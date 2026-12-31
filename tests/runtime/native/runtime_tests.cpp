// Tests the library the way an app uses it: real windows, a real browser, real processes. Nothing gets the focus, and
// nothing shows up on a monitor. Most tests run twice: with UIs drawn by web views, and by Diastole's own engine.
//
//   dia-runtime-tests web|engine <folder with packages> <folder for data> [part of a test's name]
#define _CRT_SECURE_NO_WARNINGS  // std::getenv
#include "diastole.h"

#include <cmath>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../../runtime/src/core/json.h"
#include "check.h"
#include "frame_watch.h"
#include "test_window.h"
#ifdef _WIN32
#include "window_tools.h"
#endif

using dia::Json;
using dia::to_json;

namespace {

// For tests that are about one kind of UI only.
#define WEB_TEST(name) TEST_OF("web", name)
#define ENGINE_TEST(name) TEST_OF("engine", name)

bool g_engine = false;  // what draws the UIs in this run
std::string g_packages, g_data;

// For what has to come. Only a very busy PC needs that long, and how long it really took is what the tests print.
constexpr double kPatience = 30000;

std::string package(const char* name) { return g_packages + "/" + name + ".dia"; }

constexpr char kContract[] = R"({
  "format": 1, "hash": "tests",
  "types": { "Item": { "k": "object", "fields": { "id": { "k": "number" }, "on": { "k": "boolean" } }, "optional": [] } },
  "data": { "order": { "k": "string" }, "counter": { "k": "number" }, "items": { "k": "array", "of": { "k": "ref", "name": "Item" } } },
  "streams": { "wave": { "length": 64 } },
  "commands": {
    "report": { "params": [{ "name": "text", "type": { "k": "string" } }], "returns": null },
    "add": { "params": [{ "name": "a", "type": { "k": "number" } }, { "name": "b", "type": { "k": "number" } }], "returns": { "k": "number" } }
  }
})";

constexpr uint32_t kBackground = 0x0000FF;  // of the view: no UI has it

// ---- an app with one view --------------------------------------------------------------------------------------------

struct Options {
  unsigned flags = 0;
  std::string builtin = "red";
  bool keep_data = false;
  AppWindow parent = nullptr;  // a window that exists already
  const char* suffix = "";
};

class TestApp {
 public:
  struct Event {
    uint32_t type;
    uint64_t call_id;
    std::string name;
    Json json;
    double ms;
  };

  explicit TestApp(Options options = {}) {
    if (options.parent) {
      window = options.parent;
    } else {
      window = open_window(keys);
      owns_window = true;
      run(50);  // until it has its first picture
    }
    const std::string data = g_data + "/" + current_test() + options.suffix, builtin = package(options.builtin.c_str());
    std::error_code ec;
    if (!options.keep_data) std::filesystem::remove_all(data, ec);
    dia_config c{};
    c.struct_size = sizeof c;
    c.flags = options.flags | DIA_CHECK_DATA;
    c.app_id = "com.example.tests";
    c.contract = kContract;
    c.builtin_ui = builtin.c_str();
    c.data_dir = data.c_str();
    c.parent = window;
    c.backend = g_engine ? DIA_BACKEND_ENGINE : DIA_BACKEND_WEB;
    c.background = kBackground;
    c.user = this;
    c.on_event = [](void* user, dia_view* v, const dia_event* e) { static_cast<TestApp*>(user)->on_event(v, e); };
    call([&] { return (view = dia_open(&c)) != nullptr; });
    CHECK(view != nullptr);
    call([&] { return dia_set(view, "order", "\"\""); });
    call([&] { return dia_set(view, "counter", "0"); });
    call([&] { return dia_set(view, "items", "[]"); });
  }
  ~TestApp() {
    if (g_engine && !uses_browser) CHECK(browser_processes().empty());
    if (view) dia_close(view);
    if (owns_window) close_own_window();
  }
  void close_own_window() {
    owns_window = false;
    close_window(window);
  }

  // Every call from the app goes through here, so that events that arrive inside one are noticed.
  int call(const std::function<int()>& f) {
    ++depth;
    const double began = FrameWatch::now_ms();
    const int ok = f();
    longest_ = std::max(longest_, FrameWatch::now_ms() - began);
    --depth;
    if (!ok) std::printf("    %s\n", dia_last_error());
    return ok;
  }
  // The longest time that the runtime kept the app's thread from everything else, since this was asked before.
  double longest_stop() { return std::exchange(longest_, 0); }

  bool run_until(const std::function<bool()>& condition, double ms = kPatience) {
    const double until = FrameWatch::now_ms() + ms;
    for (;;) {
      for (double took = 0; FrameWatch::now_ms() < until && (took = run_message()) >= 0;) {
        longest_ = std::max(longest_, took);
        if (condition()) return true;
      }
      const double left = until - FrameWatch::now_ms();
      if (condition()) return true;
      if (left <= 0) return false;
      wait_for_message(std::min(left, 20.0));
    }
  }
  void run(double ms) {
    run_until([] { return false; }, ms);
  }

  // The next event of a kind after the ones that were looked at before. Null if it doesn't come.
  const Event* next(uint32_t type, double ms = kPatience) {
    const auto find = [&]() -> const Event* {
      for (size_t i = seen; i < events.size(); ++i)
        if (events[i]->type == type) {
          seen = i + 1;
          return events[i].get();
        }
      return nullptr;
    };
    const Event* found = nullptr;
    run_until([&] { return (found = find()) != nullptr; }, ms);
    return found;
  }

  // The next report of a probe about something.
  Json report(const char* what, double ms = kPatience) {
    const double until = FrameWatch::now_ms() + ms;
    while (const Event* e = next(DIA_EVENT_CALL, until - FrameWatch::now_ms())) {
      if (e->name != "report") continue;
      Json r;
      parse_json(e->json.items()[0].string(), r);
      if (r.text("what") == what) return *r.find("value");
    }
    CHECK(!"no report");
    std::printf("    about %s\n", what);
    return {};
  }
  void order(const char* what, Json order = Json::object()) {
    order.set("to", showing).set("do", what).set("number", ++orders);  // the same order twice has to be a change
    call([&] { return dia_set(view, "order", to_json(Json(to_json(order))).c_str()); });
  }

  // Replaces the UI and waits until the new one is on screen.
  bool load(const char* name, double ms = kPatience) {
    call([&] { return dia_load(view, package(name).c_str()); });
    const Event* e = next(DIA_EVENT_SWAPPED, ms);
    if (CHECK(e != nullptr) && CHECK_EQ(e->json.text("name"), name)) {
      swap_ms = e->json.num("ms");
      return true;
    }
    print_log();
    return false;
  }
  bool started() { return CHECK(next(DIA_EVENT_SWAPPED) != nullptr) || (print_log(), false); }

  void print_log() const {
    for (const auto& e : events) std::printf("    %8.0f %u %s %s\n", e->ms - events[0]->ms, e->type, e->name.c_str(), to_json(e->json).substr(0, 300).c_str());
  }

