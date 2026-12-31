#include "win_view.h"

#include "processes.h"
#ifdef DIA_WITH_ENGINE
#include "engine_surface.h"
#endif

#include <realtimeapiset.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace dia {

bool View::check_parent(void* parent, std::string& error) {
  const HWND window = static_cast<HWND>(parent);
  if (!IsWindow(window)) error = "parent isn't a window";
  else if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) error = "the parent window belongs to another thread";
  else return true;
  return false;
}

std::shared_ptr<View> View::open(Config config, std::string& error) {
  const auto view = std::make_shared<win::WinView>(std::move(config));
  return view->open(error) ? view : nullptr;
}

namespace win {

namespace {

constexpr wchar_t kContainerClass[] = L"DiastoleView";
constexpr wchar_t kMessageClass[] = L"DiastoleMessages";
constexpr UINT kTasks = WM_APP + 1;

constexpr double kEngineMs = 5000;  // for an engine surface to start

// Hooks belong to a thread, and a thread may have several views. One is for the reserved key, one for windows that move.
struct HookedViews {
  HHOOK messages = nullptr;
  HWINEVENTHOOK moves = nullptr;
  std::vector<WinView*> views;
};
thread_local HookedViews t_hooked;

void register_classes(WNDPROC container, WNDPROC messages) {
  WNDCLASSW c{};
  c.hInstance = this_module();
  c.lpfnWndProc = container;
  c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  c.lpszClassName = kContainerClass;
  RegisterClassW(&c);
  c.lpfnWndProc = messages;
  c.hCursor = nullptr;
  c.lpszClassName = kMessageClass;
  RegisterClassW(&c);
  WebSurface::register_window_class();
}

}  // namespace

// ---- opening and closing --------------------------------------------------------------------------------------------

bool WinView::open(std::string& error) {
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (com == RPC_E_CHANGED_MODE) {
    error = "this thread uses COM in multi-threaded mode; a view needs a thread with CoInitializeEx(COINIT_APARTMENTTHREADED), or none yet";
    return false;
  }
  owns_com_ = SUCCEEDED(com);
  if (!create_windows(error)) return false;
  begin();
  return true;
}

bool WinView::create_windows(std::string& error) {
  register_classes(container_window, message_window);
  RECT room{};
  GetClientRect(parent(), &room);
  bounds_ = {0, 0, room.right, room.bottom};
  messages_ = CreateWindowExW(0, kMessageClass, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, this_module(), this);
  container_ = CreateWindowExW(0, kContainerClass, nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE, 0, 0, room.right, room.bottom, parent(), nullptr,
                               this_module(), this);
  if (container_ && messages_) timer_ = CreateThreadpoolTimer(timer_callback, this, nullptr);
  if (!timer_) {
    error = "a window couldn't be created: " + hresult_text(HRESULT_FROM_WIN32(GetLastError()));
    return false;
  }
  if (t_hooked.views.empty()) {
    t_hooked.messages = SetWindowsHookExW(WH_GETMESSAGE, message_hook, nullptr, GetCurrentThreadId());
    t_hooked.moves = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, move_hook, GetCurrentProcessId(),
                                     GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
  }
  t_hooked.views.push_back(this);
  return true;
}

WinView::~WinView() { close(); }

void WinView::end_platform() {
  if (std::erase(t_hooked.views, this) && t_hooked.views.empty()) {
    if (t_hooked.messages) UnhookWindowsHookEx(std::exchange(t_hooked.messages, nullptr));
    if (t_hooked.moves) UnhookWinEvent(std::exchange(t_hooked.moves, nullptr));
  }
  drop_stream_buffer();
  environment_.reset();
  browser_folder_.reset();
  if (container_) DestroyWindow(container_);
  if (timer_) {
    SetThreadpoolTimer(timer_, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(timer_, TRUE);
    CloseThreadpoolTimer(std::exchange(timer_, nullptr));
  }
  if (messages_) DestroyWindow(std::exchange(messages_, nullptr));
  if (std::exchange(owns_com_, false)) CoUninitialize();
}

// ---- windows --------------------------------------------------------------------------------------------------------

LRESULT CALLBACK WinView::container_window(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
  auto* const self = reinterpret_cast<WinView*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  switch (message) {
    case WM_ERASEBKGND: {
      if (!self) break;
      const uint32_t c = self->config_.background;  // seen until the first UI is ready
      RECT area;
      GetClientRect(window, &area);
      const HBRUSH brush = CreateSolidBrush(RGB(c >> 16 & 255, c >> 8 & 255, c & 255));
      FillRect(reinterpret_cast<HDC>(w), &area, brush);
      DeleteObject(brush);
      return 1;
    }
    case WM_SETFOCUS:
      if (self) self->focus();
      return 0;
    case WM_DESTROY:
      // The app's window goes away before dia_close. The surfaces have to end while their windows still exist.
      if (self) {
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        self->container_ = nullptr;
        self->close();
      }
      return 0;
  }
  return DefWindowProcW(window, message, w, l);
}

LRESULT CALLBACK WinView::message_window(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
  if (message != kTasks) return DefWindowProcW(window, message, w, l);
  // The pointer keeps the view alive: an event handler may close it.
  auto* const self = reinterpret_cast<WinView*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  const auto alive = self->shared_from_this();
  self->run_tasks();
  return 0;
}

// Keys go to the window with the focus. If that's a page, WebView2 tells us. If it's one of the app's own windows, this
// hook sees them, before the app does.
LRESULT CALLBACK WinView::message_hook(int code, WPARAM taken, LPARAM message) {
  auto& m = *reinterpret_cast<MSG*>(message);
  if (code == HC_ACTION && taken == PM_REMOVE && (m.message == WM_KEYDOWN || m.message == WM_KEYUP) && is_rescue_key(static_cast<UINT>(m.wParam))) {
    const bool pressed = m.message == WM_KEYDOWN && !(m.lParam & 1 << 30);  // bit 30: it was down already
    const HWND root = GetAncestor(m.hwnd, GA_ROOT);
    for (WinView* v : t_hooked.views) {
      if (GetAncestor(v->container_, GA_ROOT) != root) continue;
      if (pressed) v->rescue_key_pressed();
      m.message = WM_NULL;
    }
  }
  return CallNextHookEx(nullptr, code, taken, message);
}

void CALLBACK WinView::move_hook(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
  if (object != OBJID_WINDOW) return;
  for (WinView* v : t_hooked.views) {
    if (window != v->container_ && !IsChild(window, v->container_)) continue;
    if (std::exchange(v->moved_, true)) continue;
    v->post([v] {
      v->moved_ = false;
      for (ViewSurface* s : v->surfaces()) s->window_moved();
    });
  }
}

void WinView::place_container(const Bounds& b) {
  SetWindowPos(container_, nullptr, b.x, b.y, std::max(0, b.width), std::max(0, b.height), SWP_NOZORDER | SWP_NOACTIVATE);
}

std::string WinView::window_title() {
  wchar_t text[300] = L"";
  GetWindowTextW(GetAncestor(parent(), GA_ROOT), text, static_cast<int>(std::size(text)));
  return to_utf8(text);
}

// ---- the message loop and the clock ---------------------------------------------------------------------------------

void WinView::wake_loop() {
  if (messages_) PostMessageW(messages_, kTasks, 0, 0);
}

double WinView::now() {
  // This clock stands still while the PC sleeps, so nobody is blamed for not answering meanwhile.
  ULONGLONG time = 0;
  QueryUnbiasedInterruptTimePrecise(&time);
  return static_cast<double>(time) / 10000;
}

void WinView::start_timer(double ms) {
  if (ms == kNever) return SetThreadpoolTimer(timer_, nullptr, 0, 0);
  LARGE_INTEGER due;
  due.QuadPart = -std::llround(ms * 10000);  // negative: from now on
  FILETIME time{due.LowPart, static_cast<DWORD>(due.HighPart)};
  SetThreadpoolTimer(timer_, &time, 0, static_cast<DWORD>(ms / 20));  // may be 5 % late, together with others
}

// ---- surfaces -------------------------------------------------------------------------------------------------------

void WinView::start_browser() {
  if (!browser_folder_)
    browser_folder_ = std::make_shared<BrowserFolder>(config_.data_folder / L"webview", [this](std::function<void()> task) { post(std::move(task)); });
  environment_ = WebEnvironment::start(browser_folder_);
}

void WinView::end_browser() {
  if (environment_) environment_->kill();  // the next surface starts a new one
}

std::unique_ptr<Surface> WinView::create_surface(std::shared_ptr<const Package> package, [[maybe_unused]] bool engine, SurfaceClient& client) {
  auto& site = static_cast<ViewSurface::Site&>(*this);
#ifdef DIA_WITH_ENGINE
  config_.use_engine = engine;
  if (engine && package->find("engine/ui.js")) {
    if (engine_problem().empty()) {
      start_limit_ = kEngineMs;
      return make_engine_surface(site, container_, page_size(), config_.background, package, config_.desk, stream_values(), client);
    }
    core_->warn("A web view draws the UI, because Diastole's own engine can't run here: " + engine_problem());
  }
#endif
  if (!environment_ || environment_->ended()) {
    drop_stream_buffer();
    start_browser();
  }
  start_limit_ = environment_->patience();
  return std::make_unique<WebSurface>(site, static_cast<WebSurface::Streams&>(*this), container_, page_size(), config_.background, environment_,
                                      std::move(package), client);
}

ICoreWebView2SharedBuffer* WinView::buffer() {
  const size_t bytes = config_.desk->stream_floats() * sizeof(float);
  if (stream_buffer_ || bytes == 0 || !environment_ || !environment_->get()) return stream_buffer_.Get();
  BYTE* memory = nullptr;
  if (FAILED(environment_->get()->CreateSharedBuffer(bytes, &stream_buffer_)) || FAILED(stream_buffer_->get_Buffer(&memory))) {
    stream_buffer_.Reset();
    return nullptr;
  }
  share_streams(reinterpret_cast<float*>(memory));
  return stream_buffer_.Get();
}

void WinView::drop_stream_buffer() {
  share_streams(nullptr);
  if (stream_buffer_) stream_buffer_->Close();
  stream_buffer_.Reset();
}

// ---- for the tools --------------------------------------------------------------------------------------------------

WinView::Window WinView::window() {
  const Size size = page_size();
  const ViewSurface* const s = surface();
  const double scale = s ? s->scale() : GetDpiForWindow(container_) / 96.0;
  return {size.width / scale, size.height / scale, scale, backend()};
}

WinView::Usage WinView::usage() {
  std::vector<DWORD> ids = environment_ ? environment_->process_ids() : std::vector<DWORD>();
  ids.push_back(GetCurrentProcessId());
  const ProcessUsage sum = usage_of(ids);
  return {sum.cpu_ms, sum.memory_mb, screens_asleep()};
}

}  // namespace win

}  // namespace dia
