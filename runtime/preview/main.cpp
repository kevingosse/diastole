// diastole-preview: runs a package off screen for the kit. JSON lines in, JSON lines out, see docs/architecture.md.
//
// It plays the runtime's part (hello, start, mounted) with data from the request instead of an app, and passes input,
// scripts and captures through DevTools. Requests run one after the other, in order. It ends when its input does.

#include "../src/win/util.h"

#include <shellapi.h>
#include <shlobj.h>

#include <cmath>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "../src/core/flood.h"
#include "../src/core/json.h"
#include "../src/core/package.h"
#include "../src/win/web_page.h"
#include "keys.h"

namespace dia::preview {

using win::ComPtr;

namespace {

constexpr UINT kLine = WM_APP + 1;   // lParam: a std::string*, one request
constexpr UINT kEnd = WM_APP + 2;    // the input is closed
constexpr UINT kNext = WM_APP + 3;   // time for the next request
constexpr UINT kEndPage = WM_APP + 4;
constexpr UINT kTask = WM_APP + 5;   // lParam: a std::function<void()>*, from another thread

constexpr UINT_PTR kTimer = 1;
constexpr UINT kHelloMs = 5000;  // the same limits as in the runtime
constexpr UINT kMountMs = 3000;
constexpr UINT kLoadErrorMs = 250;  // after an error while loading, hello isn't likely to come any more
constexpr UINT kAnswerMs = 30000;

void write_line(std::string line) {
  line += '\n';
  const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  for (size_t done = 0; done < line.size();) {
    DWORD n = 0;
    if (!WriteFile(out, line.data() + done, static_cast<DWORD>(line.size() - done), &n, nullptr) || n == 0) return;
    done += n;
  }
}

class Preview final : public win::WebPageClient {
 public:
  explicit Preview(std::filesystem::path data_folder) : data_folder_(std::move(data_folder)) {}