  AppWindow window = nullptr;
  bool owns_window = false;
  dia_view* view = nullptr;
  std::vector<std::unique_ptr<Event>> events;
  size_t seen = 0;
  int depth = 0, wrong_moment = 0, keys = 0, orders = 0;
  double swap_ms = 0;   // of the last load()
  std::string showing;  // the name of the UI on screen
  bool uses_browser = !g_engine;
  std::function<void(const Event&)> on_each;

 private:
  void on_event(dia_view* v, const dia_event* e) {
    CHECK(std::this_thread::get_id() == thread);
    if (depth > 0) ++wrong_moment;
    if (view) CHECK(v == view);
    auto copy = std::make_unique<Event>(Event{e->type, e->call_id, e->name, {}, FrameWatch::now_ms()});
    std::string error;
    if (!parse_json(e->json, copy->json, &error)) CHECK(!"an event without valid JSON");
    if (e->type == DIA_EVENT_SWAPPED || e->type == DIA_EVENT_ROLLED_BACK) showing = copy->json.text("name");
    events.push_back(std::move(copy));
    if (on_each) on_each(*events.back());
  }

  double longest_ = 0;
  const std::thread::id thread = std::this_thread::get_id();
};

// How many UIs this app has at the moment, on screen, asleep or on their way.
size_t count_uis() {
  return g_engine ? count_engine_uis() : page_processes().size();
}
// Of the process that has the UIs' messages in its hands, in MB.
double message_memory() {
  if (g_engine || !kSharedBrowser) return static_cast<double>(private_memory(own_process())) / (1 << 20);
  size_t sum = 0;
  for (const ProcessId id : browser_processes()) sum += private_memory(id);
  return static_cast<double>(sum) / (1 << 20);
}

// Frames per second of the UI on screen, as it counts them itself.
double frame_rate(TestApp& app, double ms) {
  app.order("frames");
  app.report("frames");
  app.run(ms);
  app.order("frames");
  const Json r = app.report("frames");
  return r.num("count") / r.num("ms") * 1000;
}

// ---- what is on screen ------------------------------------------------------------------------------------------------

constexpr uint32_t kRed = 0xC02020, kGreen = 0x20A040;

bool is_near(uint32_t color, uint32_t wanted) {
  for (int shift : {0, 8, 16})
    if (std::abs(static_cast<int>(color >> shift & 255) - static_cast<int>(wanted >> shift & 255)) > 3) return false;
  return true;
}

// Looks at every frame of the window: which UI is it?
class Watcher {
 public:
  explicit Watcher(AppWindow window)
      : watch_(window, [this](double ms, const FrameView& f, int look) {
          // Away from the text and from the moving box.
          uint32_t color = f.at(f.width * 9 / 10, f.height / 10);
          for (const auto [x, y] : {std::pair{0.6, 0.5}, {0.9, 0.7}, {0.5, 0.3}})
            if (f.at(static_cast<uint32_t>(f.width * x), static_cast<uint32_t>(f.height * y)) != color) color = kMixed;
          const bool odd = color == kMixed || is_near(color, kBackground);
          if (color == kMixed) keep_picture(ms, f, look);
          if (odd && look < FrameWatch::kLooks) return false;
          if (look > 1 && !odd) std::printf("    the frame at %.0f ms was reported before it was finished\n", ms);
          std::lock_guard lock(mutex_);
          frames_.push_back({ms, color});
          return true;
        }) {
    CHECK(watch_.running());
  }
  struct Frame {
    double ms;
    uint32_t color;
  };
  std::vector<Frame> take() {
    watch_.catch_up();
    std::lock_guard lock(mutex_);
    return std::exchange(frames_, {});
  }

 private:
  static constexpr uint32_t kMixed = 0x123456;  // a bit of both UIs

  // With DIA_ODD_FRAMES=<folder>, for a closer look: width, height, and the pixels.
  static void keep_picture(double ms, const FrameView& f, int look) {
    const char* const folder = std::getenv("DIA_ODD_FRAMES");
    if (!folder) return;
    std::ofstream out(std::string(folder) + "/" + std::to_string(static_cast<long long>(ms)) + "-" + std::to_string(look) + ".raw", std::ios::binary);
    out.write(reinterpret_cast<const char*>(&f.width), 4).write(reinterpret_cast<const char*>(&f.height), 4);
    for (uint32_t y = 0; y < f.height; ++y) out.write(reinterpret_cast<const char*>(f.pixels + size_t{y} * f.stride), size_t{f.width} * 4);
  }

  std::mutex mutex_;
  std::vector<Frame> frames_;
  FrameWatch watch_;
};

double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v.empty() ? 0 : v[v.size() / 2];
}
double p95(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v.empty() ? 0 : v[(v.size() - 1) * 95 / 100];
}

// ---- tests --------------------------------------------------------------------------------------------------------------

// The tests that look at every frame need some.
bool nobody_can_watch() {
  if (!screens_asleep()) return false;
  std::printf("    not tested: the screens are off or the computer is locked, so the system takes hardly any frames\n");
  return true;
}

// Every frame has to show the red UI or the green one, and there must be exactly as many changes as there were swaps. Only
// if the whole desktop stood still while a UI was on screen, nobody could see that one.
void check_frames(Watcher& watcher, int swaps, const std::vector<double>& shown_at, bool may_stand_still = false) {
  const auto frames = watcher.take();
  int red = 0, green = 0, other = 0, switches = 0;
  double longest = 0;
  for (size_t i = 0; i < frames.size(); ++i) {
    const bool is_red = is_near(frames[i].color, kRed), is_green = is_near(frames[i].color, kGreen);
    red += is_red;
    green += is_green;
    if (!is_red && !is_green) {
      ++other;
      const auto after = std::upper_bound(shown_at.begin(), shown_at.end(), frames[i].ms);
      std::printf("    frame %zu of %zu is %06X, at %.0f ms: ", i, frames.size(), frames[i].color, frames[i].ms);
      if (after != shown_at.begin()) std::printf("%.0f ms after swap %td was reported", frames[i].ms - *(after - 1), after - shown_at.begin());
      if (after != shown_at.end()) std::printf(", %.0f ms before the next one", *after - frames[i].ms);
      std::printf("\n");
    }
    if (i == 0) continue;
    switches += frames[i].color != frames[i - 1].color;
    longest = std::max(longest, frames[i].ms - frames[i - 1].ms);
  }
  std::printf("    %d swaps, %zu frames: %d red, %d green, %d of neither, %d switches, longest time between two frames %.0f ms\n", swaps, frames.size(),
              red, green, other, switches, longest);
  int unseen = 0;
  for (size_t i = 1; i < frames.size(); ++i)
    for (size_t k = 0; k + 1 < shown_at.size(); ++k) unseen += frames[i - 1].ms < shown_at[k] + 20 && frames[i].ms > shown_at[k + 1] - 20;
  if (unseen) std::printf("    the desktop stood still while %d of the UIs were on screen\n", unseen);
  CHECK_EQ(other, 0);
  CHECK(switches <= swaps && switches >= swaps - 2 * unseen);
  if (!may_stand_still) CHECK(red > swaps && green > swaps);
}

