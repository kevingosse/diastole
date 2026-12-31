#include "view.h"

#include "keys_win.h"
#include "tooltip_win.h"

#include <dwmapi.h>
#include <imm.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

#include "../script/thread.h"
#include "../win/gpu.h"
#include "document.h"

namespace dia::engine {

namespace {

constexpr wchar_t kClass[] = L"DiastoleEngineView";
// From the engine's thread to the window.
constexpr UINT kCursorChanged = WM_APP + 1, kCopy = WM_APP + 2, kPaste = WM_APP + 3, kDragWindow = WM_APP + 4, kThreadEnded = WM_APP + 5, kTipChanged = WM_APP + 6;

constexpr double kNever = std::numeric_limits<double>::infinity();
constexpr size_t kStack = 16 << 20;         // address space only. Layout and painting go as deep as the document
constexpr DWORD kResizesWithin = 80;        // ms that the app waits for the UI in its new size
constexpr std::chrono::seconds kEndsWithin{3};  // a script stops at once, a huge layout may take a while
constexpr double kLookAgain = 100;          // ms between looks at whether anybody can see the window
constexpr double kFrameLate = 100;          // ms after which somebody who waits for a frame gets it without the screen
constexpr double kScreenAsleep = 1000;      // ms between frames for nobody, while the screen doesn't take any
constexpr double kNotchPixels = 100;        // CSS px per notch of the wheel at three lines, as in Chromium

HINSTANCE this_module() {
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&this_module), &module);
  return module;
}

std::wstring wide(std::string_view s) {
  std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
  return w;
}
std::string narrow(std::wstring_view w) {
  std::string s(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), 0);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
  return s;
}

HCURSOR cursor_for(std::string_view name) {
  static const std::pair<std::string_view, LPCWSTR> kCursors[] = {
      {"pointer", IDC_HAND}, {"text", IDC_IBEAM}, {"vertical-text", IDC_IBEAM}, {"move", IDC_SIZEALL}, {"all-scroll", IDC_SIZEALL}, {"grab", IDC_HAND}, {"grabbing", IDC_HAND},
      {"ew-resize", IDC_SIZEWE}, {"col-resize", IDC_SIZEWE}, {"e-resize", IDC_SIZEWE}, {"w-resize", IDC_SIZEWE}, {"ns-resize", IDC_SIZENS}, {"row-resize", IDC_SIZENS}, {"n-resize", IDC_SIZENS}, {"s-resize", IDC_SIZENS},
      {"nesw-resize", IDC_SIZENESW}, {"ne-resize", IDC_SIZENESW}, {"sw-resize", IDC_SIZENESW}, {"nwse-resize", IDC_SIZENWSE}, {"nw-resize", IDC_SIZENWSE}, {"se-resize", IDC_SIZENWSE},
      {"not-allowed", IDC_NO}, {"no-drop", IDC_NO}, {"wait", IDC_WAIT}, {"progress", IDC_APPSTARTING}, {"help", IDC_HELP}, {"crosshair", IDC_CROSS}, {"cell", IDC_CROSS}};
  if (name == "none") return nullptr;
  for (const auto& [css, windows] : kCursors)
    if (name == css) return LoadCursorW(nullptr, windows);
  return LoadCursorW(nullptr, IDC_ARROW);
}

// What the user chose in Windows' settings, and an event for when that changes.
class SystemMedia {
 public:
  SystemMedia() {
    RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &colors_);
    RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_NOTIFY, &effects_);
    watch();
  }
  ~SystemMedia() {
    if (colors_) RegCloseKey(colors_);
    if (effects_) RegCloseKey(effects_);
    CloseHandle(changed_);
  }
  SystemMedia(const SystemMedia&) = delete;

  HANDLE changed() const { return changed_; }
  // Call it again after each change.
  void watch() {
    for (const HKEY key : {colors_, effects_})
      if (key) RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed_, TRUE);
  }
  uint32_t get() const {
    DWORD light = 1, size = sizeof light;
    if (colors_) RegGetValueW(colors_, nullptr, L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    return (light ? 0u : uint32_t(DIA_MEDIA_DARK)) | (animations ? 0u : uint32_t(DIA_MEDIA_REDUCED_MOTION));
  }

 private:
  HKEY colors_ = nullptr, effects_ = nullptr;
  HANDLE changed_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
};

