// Lets the scripts use a running program on Linux, like dia-poke on Windows. LD_PRELOAD puts it into every program that the tests
// start, and it does something in two of them.
//
// The demo app gets a Wayland display of its own, a thread in the same process: nobody sees its window, and its clicks and
// keys are real ones. It reads one command per line from the standard input and answers each with a line "poke <result>":
//
//   click <x> <y>     in CSS pixels of the page
//   double <x> <y>    a double click
//   type <text>       plain letters, to the field that was clicked last
//   press <key>       a letter, a digit, Tab, Enter, Escape, Space, Up, Down, Left, Right, Home, End, PageUp, PageDown
//   key               the reserved key
//   leave | return    another window comes in front, or this one does
//   minimize | restore | close
//   shape             says whether the window is normal, maximized or minimized
//   watch <x> <y>     from now on, looks at this pixel in every picture of the window
//   seen              what it saw: "<pictures> <colour> <pictures> <colour> ..."
//   changes           for each of these colours, how many pixels of the window differed between its first and its last picture
//   drag <x> <y>      presses there and moves 60 pixels to the right. Says how often the app wanted its window to be moved so far
//
// With DIA_LIST_WINDOWS=1, the preview program writes a line "window: <name>" for every window that it opens.
//
// GTK isn't linked: this library is loaded into programs without it, too.

#include <gtk/gtk.h>
#include <linux/input-event-codes.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../../runtime/preview/linux_display.h"

namespace {

using dia::display::Display;
using dia::display::Picture;

Display* g_display = nullptr;

void ask(const std::function<void(Display&)>& task) {
  std::promise<void> done;
  g_display->post([&] {
    task(*g_display);
    done.set_value();
  });
  done.get_future().wait();
}

// ---- in GTK's thread ------------------------------------------------------------------------------------------------

// The page on screen: the last one that takes clicks.
GtkWidget* page_in(GtkWidget* widget) {
  if (!gtk_widget_get_child_visible(widget)) return nullptr;
  if (std::string_view(G_OBJECT_TYPE_NAME(widget)) == "WebKitWebView") return gtk_widget_get_can_target(widget) ? widget : nullptr;
  for (GtkWidget* child = gtk_widget_get_last_child(widget); child; child = gtk_widget_get_prev_sibling(child))
    if (GtkWidget* const page = page_in(child)) return page;
  return nullptr;
}

// From the page's pixels to those of the window.
bool find_place(double& x, double& y) {
  struct Place {
    double x, y;
    std::promise<bool> found;
  } place{x, y, {}};
  g_main_context_invoke_full(
      nullptr, G_PRIORITY_HIGH,
      [](gpointer data) -> gboolean {
        auto& p = *static_cast<Place*>(data);
        GListModel* const windows = gtk_window_get_toplevels();
        for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
          auto* const window = static_cast<GtkWidget*>(g_list_model_get_item(windows, i));
          g_object_unref(window);  // the list keeps it
          GtkWidget* const page = page_in(window);
          graphene_point_t to;
          const graphene_point_t from{static_cast<float>(p.x), static_cast<float>(p.y)};
          if (!page || !gtk_widget_compute_point(page, window, &from, &to)) continue;
          p.x = to.x;
          p.y = to.y;
          p.found.set_value(true);
          return G_SOURCE_REMOVE;
        }
        p.found.set_value(false);
        return G_SOURCE_REMOVE;
      },
      &place, nullptr);
  const bool found = place.found.get_future().get();
  x = place.x;
  y = place.y;
  return found;
}

gboolean list_windows(gpointer) {
  static std::set<void*> known;
  if (!gtk_is_initialized()) return G_SOURCE_CONTINUE;
  GListModel* const windows = gtk_window_get_toplevels();
  for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
    auto* const window = static_cast<GtkWidget*>(g_list_model_get_item(windows, i));
    if (known.insert(window).second) std::fprintf(stderr, "window: %s\n", gtk_widget_get_name(window));
    g_object_unref(window);
  }
  return G_SOURCE_CONTINUE;
}

