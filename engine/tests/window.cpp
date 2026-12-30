// Runs one UI in the engine, without an app: window <folder> <data.json> [--size 1200x800] [--stream spectrum:48] [actions...]
//
// The folder is an unpacked package. Actions run one after the other and go through the window's own messages:
//   wait:ms            shot:file.png        move:x,y           down   up   click:x,y       wheel:x,y,notches
//   key:VK             type:text            resize:w,h         sleep:ms (nothing drawn)    stats:ms
// Positions are CSS px. Without actions the window stays until it's closed.
#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include "../host/view.h"
#include "../win/tests/png.h"

using namespace dia::engine;
using Clock = std::chrono::steady_clock;

static std::string read(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
static double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

struct App final : View::Client {
  std::string data;
  View* view = nullptr;
  Clock::time_point begin = Clock::now();
  std::atomic<double> mounted = -1;
  std::atomic<bool> failed = false;

  void view_message(std::string json) override {
    if (json.starts_with(R"({"t":"hello")")) view->send(R"({"t":"start","reason":"launch","state":null,"data":)" + data + "}");
    else {
      if (json.starts_with(R"({"t":"mounted")")) mounted = ms_since(begin);
      printf("%7.0f  %s\n", ms_since(begin), json.substr(0, 2000).c_str());
      fflush(stdout);
    }
  }
  void view_failed(std::string why, bool) override {
    printf("%7.0f  FAILED: %s\n", ms_since(begin), why.c_str());
    fflush(stdout);
    failed = true;
  }
  void view_rescue_key() override { puts("rescue key"); }
};

static bool scripted = false;  // there are actions

// Handles messages for a while, or until something has happened.
template <class F>
static bool pump(double ms, F until) {
  const auto start = Clock::now();
  while (!until()) {
    const double left = ms - ms_since(start);
    if (left <= 0) return false;
    MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(std::min(left, 5.0) + 1), QS_ALLINPUT);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      if (m.message == WM_QUIT) exit(0);
      // The real pointer may be above the window. Only what the actions send counts, and that doesn't come through here.
      if (scripted && (m.message == WM_MOUSELEAVE || (m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST))) continue;
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
  }
  return true;
}
static void pump(double ms) { pump(ms, [] { return false; }); }

static double cpu_ms() {
  FILETIME created, ended, kernel, user;
  GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
  const auto number = [](FILETIME t) { return double(ULARGE_INTEGER{{t.dwLowDateTime, t.dwHighDateTime}}.QuadPart) / 10000; };
  return number(kernel) + number(user);
}
static double private_mb() {
  PROCESS_MEMORY_COUNTERS_EX2 m{};
  m.cb = sizeof m;
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
  return double(m.PrivateWorkingSetSize) / (1 << 20);
}