double refresh_ms() {
  DWM_TIMING_INFO info{sizeof info};
  LARGE_INTEGER frequency;
  QueryPerformanceFrequency(&frequency);
  if (FAILED(DwmGetCompositionTimingInfo(nullptr, &info)) || !info.qpcRefreshPeriod) return 1000.0 / 60;
  return double(info.qpcRefreshPeriod) * 1000 / double(frequency.QuadPart);
}

// Threads outlive their Views a little. Nobody has to wait for that, except at the end: a program that ends in the middle
// of a graphics driver's work may hang.
class Threads {
 public:
  static void view_opened() { change(1, 1); }
  static void ended() { change(0, -1); }
  static void view_closed() {
    Threads& t = all();
    std::unique_lock lock(t.mutex_);
    if (--t.views_ == 0) t.fewer_.wait_for(lock, kEndsWithin, [&] { return t.threads_ == 0; });
  }

 private:
  static Threads& all() {
    static Threads* const threads = new Threads;  // never destroyed: a thread that is stuck may outlive everything else
    return *threads;
  }
  static void change(int views, int threads) {
    Threads& t = all();
    std::lock_guard lock(t.mutex_);
    t.views_ += views;
    t.threads_ += threads;
    t.fewer_.notify_all();
  }

  std::mutex mutex_;
  std::condition_variable fewer_;
  int views_ = 0, threads_ = 0;
};

}  // namespace

// Lives as long as the View, its window and the engine's thread, whichever ends last.
struct View::Core final : Document::Stage {
  using Task = std::function<void(Core&)>;

  // ---- the window's thread
  std::shared_ptr<Core> held_by_window;
  bool out_of_sight = false;
  bool hovered = false;                      // WM_MOUSELEAVE will come
  uint32_t buttons = 0;                      // held down
  WPARAM mouse_keys = 0;                     // MK_*, as the last message of the mouse has them
  wchar_t first_half = 0;                    // of a character that comes in two messages
  Tooltip tooltip;

  // ---- any thread
  std::atomic<HWND> window = nullptr;
  std::atomic<bool> ending = false;
  std::atomic<bool> wanted = true;           // something changed since the last frame
  std::atomic<bool> has_focus = false;
  std::atomic<HCURSOR> cursor = LoadCursorW(nullptr, IDC_ARROW);
  std::atomic<LONG> caret_x = 0, caret_y = 0, caret_height = 0;
  std::atomic<uint64_t> frames = 0;
  std::atomic<double> engine_ms = 0, render_ms = 0, script_ms = 0;
  HANDLE work = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE resized = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  std::mutex mutex;                          // for these
  std::vector<Task> tasks;
  std::optional<dia_pointer> newest_move;    // only the last one before a frame counts
  std::vector<float> numbers;                // of all streams, written since the last frame. Empty: none
  std::string clipboard;                     // on its way there
  std::string tip;                           // see Document::tip

  std::mutex client_mutex;                   // held during calls, so that none comes after the View is gone
  Client* client = nullptr;

  // ---- the engine's thread
  Document::Options options;
  uint32_t width = 0, height = 0;
  dia_gpu* gpu = nullptr;
  std::unique_ptr<Document> document;
  SystemMedia media;
  bool awake = true, failed = false;
  bool drew = false, broken = false;         // in the frame that is being made
  bool continues = false;                    // something is moving
  bool resizing = false;                     // the window's thread waits
  bool has_turn = false;                     // it's time for a frame, and there has been none since
  double asked_at = 0;                       // when we began to wait for that
  bool late = false;                         // it's time although the screen hasn't taken the last frame
  bool behind = false;                       // the window has missed something because of that
  double earliest = 0;                       // the next frame shouldn't start before
  double seen_at = -kNever;
  bool seen = true;
  std::string cursor_name = "default", known_tip;
  struct PaintWaiter { double time; std::function<void()> done; };
  std::vector<PaintWaiter> paint_waiters;
  std::vector<std::function<void()>> on_the_way;  // to be told when the screen has taken the last frame
  std::vector<std::function<void(Picture)>> captures;
  struct Watch { double until, last; std::vector<double> gaps; std::function<void(std::vector<double>)> done; };
  std::vector<Watch> watches;

  ~Core() {
    CloseHandle(work);
    CloseHandle(resized);
  }

  void post(Task task) {
    {
      std::lock_guard lock(mutex);
      tasks.push_back(std::move(task));
    }
    SetEvent(work);
  }
  void post_pointer(const dia_pointer& p);

