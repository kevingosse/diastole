#include "web_surface.h"

#include <cmath>
#include <utility>

namespace dia::win {

namespace {

constexpr wchar_t kWindowClass[] = L"DiastoleSurface";

LRESULT CALLBACK surface_window(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_ERASEBKGND) {
    // Seen only for a moment, if at all: when the window grows faster than the page paints.
    RECT area;
    GetClientRect(window, &area);
    const HBRUSH brush = CreateSolidBrush(static_cast<COLORREF>(GetWindowLongPtrW(window, GWLP_USERDATA)));
    FillRect(reinterpret_cast<HDC>(w), &area, brush);
    DeleteObject(brush);
    return 1;
  }
  return DefWindowProcW(window, message, w, l);
}

}  // namespace

bool is_rescue_key(UINT virtual_key) {
  const auto held = [](int key) { return GetKeyState(key) < 0; };
  return virtual_key == VK_F12 && held(VK_CONTROL) && held(VK_SHIFT) && !held(VK_MENU);
}

void WebSurface::register_window_class() {
  WNDCLASSW c{};
  c.lpfnWndProc = surface_window;
  c.hInstance = this_module();
  c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  c.lpszClassName = kWindowClass;
  RegisterClassW(&c);  // fails harmlessly if another view did it already
}

WebSurface::WebSurface(Site& site, HWND container, SIZE size, uint32_t background, std::shared_ptr<WebEnvironment> environment,
                       std::shared_ptr<const Package> package, SurfaceClient& client)
    : site_(site), client_(std::make_shared<SurfaceClient*>(&client)) {
  // A page isn't drawn into its window but on top of it, and of ordinary windows in front of it, too. So nothing but
  // another UI could hide it while it isn't ready. That's why it waits outside the container's visible area.
  //
  // No WS_CLIPSIBLINGS: with it, about one in a hundred swaps shows neither UI for a frame, because Windows gives the
  // raised window its area only after it has taken it from the old one.
  window_ = CreateWindowExW(0, kWindowClass, nullptr, WS_CHILD | WS_CLIPCHILDREN, -size.cx, 0, size.cx, size.cy, container, nullptr,
                            this_module(), nullptr);
  SetWindowLongPtrW(window_, GWLP_USERDATA, RGB(background >> 16 & 255, background >> 8 & 255, background & 255));
  SetWindowPos(window_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

  WebPage::Options options;
  options.parent = window_;
  options.bounds = {0, 0, size.cx, size.cy};
  options.background = background;
  page_ = std::make_unique<WebPage>(std::move(environment), std::move(package), std::move(options), static_cast<WebPageClient&>(*this));
  site_.surface_added(*this);
}

WebSurface::~WebSurface() {
  site_.surface_removed(*this);
  client_.reset();
  page_.reset();
  DestroyWindow(window_);
}

void WebSurface::later(std::function<void(SurfaceClient&)> call) {
  site_.post([weak = std::weak_ptr(client_), call = std::move(call)] {
    if (const auto client = weak.lock()) call(**client);
  });
}

void WebSurface::page_loading() {
  later([](SurfaceClient& c) { c.surface_loading(); });
}

void WebSurface::page_message(std::string text) {
  later([text = std::move(text)](SurfaceClient& c) { c.surface_message(text); });
}

void WebSurface::page_lost(bool browser, std::string why) {
  later([browser, why = std::move(why)](SurfaceClient& c) { c.surface_lost(browser ? Loss::kBrowser : Loss::kSurface, why); });
}

bool WebSurface::page_key(UINT virtual_key, bool down, bool repeat) {
  if (!is_rescue_key(virtual_key)) return false;
  if (down && !repeat) site_.rescue_key_pressed();
  return true;
}

void WebSurface::send_streams() {
  if (ICoreWebView2SharedBuffer* buffer = site_.stream_buffer()) page_->post_buffer(buffer, site_.stream_layout());
}

void WebSurface::capture(const std::string& path, std::function<void(std::string error)> done) {
  page_->capture(path_from_utf8(path), std::nullopt, std::move(done));
}

void WebSurface::measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) {
  const std::string script = R"js(new Promise(done => {
    const gaps = [], ms = )js" + std::to_string(std::lround(ms)) + R"js(, end = performance.now() + ms;
    setTimeout(() => done(gaps), ms + 500);  // in case there are no frames
    let last = 0;
    requestAnimationFrame(function next(now) {
      if (last) gaps.push(now - last);
      last = now;
      if (performance.now() < end) requestAnimationFrame(next); else done(gaps);
    });
  }))js";
  page_->run_script(script, [done = std::move(done)](const Json& value, std::string error) {
    std::vector<double> frames;
    if (value.is_array())
      for (const Json& v : value.items())
        if (v.is_number()) frames.push_back(v.number());
    done(std::move(frames), std::move(error));
  });
}

void WebSurface::raise() {
  SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
  if (!std::exchange(in_view_, true)) page_->window_moved();
}

void WebSurface::resize(SIZE size) {
  SetWindowPos(window_, nullptr, in_view_ ? 0 : -size.cx, 0, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
  page_->set_bounds({0, 0, size.cx, size.cy});
}

bool WebSurface::has_focus() const {
  // The page's own report comes a little late, and Windows doesn't know about pages in all cases.
  const HWND focus = GetFocus();
  return has_focus_ || focus == window_ || IsChild(window_, focus);
}

}  // namespace dia::win