int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  SetConsoleOutputCP(CP_UTF8);
  if (argc < 3) return puts("window <folder> <data.json> [options] [actions]"), 1;
  const std::string folder = argv[1];
  App app;
  app.data = read(argv[2]);
  int width = 1200, height = 800;
  std::vector<StreamPlace> places;
  size_t floats = 0;
  std::vector<std::string> actions;
  for (int i = 3; i < argc; i++) {
    const std::string a = argv[i];
    if (a == "--size") sscanf(argv[++i], "%dx%d", &width, &height);
    else if (a == "--stream") {
      const std::string s = argv[++i];
      const size_t colon = s.find(':'), length = size_t(atoi(s.c_str() + colon + 1));
      places.push_back({s.substr(0, colon), uint32_t(floats), uint32_t(length)});
      floats += length;
    } else actions.push_back(a);
  }

  WNDCLASSW c{};
  c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
  };
  c.hInstance = GetModuleHandleW(nullptr);
  c.lpszClassName = L"DiastoleTestWindow";
  RegisterClassW(&c);
  // It must not take the keyboard away from whoever is working on this PC.
  const bool automatic = !actions.empty();
  const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, extended = automatic ? WS_EX_NOACTIVATE : 0;
  const HWND frame = CreateWindowExW(extended, c.lpszClassName, L"Diastole", style, 40, 40, 400, 300, nullptr, nullptr, c.hInstance, nullptr);
  const double scale = GetDpiForWindow(frame) / 96.0;
  RECT r{0, 0, LONG(width * scale), LONG(height * scale)};
  AdjustWindowRectExForDpi(&r, style, FALSE, extended, GetDpiForWindow(frame));
  SetWindowPos(frame, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  ShowWindow(frame, automatic ? SW_SHOWNOACTIVATE : SW_SHOW);

  std::map<std::string, std::string, std::less<>> files;
  View::Options options;
  options.css = read(folder + "/engine/ui.css");
  options.script = read(folder + "/engine/ui.js");
  options.file = [&](std::string_view path) -> std::string_view {
    const auto [at, _] = files.try_emplace(std::string(path), read(folder + "/" + std::string(path)));
    return at->second;
  };
  options.parent = frame;
  options.width = int(width * scale);
  options.height = int(height * scale);
  app.begin = Clock::now();
  {
    // The first message can come before the constructor returns.
    struct Early final : View::Client {
      App& app; std::mutex mutex; std::vector<std::string> held; bool open = false;
      explicit Early(App& a) : app(a) {}
      void view_message(std::string json) override { std::lock_guard lock(mutex); if (open) app.view_message(std::move(json)); else held.push_back(std::move(json)); }
      void view_failed(std::string why, bool no_graphics) override { app.view_failed(std::move(why), no_graphics); }
      void view_rescue_key() override { app.view_rescue_key(); }
    } client(app);
    View view(client, std::move(options));
    {
      std::lock_guard lock(client.mutex);
      app.view = &view;
      client.open = true;
      for (std::string& json : client.held) app.view_message(std::move(json));
    }

    // Streams change 60 times a second, like those of the demo app.
    std::atomic<bool> quit = false;
    std::thread ticker([&] {
      if (places.empty()) return;
      const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
      LARGE_INTEGER due{};
      due.QuadPart = -166667;
      std::vector<float> numbers(floats);
      for (bool first = true; !quit; first = false) {
        const double t = ms_since(app.begin) / 1000;
        for (size_t i = 0; i < floats; i++) {
          const double k = double(i) / double(floats - 1);
          const double beat = std::pow(std::max(0.0, std::sin(t * 6.47)), 6) * (1 - k) * 0.6;
          const double target = std::min(1.0, std::abs(0.5 + 0.5 * std::sin(t * (2.1 + double(i) * 0.37) + double(i) * 1.7)) * (0.75 - 0.5 * k) * 0.8 + beat + 0.06);
          numbers[i] += float((target - numbers[i]) * (target > numbers[i] ? 0.45 : 0.12));
        }
        view.streams(numbers, first ? places : std::vector<StreamPlace>());
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        WaitForSingleObject(timer, INFINITE);
      }
      CloseHandle(timer);
    });

    const HWND target = static_cast<HWND>(view.window());
    const auto at = [&](int x, int y) { return MAKELPARAM(int(x * scale), int(y * scale)); };
    scripted = !actions.empty();
    if (!scripted) {
      pump(1e12);
    } else {
      pump(15000, [&] { return app.mounted >= 0 || app.failed; });
      bool painted = false;
      const auto wait_for_paint = [&] {
        painted = false;
        view.after_paint([&] { painted = true; });
        if (!pump(5000, [&] { return painted || app.failed; })) puts("no frame within 5 s");
      };
      wait_for_paint();
      printf("%7.0f  first frame\n", ms_since(app.begin));
      for (const std::string& a : actions) {
        const std::string name = a.substr(0, a.find(':')), rest = a.size() > name.size() ? a.substr(name.size() + 1) : "";
        int x = 0, y = 0, n = 0;
        sscanf(rest.c_str(), "%d,%d,%d", &x, &y, &n);
        if (name == "wait") pump(x);
        else if (name == "move") SendMessageW(target, WM_MOUSEMOVE, 0, at(x, y));
        else if (name == "down") SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, at(x, y));
        else if (name == "up") SendMessageW(target, WM_LBUTTONUP, 0, at(x, y));
        else if (name == "click") {
          SendMessageW(target, WM_MOUSEMOVE, 0, at(x, y));
          SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, at(x, y));
          SendMessageW(target, WM_LBUTTONUP, 0, at(x, y));
          pump(20);
        } else if (name == "wheel") {
          POINT p{LONG(x * scale), LONG(y * scale)};
          ClientToScreen(target, &p);
          SendMessageW(target, WM_MOUSEWHEEL, MAKEWPARAM(0, n * WHEEL_DELTA), MAKELPARAM(p.x, p.y));
        } else if (name == "key") {
          const UINT vk = UINT(strtol(rest.c_str(), nullptr, 0)), scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
          const LPARAM l = LPARAM(1 | (scan & 0xFF) << 16 | (scan >> 8 ? 1 << 24 : 0));
          PostMessageW(target, WM_KEYDOWN, vk, l);
          PostMessageW(target, WM_KEYUP, vk, l | LPARAM(3) << 30);
        } else if (name == "type") {
          for (const char ch : rest) PostMessageW(target, WM_CHAR, WPARAM(uint8_t(ch)), 1);
        } else if (name == "resize") view.resize(int(x * scale), int(y * scale));
        else if (name == "sleep") { view.set_awake(false); pump(x); view.set_awake(true); }
        else if (name == "shot") {
          wait_for_paint();
          std::atomic<bool> done = false;
          view.capture([&](Picture p) {
            test::Bitmap b{p.width, p.height, std::move(p.rgba)};
            if (b.rgba.empty() || !test::write_png(rest, b)) printf("no picture %s\n", rest.c_str());
            done = true;
          });
          if (!pump(5000, [&] { return done.load(); })) puts("no picture within 5 s");
        } else if (name == "stats") {
          const View::Stats s0 = view.stats();
          const double cpu = cpu_ms();
          const auto start = Clock::now();
          double engine = 0, render = 0, worst = 0;
          int samples = 0;
          uint64_t last = s0.frames;
          pump(x, [&] {
            const View::Stats s = view.stats();
            if (s.frames != last) { last = s.frames; engine += s.engine_ms; render += s.render_ms; worst = std::max(worst, s.engine_ms + s.render_ms); samples++; }
            return false;
          });
          const View::Stats s1 = view.stats();
          const double time = ms_since(start);
          printf("%7.0f  %.1f frames per second, %.1f%% of a core; per sampled frame: engine %.3f ms, render %.3f ms, worst %.2f; script %.3f ms per frame; %.1f MB\n", ms_since(app.begin),
                 double(s1.frames - s0.frames) * 1000 / time, (cpu_ms() - cpu) * 100 / time, engine / std::max(samples, 1), render / std::max(samples, 1), worst,
                 (s1.script_ms - s0.script_ms) / double(std::max<uint64_t>(s1.frames - s0.frames, 1)), private_mb());
        } else printf("unknown action %s\n", a.c_str());
        if (app.failed) break;
      }
    }
    quit = true;
    ticker.join();
    const auto end = Clock::now();
    app.view = nullptr;
    {
      std::lock_guard lock(client.mutex);
      client.open = false;
    }
    std::exchange(client.held, {});
    (void)end;
  }
  DestroyWindow(frame);
  // The PNG helper keeps a COM object for good, and its library is gone by the time the process would release it.
  fflush(stdout);
  TerminateProcess(GetCurrentProcess(), app.failed);
}