  void run();
  void run_tasks();
  void pass_on();
  void make_frame(double now);
  bool screen_is_ready(double now);
  void screen_has_it();
  void end_watches(double now);
  bool is_seen(double now);
  bool told_full = false;
  bool must_draw() const { return !paint_waiters.empty() || !captures.empty() || resizing; }
  void set_size(uint32_t w, uint32_t h, float scale);
  double scale() const { return fixed_scale > 0 ? fixed_scale : GetDpiForWindow(window) / 96.0; }
  double fixed_scale = 0;  // see View::Options
  void after_input();
  Picture picture();
  void fail(std::string why, bool no_graphics = false);
  // Calls something that was given to the View, unless that is gone.
  template <class F> void answer(F call) {
    std::lock_guard lock(client_mutex);
    if (client) call();
  }

  void wake() override {
    if (!wanted.exchange(true)) SetEvent(work);
  }
  void message(std::string json) override {
    answer([&] { client->view_message(std::move(json)); });
  }
  bool draw(const dia_frame& frame) override;
  void copy(std::string_view text) override {
    { std::lock_guard lock(mutex); clipboard = text; }
    PostMessageW(window, kCopy, 0, 0);
  }
  void paste() override { PostMessageW(window, kPaste, 0, 0); }
  void move_window(bool maximize) override { PostMessageW(window, kDragWindow, maximize, 0); }

  static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l);
  LRESULT handle(HWND window, UINT message, WPARAM w, LPARAM l);
  void pointer(HWND from, uint32_t what, LPARAM position, int32_t button = 0, float dx = 0, float dy = 0, uint32_t flags = 0);
  bool key(WPARAM key, LPARAM l, bool up);
  void type(wchar_t half);
  bool compose(HWND from, LPARAM what);
  void place_input_method(HWND from);
};

// ---------------------------------------------------------------- the engine's thread

void View::Core::run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  gpu = dia_gpu_create(window, width, height);
  options.media = media.get();
  document = std::make_unique<Document>(*this, *dia_gpu_platform(gpu), std::move(options));
  document->set_active(has_focus);
  while (!ending) {
    run_tasks();
    if (!failed) {
      if (std::string why = document->failure(); !why.empty()) fail(std::move(why));
    }
    if (failed) {
      // Nothing it says can be trusted any more. The last picture stays until the app decides what to do.
      if (std::exchange(resizing, false)) SetEvent(resized);
      end_watches(kNever);
      WaitForSingleObject(work, INFINITE);
      continue;
    }
    const double now = document->now();
    end_watches(now);
    const double blink = document->next_blink();
    const bool due = wanted || continues || behind || must_draw() || !watches.empty() || (blink > 0 && now >= blink);
    const bool can_draw = must_draw() || (awake && is_seen(now));
    if (due && can_draw && now >= earliest) {
      if (screen_is_ready(now)) {
        screen_has_it();
        make_frame(now);
      }
      continue;
    }
    if (!on_the_way.empty()) {
      if (screen_is_ready(now)) screen_has_it();
      continue;
    }
    // Nothing to do, or not yet.
    double until = kNever;
    if (due && can_draw) until = earliest;
    else if (due && awake) until = seen_at + kLookAgain;  // nobody can see it
    else if (awake && blink > 0) until = blink;
    for (const Watch& w : watches) until = std::min(until, w.until);
    const HANDLE handles[] = {work, media.changed()};
    const DWORD timeout = until == kNever ? INFINITE : DWORD(std::clamp(std::ceil(until - now), 1.0, 60000.0));
    if (WaitForMultipleObjects(2, handles, FALSE, timeout) == WAIT_OBJECT_0 + 1) {
      media.watch();
      document->set_media(media.get());
      wanted = true;
    }
  }
  document = nullptr;
  dia_gpu_destroy(std::exchange(gpu, nullptr));
}

// Whether the screen has taken the last frame, so that it's time for the next one. Waits a little for that, or for work.
// Swaps and pictures don't depend on the screen: it can be asleep.
bool View::Core::screen_is_ready(double now) {
  if (has_turn) return true;
  if (asked_at == 0) asked_at = now;
  const double patience = must_draw() || !on_the_way.empty() ? kFrameLate : kScreenAsleep;
  const double left = std::max(0.0, asked_at + patience - now);
  late = !dia_gpu_wait(gpu, work, uint32_t(left));
  return has_turn = !late || left == 0;
}

void View::Core::screen_has_it() {
  for (const auto& done : std::exchange(on_the_way, {})) answer(done);
}

void View::Core::end_watches(double now) {
  for (size_t i = 0; i < watches.size();) {
    if (now < watches[i].until) { i++; continue; }
    const Watch finished = std::move(watches[i]);
    watches.erase(watches.begin() + std::ptrdiff_t(i));
    answer([&] { finished.done(finished.gaps); });
  }
}