// ---- commands -------------------------------------------------------------------------------------------------------

const std::map<std::string, uint32_t> kKeys = {
    {"Tab", KEY_TAB}, {"Enter", KEY_ENTER}, {"Escape", KEY_ESC}, {"Space", KEY_SPACE}, {"Up", KEY_UP}, {"Down", KEY_DOWN},
    {"Left", KEY_LEFT}, {"Right", KEY_RIGHT}, {"Home", KEY_HOME}, {"End", KEY_END}, {"PageUp", KEY_PAGEUP}, {"PageDown", KEY_PAGEDOWN},
    {"Backspace", KEY_BACKSPACE}, {"Delete", KEY_DELETE},
};

uint32_t code_of(char c) {
  constexpr uint32_t letters[] = {KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
                                  KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
  if (c >= 'a' && c <= 'z') return letters[c - 'a'];
  if (c >= '1' && c <= '9') return KEY_1 + static_cast<uint32_t>(c - '1');
  return c == '0' ? KEY_0 : c == ' ' ? KEY_SPACE : 0;
}

void press(uint32_t key, uint32_t held = 0) {
  ask([=](Display& d) {
    d.hold(held);
    d.press_key(key, true);
    d.press_key(key, false);
    d.hold(0);
  });
}

struct {
  int x = -1, y = -1;
  std::vector<std::pair<int, uint32_t>> seen;  // pictures in a row, their colour
  std::vector<int> changes;
  Picture first, last;  // of the last colour

  void count_changes() {
    int count = first.width == last.width && first.height == last.height ? 0 : -1;
    if (count == 0)
      for (size_t i = 0; i < first.pixels.size(); ++i) count += first.pixels[i] != last.pixels[i];
    changes.push_back(count);
  }
} g_watch;

std::string run(const std::string& line) {
  std::istringstream words(line);
  std::string what;
  words >> what;
  bool there = false;
  ask([&](Display& d) { there = d.has_window(); });
  if (!there && what != "close") return "failed: the app has no window";
  if (what == "minimize" || what == "restore") return ask([&](Display& d) { d.set_minimized(what == "minimize"); }), "ok";
  if (what == "leave" || what == "return") return ask([&](Display& d) { d.set_active(what == "return"); }), "ok";
  if (what == "close") return ask([](Display& d) { d.close_window(); }), "ok";
  if (what == "shape") {
    std::string shape;
    bool followed = false;
    for (int i = 0; i < 100 && !followed; ++i) {
      if (i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      ask([&](Display& d) {
        shape = d.is_minimized() ? "minimized" : d.is_maximized() ? "maximized" : "normal";
        followed = d.is_minimized() || d.has_followed();
      });
    }
    // GTK has followed, but the page gets its new size some frames later. A click before that would hit something else.
    static std::string last = "normal";
    if (std::exchange(last, shape) != shape) std::this_thread::sleep_for(std::chrono::milliseconds(300));
    return shape;
  }
  if (what == "key") return press(KEY_F12, Display::kControl | Display::kShift), "ok";

  double x = 0, y = 0;
  if ((what == "click" || what == "double" || what == "watch" || what == "drag") && words >> x >> y) {
    if (!find_place(x, y)) return "failed: there is no page";
    if (what == "drag") {
      ask([&](Display& d) { d.move_mouse(x, y), d.press_button(BTN_LEFT, true); });
      for (int i = 0; i < 6; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        ask([&](Display& d) { d.move_mouse(x += 10, y); });
      }
      int moves = 0;
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      ask([&](Display& d) { d.press_button(BTN_LEFT, false), moves = d.moves(); });
      return std::to_string(moves);
    }
    // GTK 4.22 doesn't recognize a double click that comes right after a click somewhere else (gtkgestureclick.c forgets the
    // button when it starts to count again).
    static std::chrono::steady_clock::time_point last_click;
    if (what == "double") std::this_thread::sleep_until(last_click + std::chrono::milliseconds(450));
    if (what != "watch") last_click = std::chrono::steady_clock::now();
    ask([&](Display& d) {
      if (what == "watch") {
        g_watch = {static_cast<int>(x), static_cast<int>(y), {}, {}, {}, {}};
        return;
      }
      d.move_mouse(x, y);
      for (int i = 0; i < (what == "double" ? 2 : 1); ++i) {
        d.press_button(BTN_LEFT, true);
        d.press_button(BTN_LEFT, false);
      }
    });
    // Nobody types that soon after a click. WebKit's page gets clicks one by one, and a key could overtake them.
    if (what != "watch") std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return "ok";
  }
  if (what == "seen") {
    std::string all;
    ask([&](Display&) {
      for (const auto& [count, color] : g_watch.seen) {
        char text[40];
        std::snprintf(text, sizeof text, "%s%d #%06x", all.empty() ? "" : " ", count, color & 0xFFFFFF);
        all += text;
      }
    });
    return all;
  }
  if (what == "changes") {
    std::string all;
    ask([&](Display&) {
      g_watch.count_changes();
      for (const int count : std::exchange(g_watch.changes, {})) all += std::to_string(count) + " ";
    });
    return all;
  }
  std::string text;
  std::getline(words >> std::ws, text);
  if (what == "type") {
    for (const char c : text) {
      if (!code_of(c)) return "failed: there is no key for " + std::string(1, c);
      press(code_of(c));
    }
    return "ok";
  }
  if (what == "press") {
    const auto key = kKeys.find(text);
    if (const uint32_t code = key != kKeys.end() ? key->second : text.size() == 1 ? code_of(text[0]) : 0) return press(code), "ok";
  }
  return "failed: unknown command " + line;
}

void look() {
  if (g_watch.x < 0) return;
  const Picture p = g_display->picture();
  if (g_watch.x >= p.width || g_watch.y >= p.height) return;
  const uint32_t color = p.pixels[static_cast<size_t>(g_watch.y) * static_cast<size_t>(p.width) + static_cast<size_t>(g_watch.x)];
  if (g_watch.seen.empty() || g_watch.seen.back().second != color) {
    if (!g_watch.seen.empty()) g_watch.count_changes();
    g_watch.seen.emplace_back(0, color);
    g_watch.first = p;
  }
  ++g_watch.seen.back().first;
  g_watch.last = p;
}

// Not with std::cin or stdin: somebody who waits there holds a lock, and exit() wants it, too.
void read_commands() {
  std::string rest;
  char some[4096];
  for (ssize_t n; (n = read(0, some, sizeof some)) > 0;) {
    rest.append(some, static_cast<size_t>(n));
    for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1)) {
      std::printf("poke %s\n", run(rest.substr(0, end)).c_str());
      std::fflush(stdout);
    }
  }
}

__attribute__((constructor)) void start() {
  char path[4096] = {};
  if (readlink("/proc/self/exe", path, sizeof path - 1) < 0) return;
  const std::string file = path, name = file.substr(file.rfind('/') + 1);
  if (name != "diastole-preview" && name != "diastole-player") return;
  unsetenv("LD_PRELOAD");  // not for WebKit's processes
  if (name == "diastole-preview") {
    if (std::getenv("DIA_LIST_WINDOWS")) g_timeout_add(50, list_windows, nullptr);
    return;
  }
  unsetenv("DISPLAY");
  unsetenv("WAYLAND_DISPLAY");
  g_display = new Display;
  g_display->on_picture = look;
  setenv("WAYLAND_SOCKET", std::to_string(g_display->connect()).c_str(), 1);
  setenv("GDK_BACKEND", "wayland", 1);
  setenv("GSK_RENDERER", "cairo", 0);
  std::thread([] { g_display->run(); }).detach();
  std::thread(read_commands).detach();
}

}  // namespace