TEST(swaps_without_a_glitch) {
  if (nobody_can_watch()) return;
  TestApp app;
  Watcher watcher(app.window);
  if (!app.started()) return;
  const double started = FrameWatch::now_ms();
  app.run(300);

  // The start: background, then the UI, and nothing in between.
  std::vector<Watcher::Frame> seen;
  app.run_until([&] {
    for (auto f : watcher.take()) {
      if (is_near(f.color, kBackground)) f.color = kNothing;
      if (seen.empty() || !is_near(f.color, seen.back().color)) seen.push_back(f);
    }
    return !seen.empty() && is_near(seen.back().color, kRed);
  });
  if (!CHECK(!seen.empty() && is_near(seen.back().color, kRed) && (seen.size() == 1 || (seen.size() == 2 && is_near(seen[0].color, kNothing)))))
    for (const auto& f : seen) std::printf("    %06X from %.0f ms on, the first UI was reported at 0 ms\n", f.color, f.ms - started);

  constexpr int kSwaps = 30;
  std::vector<double> times, shown_at;
  for (int i = 0; i < kSwaps; ++i) {
    if (!app.load(i % 2 ? "red" : "green")) return;
    shown_at.push_back(FrameWatch::now_ms());
    times.push_back(app.swap_ms);
    app.run(120);
  }
  check_frames(watcher, kSwaps, shown_at);
  std::printf("    swap time: median %.0f ms, 95 %% below %.0f ms, slowest %.0f ms\n", median(times), p95(times), *std::max_element(times.begin(), times.end()));
}

// This one paints its background at once, but it's never ready. So nobody may ever see it.
TEST(unfinished_ui_stays_hidden) {
  if (nobody_can_watch()) return;
  constexpr uint32_t kUnfinished = 0x5A2D82;
  TestApp app({.builtin = "no-hello"});
  Watcher watcher(app.window);
  const auto look = [&](const char* when) {
    int visible = 0;
    const auto frames = watcher.take();
    for (const auto& f : frames) visible += is_near(f.color, kUnfinished);
    std::printf("    %s: visible in %d of %zu frames\n", when, visible, frames.size());
    CHECK_EQ(visible, 0);
  };
  app.run(3500);
  look("as the first UI");
  if (!app.load("red")) return;
  app.run(200);
  look("until another one comes");
  app.call([&] { return dia_load(app.view, package("no-hello").c_str()); });
  app.run(2500);
  look("behind a running UI");
}

// The old UI is only just covered, or about to fall asleep, or asleep.
void go_back_and_forth(bool may_stand_still) {
  if (nobody_can_watch()) return;
  TestApp app;
  Watcher watcher(app.window);
  if (!app.started()) return;
  app.run(300);
  watcher.take();
  constexpr int kRounds = 16;
  std::vector<double> times, shown_at;
  for (int i = 0; i < kRounds; ++i) {
    if (!app.load("green")) return;
    shown_at.push_back(FrameWatch::now_ms());
    app.run(50 + i * 53 % 300);
    app.call([&] { return dia_rollback(app.view); });
    const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
    if (!CHECK(e != nullptr) || !CHECK_EQ(e->json.text("name"), "red")) return app.print_log();
    shown_at.push_back(FrameWatch::now_ms());
    times.push_back(e->json.num("ms"));
    app.run(120);
  }
  check_frames(watcher, 2 * kRounds, shown_at, may_stand_still);
  std::printf("    time to go back: median %.0f ms, 95 %% below %.0f ms, slowest %.0f ms\n", median(times), p95(times), *std::max_element(times.begin(), times.end()));
  for (const auto& e : app.events) CHECK(e->type != DIA_EVENT_LOG || e->json.string().starts_with("back to the UI"));  // no other trouble
}
TEST(way_back_without_a_glitch) { go_back_and_forth(false); }
#ifdef __APPLE__
// On a real Mac the graphics card draws the pages, on a virtual one the processor.
TEST(graphics_card_draws_without_a_glitch) {
  setenv("DIASTOLE_DRAWING", "gpu", 1);
  go_back_and_forth(true);
}
#endif

TEST(stuck_newcomer_cannot_slow_the_running_ui) {
  TestApp app;
  if (!app.started()) return;
  const double before = frame_rate(app, 1500);
  app.call([&] { return dia_load(app.view, package("loops-on-mount").c_str()); });
  app.run(700);  // now it loops
  const double during = frame_rate(app, 1500);
  std::printf("    %.1f frames per second alone, %.1f next to a UI in an endless loop\n", before, during);
  // In one process with the loop there would be none at all. How many there are also depends on what else the PC does.
  CHECK(during > before / 3);
  const auto* e = app.next(DIA_EVENT_REJECTED);
  if (CHECK(e != nullptr)) CHECK_EQ(e->json.text("reason"), "it didn't mount within 3 s: its script is stuck, or waits for something");
}

TEST(reserved_key) {
  TestApp app;
  if (!app.started() || !app.load("green")) return;
  app.run(300);
  app.order("loop");
  app.run(300);

  // F12 alone does nothing, and it isn't lost either: the page would get it.
  press_f12(app.window, Target::kPage, false);
  CHECK(app.next(DIA_EVENT_ROLLED_BACK, 300) == nullptr);

  const auto back_to_red = [&] { return app.showing == "red"; };
  const double pressed = FrameWatch::now_ms();
  press_f12(app.window, Target::kPage, true, back_to_red);
  const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
  if (!CHECK(e != nullptr)) return app.print_log();
  std::printf("    with the script in an endless loop: back after %.0f ms\n", e->ms - pressed);
  CHECK_EQ(e->json.text("name"), "red");
  CHECK_EQ(e->json.text("reason"), "the reserved key was pressed");
  app.order("size");  // and it's alive
  CHECK(app.report("size").is_array());

  // Twice: straight to the built-in UI, over the head of green.
  app.run(2100);
  if (!app.load("green") || !app.load("blue")) return;
  app.order("loop");
  app.run(300);
  press_f12(app.window, Target::kPage, true);
  press_f12(app.window, Target::kPage, true, back_to_red);
  if (!CHECK(back_to_red())) return app.print_log();

  // The app's own window has the keyboard. The app doesn't see this key.
  app.run(2100);
  if (!app.load("green")) return;
  if (take_focus(app.window)) {
    app.keys = 0;
    press_f12(app.window, Target::kApp, true, back_to_red);
    CHECK(back_to_red());
    CHECK_EQ(app.keys, 0);
  } else {
    std::printf("    (the app's window can't have the focus here, that part was skipped)\n");
  }
}

TEST(failing_ui_is_replaced) {
  TestApp app;
  if (!app.started()) return;
  const struct { const char *order, *reason; double at_least, at_most; } cases[] = {
      {"loop", "it didn't answer for 3 s: its script seems to be stuck", 2500, 10000},  // about 4 s on a quiet PC
      {"fatal", "it gave up: I was told to", 0, 3000},                          // 50 ms
      {"blank", "it went blank", 0, 5000},                                      // 1 s
  };
  for (const auto& c : cases) {
    if (!app.load("green")) return;
    app.run(200);
    const double began = FrameWatch::now_ms();
    app.order(c.order);
    const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
    if (!CHECK(e != nullptr)) return app.print_log();
    std::printf("    %s: back after %.0f ms\n", c.order, e->ms - began);
    CHECK_EQ(e->json.text("reason"), c.reason);
    CHECK_EQ(e->json.text("name"), "red");
    CHECK(e->ms - began >= c.at_least && e->ms - began <= c.at_most);
  }
}