void View::Core::run_tasks() {
  std::vector<Task> todo;
  {
    std::lock_guard lock(mutex);
    todo.swap(tasks);
  }
  for (const Task& task : todo) {
    if (ending) return;
    task(*this);
  }
  if (todo.empty()) return;
  wanted = true;
  pass_on();
}

// Tells the script what the user did. The next frame waits a moment for what it makes of that.
void View::Core::pass_on() {
  if (!failed && document->reports()) document->ask_for_frame();
}

void View::Core::make_frame(double now) {
  wanted = false;
  asked_at = 0;
  std::optional<dia_pointer> move;
  std::vector<float> written;
  {
    std::lock_guard lock(mutex);
    move = std::exchange(newest_move, std::nullopt);
    written.swap(numbers);
  }
  if (move) {
    document->pointer(*move);
    pass_on();
  }
  if (!written.empty()) document->streams(written, {});

  if (late) late = !dia_gpu_wait(gpu, nullptr, 0);
  if (behind && !late) document->redraw();
  drew = broken = false;
  render_ms = 0;
  continues = document->frame(now);
  if (ending) return;
  engine_ms = document->engine_ms() - render_ms;
  script_ms = document->script_busy();
  if (drew) {
    has_turn = false;
    frames++;
  } else if (broken) {
    earliest = now + 500;  // the graphics driver is being replaced, for instance
    wanted = true;
  } else {
    earliest = now + refresh_ms();  // the screen won't tell when the next one is due, because it got nothing new
  }
  after_input();

  if (std::exchange(resizing, false)) SetEvent(resized);
  for (Watch& w : watches) {
    if (w.last >= 0) w.gaps.push_back(now - w.last);
    w.last = now;
  }
  if (broken) return;
  if (dia_gpu_was_full(gpu) && !std::exchange(told_full, true)) {
    std::string where = document->lacking();
    for (char& c : where) if (c == '"' || c == '\\' || uint8_t(c) < 0x20) c = '?';
    message(R"({"t":"log","l":"warn","m":"Some shapes or letters are missing)" + (where.empty() ? "" : ", the first ones in " + where) +
            R"(: the picture has more large paths and letters than the engine has room for. An image needs less room than a large, detailed drawing."})");
  }
  if (!captures.empty()) {
    const Picture p = picture();
    for (const auto& done : std::exchange(captures, {})) answer([&] { done(p); });
  }
  const double shown = document->shown_script_time();
  for (size_t i = 0; i < paint_waiters.size();) {
    if (shown < paint_waiters[i].time) { i++; continue; }
    on_the_way.push_back(std::move(paint_waiters[i].done));
    paint_waiters.erase(paint_waiters.begin() + std::ptrdiff_t(i));
  }
}

bool View::Core::draw(const dia_frame& frame) {
  // As long as the UI has never drawn anything, its window stays see-through.
  if (!frames && !frame.cmd_count && !must_draw()) return true;
  // The screen wouldn't take it, and nobody wants a picture of it.
  if (late && captures.empty()) return behind = drew = true;
  LARGE_INTEGER begin, end, frequency;
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&begin);
  const int result = dia_gpu_render(gpu, &frame);
  QueryPerformanceCounter(&end);
  render_ms = render_ms + double(end.QuadPart - begin.QuadPart) * 1000 / double(frequency.QuadPart);
  broken = result == DIA_GPU_FAILED;
  // Later on, the graphics driver is being replaced, and it will work again.
  if (broken && !frames) fail("Windows can't draw with Direct3D 11 here", true);
  if (result != DIA_GPU_DRAWN && result != DIA_GPU_LATE) return false;
  behind = result == DIA_GPU_LATE;
  return drew = true;
}

