// diastole-preview on Windows: a WebView2 in a window left of all monitors. Input, scripts and captures go through DevTools.

#include "../src/win/util.h"

#include <shlobj.h>

#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "../src/win/web_page.h"
#include "driver.h"

namespace dia::preview {

namespace {

constexpr UINT kTask = WM_APP + 1;  // lParam: a std::function<void()>*
constexpr UINT_PTR kTimer = 1;
constexpr int kMostBrowsers = 8;  // at the same time. More previews than that share the last one

void post_to(HWND window, std::function<void()> task) {
  PostMessageW(window, kTask, 0, reinterpret_cast<LPARAM>(new std::function<void()>(std::move(task))));
}

class WinPage final : public Page, win::WebPageClient {
 public:
  WinPage(std::shared_ptr<win::WebEnvironment> environment, HWND window, RECT bounds, const Options& options, Client& client)
      : window_(window), environment_(std::move(environment)), client_(client) {
    win::WebPage::Options o;
    o.parent = window;
    o.bounds = bounds;
    o.background = options.background;
    o.scale = options.scale;
    o.init = options.init;
    page_ = std::make_shared<win::WebPage>(environment_, options.package, o, static_cast<win::WebPageClient&>(*this));
  }
  ~WinPage() override {
    page_.reset();
    if (buffer_) buffer_->Close();
  }

  void stop() override {
    // Not right here: it could be the page that called.
    post_to(window_, [page = std::weak_ptr(page_)] {
      if (const auto p = page.lock()) p->end();
    });
  }

  void post(const std::string& message) override { page_->post(message); }

  void post_streams(const std::vector<float>& values, const Json& layout) override {
    BYTE* memory = nullptr;
    const size_t bytes = std::max<size_t>(values.size() * sizeof(float), 4);
    if (FAILED(environment_->get()->CreateSharedBuffer(bytes, &buffer_)) || FAILED(buffer_->get_Buffer(&memory))) return;
    memcpy(memory, values.data(), values.size() * sizeof(float));
    page_->post_buffer(buffer_.Get(), to_json(Json::object().set("streams", layout)));
  }

  void eval(const std::string& script, std::function<void(Json, std::string)> done) override {
    const Json params = Json::object().set("expression", script).set("awaitPromise", true).set("returnByValue", true).set("userGesture", true);
    page_->devtools("Runtime.evaluate", to_json(params), [done = std::move(done)](bool ok, std::string text) {
      Json r;
      parse_json(text, r);
      if (!ok) return done({}, r.text("message", text));
      if (const Json* e = r.find("exceptionDetails")) {
        const Json* exception = e->find("exception");
        std::string why = exception ? exception->text("description", exception->text("value")) : "";
        return done({}, why.empty() ? e->text("text", "the script threw") : why);
      }
      const Json* result = r.find("result");
      const Json* value = result ? result->find("value") : nullptr;
      done(value ? *value : Json(), "");
    });
  }

  void mouse(const Mouse& m, Done done) override {
    const auto name = [](int button) { return button & 1 ? "left" : button & 2 ? "right" : button & 4 ? "middle" : "none"; };
    Json p = Json::object();
    p.set("x", m.x).set("y", m.y).set("modifiers", m.modifiers).set("buttons", m.buttons);
    switch (m.type) {
      case Mouse::Type::kMove: p.set("type", "mouseMoved").set("button", name(m.buttons)); break;
      case Mouse::Type::kDown: p.set("type", "mousePressed").set("button", name(m.button)).set("clickCount", m.clicks); break;
      case Mouse::Type::kUp: p.set("type", "mouseReleased").set("button", name(m.button)).set("clickCount", m.clicks); break;
      case Mouse::Type::kWheel: p.set("type", "mouseWheel").set("deltaX", m.dx).set("deltaY", m.dy); break;
    }
    call("Input.dispatchMouseEvent", p, std::move(done));
  }

  void key(const KeyStroke& s, Done done) override {
    const bool types = s.down && !s.key.text.empty() && !(s.modifiers & (kAlt | kControl | kMeta));
    Json p = Json::object();
    p.set("type", !s.down ? "keyUp" : types ? "keyDown" : "rawKeyDown");
    p.set("key", s.name).set("code", s.key.code).set("windowsVirtualKeyCode", s.key.virtual_key).set("modifiers", s.modifiers);
    if (types) p.set("text", s.key.text).set("unmodifiedText", s.key.text);
    call("Input.dispatchKeyEvent", p, std::move(done));
  }

  void type(const std::string& text, Done done) override { call("Input.insertText", Json::object().set("text", text), std::move(done)); }

  void capture(const std::filesystem::path& file, const std::optional<std::array<double, 4>>& c, Done done) override {
    std::optional<win::WebPage::Clip> clip;
    if (c) clip = {(*c)[0], (*c)[1], (*c)[2], (*c)[3]};
    page_->capture(file, clip, std::move(done));
  }

 private:
  void call(const char* method, const Json& params, Done done) {
    page_->devtools(method, to_json(params), [done = std::move(done)](bool ok, std::string text) {
      Json result;
      if (!ok) parse_json(text, result);
      done(ok ? "" : result.text("message", text));
    });
  }