TEST(flooding_ui_is_stopped) {
  TestApp app;
  if (!app.started()) return;
  for (const char* how : {"flood", "flood in an endless loop", "flood with long texts"}) {
    if (!app.load("green")) return;
    app.run(200);
    const double before = message_memory(), began = FrameWatch::now_ms();
    app.order(how);
    const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
    if (!CHECK(e != nullptr)) return app.print_log();
    std::printf("    %s: back after %.0f ms, the %s grew from %.0f to %.0f MB\n", how, e->ms - began, g_engine || !kSharedBrowser ? "app" : "browser process", before, message_memory());
    CHECK_EQ(e->json.text("reason"), "it flooded the app with messages");
    CHECK(e->ms - began < 5000);
    app.events.clear();  // thousands of reports
    app.seen = 0;
  }
  // Out of sight, but still there for half a minute. That's enough to do harm.
  if (!app.load("green")) return;
  app.order("flood while asleep");
  app.run(100);
  if (!app.load("blue")) return;
  const size_t uis = count_uis();
  CHECK(app.run_until([&] { return count_uis() < uis; }));
  app.order("size");
  CHECK(app.report("size").is_array());
}

// Enough requests block the browser process itself. Then nothing of any other UI gets through, and no new one starts.
void block_browser(const char* how) {
  TestApp app;
  if (!app.started() || !app.load("green")) return;
  app.run(300);
  const double began = FrameWatch::now_ms();
  app.order(how);
  const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
  if (!CHECK(e != nullptr)) return app.print_log();
  std::printf("    red is back after %.0f ms: %s\n", e->ms - began, e->json.text("reason").c_str());
  CHECK_EQ(e->json.text("name"), "red");
  CHECK_EQ(e->json.text("reason"), "it requested files in an endless loop");
  app.order("size");
  CHECK(app.report("size").is_array());
}
WEB_TEST(browser_blocked_by_a_loop) { block_browser("flood with requests in an endless loop"); }
WEB_TEST(browser_blocked_slowly) { block_browser("flood with requests"); }

WEB_TEST(browser_blocked_by_a_new_ui) {
  TestApp app;
  if (!app.started()) return;
  app.order("focus the input");
  app.run(300);
  const double began = FrameWatch::now_ms();
  app.call([&] { return dia_load(app.view, package("requests-forever").c_str()); });
  const auto* e = app.next(DIA_EVENT_REJECTED);
  if (!CHECK(e != nullptr)) return app.print_log();
  std::printf("    refused after %.0f ms: %s\n", e->ms - began, e->json.text("reason").c_str());
  CHECK_EQ(e->json.text("reason"), "it requested files in an endless loop");
  // The one on screen may have to go with the browser. It isn't blamed, and comes back as it was a moment ago.
  if (const auto* again = app.next(DIA_EVENT_SWAPPED, 6000)) {
    std::printf("    red had to start again, that took %.0f ms\n", again->json.num("ms"));
    CHECK_EQ(again->json.text("name") + ", " + again->json.text("reason"), "red, restart");
    CHECK_EQ(app.report("mounted").find("state")->text("focus"), "input");
  } else {
    std::printf("    the browser got over it\n");
  }
  app.order("size");
  CHECK(app.report("size").is_array());
  for (const auto& all : app.events) CHECK(all->type != DIA_EVENT_ROLLED_BACK);
}

TEST(builtin_ui_that_keeps_failing) {
  TestApp app;
  if (!app.started()) return;
  for (int i = 0; i < 3; ++i) {
    app.run(100);
    app.order("fatal");
    if (i < 2 && !CHECK(app.next(DIA_EVENT_ROLLED_BACK) != nullptr)) return app.print_log();
  }
  // Now the runtime gives up. The UI has ended, and so does the browser, because it has nothing left to do.
  CHECK(app.run_until([] { return count_uis() == 0 && browser_processes().empty(); }));
  // Not for good, though.
  press_f12(app.window, Target::kApp, true);
  const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
  if (!CHECK(e != nullptr)) return app.print_log();
  app.order("size");
  CHECK(app.report("size").is_array());
}

WEB_TEST(ending_processes) {
  TestApp app;
  if (!app.started() || !app.load("green")) return;
  app.run(500);
  // Which of the browser's processes belongs to green? The one that is busy now. Red's has to survive.
  std::map<ProcessId, double> before;
  for (const ProcessId id : page_processes()) before[id] = cpu_time(id);
  app.order("loop");
  app.run(600);
  const auto busy = std::max_element(before.begin(), before.end(), [](const auto& a, const auto& b) { return cpu_time(a.first) - a.second < cpu_time(b.first) - b.second; });
  if (!CHECK(busy != before.end())) return;
  const double began = FrameWatch::now_ms();
  CHECK(end_process(busy->first));
  const auto* e = app.next(DIA_EVENT_ROLLED_BACK);
  if (!CHECK(e != nullptr)) return app.print_log();
  std::printf("    page process ended: red is back after %.0f ms, because %s\n", e->ms - began, e->json.text("reason").c_str());
  CHECK_EQ(e->json.text("name"), "red");
  CHECK(e->json.text("reason").starts_with("its process"));

  // The browser itself: everything is gone, and nobody's fault. The same UI has to come back.
  app.run(500);
  for (int round = 0; kSharedBrowser && round < 2; ++round) {
    const auto browsers = browser_processes();
    if (!CHECK_EQ(browsers.size(), size_t{1})) return;
    const double killed = FrameWatch::now_ms();
    CHECK(end_process(browsers[0]));
    e = app.next(DIA_EVENT_SWAPPED);
    if (!CHECK(e != nullptr)) return app.print_log();
    std::printf("    browser ended: %s is back after %.0f ms\n", e->json.text("name").c_str(), e->ms - killed);
    CHECK_EQ(e->json.text("name"), "red");
    app.order("size");
    CHECK(app.report("size").is_array());
  }
}

#ifdef _WIN32
WEB_TEST(browser_stands_still) {
  TestApp app;
  if (!app.started() || !app.load("green")) return;
  app.run(500);
  const auto browsers = browser_processes();
  if (!CHECK_EQ(browsers.size(), size_t{1})) return;
  const double began = FrameWatch::now_ms();
  CHECK(freeze_process(browsers[0]));
  double longest = 0, last = began;
  const bool back = app.run_until([&] {
    const double now = FrameWatch::now_ms();
    longest = std::max(longest, now - last);
    last = now;
    return std::any_of(app.events.begin() + static_cast<std::ptrdiff_t>(app.seen), app.events.end(),
                       [](const auto& e) { return e->type == DIA_EVENT_ROLLED_BACK || e->type == DIA_EVENT_SWAPPED; });
  });
  std::printf("    after %.0f ms %s is on screen; the app's thread stood still for up to %.0f ms\n", FrameWatch::now_ms() - began, app.showing.c_str(), longest);
  if (!CHECK(back)) return app.print_log();
  app.order("size");
  CHECK(app.report("size").is_array());
}