bool View::Core::is_seen(double now) {
  if (now < seen_at + kLookAgain) return seen;
  seen_at = now;
  const HWND root = GetAncestor(window, GA_ROOT);
  DWORD cloaked = 0;  // on another virtual desktop, for instance
  DwmGetWindowAttribute(root, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
  return seen = IsWindowVisible(window) && !IsIconic(root) && !cloaked;
}

// What the window has to know: the cursor, the tooltip, and where an input method should open.
void View::Core::after_input() {
  if (std::string name = document->cursor(); name != cursor_name) {
    cursor_name = std::move(name);
    cursor = cursor_for(cursor_name);
    PostMessageW(window, kCursorChanged, 0, 0);
  }
  if (std::string now = document->tip(); now != known_tip) {
    known_tip = now;
    {
      std::lock_guard lock(mutex);
      tip = std::move(now);
    }
    PostMessageW(window, kTipChanged, 0, 0);
  }
  if (float r[4]; document->caret(r)) {
    caret_x = std::lround(r[0]);
    caret_y = std::lround(r[1]);
    caret_height = std::lround(r[3]);
  }
}

void View::Core::set_size(uint32_t w, uint32_t h, float scale) {
  width = w;
  height = h;
  document->with_platform([&] { dia_gpu_resize(gpu, w, h); });
  document->resize(float(w) / scale, float(h) / scale, scale);
}

Picture View::Core::picture() {
  std::shared_ptr<dia_picture> copy;
  document->with_platform([&] { copy.reset(dia_gpu_picture(gpu), dia_picture_free); });
  return {width, height, [copy, size = size_t(width) * height * 4] {
    std::vector<uint8_t> rgba(size);
    if (!copy || !dia_picture_read(copy.get(), rgba.data())) rgba.clear();
    return rgba;
  }};
}

void View::Core::fail(std::string why, bool no_graphics) {
  failed = true;
  answer([&] { client->view_failed(std::move(why), no_graphics); });
}

// ---------------------------------------------------------------- the window's thread: input

void View::Core::post_pointer(const dia_pointer& p) {
  const auto deliver = [](const dia_pointer& input) {
    return [input](Core& c) {
      if (c.failed) return;
      c.document->pointer(input);
      c.after_input();
    };
  };
  {
    std::lock_guard lock(mutex);
    if (p.what == DIA_P_MOVE) newest_move = p;
    else {
      // The engine has to know where the pointer was before anything else happens there.
      if (newest_move) tasks.push_back(deliver(*std::exchange(newest_move, std::nullopt)));
      tasks.push_back(deliver(p));
    }
  }
  if (p.what == DIA_P_MOVE) wake();
  else SetEvent(work);
}

void View::Core::pointer(HWND from, uint32_t what, LPARAM position, int32_t button, float dx, float dy, uint32_t flags) {
  dia_pointer p{};
  p.what = what;
  p.x = float(GET_X_LPARAM(position));
  p.y = float(GET_Y_LPARAM(position));
  p.dx = dx;
  p.dy = dy;
  p.button = button;
  p.mods = mouse_modifiers(mouse_keys);
  p.flags = flags;
  if (what != DIA_P_LEAVE && what != DIA_P_CANCEL && !hovered) {
    TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, from, 0};
    hovered = TrackMouseEvent(&track) != 0;
  }
  const uint32_t bit = button == 0 ? 1u : button == 1 ? 4u : 2u;
  if (what == DIA_P_DOWN) {
    buttons |= bit;
    SetCapture(from);
  } else if (what == DIA_P_UP) {
    buttons &= ~bit;
  } else if (what == DIA_P_CANCEL) {
    buttons = 0;
  }
  p.buttons = buttons;
  post_pointer(p);
  if (what == DIA_P_UP && !buttons) ReleaseCapture();
}

bool View::Core::key(WPARAM key, LPARAM l, bool up) {
  if (key == VK_F12 && (held_modifiers() & (DIA_MOD_CTRL | DIA_MOD_SHIFT | DIA_MOD_ALT)) == (DIA_MOD_CTRL | DIA_MOD_SHIFT)) {
    std::lock_guard lock(client_mutex);
    if (!up && !(l & (1 << 30)) && client) client->view_rescue_key();
    return true;
  }
  const uint32_t flags = !up && (l & (1 << 30)) ? uint32_t(DIA_RF_REPEAT) : 0u;
  post([name = key_name(key, l), code = std::string(key_code(l)), mods = held_modifiers(), flags, up](Core& c) {
    if (!c.failed) c.document->key(up, name, code, flags, mods);
  });
  // Alt+F4 and Alt+Space belong to Windows.
  return !(GetKeyState(VK_MENU) < 0 && (key == VK_F4 || key == VK_SPACE));
}

void View::Core::type(wchar_t half) {
  std::wstring text;
  if (IS_HIGH_SURROGATE(half)) {
    first_half = half;
    return;
  }
  if (IS_LOW_SURROGATE(half) && first_half) text += std::exchange(first_half, 0);
  text += half;
  if (half < 0x20 || half == 0x7F) return;  // Enter, Tab, Backspace and shortcuts came as keys already
  post([typed = narrow(text)](Core& c) {
    if (!c.failed) c.document->text(typed);
  });
}