  void page_loading() override {
    client_.page_loading();
    // Without this the page would believe that its window is in the background: no focus rings, no caret.
    page_->devtools("Emulation.setFocusEmulationEnabled", R"({"enabled":true})", nullptr);
  }
  void page_message(std::string text) override { client_.page_message(std::move(text)); }
  void page_lost(bool, std::string why) override { client_.page_lost(std::move(why)); }
  bool page_key(UINT, bool, bool) override { return false; }
  void page_focus(bool) override {}

  const HWND window_;
  const std::shared_ptr<win::WebEnvironment> environment_;
  Client& client_;
  std::shared_ptr<win::WebPage> page_;
  win::ComPtr<ICoreWebView2SharedBuffer> buffer_;
};

class WinHost final : public Host {
 public:
  explicit WinHost(std::filesystem::path data_folder) : data_folder_(std::move(data_folder)) {}

  int run() {
    if (!create_window()) return 1;
    driver_.start();
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
      // WM_TIMER alone isn't enough: it only comes when there are no other messages, and a UI can send them without end.
      if (deadline_ == 0 || GetTickCount64() < deadline_) continue;
      start_timer(0);
      driver_.time_is_up();
    }
    driver_.close_page();
    environment_.reset();
    browser_folder_.reset();
    DestroyWindow(window_);
    return 0;
  }

 private:
  bool create_window() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = on_window;
    wc.hInstance = win::this_module();
    wc.lpszClassName = L"DiastolePreview";
    RegisterClassW(&wc);
    // Left of every monitor. It has to count as visible, because the browser doesn't paint hidden windows.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Diastole preview", WS_POPUP, off_screen_x(1200),
                              0, 1200, 800, nullptr, nullptr, wc.hInstance, nullptr);
    if (window_) ShowWindow(window_, SW_SHOWNOACTIVATE);
    return window_ != nullptr;
  }

  static int off_screen_x(int width) { return GetSystemMetrics(SM_XVIRTUALSCREEN) - width - 2000; }

  static LRESULT CALLBACK on_window(HWND h, UINT message, WPARAM w, LPARAM l) {
    if (message == kTask) (*std::unique_ptr<std::function<void()>>(reinterpret_cast<std::function<void()>*>(l)))();
    else if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    else if (message != WM_TIMER) return DefWindowProcW(h, message, w, l);
    return 0;
  }

  std::unique_ptr<Page> open_page(const Page::Options& options, Page::Client& client) override {
    if (!environment_ || environment_->ended()) {
      if (!browser_folder_) browser_folder_ = take_folder();
      environment_ = win::WebEnvironment::start(browser_folder_);
    }
    const RECT bounds{0, 0, std::lround(options.width * options.scale), std::lround(options.height * options.scale)};
    SetWindowPos(window_, nullptr, off_screen_x(bounds.right), 0, bounds.right, bounds.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    return std::make_unique<WinPage>(environment_, window_, bounds, options, client);
  }

  // Every preview has a browser of its own. A stuck UI could block the others otherwise, and once in a while a browser ends
  // together with the program that started it, although others have pages in it.
  std::shared_ptr<win::BrowserFolder> take_folder() {
    for (int i = 1;; ++i) {
      std::filesystem::path path = data_folder_;
      if (i > 1) path += L"-" + std::to_wstring(i);
      auto folder = std::make_shared<win::BrowserFolder>(std::move(path), [this](std::function<void()> task) { post(std::move(task)); });
      if (folder->take_alone() || i == kMostBrowsers) return folder;
    }
  }

  double patience() override { return environment_->patience(); }
  void end_browser() override { environment_->kill(); }

  void post(std::function<void()> task) override { post_to(window_, std::move(task)); }
  double now() override { return static_cast<double>(GetTickCount64()); }
  void quit() override { PostQuitMessage(0); }

  void start_timer(double ms) override {
    deadline_ = ms > 0 ? GetTickCount64() + static_cast<ULONGLONG>(ms) : 0;
    if (deadline_) SetTimer(window_, kTimer, static_cast<UINT>(ms), nullptr);
    else KillTimer(window_, kTimer);
  }

  const std::filesystem::path data_folder_;
  HWND window_ = nullptr;
  std::shared_ptr<win::BrowserFolder> browser_folder_;
  std::shared_ptr<win::WebEnvironment> environment_;
  ULONGLONG deadline_ = 0;
  Driver driver_{*this};
};

std::filesystem::path default_data_folder() {
  win::CoString local;
  SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, local.out());
  return std::filesystem::path(local.view()) / L"Diastole" / L"preview";
}

int run(int argc, wchar_t** argv) {
  std::filesystem::path data_folder = default_data_folder();
  for (int i = 1; i + 1 < argc; ++i)
    if (std::wstring_view(argv[i]) == L"--data-dir") data_folder = argv[i + 1];
  std::error_code ec;
  std::filesystem::create_directories(data_folder, ec);

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
  const int result = WinHost(std::move(data_folder)).run();
  CoUninitialize();
  return result;
}

}  // namespace

}  // namespace dia::preview

int wmain(int argc, wchar_t** argv) { return dia::preview::run(argc, argv); }