// A list opens in a window of the browser. It has to know where the page is now, not where it was at the start.
WEB_TEST(popups_follow_the_window) {
  if (!on_hidden_desktop()) return (void)std::printf("    skipped: only for dia-hidden, because one could see it\n");
  TestApp app;
  if (!app.started()) return;
  app.order("list");
  app.report("list");
  const HWND window = static_cast<HWND>(app.window);
  const double scale = units_per_css_pixel(app.window);
  for (const POINT at : {POINT{100, 50}, POINT{500, 200}, POINT{20, 10}}) {
    SetWindowPos(window, HWND_TOP, at.x, at.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    app.run(300);
    click_page(window, 60, 55);
    HWND popup = nullptr;
    if (!CHECK(app.run_until([&] { return (popup = find_popup(window)) != nullptr; }))) return;
    app.run(100);
    RECT r{};
    GetWindowRect(popup, &r);
    std::printf("    the window is at %ld,%ld, the list opens at %ld,%ld\n", at.x, at.y, r.left - at.x, r.top - at.y);
    CHECK(std::abs(r.left - at.x - 40 * scale) < 12 && std::abs(r.top - at.y - 70 * scale) < 12);
    click_page(window, 400, 300);
    CHECK(app.run_until([&] { return !IsWindowVisible(popup); }));
  }
}

// Browsers show what `title` says by themselves.
ENGINE_TEST(popups_with_a_title) {
  if (!on_hidden_desktop()) return (void)std::printf("    skipped: only for dia-hidden, because one could see it\n");
  TestApp app;
  if (!app.started()) return;
  const HWND window = static_cast<HWND>(app.window);
  const double scale = units_per_css_pixel(app.window);
  SetWindowPos(window, HWND_TOP, 100, 50, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
  HWND popup = nullptr;
  const auto appears = [&] { return app.run_until([&] { return (popup = find_popup(window)) != nullptr; }, 5000); };
  const auto goes = [&] { return app.run_until([&] { return !find_popup(window); }, 5000); };
  // It waits until the pointer rests.
  hover_page(window, 90, 50);
  app.run(300);
  hover_page(window, 100, 50);
  const double began = FrameWatch::now_ms();
  if (!CHECK(appears())) return;
  const double after = FrameWatch::now_ms() - began;
  wchar_t text[100] = L"";
  GetWindowTextW(popup, text, 100);
  CHECK(std::wstring(text) == L"This is red");
  RECT r{};
  GetWindowRect(popup, &r);
  std::printf("    after %.0f ms, at %ld,%ld from the window, %ld x %ld\n", after, r.left - 100, r.top - 50, r.right - r.left, r.bottom - r.top);
  CHECK(after > 400);
  // It's a window of its own, so DIASTOLE_SCALE doesn't change its size.
  const double real = GetDpiForWindow(window) / 96.0;
  CHECK(std::abs(r.left - 100 - 100 * scale) < 2 && r.top - 50 > 50 * scale + 5 * real && r.top - 50 < 50 * scale + 40 * real);
  CHECK(r.right - r.left > 40 * real && r.right - r.left < 150 * real && r.bottom - r.top > 15 * real && r.bottom - r.top < 50 * real);
  // It stays while the pointer moves inside. A click takes it away, until the pointer has been somewhere else.
  hover_page(window, 105, 52);
  app.run(200);
  CHECK(IsWindowVisible(popup));
  // Another text changes nothing but the text.
  app.call([&] { return dia_set(app.view, "counter", "5"); });
  bool stays = true;
  RECT now{};
  CHECK(app.run_until([&] {
    stays = stays && IsWindowVisible(popup);
    GetWindowTextW(popup, text, 100);
    return std::wstring(text) == L"This is red5";
  }, 5000));
  GetWindowRect(popup, &now);
  CHECK(stays && IsWindowVisible(popup) && now.left == r.left && now.top == r.top && now.right > r.right);
  click_page(window, 105, 52);
  CHECK(goes());
  hover_page(window, 110, 52);
  app.run(900);
  CHECK(!find_popup(window));
  hover_page(window, 110, 400);
  app.run(screens_asleep() ? 1500 : 200);  // only the newest place counts for the next frame, and that one may take a second then
  hover_page(window, 110, 52);
  CHECK(appears());
  // It goes with its UI.
  if (!app.load("green")) return;
  CHECK(goes());
}
#endif

WEB_TEST(graphics_process_ends) {
  TestApp app;
  if (!app.started()) return;
  Watcher watcher(app.window);
  app.order("canvas");  // WebKit draws everything else in the page's own process
  app.run(300);
  watcher.take();
  for (int round = 0; round < 2; ++round) {
    std::vector<ProcessId> graphics;
    app.run_until([&] { return !(graphics = graphics_processes()).empty(); });
    if (!CHECK_EQ(graphics.size(), size_t{1})) return;
    CHECK(end_process(graphics[0]));
    app.run_until([&] { return !is_running(graphics[0]); });
    const double began = FrameWatch::now_ms();
    // The page goes on, and so does everything else. The second time, right in the middle of a swap.
    if (round == 1 && !app.load("green")) return;
    double back = 0;
    int right = 0, wrong = 0;
    const bool goes_on = app.run_until([&] {
      for (const auto& f : watcher.take()) {
        const bool ok = f.ms > began && is_near(f.color, round ? kGreen : kRed);
        if (ok && !right++) back = f.ms - began;
        wrong += !ok && f.ms > began;
      }
      return right > 60;
    });
    std::printf("    graphics process ended: the first good frame after %.0f ms, %d without the UI\n", back, wrong);
    CHECK(goes_on);
    for (const auto& e : app.events) CHECK(e->type != DIA_EVENT_ROLLED_BACK);
  }
}

TEST(data_from_many_threads) {
  TestApp app;
  if (!app.started()) return;
  std::string items = "[";
  for (int i = 0; i < 100; ++i) items += (i ? "," : "") + (R"({"id":)" + std::to_string(i) + R"(,"on":false})");
  app.call([&] { return dia_set(app.view, "items", (items + "]").c_str()); });
  app.order("data");
  const double sets_before = app.report("data").num("sets");

  std::atomic<int> failed{0}, calls{0};
  std::vector<std::thread> threads;
  const double began = FrameWatch::now_ms();
  for (int t = 0; t < 4; ++t)
    threads.emplace_back([&, t] {
      float wave[64];
      for (int i = 0; FrameWatch::now_ms() < began + 1500; ++i) {
        for (float& v : wave) v = static_cast<float>(i);
        const std::string path = "items[" + std::to_string(i % 25 + t * 25) + "].on";
        failed += !dia_set(app.view, "counter", std::to_string(i).c_str());
        failed += !dia_set(app.view, path.c_str(), i / 25 % 2 ? "true" : "false");
        failed += !dia_stream(app.view, "wave", wave, 64);
        calls += 3;
      }
      for (int i = 0; i < 25; ++i) failed += !dia_set(app.view, ("items[" + std::to_string(i + t * 25) + "].on").c_str(), (i + t) % 2 ? "true" : "false");
    });
  app.run(1500);
  for (auto& t : threads) t.join();
  const double ms = FrameWatch::now_ms() - began;
  float wave[64];
  for (int i = 0; i < 64; ++i) wave[i] = static_cast<float>(i) / 64;
  app.call([&] { return dia_stream(app.view, "wave", wave, 64); });
  app.call([&] { return dia_set(app.view, "counter", "-1"); });
  app.call([&] { return dia_splice(app.view, "items", 100, 0, R"([{"id":100,"on":true}])"); });
  app.call([&] { return dia_splice(app.view, "items", 0, 2, "[]"); });
  app.run(250);  // the engine takes new numbers along with the next frame, and there are few while the monitors are off
  app.order("data");
  const Json r = app.report("data");
  const double sets = r.num("sets") - sets_before;
  std::printf("    %.0f calls per second from 4 threads became %.0f changes per second in the UI\n", calls / ms * 1000, sets / ms * 1000);
  CHECK_EQ(failed.load(), 0);
  // At most 4 messages per frame, and in each of them every value once.
  CHECK(sets < ms / 16 * 4 * 102 * 1.2);
  if (!CHECK(r.find("data") != nullptr)) return;
  const Json& data = *r.find("data");
  CHECK_EQ(data.num("counter"), -1.0);
  const auto& list = data.find("items")->items();
  if (CHECK_EQ(list.size(), size_t{99}))
    for (int i = 2; i <= 100; ++i) {
      CHECK_EQ(list[static_cast<size_t>(i - 2)].num("id"), static_cast<double>(i));
      CHECK_EQ(list[static_cast<size_t>(i - 2)].flag("on"), i == 100 || (i % 25 + i / 25) % 2 == 1);
    }
  CHECK_EQ(r.find("wave")->items()[32].number(), 0.5);
}

TEST(commands_with_answers) {
  TestApp app;
  if (!app.started()) return;
  const auto ask = [&](double a, double b) {
    app.order("add", Json::object().set("a", a).set("b", b));
    for (;;) {
      const auto* e = app.next(DIA_EVENT_CALL);
      if (!CHECK(e != nullptr)) return uint64_t{0};
      if (e->name != "add") continue;
      CHECK(e->call_id != 0);
      CHECK_EQ(to_json(e->json), to_json(Json::array().push(a).push(b)));
      return e->call_id;
    }
  };
  uint64_t id = ask(2, 3);
  CHECK(!dia_reply(app.view, id, "\"five\""));
  CHECK_EQ(std::string(dia_last_error()), "the answer of add() should be a number, not \"five\"");
  CHECK(!dia_reply(app.view, id, "5,"));
  app.call([&] { return dia_reply(app.view, id, "5"); });
  CHECK_EQ(app.report("sum").number(), 5.0);
  CHECK(!dia_reply(app.view, id, "5"));
  id = ask(1, 0);
  app.call([&] { return dia_fail(app.view, id, "the \"calculator\" is broken"); });
  CHECK_EQ(app.report("no sum").string(), "the \"calculator\" is broken");
  id = ask(4, 4);
  int ok = 0;
  std::thread([&] { ok = dia_reply(app.view, id, "8"); }).join();
  CHECK_EQ(ok, 1);
  CHECK_EQ(app.report("sum").number(), 8.0);
  // The UI is replaced before the answer is there.
  id = ask(5, 5);
  if (!app.load("green")) return;
  CHECK(dia_reply(app.view, id, "10"));
  app.order("size");
  CHECK(app.report("size").is_array());
  CHECK_EQ(app.wrong_moment, 0);
}

TEST(keyboard_focus) {
  TestApp app;
  if (!app.started()) return;
  const auto has_focus = [&] {
    if (g_engine) return page_has_focus(app.window);
    app.order("focus");
    return app.report("focus").flag("has");
  };
  // Nobody asked for it, so the UI doesn't take it, and neither does the next one.
  CHECK(!has_focus());
  if (!app.load("green")) return;
  CHECK(!has_focus());

  app.call([&] { return dia_focus(app.view), 1; });
  app.run(200);
  if (!has_focus()) {
    std::printf("    (a window in the background can't have the focus here, the rest was skipped)\n");
    return;
  }
  // From one UI to the next, back again, and through a crash.
  if (!app.load("red")) return;
  app.run(100);
  CHECK(has_focus());
  app.call([&] { return dia_rollback(app.view); });
  CHECK(app.next(DIA_EVENT_ROLLED_BACK) != nullptr);
  app.run(100);
  CHECK(has_focus());
  if (!app.load("blue")) return;
  app.order("loop");
  CHECK(app.next(DIA_EVENT_ROLLED_BACK) != nullptr);
  app.run(100);
  CHECK(has_focus());
  CHECK(!is_in_front(app.window));
}

TEST(hidden_view) {
  if (nobody_can_watch()) return;
  TestApp app;
  if (!app.started()) return;
  Watcher watcher(app.window);
  app.run(300);
  app.order("frames");
  app.report("frames");
  app.call([&] { return dia_set_visible(app.view, 0), 1; });
  app.run(2000);
  // It hears nothing while it sleeps, and everything once it's awake.
  const size_t before = app.events.size();
  app.call([&] { return dia_set(app.view, "counter", "42"); });
  app.order("frames");
  app.run(500);
  CHECK_EQ(app.events.size(), before);
  app.call([&] { return dia_set_visible(app.view, 1), 1; });
  Json r = app.report("frames");
  std::printf("    %.0f frames in the 2.5 s while it was hidden\n", r.num("count"));
  CHECK(r.num("count") < 30);
  app.order("data");
  CHECK_EQ(app.report("data").find("data")->num("counter"), 42.0);
  app.run(200);
  std::string seen, last;
  for (const auto& f : watcher.take()) {
    char hex[8];
    std::snprintf(hex, sizeof hex, "%06X", f.color);
    const std::string now = is_near(f.color, kRed) ? "red" : is_near(f.color, kNothing) ? "nothing" : hex;
    if (now != last) seen += " " + now;
    last = now;
  }
  CHECK_EQ(seen, " red nothing red");

  // Replaced while hidden: the new one is there at once when the view comes back.
  app.call([&] { return dia_set_visible(app.view, 0), 1; });
  app.run(100);
  if (!app.load("green")) return;
  app.run(300);
  watcher.take();
  const double began = FrameWatch::now_ms();
  app.call([&] { return dia_set_visible(app.view, 1), 1; });
  app.run(300);
  double first = 0;
  int green = 0, other = 0;
  for (const auto& f : watcher.take()) {
    if (is_near(f.color, kGreen)) {
      if (!green++) first = f.ms - began;
    } else if (!is_near(f.color, kNothing) || green) {
      ++other;
    }
  }
  std::printf("    shown again after a swap: the new UI is there after %.0f ms\n", first);
  CHECK(green > 5 && first < 150);
  CHECK_EQ(other, 0);
}

TEST(sizes) {
  TestApp app;
  if (!app.started()) return;
  const double scale = units_per_css_pixel(app.window);
  const auto size = [&] {
    app.run(100);
    app.order("size");
    return app.report("size");
  };
  // A page has whole CSS pixels, so with a scale like 1.5 it can be up to one larger than its place.
  const auto fits = [&](const Json& css, double pixels) { return css.number() > pixels / scale - 0.01 && css.number() < pixels / scale + 1; };
  Json s = size();
  CHECK(fits(s.items()[0], 1000));  // the whole window, although the app never said so
  CHECK_EQ(s.items()[2].number(), pixel_ratio(app.window));
  app.call([&] { return dia_set_bounds(app.view, 100, 50, 600, 400), 1; });
  s = size();
  CHECK(fits(s.items()[0], 600));
  CHECK(fits(s.items()[1], 400));
  // An app may have no room for a while. That's no reason to call a UI blank.
  app.call([&] { return dia_set_bounds(app.view, 0, 0, 0, 0), 1; });
  if (!app.load("green")) return;
  app.call([&] { return dia_set_bounds(app.view, 0, 0, 800, 600), 1; });
  s = size();
  CHECK(fits(s.items()[0], 800));
}

TEST(mistakes_of_the_app) {
  const auto why = [](const std::function<void(dia_config&)>& spoil) {
    static const std::string builtin = package("red");
    dia_config c{};
    c.struct_size = sizeof c;
    c.app_id = "com.example.tests";
    c.contract = kContract;
    c.builtin_ui = builtin.c_str();
#ifdef _WIN32
    c.parent = GetDesktopWindow();
#endif
    spoil(c);
    dia_view* view = dia_open(&c);
    CHECK(view == nullptr);
    return std::string(dia_last_error());
  };
  CHECK_EQ(why([](dia_config& c) { c.struct_size = 4; }), "struct_size must be sizeof(dia_config)");
  CHECK_EQ(why([](dia_config& c) { c.app_id = "../evil"; }), "app_id must look like \"com.example.player\": letters, digits, '.', '-' and '_'");
  CHECK_EQ(why([](dia_config& c) { c.contract = "{}"; }), "the contract is invalid: 'format' must be 1");
  CHECK_EQ(why([](dia_config& c) { c.builtin_ui = nullptr; }), "builtin_ui is missing: an app always needs a UI of last resort");
  CHECK_EQ(why([](dia_config& c) { c.backend = 7; }), "unknown backend");
#ifdef _WIN32
  CHECK_EQ(why([](dia_config& c) { c.parent = nullptr; }), "parent isn't a window");
  CHECK_EQ(why([](dia_config&) {}), "the parent window belongs to another thread");
#else
  CHECK(why([](dia_config&) {}).starts_with("parent is missing"));
#endif
  CHECK(!dia_set(nullptr, "counter", "1"));
  CHECK_EQ(std::string(dia_last_error()), "the view is NULL");

  TestApp app;
  if (!app.started()) return;
  const auto error = [](int ok) { return ok ? std::string("fine") : std::string(dia_last_error()); };
  CHECK_EQ(error(dia_set(app.view, "nope", "1")), "the contract has no data called 'nope'");
  CHECK_EQ(error(dia_set(app.view, "counter", "\"1\"")), "counter should be a number, not \"1\"");
  CHECK_EQ(error(dia_set(app.view, nullptr, "1")), "the path or the value is NULL");
  CHECK_EQ(error(dia_stream(app.view, "wave", std::vector<float>(3).data(), 3)), "the stream wave has 64 values, not 3");
  CHECK_EQ(error(dia_rollback(app.view)), "there is no earlier UI");
  std::string from_thread;
  std::thread([&] { from_thread = error(dia_load(app.view, "x.dia")); }).join();
  CHECK_EQ(from_thread, "this function has to be called from the thread that opened the view");
#ifdef _WIN32
  constexpr char kNoSuchFile[] = "C:/no/such/file.dia", kWhatItSays[] = "can't read the package C:\\no\\such\\file.dia";
  std::string said;
  app.call([&] { return dia_load(app.view, "C:/J\xE9r\xF4me.dia") ? 0 : (said = dia_last_error(), 1); });
  CHECK(said.starts_with("a path isn't UTF-8."));
#else
  constexpr char kNoSuchFile[] = "/no/such/file.dia", kWhatItSays[] = "can't read the package /no/such/file.dia";
#endif
  app.call([&] { return dia_load(app.view, kNoSuchFile); });
  const auto* e = app.next(DIA_EVENT_REJECTED);
  if (CHECK(e != nullptr)) CHECK_EQ(e->json.text("reason"), kWhatItSays);
  dia_view* const old = app.view;
  dia_close(old);
  app.view = nullptr;
  CHECK_EQ(error(dia_set(old, "counter", "1")), "this view is closed, or never was one");
  dia_close(old);
}

// The probe has a white mark in its lower right corner. So every frame tells whether the picture was made for the size that
// the view has.
TEST(resizing) {
  TestApp app;
  if (!app.started()) return;
  int frames = 0, gaps = 0, cuts = 0;
  long widest = 0, width = 0, height = 0;
  bool complete = false;
  std::mutex mutex;
  FrameWatch watch(app.window, [&](double, const FrameView& f, int look) {
    long w = static_cast<long>(f.width), h = static_cast<long>(f.height);
    while (w > 50 && is_near(f.at(static_cast<uint32_t>(w - 1), 250), kNothing)) --w;
    while (h > 50 && is_near(f.at(300, static_cast<uint32_t>(h - 1)), kNothing)) --h;
    long gap = 0;  // the view's background, where the UI should be
    while (gap < w - 50 && is_near(f.at(static_cast<uint32_t>(w - gap - 1), 250), kBackground)) ++gap;
    const auto at = [&](long from_right, long from_bottom) { return f.at(static_cast<uint32_t>(w - from_right), static_cast<uint32_t>(h - from_bottom)); };
    const bool whole = is_near(at(3, 3), 0xFFFFFF) && is_near(at(40, 3), kRed) && is_near(at(3, 40), kRed);
    if (!whole && look == 1) return false;
    std::lock_guard lock(mutex);
    ++frames;
    width = w, height = h;
    complete = whole;
    gaps += gap > 0;
    cuts += !gap && !complete;
    widest = std::max(widest, gap);
    return true;
  });
  app.run(300);
  const auto take = [&](const char* what) {
    std::lock_guard lock(mutex);
    std::printf("    %s, %d frames: %d with a gap of up to %ld pixels, %d with a part cut off. The app was held up for at most %.1f ms\n", what, frames, gaps,
                widest, cuts, app.longest_stop());
    frames = gaps = cuts = 0;
    widest = 0;
  };
  const auto step = [&](long i) {
    app.call([&] { return dia_set_bounds(app.view, 0, 0, 1000 - i * 10, 700 - i * 7), 1; });
    app.run(25);
  };
  take("at rest");
  for (long i = 1; i <= 40; ++i) step(i);
  take("40 steps smaller");
  for (long i = 39; i >= 0; --i) step(i);
  take("40 steps larger");
  app.run(500);
  std::lock_guard lock(mutex);
  CHECK(complete && width == 1000 && height == 700);
}

// Two views in one window know nothing of each other, not even when one is in trouble.
TEST(two_views) {
  TestApp left({.suffix = "1"}), right({.builtin = "green", .parent = left.window, .suffix = "2"});
  dia_set_bounds(left.view, 0, 0, 500, 700);
  dia_set_bounds(right.view, 500, 0, 500, 700);
  if (!left.started() || !right.started() || !left.load("blue")) return;
  const double before = frame_rate(right, 1000);
  left.order("loop");
  left.run(200);
  const double during = frame_rate(right, 1000);
  std::printf("    the right one draws %.1f frames per second, and %.1f while the left one is stuck\n", before, during);
  CHECK(during > before / 3);
  if (const auto* e = left.next(DIA_EVENT_ROLLED_BACK); CHECK(e != nullptr)) CHECK_EQ(e->json.text("name"), "red");
  for (const auto& e : right.events) CHECK(e->type != DIA_EVENT_ROLLED_BACK);
  if (!right.load("red")) return;
}

// As long as the runtime works in the app's thread, the app can't draw its own windows or listen to its user.
TEST(app_is_not_held_up) {
  {
    TestApp app;
    if (!app.started()) return;
    std::printf("    from opening to the first UI on screen: at most %.1f ms at a time\n", app.longest_stop());
    std::vector<double> stops;
    for (int i = 0; i < 20; ++i) {
      if (!app.load(i % 2 ? "red" : "green")) return;
      app.run(150);  // now the old one has gone to sleep
      stops.push_back(app.longest_stop());
    }
    std::printf("    20 swaps: at most %.1f ms at a time, median %.1f ms\n", *std::max_element(stops.begin(), stops.end()), median(stops));
  }
  const std::pair<const char*, std::function<void(TestApp&)>> cases[] = {
      {"a UI at work", [](TestApp&) {}},
      {"a UI in an endless loop", [](TestApp& app) { app.order("loop"), app.run(300); }},
      {"a UI and one asleep", [](TestApp& app) { app.load("green"), app.run(300); }},
      {"a swap in progress", [](TestApp& app) { app.call([&] { return dia_load(app.view, package("green").c_str()); }), app.run(30); }},
      {"a new UI in an endless loop", [](TestApp& app) { app.call([&] { return dia_load(app.view, package("loops-on-mount").c_str()); }), app.run(1000); }},
  };
  std::string suffix;
  for (const auto& [what, prepare] : cases) {
    suffix += "x";
    TestApp app({.suffix = suffix.c_str()});
    if (!app.started()) return;
    app.run(300);
    prepare(app);
    const double began = FrameWatch::now_ms();
    dia_close(std::exchange(app.view, nullptr));
    const double ms = FrameWatch::now_ms() - began;
    std::printf("    closing with %s: %.1f ms\n", what, ms);
    CHECK(ms < 1000);
  }
}

// A package without a variant for the engine gets a web view. Nobody sees the difference, and no browser stays behind.
ENGINE_TEST(web_ui_in_between) {
  if (nobody_can_watch()) return;
  TestApp app;
  Watcher watcher(app.window);
  if (!app.started()) return;
  app.run(300);
  watcher.take();
  CHECK(browser_processes().empty());
  app.uses_browser = true;
  constexpr int kSwaps = 8;
  std::vector<double> shown_at, there, back;
  for (int i = 0; i < kSwaps; ++i) {
    app.call([&] { return dia_load(app.view, package(i % 2 ? "red" : "green-web").c_str()); });
    const auto* e = app.next(DIA_EVENT_SWAPPED);
    if (!CHECK(e != nullptr)) return app.print_log();
    shown_at.push_back(FrameWatch::now_ms());
    (i % 2 ? back : there).push_back(e->json.num("ms"));
    app.showing = i % 2 ? "red" : "green";
    app.order("data");
    app.report("data");
    app.run(150);
  }
  check_frames(watcher, kSwaps, shown_at);
  std::printf("    from the engine to a web view: %.0f ms the first time, then %.0f ms. Back: median %.0f ms\n", there[0], median({there.begin() + 1, there.end()}), median(back));
  for (const auto& e : app.events) CHECK(e->type != DIA_EVENT_REJECTED && e->type != DIA_EVENT_ROLLED_BACK);
}

TEST(closing) {
  {
    // Inside an event handler, in the middle of a swap.
    TestApp app;
    if (!app.started()) return;
    app.on_each = [&](const TestApp::Event& e) {
      if (e.type == DIA_EVENT_CALL && e.json.items()[0].string().find("mounted") != std::string::npos && app.view) dia_close(std::exchange(app.view, nullptr));
    };
    app.call([&] { return dia_load(app.view, package("green").c_str()); });
    app.run_until([&] { return !app.view; });
    CHECK(app.view == nullptr);
    app.run(100);
  }
  {
    // The window goes first.
    TestApp app({.suffix = "2"});
    if (!app.started()) return;
    app.close_own_window();
    app.run(100);
    CHECK_EQ(dia_load(app.view, package("green").c_str()), 1);
    app.run(100);
  }
  {
    // Right away, before anything has happened. And two views in one window, which know nothing of each other.
    TestApp first({.suffix = "3"});
    dia_close(std::exchange(first.view, nullptr));
    TestApp left({.parent = first.window, .suffix = "4"}), right({.builtin = "green", .parent = first.window, .suffix = "5"});
    dia_set_bounds(left.view, 0, 0, 500, 700);
    dia_set_bounds(right.view, 500, 0, 500, 700);
    if (!left.started() || !right.started()) return;
    left.order("size");
    right.order("frames");
    CHECK(left.report("size").is_array());
    CHECK(right.report("frames").is_object());
  }
}

TEST(broken_builtin_ui) {
  TestApp app({.builtin = "throws-on-load"});
  const auto* e = app.next(DIA_EVENT_REJECTED);
  const std::string why = g_engine ? "it gave up: " : "its script failed while loading: ";
  if (CHECK(e != nullptr)) CHECK(e->json.text("reason").starts_with("the built-in UI doesn't start: " + why));
  std::printf("    %s\n", e ? e->json.text("reason").c_str() : "");
  // The app can still be saved.
  app.load("green");
}

}  // namespace

int main(int argc, char** argv) {
  prepare_windows();
  if (argc < 3) return 2;
  const char* const kind = argv[1];
  if (std::strcmp(argv[2], "--list") == 0) {
    for (const TestCase& t : test_cases())
      if (belongs_to(t, kind)) std::printf("%s\n", t.name);
    return 0;
  }
  if (argc < 4) return 2;
  g_engine = std::strcmp(kind, "engine") == 0;
  g_packages = argv[2];
  g_data = argv[3];
  return run_tests(argc > 4 ? argv[4] : nullptr, kind);
}