void View::Core::place_input_method(HWND from) {
  const HIMC context = ImmGetContext(from);
  if (!context) return;
  const LONG x = caret_x, y = caret_y, h = caret_height;
  CANDIDATEFORM candidates{0, CFS_EXCLUDE, {x, y}, {x, y, x + 1, y + h}};
  ImmSetCandidateWindow(context, &candidates);
  ImmReleaseContext(from, context);
}

// Shows what an input method is working on inside the text field. Returns whether that's all there is to do.
bool View::Core::compose(HWND from, LPARAM what) {
  const HIMC context = ImmGetContext(from);
  if (!context) return false;
  const auto read = [&](DWORD part) {
    const LONG size = ImmGetCompositionStringW(context, part, nullptr, 0);
    std::wstring text(size > 0 ? size_t(size) / sizeof(wchar_t) : 0, 0);
    if (!text.empty()) ImmGetCompositionStringW(context, part, text.data(), DWORD(size));
    return text;
  };
  if (what & GCS_RESULTSTR) {
    post([done = narrow(read(GCS_RESULTSTR))](Core& c) {
      if (c.failed) return;
      c.document->compose("", 0);
      c.document->text(done);
    });
  }
  if (what & GCS_COMPSTR) {
    const LONG caret = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
    post([text = narrow(read(GCS_COMPSTR)), caret = uint32_t(std::max(caret, 0L))](Core& c) {
      if (!c.failed) c.document->compose(text, caret);
    });
  }
  ImmReleaseContext(from, context);
  place_input_method(from);
  return true;
}