  bool create_window() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
      auto* self = reinterpret_cast<Preview*>(GetWindowLongPtrW(h, GWLP_USERDATA));
      return self ? self->on_window(h, m, w, l) : DefWindowProcW(h, m, w, l);
    };
    wc.hInstance = win::this_module();
    wc.lpszClassName = L"DiastolePreview";
    RegisterClassW(&wc);
    // Left of every monitor. It has to count as visible, because the browser doesn't paint hidden windows.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Diastole preview", WS_POPUP, off_screen_x(1200),
                              0, 1200, 800, nullptr, nullptr, wc.hInstance, nullptr);
    if (!window_) return false;
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
  }

  HWND window() const { return window_; }

  // Called after every message. WM_TIMER alone isn't enough: it only comes when there are no other messages, and a UI
  // can send them without end.
  void check_time() {
    if (deadline_ == 0 || GetTickCount64() < deadline_) return;
    no_limit();
    on_timeout();
  }

  void destroy() {
    page_.reset();
    environment_.reset();
    browser_folder_.reset();
    SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    DestroyWindow(window_);
  }

 private:
  enum class Phase { kClosed, kStarting, kLoading, kMounting, kRunning, kLost };

  static int off_screen_x(int width) { return GetSystemMetrics(SM_XVIRTUALSCREEN) - width - 2000; }

  LRESULT on_window(HWND h, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
      case kLine: {
        std::unique_ptr<std::string> line(reinterpret_cast<std::string*>(l));
        Json request;
        std::string why;
        if (!parse_json(*line, request, &why) || !request.is_object()) {
          write_line(to_json(Json::object().set("id", Json()).set("ok", false).set("error", "not a JSON object: " + why)));
          return 0;
        }
        queue_.push_back(std::move(request));
        PostMessageW(window_, kNext, 0, 0);
        return 0;
      }
      case kEnd:
        ended_ = true;
        PostMessageW(window_, kNext, 0, 0);
        return 0;
      case kNext:
        next();
        return 0;
      case kTask:
        (*std::unique_ptr<std::function<void()>>(reinterpret_cast<std::function<void()>*>(l)))();
        return 0;
      case kEndPage:
        if (page_ && phase_ == Phase::kLost) page_->end();
        return 0;
      case WM_TIMER:
        return 0;  // see check_time
      case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
      default:
        return DefWindowProcW(h, message, w, l);
    }
  }

  // ---- requests ----------------------------------------------------------------------------------------------------

  void next() {
    if (busy_) return;
    if (queue_.empty()) {
      if (ended_) PostQuitMessage(0);
      return;
    }
    request_ = std::move(queue_.front());
    queue_.pop_front();
    busy_ = true;
    ++turn_;

    const std::string op = request_.text("op");
    if (op == "open") return open();
    if (op == "close") {
      close();
      return done();
    }
    if (op == "log") return done(Json::object().set("log", take(log_)));
    if (op == "calls") return done(Json::object().set("calls", take(calls_)));

    const bool known = op == "eval" || op == "mouse" || op == "key" || op == "text" || op == "capture";
    if (!known) return fail("unknown op '" + op + "'");
    if (phase_ == Phase::kLost) return fail(lost_why_);
    if (phase_ != Phase::kRunning) return fail("no UI is open");
    limit(static_cast<UINT>(std::clamp(request_.num("timeout", kAnswerMs), 1.0, 600000.0)));
    if (op == "eval") return eval();
    if (op == "mouse") return mouse();
    if (op == "key") return key();
    if (op == "text") return call("Input.insertText", Json::object().set("text", request_.text("text")));
    capture();
  }

  void limit(UINT ms) {
    deadline_ = GetTickCount64() + ms;
    SetTimer(window_, kTimer, ms, nullptr);
  }
  void no_limit() {
    deadline_ = 0;
    KillTimer(window_, kTimer);
  }

  void answer(bool ok, Json fields) {
    no_limit();
    Json out = Json::object();
    const Json* id = request_.find("id");
    out.set("id", id ? *id : Json());
    out.set("ok", ok);
    if (fields.is_object())
      for (JsonMember& m : fields.members()) out.members().push_back(std::move(m));
    write_line(to_json(out));
    busy_ = false;
    // Not right here: the next request may close the page, and we may be inside one of its callbacks.
    PostMessageW(window_, kNext, 0, 0);
  }

  void done(Json fields = {}) { answer(true, std::move(fields)); }

  void fail(std::string why) {
    Json fields = Json::object().set("error", std::move(why));
    if (request_.text("op") == "open") fields.set("log", take(log_));
    answer(false, std::move(fields));
  }

  static Json take(Json& list) {
    Json out = std::move(list);
    list = Json::array();
    return out;
  }

  void on_timeout() {
    if (!busy_) return;
    switch (phase_) {
      case Phase::kStarting:
        // An earlier UI may have blocked the browser process, with requests in an endless loop for example.
        environment_->kill();
        if (!std::exchange(second_try_, true)) return load();
        return fail_open("the web view didn't start");
      case Phase::kLoading:
        return fail_open(load_error_.empty() ? "no hello within 5 s: the UI's script didn't load, or never got to the end"
                                             : "the UI's script failed while loading: " + load_error_);
      case Phase::kMounting: return fail_open("not mounted within 3 s after start: the script is stuck, or waits for something");
      default: return fail("no answer in time: the UI's script is stuck, or the promise is still pending");
    }
  }

  // ---- open and close ----------------------------------------------------------------------------------------------

  void open() {
    close();
    std::string error;
    const auto package = Package::read(path_from_utf8(request_.text("package")), error);
    if (!package) return fail(error);

    double width = 1200, height = 800;
    if (const Json* size = request_.find("size"); size && size->is_array() && size->items().size() == 2 &&
                                                  size->items()[0].is_number() && size->items()[1].is_number()) {
      width = size->items()[0].number();
      height = size->items()[1].number();
    }
    const double scale = request_.num("scale", 1);
    if (!(width >= 1 && height >= 1 && scale >= 0.25 && scale <= 8 && width * scale <= 16384 && height * scale <= 16384))
      return fail("bad size or scale");
    const RECT bounds{0, 0, static_cast<LONG>(std::lround(width * scale)), static_cast<LONG>(std::lround(height * scale))};
    SetWindowPos(window_, nullptr, off_screen_x(bounds.right), 0, bounds.right, bounds.bottom, SWP_NOZORDER | SWP_NOACTIVATE);

    package_ = package;
    options_ = {};
    options_.parent = window_;
    options_.bounds = bounds;
    options_.background = static_cast<uint32_t>(request_.num("background", 0xFFFFFF));
    options_.scale = scale;
    options_.init = request_.text("init");
    second_try_ = false;
    load();
  }

  void load() {
    page_.reset();
    if (!environment_ || environment_->ended()) {
      if (!browser_folder_) {
        browser_folder_ = std::make_shared<win::BrowserFolder>(data_folder_, [window = window_](std::function<void()> task) {
          PostMessageW(window, kTask, 0, reinterpret_cast<LPARAM>(new std::function<void()>(std::move(task))));
        });
      }
      environment_ = win::WebEnvironment::start(browser_folder_);
    }
    phase_ = Phase::kStarting;
    limit(static_cast<UINT>(environment_->patience()));
    page_ = std::make_unique<win::WebPage>(environment_, package_, options_, *this);
  }

  void close() {
    page_.reset();
    meter_ = FloodMeter();
    flooded_ = false;
    phase_ = Phase::kClosed;
    log_ = Json::array();
    calls_ = Json::array();
    buttons_ = 0;
    held_ = 0;
    load_error_.clear();
    if (buffer_) buffer_->Close();
    buffer_.Reset();
  }

  // The page stays until the next request, but it's of no use any more.
  void fail_open(std::string why) {
    phase_ = Phase::kLost;
    lost_why_ = why;
    fail(std::move(why));
  }

  void start() {
    phase_ = Phase::kMounting;
    limit(kMountMs);
    post_streams();
    Json message = Json::object();
    const Json* data = request_.find("data");
    const Json* state = request_.find("state");
    message.set("t", "start");
    message.set("data", data && data->is_object() ? *data : Json::object());
    message.set("state", state ? *state : Json());
    message.set("reason", "preview");
    page_->post(to_json(message));
    // Without this the page would believe that its window is in the background: no focus rings, no caret.
    page_->devtools("Emulation.setFocusEmulationEnabled", R"({"enabled":true})", nullptr);
  }

  void post_streams() {
    const Json* streams = request_.find("streams");
    if (!streams || !streams->is_object() || streams->members().empty()) return;
    std::vector<float> values;
    Json layout = Json::object();
    for (const JsonMember& m : streams->members()) {
      if (!m.value.is_array()) continue;
      const size_t offset = values.size();
      for (const Json& v : m.value.items()) values.push_back(v.is_number() ? static_cast<float>(v.number()) : 0.0f);
      layout.set(m.key, Json::array().push(uint64_t{offset}).push(uint64_t{values.size() - offset}));
    }
    BYTE* memory = nullptr;
    const size_t bytes = std::max<size_t>(values.size() * sizeof(float), 4);
    if (FAILED(environment_->get()->CreateSharedBuffer(bytes, &buffer_)) || FAILED(buffer_->get_Buffer(&memory))) return;
    memcpy(memory, values.data(), values.size() * sizeof(float));
    page_->post_buffer(buffer_.Get(), to_json(Json::object().set("streams", std::move(layout))));
  }

  // ---- what the page does ------------------------------------------------------------------------------------------

  void page_loading() override {
    phase_ = Phase::kLoading;
    limit(kHelloMs);
  }

  void page_lost(bool, std::string why) override {
    PostMessageW(window_, kEndPage, 0, 0);  // it may still be at work, but it can't end in here
    const bool opening = phase_ == Phase::kStarting || phase_ == Phase::kLoading || phase_ == Phase::kMounting;
    if (busy_ && opening) return fail_open(std::move(why));
    phase_ = Phase::kLost;
    lost_why_ = "the UI is gone: " + why;
    if (busy_) fail(lost_why_);
  }

  bool page_key(UINT, bool, bool) override { return false; }
  void page_focus(bool) override {}

  void add_log(const char* level, std::string text) {
    if (log_.items().size() < 1000) log_.push(Json::object().set("l", level).set("m", std::move(text)));
  }

  void page_message(std::string text) override {
    if (flooded_) return;
    if (meter_.add(text.size(), static_cast<double>(GetTickCount64()))) {
      flooded_ = true;
      return page_lost(false, "it flooded the app with messages");
    }
    Json m;
    std::string why;
    if (!parse_json(text, m, &why) || !m.is_object()) return add_log("error", "the UI sent something that isn't a message: " + why);
    const std::string type = m.text("t");
    if (type == "log") {
      const std::string level = m.text("l");
      add_log(level == "error" || level == "warn" ? level.c_str() : "info", m.text("m"));
    } else if (type == "_warn") {
      add_log("warn", m.text("m"));
    } else if (type == "_error") {
      // Once it has said hello, the UI reports its own errors.
      if (phase_ != Phase::kLoading) return;
      if (load_error_.empty()) load_error_ = m.text("m");
      add_log("error", m.text("m"));
      limit(kLoadErrorMs);
    } else if (type == "hello") {
      if (phase_ == Phase::kLoading) start();
    } else if (type == "mounted") {
      if (phase_ != Phase::kMounting) return;
      phase_ = Phase::kRunning;
      done(Json::object().set("marks", m.num("marks")).set("ms", m.num("ms")).set("log", take(log_)));
    } else if (type == "call") {
      on_call(m);
    } else if (type == "fatal") {
      const std::string message = m.text("m");
      if (phase_ == Phase::kLoading || phase_ == Phase::kMounting) return fail_open("the UI gave up: " + message);
      add_log("error", "fatal: " + message);
    } else if (type == "blank") {
      add_log("error", "the UI went blank");
    }
  }

  void on_call(const Json& m) {
    const Json* args = m.find("a");
    calls_.push(Json::object().set("m", m.text("m")).set("a", args && args->is_array() ? *args : Json::array()));
    const Json* id = m.find("id");
    if (!id) return;
    // There is no app here. The kit can bring prepared answers, by command name.
    const Json* answers = request_answers();
    const Json* value = answers ? answers->find(m.text("m")) : nullptr;
    Json reply = Json::object().set("t", value ? "ret" : "fail").set("id", *id);
    if (value) reply.set("v", *value);
    else reply.set("e", "the preview has no app behind it");
    page_->post(to_json(reply));
  }

  const Json* request_answers() {
    if (request_.text("op") == "open") {
      const Json* answers = request_.find("answers");
      answers_ = answers ? *answers : Json();
    }
    return answers_.is_object() ? &answers_ : nullptr;
  }

  // ---- input, scripts, captures ------------------------------------------------------------------------------------

  // Runs a DevTools command and answers the request with what `convert` makes of its result.
  void call(const char* method, const Json& params, std::function<void(const Json&)> convert = nullptr) {
    page_->devtools(method, to_json(params), [this, turn = turn_, convert = std::move(convert)](bool ok, std::string text) {
      if (turn != turn_ || !busy_) return;  // too late, it has already been answered
      Json result;
      parse_json(text, result);
      if (!ok) return fail(result.text("message", text));
      if (convert) convert(result);
      else done();
    });
  }

  void eval() {
    call("Runtime.evaluate",
         Json::object()
             .set("expression", request_.text("js"))
             .set("awaitPromise", true)
             .set("returnByValue", true)
             .set("userGesture", true),
         [this](const Json& r) {
           if (const Json* e = r.find("exceptionDetails")) {
             const Json* exception = e->find("exception");
             std::string why = exception ? exception->text("description", exception->text("value")) : "";
             return fail(why.empty() ? e->text("text", "the script threw") : why);
           }
           const Json* result = r.find("result");
           const Json* value = result ? result->find("value") : nullptr;
           done(Json::object().set("value", value ? *value : Json()));
         });
  }

  void mouse() {
    const std::string type = request_.text("type");
    const std::string button = request_.text("button", "left");
    const int bit = button == "right" ? 2 : button == "middle" ? 4 : 1;
    Json p = Json::object();
    p.set("x", request_.num("x")).set("y", request_.num("y"));
    p.set("modifiers", held_ | parse_modifiers(request_.find("mods")));
    if (type == "move") {
      p.set("type", "mouseMoved").set("button", buttons_ & 1 ? "left" : buttons_ & 2 ? "right" : buttons_ & 4 ? "middle" : "none");
    } else if (type == "down" || type == "up") {
      buttons_ = type == "down" ? buttons_ | bit : buttons_ & ~bit;
      p.set("type", type == "down" ? "mousePressed" : "mouseReleased").set("button", button).set("clickCount", request_.num("clicks", 1));
    } else if (type == "wheel") {
      p.set("type", "mouseWheel").set("deltaX", request_.num("dx")).set("deltaY", request_.num("dy"));
    } else {
      return fail("mouse 'type' must be move, down, up or wheel");
    }
    p.set("buttons", buttons_);
    call("Input.dispatchMouseEvent", p);
  }

  void key() {
    const std::string type = request_.text("type");
    const std::string name = request_.text("key");
    if (type != "down" && type != "up") return fail("key 'type' must be down or up");
    const Key k = find_key(name);
    held_ = type == "down" ? held_ | k.modifier : held_ & ~k.modifier;
    const int mods = held_ | parse_modifiers(request_.find("mods"));
    const bool types = type == "down" && !k.text.empty() && !(mods & (kAlt | kControl | kMeta));
    Json p = Json::object();
    p.set("type", type == "up" ? "keyUp" : types ? "keyDown" : "rawKeyDown");
    p.set("key", name).set("code", k.code).set("windowsVirtualKeyCode", k.virtual_key).set("modifiers", mods);
    if (types) p.set("text", k.text).set("unmodifiedText", k.text);
    call("Input.dispatchKeyEvent", p);
  }

  void capture() {
    std::optional<win::WebPage::Clip> clip;
    if (const Json* c = request_.find("clip"); c && c->is_array() && c->items().size() == 4) {
      double v[4] = {};
      for (int i = 0; i < 4; ++i) v[i] = c->items()[i].is_number() ? c->items()[i].number() : 0;
      clip = {v[0], v[1], v[2], v[3]};
    }
    page_->capture(path_from_utf8(request_.text("path")), clip, [this, turn = turn_](std::string error) {
      if (turn != turn_ || !busy_) return;  // too late, it has already been answered
      if (error.empty()) done();
      else fail(std::move(error));
    });
  }

  HWND window_ = nullptr;
  std::filesystem::path data_folder_;
  std::shared_ptr<win::BrowserFolder> browser_folder_;
  std::shared_ptr<win::WebEnvironment> environment_;
  std::unique_ptr<win::WebPage> page_;
  std::shared_ptr<const Package> package_;
  win::WebPage::Options options_;
  bool second_try_ = false;
  ComPtr<ICoreWebView2SharedBuffer> buffer_;

  std::deque<Json> queue_;
  Json request_, answers_;
  bool busy_ = false, ended_ = false;
  uint64_t turn_ = 0;
  ULONGLONG deadline_ = 0;  // for the request that is running, 0 if there is none

  FloodMeter meter_;
  bool flooded_ = false;

  Phase phase_ = Phase::kClosed;
  std::string lost_why_, load_error_;
  Json log_ = Json::array(), calls_ = Json::array();
  int buttons_ = 0, held_ = 0;
};

