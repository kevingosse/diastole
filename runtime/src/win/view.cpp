#include "view.h"

#include "processes.h"
#ifdef DIA_WITH_ENGINE
#include "engine_surface.h"
#endif

#include <realtimeapiset.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace dia::win {

namespace {

constexpr wchar_t kContainerClass[] = L"DiastoleView";
constexpr wchar_t kMessageClass[] = L"DiastoleMessages";
constexpr UINT kTasks = WM_APP + 1;

// An app that changes data all the time, from other threads maybe, gets at most this many messages to the UI per frame.
constexpr double kFrameMs = 16;
constexpr int kMaxFlushes = 4;

constexpr double kEngineMs = 5000;  // for an engine surface to start

constexpr char kClosed[] = "the view is closed";

// Hooks belong to a thread, and a thread may have several views. One is for the reserved key, one for windows that move.
struct HookedViews {
  HHOOK messages = nullptr;
  HWINEVENTHOOK moves = nullptr;
  std::vector<View*> views;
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

std::string window_title(HWND window) {
  wchar_t text[300] = L"";
  GetWindowTextW(GetAncestor(window, GA_ROOT), text, static_cast<int>(std::size(text)));
  return to_utf8(text);
}

}  // namespace

// ---- opening and closing --------------------------------------------------------------------------------------------

View::View(Config config) : config_(std::move(config)), stream_values_(config_.contract->stream_floats()), store_(config_.contract, config_.check_data) {
  Json layout = Json::object();
  for (const auto& s : config_.contract->streams()) layout.set(s.name, Json::array().push(uint64_t{s.offset}).push(uint64_t{s.length}));
  stream_layout_ = to_json(Json::object().set("streams", std::move(layout)));
}

std::shared_ptr<View> View::open(Config config, std::string& error) {
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (com == RPC_E_CHANGED_MODE) {
    error = "this thread uses COM in multi-threaded mode; a view needs a thread with CoInitializeEx(COINIT_APARTMENTTHREADED), or none yet";
    return nullptr;
  }
  std::shared_ptr<View> view(new View(std::move(config)));
  view->owns_com_ = SUCCEEDED(com);
  if (!view->create_windows(error)) {
    view->close();
    return nullptr;
  }
  Config& c = view->config_;
  view->library_ = std::make_unique<Library>(c.data_folder);
  view->session_ = std::make_unique<Session>(static_cast<SessionHost&>(*view), view->store_, *view->library_,
                                             Session::Config{c.contract, c.builtin_ui, c.fresh, c.check_data});
#ifndef DIA_WITH_ENGINE
  if (std::exchange(c.use_engine, false)) view->session_->warn("this version comes without Diastole's own engine, so web views draw the UIs");
#endif
  if (!c.use_engine) view->start_browser();  // takes a while, so begin now
  if (c.allow_push) view->open_control();
  view->post([v = view.get()] { v->session_->launch(); });
  return view;
}

bool View::create_windows(std::string& error) {
  register_classes(container_window, message_window);
  GetClientRect(config_.parent, &bounds_);
  messages_ = CreateWindowExW(0, kMessageClass, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, this_module(), this);
  container_ = CreateWindowExW(0, kContainerClass, nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE, 0, 0, bounds_.right,
                               bounds_.bottom, config_.parent, nullptr, this_module(), this);
  if (container_ && messages_) timer_ = CreateThreadpoolTimer(time_is_up, this, nullptr);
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

void View::open_control() {
  const std::string name = R"(\\.\pipe\diastole.)" + config_.app_id + "." + std::to_string(GetCurrentProcessId());
  std::string error;
  control_ = std::make_unique<Control>(static_cast<ControlHost&>(*this), *session_, store_, *config_.contract, config_.app_id);
  pipe_ = PipeServer::start(
      name,
      [this](uint64_t client, std::string line) {
        post([this, client, line = std::move(line)] {
          control_->handle(line, [this, client](std::string answer) {
            if (pipe_) pipe_->send(client, std::move(answer));
          });
        });
      },
      error);
  if (pipe_) announcement_ = std::make_unique<Announcement>(config_.app_id, name, window_title(config_.parent));
  else emit({EventType::kLog, 0, "warn", to_json(Json("the control pipe isn't available: " + error))});
}

View::~View() { close(); }

void View::close() {
  {
    std::unique_lock lock(life_);
    if (std::exchange(closed_, true)) return;
  }
  std::erase(t_hooked.views, this);
  if (t_hooked.views.empty()) {
    if (t_hooked.messages) UnhookWindowsHookEx(std::exchange(t_hooked.messages, nullptr));
    if (t_hooked.moves) UnhookWinEvent(std::exchange(t_hooked.moves, nullptr));
  }
  if (session_) session_->close();
  announcement_.reset();
  pipe_.reset();  // from here on no other thread of ours knows this object
  control_.reset();
  session_.reset();  // and with it all surfaces
  drop_stream_buffer();
  environment_.reset();
  browser_folder_.reset();
  if (container_) DestroyWindow(container_);
  if (timer_) {
    SetThreadpoolTimer(timer_, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(timer_, TRUE);
    CloseThreadpoolTimer(std::exchange(timer_, nullptr));
  }
  timers_.clear();
  std::lock_guard lock(tasks_mutex_);
  tasks_.clear();
  if (messages_) DestroyWindow(std::exchange(messages_, nullptr));
  if (std::exchange(owns_com_, false)) CoUninitialize();
}

// ---- windows --------------------------------------------------------------------------------------------------------

LRESULT CALLBACK View::container_window(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
  auto* const self = reinterpret_cast<View*>(GetWindowLongPtrW(window, GWLP_USERDATA));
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

LRESULT CALLBACK View::message_window(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
  if (message != kTasks) return DefWindowProcW(window, message, w, l);
  // The pointer keeps the view alive: an event handler may close it.
  reinterpret_cast<View*>(GetWindowLongPtrW(window, GWLP_USERDATA))->shared_from_this()->run_tasks();
  return 0;
}

// Keys go to the window with the focus. If that's a page, WebView2 tells us. If it's one of the app's own windows, this
// hook sees them, before the app does.
LRESULT CALLBACK View::message_hook(int code, WPARAM taken, LPARAM message) {
  auto& m = *reinterpret_cast<MSG*>(message);
  if (code == HC_ACTION && taken == PM_REMOVE && (m.message == WM_KEYDOWN || m.message == WM_KEYUP) && is_rescue_key(static_cast<UINT>(m.wParam))) {
    const bool pressed = m.message == WM_KEYDOWN && !(m.lParam & 1 << 30);  // bit 30: it was down already
    const HWND root = GetAncestor(m.hwnd, GA_ROOT);
    for (View* v : t_hooked.views) {
      if (GetAncestor(v->container_, GA_ROOT) != root) continue;
      if (pressed) v->rescue_key_pressed();
      m.message = WM_NULL;
    }
  }
  return CallNextHookEx(nullptr, code, taken, message);
}

void CALLBACK View::move_hook(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
  if (object != OBJID_WINDOW) return;
  for (View* v : t_hooked.views) {
    if (window != v->container_ && !IsChild(window, v->container_)) continue;
    if (std::exchange(v->moved_, true)) continue;
    v->post([v] {
      v->moved_ = false;
      for (WinSurface* s : v->surfaces_) s->window_moved();
    });
  }
}

void View::rescue_key_pressed() {
  post([this] { session_->rescue(); });
}

SIZE View::page_size() const {
  // A page without a size would count as blank. While there is no room for it, it keeps what it had.
  const SIZE size{bounds_.right - bounds_.left, bounds_.bottom - bounds_.top};
  return size.cx > 0 && size.cy > 0 ? size : SIZE{1200, 800};
}

void View::set_bounds(const RECT& bounds) {
  if (closed_) return;
  const bool resized = bounds.right - bounds.left != bounds_.right - bounds_.left || bounds.bottom - bounds.top != bounds_.bottom - bounds_.top;
  SetWindowPos(container_, nullptr, bounds.left, bounds.top, std::max(0L, bounds.right - bounds.left), std::max(0L, bounds.bottom - bounds.top),
               SWP_NOZORDER | SWP_NOACTIVATE);
  if (bounds.right <= bounds.left || bounds.bottom <= bounds.top) return;
  bounds_ = bounds;
  if (resized) resize_surfaces();
}

void View::resize_surfaces() {
  const SIZE size = page_size();
  for (WinSurface* s : surfaces_) s->resize(size);
}

void View::set_visible(bool visible) {
  if (closed_) return;
  session_->set_visible(visible);
  ShowWindow(container_, visible ? SW_SHOWNA : SW_HIDE);
}

void View::focus() {
  if (closed_) return;
  wants_focus_ = true;
  if (auto* const surface = static_cast<WinSurface*>(session_->surface())) surface->focus();
}

// ---- session host ---------------------------------------------------------------------------------------------------

void View::start_browser() {
  if (!browser_folder_)
    browser_folder_ = std::make_shared<BrowserFolder>(config_.data_folder / L"webview", [this](std::function<void()> task) { post(std::move(task)); });
  environment_ = WebEnvironment::start(browser_folder_);
}

std::unique_ptr<Surface> View::create_surface(std::shared_ptr<const Package> package, SurfaceClient& client) {
#ifdef DIA_WITH_ENGINE
  if (config_.use_engine && package->find("engine/ui.js")) {
    start_limit_ = kEngineMs;
    if (auto surface = make_engine_surface(static_cast<WinSurface::Site&>(*this), container_, page_size(), config_.background, package,
                                           config_.contract, stream_values(), client))
      return surface;
    session_->warn("Diastole's own engine can't run here, so a web view draws the UI");
  }
#endif
  if (!environment_ || environment_->ended()) {
    drop_stream_buffer();
    start_browser();
  }
  start_limit_ = environment_->patience();
  return std::make_unique<WebSurface>(static_cast<WebSurface::Site&>(*this), container_, page_size(), config_.background, environment_, std::move(package), client);
}

void View::show(Surface& next, Surface* previous) {
  auto& surface = static_cast<WinSurface&>(next);
  const auto* const old = static_cast<const WinSurface*>(previous);
  const bool with_focus = old ? old->has_focus() : wants_focus_;
  surface.raise();
  if (with_focus) surface.focus();
}

void View::surface_added(WinSurface& surface) {
  // Both under one lock, so that no change of a stream can get lost in between.
  std::lock_guard lock(stream_mutex_);
  surfaces_.push_back(&surface);
  if (!stream_values_.empty()) surface.streams_written(stream_values_);
}

void View::surface_removed(WinSurface& surface) {
  std::lock_guard lock(stream_mutex_);
  std::erase(surfaces_, &surface);
}

double View::now() {
  // This clock stands still while the PC sleeps, so nobody is blamed for not answering meanwhile.
  ULONGLONG time = 0;
  QueryUnbiasedInterruptTimePrecise(&time);
  return static_cast<double>(time) / 10000;
}

void View::emit(Event event) {
  if (!config_.on_event) return;
  post([this, event = std::move(event)] { config_.on_event(event); });
}

void View::end_browser() {
  if (environment_) environment_->kill();  // the next surface starts a new one
}

// ---- tasks and timers -----------------------------------------------------------------------------------------------

void View::post(std::function<void()> task) {
  std::lock_guard lock(tasks_mutex_);
  tasks_.push_back(std::move(task));
  if (!std::exchange(woken_up_, true) && messages_) PostMessageW(messages_, kTasks, 0, 0);
}

void View::wake_up() {
  tasks_waited_ = false;
  std::lock_guard lock(tasks_mutex_);
  if (!std::exchange(woken_up_, true) && messages_) PostMessageW(messages_, kTasks, 0, 0);
}

void View::run_tasks() {
  size_t count = 0;
  {
    std::lock_guard lock(tasks_mutex_);
    woken_up_ = false;
    count = tasks_.size();
  }
  // Only as many as there are now: a UI that floods us mustn't keep the app from its own messages. One by one from the
  // shared list, because an event handler may run a message loop of its own, and then this function runs inside it.
  while (count-- > 0) {
    if (app_calls_ > 0) {
      tasks_waited_ = true;
      return;
    }
    std::function<void()> task;
    {
      std::lock_guard lock(tasks_mutex_);
      if (tasks_.empty()) return;
      task = std::move(tasks_.front());
      tasks_.pop_front();
    }
    task();
    if (closed_) return;
  }
}

void View::set_alarm(double when) {
  if (alarm_ == when) return;
  alarm_ = when;
  set_timer();
}

void View::call_after(double ms, std::function<void()> task) {
  timers_.push_back({now() + ms, std::move(task)});
  set_timer();
}

// WM_TIMER only comes when the app's message queue is empty. A busy app, or a UI that sends a lot, would switch off all
// time limits that way. So another thread watches the clock, and what it posts waits in line like everything else.
void View::set_timer() {
  double when = alarm_;
  for (const Timer& t : timers_) when = std::min(when, t.when);
  if (when == kNever) return SetThreadpoolTimer(timer_, nullptr, 0, 0);
  const double wait = std::clamp(when - now(), 0.0, 1e9);
  LARGE_INTEGER due;
  due.QuadPart = -std::llround(wait * 10000);  // negative: from now on
  FILETIME time{due.LowPart, static_cast<DWORD>(due.HighPart)};
  SetThreadpoolTimer(timer_, &time, 0, static_cast<DWORD>(wait / 20));  // may be 5 % late, together with others
}

void CALLBACK View::time_is_up(PTP_CALLBACK_INSTANCE, void* view, PTP_TIMER) {
  auto* const self = static_cast<View*>(view);
  self->post([self] { self->on_timer(); });
}

void View::on_timer() {
  const double time = now();
  std::vector<Timer> due;
  for (size_t i = 0; i < timers_.size();) {
    if (timers_[i].when > time) {
      ++i;
      continue;
    }
    due.push_back(std::move(timers_[i]));
    timers_.erase(timers_.begin() + static_cast<std::ptrdiff_t>(i));
  }
  const bool alarm = time >= alarm_;
  if (alarm) alarm_ = kNever;
  if (alarm) session_->tick();
  for (const Timer& t : due)
    if (!closed_) t.task();
  if (!closed_) set_timer();
}

// ---- data and streams -----------------------------------------------------------------------------------------------

bool View::set(std::string_view path, std::string_view json, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  bool changed = false;
  if (!store_.set(path, json, changed, error)) return false;
  if (changed) data_changed();
  return true;
}

bool View::splice(std::string_view path, size_t index, size_t remove, std::string_view json_array, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  bool changed = false;
  if (!store_.splice(path, index, remove, json_array, changed, error)) return false;
  if (changed) data_changed();
  return true;
}

// Everything the app sets while it handles one message goes out together: the task runs after that.
void View::data_changed() {
  if (flush_pending_.exchange(true)) return;
  post([this] {
    const double time = now();
    if (time - burst_began_ >= kFrameMs) {
      burst_began_ = time;
      burst_ = 0;
    }
    if (++burst_ <= kMaxFlushes) flush();
    else call_after(kFrameMs - (time - burst_began_), [this] { flush(); });
  });
}

void View::flush() {
  flush_pending_ = false;
  session_->flush();
}

bool View::set_stream(std::string_view name, const float* values, size_t count, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  const Contract::Stream* stream = config_.contract->find_stream(name);
  if (!stream) {
    error = "the contract has no stream called '" + std::string(name) + "'";
    return false;
  }
  if (count != stream->length) {
    error = "the stream " + stream->name + " has " + std::to_string(stream->length) + " values, not " + std::to_string(count);
    return false;
  }
  std::lock_guard lock(stream_mutex_);
  std::copy_n(values, count, stream_values_.data() + stream->offset);
  if (stream_memory_) std::copy_n(values, count, stream_memory_ + stream->offset);
  for (WinSurface* s : surfaces_) s->streams_written(stream_values_);
  return true;
}

std::vector<float> View::stream_values() {
  std::lock_guard lock(stream_mutex_);
  return stream_values_;
}

ICoreWebView2SharedBuffer* View::stream_buffer() {
  if (stream_buffer_ || stream_values_.empty() || !environment_ || !environment_->get()) return stream_buffer_.Get();
  BYTE* memory = nullptr;
  if (FAILED(environment_->get()->CreateSharedBuffer(stream_values_.size() * sizeof(float), &stream_buffer_)) ||
      FAILED(stream_buffer_->get_Buffer(&memory))) {
    stream_buffer_.Reset();
    return nullptr;
  }
  std::lock_guard lock(stream_mutex_);
  stream_memory_ = reinterpret_cast<float*>(memory);
  std::copy(stream_values_.begin(), stream_values_.end(), stream_memory_);
  return stream_buffer_.Get();
}

void View::drop_stream_buffer() {
  {
    std::lock_guard lock(stream_mutex_);
    stream_memory_ = nullptr;
  }
  if (stream_buffer_) stream_buffer_->Close();
  stream_buffer_.Reset();
}

// ---- requests -------------------------------------------------------------------------------------------------------

void View::load(std::string path) {
  if (!closed_) session_->push(std::move(path));
}

bool View::rollback() { return !closed_ && session_->rollback("the app asked for it"); }

void View::reset() {
  if (!closed_) session_->reset("the app asked for it");
}

bool View::reply(uint64_t call_id, std::string_view json, std::string& error) {
  Json value;
  if (!parse_json(json, value, &error)) {
    error = "the answer isn't valid JSON: " + error;
    return false;
  }
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  if (!session_->reply(call_id, value, error)) return false;
  post([this] { session_->flush_answers(); });
  return true;
}

bool View::fail(uint64_t call_id, std::string_view message, std::string& error) {
  std::shared_lock alive(life_);
  if (closed_) {
    error = kClosed;
    return false;
  }
  if (!session_->fail(call_id, message, error)) return false;
  post([this] { session_->flush_answers(); });
  return true;
}

// ---- for the tools --------------------------------------------------------------------------------------------------

View::Window View::window() {
  const SIZE size = page_size();
  const auto* const surface = static_cast<const WinSurface*>(session_->surface());
  const double scale = surface ? surface->scale() : GetDpiForWindow(container_) / 96.0;
  const bool by_engine = surface ? !surface->in_browser() : config_.use_engine;
  return {size.cx / scale, size.cy / scale, scale, by_engine ? "engine" : "web"};
}

View::Usage View::usage() {
  std::vector<DWORD> ids = environment_ ? environment_->process_ids() : std::vector<DWORD>();
  ids.push_back(GetCurrentProcessId());
  const ProcessUsage sum = usage_of(ids);
  return {sum.cpu_ms, sum.memory_mb};
}

}  // namespace dia::win