LRESULT View::Core::handle(HWND from, UINT message, WPARAM w, LPARAM l) {
  if (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) mouse_keys = GET_KEYSTATE_WPARAM(w);
  // Buttons and the wheel, keys, and other windows.
  if ((message > WM_MOUSEMOVE && message <= WM_MOUSELAST) || message == WM_KEYDOWN || message == WM_SYSKEYDOWN || message == WM_KILLFOCUS) tooltip.dismiss();
  switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(from, nullptr); return 0;  // the picture belongs to the screen, not to the window
    case WM_GETDLGCODE: return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS;

    case WM_WINDOWPOSCHANGING: {
      // The UI is drawn in the new size first, so that the window never shows a part of it that isn't there yet.
      const auto& p = *reinterpret_cast<const WINDOWPOS*>(l);
      RECT now;
      GetClientRect(from, &now);
      if (!(p.flags & SWP_NOSIZE) && p.cx > 0 && p.cy > 0 && (p.cx != now.right || p.cy != now.bottom)) {
        ResetEvent(resized);
        post([cx = uint32_t(p.cx), cy = uint32_t(p.cy), scale = float(scale())](Core& c) {
          if (c.failed) { SetEvent(c.resized); return; }
          c.set_size(cx, cy, scale);
          c.resizing = true;
        });
        WaitForSingleObject(resized, kResizesWithin);
      }
      break;
    }
    case WM_DPICHANGED_AFTERPARENT:
      post([scale = float(scale())](Core& c) { if (!c.failed) c.set_size(c.width, c.height, scale); });
      return 0;
    case kThreadEnded: DestroyWindow(from); return 0;
    case WM_NCDESTROY: {
      const std::shared_ptr<Core> last = std::move(held_by_window);  // until this function returns
      window = nullptr;
      tooltip.close();
      SetWindowLongPtrW(from, GWLP_USERDATA, 0);
      return DefWindowProcW(from, message, w, l);
    }

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      has_focus = message == WM_SETFOCUS;
      post([](Core& c) { if (!c.failed) c.document->set_active(c.has_focus); });
      return 0;

    case WM_MOUSEMOVE:
      tooltip.moved({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
      pointer(from, DIA_P_MOVE, l);
      return 0;
    case WM_LBUTTONDOWN: SetFocus(from); pointer(from, DIA_P_DOWN, l, 0); return 0;
    case WM_MBUTTONDOWN: SetFocus(from); pointer(from, DIA_P_DOWN, l, 1); return 0;
    case WM_RBUTTONDOWN: SetFocus(from); pointer(from, DIA_P_DOWN, l, 2); return 0;
    case WM_LBUTTONUP: pointer(from, DIA_P_UP, l, 0); return 0;
    case WM_MBUTTONUP: pointer(from, DIA_P_UP, l, 1); return 0;
    case WM_RBUTTONUP: pointer(from, DIA_P_UP, l, 2); return 0;
    case WM_CAPTURECHANGED:
      if (buttons) pointer(from, DIA_P_CANCEL, 0);
      return 0;
    case WM_MOUSELEAVE:
      hovered = false;
      // While a button is held, the pointer belongs to this window wherever it is.
      if (!buttons) pointer(from, DIA_P_LEAVE, 0);
      return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
      POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      ScreenToClient(from, &at);
      const int delta = GET_WHEEL_DELTA_WPARAM(w);
      const bool sideways = message == WM_MOUSEHWHEEL;
      UINT lines = 3;
      SystemParametersInfoW(sideways ? SPI_GETWHEELSCROLLCHARS : SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
      if (lines > 100) lines = 10;  // "one page at a time" is a very large number
      const float way = float(delta / double(WHEEL_DELTA) * kNotchPixels * lines / 3);
      const bool across = sideways || GetKeyState(VK_SHIFT) < 0;
      // Touchpads report parts of a notch. They move smoothly by themselves.
      pointer(from, DIA_P_WHEEL, MAKELPARAM(at.x, at.y), 0, sideways ? way : across ? -way : 0, across ? 0 : -way, delta % WHEEL_DELTA ? uint32_t(DIA_RF_TOUCH) : 0u);
      return 0;
    }
    case WM_SETCURSOR:
      if (LOWORD(l) != HTCLIENT) break;
      SetCursor(cursor);
      return TRUE;
    case kCursorChanged:
      if (hovered) SetCursor(cursor);
      return 0;
    case kTipChanged: {
      std::string said;
      { std::lock_guard lock(mutex); said = tip; }
      const size_t space = std::min(said.find(' '), said.size());
      tooltip.over(from, said.substr(0, space), space < said.size() ? wide(said.substr(space + 1)) : L"");
      return 0;
    }

    case WM_KEYDOWN:
    case WM_KEYUP: key(w, l, message == WM_KEYUP); return 0;
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
      // Left to itself, Windows would open the window's menu for Alt and F10.
      if (key(w, l, message == WM_SYSKEYUP)) return 0;
      break;
    case WM_CHAR: type(wchar_t(w)); return 0;
    case WM_SYSCHAR:
      if (w == VK_SPACE) break;
      return 0;

    case WM_IME_SETCONTEXT: return DefWindowProcW(from, message, w, l & ~LPARAM(ISC_SHOWUICOMPOSITIONWINDOW));
    case WM_IME_STARTCOMPOSITION: place_input_method(from); return 0;
    case WM_IME_COMPOSITION:
      if (compose(from, l)) return 0;
      break;
    case WM_IME_ENDCOMPOSITION:
      post([](Core& c) { if (!c.failed) c.document->compose("", 0); });
      return 0;

    case kCopy: {
      std::wstring text;
      { std::lock_guard lock(mutex); text = wide(clipboard); }
      if (!OpenClipboard(from)) return 0;
      EmptyClipboard();
      if (const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t))) {
        std::memcpy(GlobalLock(memory), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(memory);
        if (!SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
      }
      CloseClipboard();
      return 0;
    }
    case kPaste: {
      if (!OpenClipboard(from)) return 0;
      std::string text;
      if (const HANDLE memory = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* const data = static_cast<const wchar_t*>(GlobalLock(memory))) {
          text = narrow({data, wcsnlen(data, GlobalSize(memory) / sizeof(wchar_t))});
          GlobalUnlock(memory);
        }
      }
      CloseClipboard();
      if (!text.empty()) post([text = std::move(text)](Core& c) { if (!c.failed) c.document->text(text); });
      return 0;
    }
    case kDragWindow: {
      const bool maximize = w != 0;
      if (!maximize && !(GetKeyState(VK_LBUTTON) < 0)) return 0;  // released meanwhile
      buttons = 0;
      ReleaseCapture();
      POINT at;
      GetCursorPos(&at);
      // As if the mouse were on the title bar. Returns when the window has been dropped.
      SendMessageW(GetAncestor(from, GA_ROOT), maximize ? WM_NCLBUTTONDBLCLK : WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(at.x, at.y));
      pointer(from, DIA_P_CANCEL, 0);
      return 0;
    }
  }
  return DefWindowProcW(from, message, w, l);
}

LRESULT CALLBACK View::Core::procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
  auto* const core = reinterpret_cast<Core*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  return core ? core->handle(window, message, w, l) : DefWindowProcW(window, message, w, l);
}

// ---------------------------------------------------------------- the view