void read_input(HWND window) {
  const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
  std::string pending;
  char chunk[16384];
  for (DWORD n = 0; ReadFile(in, chunk, sizeof chunk, &n, nullptr) && n > 0;) {
    pending.append(chunk, n);
    size_t start = 0;
    for (size_t end; (end = pending.find('\n', start)) != std::string::npos; start = end + 1) {
      std::string line = pending.substr(start, end - start);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (!line.empty()) PostMessageW(window, kLine, 0, reinterpret_cast<LPARAM>(new std::string(std::move(line))));
    }
    pending.erase(0, start);
  }
  if (!pending.empty()) PostMessageW(window, kLine, 0, reinterpret_cast<LPARAM>(new std::string(std::move(pending))));
  PostMessageW(window, kEnd, 0, 0);
}

std::filesystem::path default_data_folder() {
  PWSTR local = nullptr;
  std::filesystem::path path;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) path = local;
  CoTaskMemFree(local);
  return path / L"Diastole" / L"preview";
}

int run(int argc, wchar_t** argv) {
  std::filesystem::path data_folder = default_data_folder();
  for (int i = 1; i + 1 < argc; ++i)
    if (std::wstring_view(argv[i]) == L"--data-dir") data_folder = argv[i + 1];
  std::error_code ec;
  std::filesystem::create_directories(data_folder, ec);

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
  {
    Preview preview(std::move(data_folder));
    if (!preview.create_window()) return 1;
    std::thread(read_input, preview.window()).detach();
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
      preview.check_time();
    }
    preview.destroy();
  }
  CoUninitialize();
  return 0;
}

}  // namespace

}  // namespace dia::preview

int wmain(int argc, wchar_t** argv) { return dia::preview::run(argc, argv); }