View::View(Client& client, Options options) : core_(std::make_shared<Core>()) {
  static const ATOM registered = [] {
    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = Core::procedure;
    c.hInstance = this_module();
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = kClass;
    return RegisterClassExW(&c);
  }();
  (void)registered;
  Core& c = *core_;
  c.client = &client;
  c.width = uint32_t(std::max(options.width, 1));
  c.height = uint32_t(std::max(options.height, 1));
  c.out_of_sight = options.out_of_sight;
  c.fixed_scale = options.scale;
  c.window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, kClass, nullptr, WS_CHILD, c.out_of_sight ? -int(c.width) : 0, 0, int(c.width), int(c.height), static_cast<HWND>(options.parent), nullptr, this_module(), &c);
  if (!c.window) {
    client.view_failed("the window couldn't be created", false);
    return;
  }
  c.held_by_window = core_;
  c.options.css = std::move(options.css);
  c.options.script = std::move(options.script);
  c.options.file = std::move(options.file);
  c.options.background = options.background;
  c.options.scale = float(scale());
  c.options.width = float(c.width) / c.options.scale;
  c.options.height = float(c.height) / c.options.scale;
  Threads::view_opened();
  NativeThread thread;
  thread.start("Diastole engine", kStack, [core = core_]() mutable {
    core->run();
    if (const HWND window = core->window) PostMessageW(window, kThreadEnded, 0, 0);
    core = nullptr;
    // A UI leaves several MB of free blocks behind. The heap would keep them for later.
    HEAP_OPTIMIZE_RESOURCES_INFORMATION all{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION, 0};
    HeapSetInformation(GetProcessHeap(), HeapOptimizeResources, &all, sizeof all);
    Threads::ended();
  });
  // From here on it ends by itself. One that is stuck in a layout without end keeps its memory.
  thread.detach();
  started_ = true;
  ShowWindow(c.window, SW_SHOWNA);
}

View::~View() {
  Core& c = *core_;
  {
    std::lock_guard lock(c.client_mutex);
    c.client = nullptr;
  }
  c.ending = true;
  SetEvent(c.work);
  if (const HWND window = c.window) ShowWindow(window, SW_HIDE);  // it's destroyed when the thread has ended
  if (started_) Threads::view_closed();
}

void* View::window() const { return core_->window.load(); }
void View::resize(int width, int height) { SetWindowPos(core_->window, nullptr, core_->out_of_sight ? -width : 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE); }
void View::raise() {
  core_->out_of_sight = false;
  SetWindowPos(core_->window, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}
void View::focus() { SetFocus(core_->window); }
bool View::has_focus() const { return core_->has_focus; }
double View::scale() const { return core_->scale(); }

void View::send(std::string json) {
  core_->post([json = std::move(json)](Core& c) { if (c.document) c.document->send(json); });
}
void View::streams(std::span<const float> numbers, const std::vector<StreamPlace>& places) {
  if (!places.empty()) {
    core_->post([numbers = std::vector<float>(numbers.begin(), numbers.end()), places](Core& c) { if (c.document) c.document->streams(numbers, places); });
    return;
  }
  // A UI that shows a stream asks for frames by itself, so there's no need to wake anybody.
  std::lock_guard lock(core_->mutex);
  core_->numbers.assign(numbers.begin(), numbers.end());
}
void View::stop() {
  core_->post([](Core& c) { if (c.document) c.document->stop(); });
}
void View::set_awake(bool awake) {
  core_->post([awake](Core& c) {
    if (std::exchange(c.awake, awake) == awake || c.failed) return;
    if (!awake) return c.document->with_platform([&] { dia_gpu_trim(c.gpu); });
    // The app is about to show it, but its window may not be visible yet.
    c.seen = true;
    c.seen_at = c.document->now();
  });
}
void View::after_paint(std::function<void()> done) {
  core_->post([done = std::move(done)](Core& c) { if (!c.failed) c.paint_waiters.push_back({c.document->ask_for_frame(), done}); });
}
void View::capture(std::function<void(Picture)> done) {
  core_->post([done = std::move(done)](Core& c) {
    if (c.failed) return c.answer([&] { done({}); });
    c.document->redraw();
    c.captures.push_back(done);
  });
}
void View::measure(double ms, std::function<void(std::vector<double>)> done) {
  core_->post([ms, done = std::move(done)](Core& c) {
    if (c.failed) return c.answer([&] { done({}); });
    c.watches.push_back({c.document->now() + ms, -1, {}, done});
  });
}
View::Stats View::stats() const {
  const Core& c = *core_;
  return {c.frames, c.engine_ms, c.render_ms, c.script_ms};
}

}  // namespace dia::engine
