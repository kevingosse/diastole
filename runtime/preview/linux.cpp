// diastole-preview on Linux: a web view in a window on a Wayland display of its own. That display is a thread of this process,
// so nobody sees the window, clicks and keys are as real as they get, and pictures show what a screen would show.

#include <gtk/gtk.h>
#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../src/linux/util.h"
#include "../src/linux/wake_up.h"
#include "../src/linux/web_page.h"
#include "driver.h"
#include "linux_display.h"

namespace dia::preview {

namespace {

using display::Display;
using display::Picture;

// The display and its thread. It lives as long as the process does.
class Screen {
 public:
  bool start() {
    const int end = display_.connect();
    if (end < 0) return false;
    // For GTK, which looks at them when it starts.
    g_setenv("WAYLAND_SOCKET", std::to_string(end).c_str(), TRUE);
    g_setenv("GDK_BACKEND", "wayland", TRUE);
    g_setenv("GSK_RENDERER", "cairo", TRUE);
    std::thread([this] { display_.run(); }).detach();
    return true;
  }
  // Runs something in the display's thread and waits for it.
  void ask(const std::function<void(Display&)>& task) {
    std::promise<void> done;
    display_.post([&] {
      task(display_);
      done.set_value();
    });
    done.get_future().wait();
  }

 private:
  Display display_;
};

struct Code {
  std::string_view name;  // KeyboardEvent.code
  uint32_t number;        // what the kernel calls it
};
constexpr Code kCodes[] = {
    {"KeyA", KEY_A}, {"KeyB", KEY_B}, {"KeyC", KEY_C}, {"KeyD", KEY_D}, {"KeyE", KEY_E}, {"KeyF", KEY_F}, {"KeyG", KEY_G}, {"KeyH", KEY_H},
    {"KeyI", KEY_I}, {"KeyJ", KEY_J}, {"KeyK", KEY_K}, {"KeyL", KEY_L}, {"KeyM", KEY_M}, {"KeyN", KEY_N}, {"KeyO", KEY_O}, {"KeyP", KEY_P},
    {"KeyQ", KEY_Q}, {"KeyR", KEY_R}, {"KeyS", KEY_S}, {"KeyT", KEY_T}, {"KeyU", KEY_U}, {"KeyV", KEY_V}, {"KeyW", KEY_W}, {"KeyX", KEY_X},
    {"KeyY", KEY_Y}, {"KeyZ", KEY_Z}, {"Digit1", KEY_1}, {"Digit2", KEY_2}, {"Digit3", KEY_3}, {"Digit4", KEY_4}, {"Digit5", KEY_5},
    {"Digit6", KEY_6}, {"Digit7", KEY_7}, {"Digit8", KEY_8}, {"Digit9", KEY_9}, {"Digit0", KEY_0}, {"Semicolon", KEY_SEMICOLON},
    {"Equal", KEY_EQUAL}, {"Comma", KEY_COMMA}, {"Minus", KEY_MINUS}, {"Period", KEY_DOT}, {"Slash", KEY_SLASH}, {"Backquote", KEY_GRAVE},
    {"BracketLeft", KEY_LEFTBRACE}, {"Backslash", KEY_BACKSLASH}, {"BracketRight", KEY_RIGHTBRACE}, {"Quote", KEY_APOSTROPHE},
    {"Space", KEY_SPACE}, {"Enter", KEY_ENTER}, {"Tab", KEY_TAB}, {"Backspace", KEY_BACKSPACE}, {"Delete", KEY_DELETE},
    {"Escape", KEY_ESC}, {"ArrowLeft", KEY_LEFT}, {"ArrowUp", KEY_UP}, {"ArrowRight", KEY_RIGHT}, {"ArrowDown", KEY_DOWN},
    {"Home", KEY_HOME}, {"End", KEY_END}, {"PageUp", KEY_PAGEUP}, {"PageDown", KEY_PAGEDOWN}, {"Insert", KEY_INSERT},
    {"ShiftLeft", KEY_LEFTSHIFT}, {"ControlLeft", KEY_LEFTCTRL}, {"AltLeft", KEY_LEFTALT}, {"MetaLeft", KEY_LEFTMETA},
    {"CapsLock", KEY_CAPSLOCK}, {"ContextMenu", KEY_COMPOSE}, {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4},
    {"F5", KEY_F5}, {"F6", KEY_F6}, {"F7", KEY_F7}, {"F8", KEY_F8}, {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
};

constexpr double kScrollFactor = 2.5;  // WebKit scrolls that much further than the event says, like all of GTK

uint32_t held_keys(int modifiers) {
  return (modifiers & kShift ? Display::kShift : 0u) | (modifiers & kControl ? Display::kControl : 0u) |
         (modifiers & kAlt ? Display::kAlt : 0u) |
         (modifiers & kMeta ? Display::kMeta : 0u);
}

std::string save(const Picture& picture, const std::filesystem::path& file, const std::optional<std::array<double, 4>>& clip,
                 double scale) {
  int left = 0, top = 0, right = picture.width, bottom = picture.height;
  if (clip) {
    const auto [x, y, w, h] = *clip;
    left = std::clamp(static_cast<int>(std::lround(x * scale)), 0, right);
    top = std::clamp(static_cast<int>(std::lround(y * scale)), 0, bottom);
    right = std::clamp(static_cast<int>(std::lround((x + w) * scale)), left, right);
    bottom = std::clamp(static_cast<int>(std::lround((y + h) * scale)), top, bottom);
  }
  if (left == right || top == bottom) return "there is nothing to take a picture of";
  const size_t stride = static_cast<size_t>(picture.width) * 4;
  const auto* const first = reinterpret_cast<const char*>(picture.pixels.data()) + static_cast<size_t>(top) * stride +
                            static_cast<size_t>(left) * 4;
  GBytes* const bytes = g_bytes_new(first, static_cast<size_t>(bottom - top) * stride - static_cast<size_t>(left) * 4);
  const gtk::Ref<GdkTexture> texture(gdk_memory_texture_new(right - left, bottom - top, GDK_MEMORY_B8G8R8A8_PREMULTIPLIED, bytes, stride));
  g_bytes_unref(bytes);
  return gdk_texture_save_to_png(texture.get(), file.c_str()) ? "" : "can't write " + path_to_utf8(file);
}

class LinuxPage final : public Page, gtk::WebPageClient {
 public:
  LinuxPage(Screen& screen, std::shared_ptr<gtk::Browser> browser, const Options& options, Client& client)
      : screen_(screen), client_(client), scale_(options.scale), window_(GTK_WINDOW(gtk_window_new())) {
    const int width = static_cast<int>(std::lround(options.width)), height = static_cast<int>(std::lround(options.height));
    screen_.ask([&](Display& d) {
      d.set_scale(options.scale);
      d.set_size(width, height);
      d.hold(0);
    });
    gtk_widget_set_name(GTK_WIDGET(window_), "DiastolePreview");
    gtk_window_set_decorated(window_, FALSE);
    gtk_window_set_default_size(window_, width, height);
    page_ = std::make_shared<gtk::WebPage>(std::move(browser), options.package, gtk::WebPage::Options{options.background, options.init},
                                           static_cast<gtk::WebPageClient&>(*this));
    gtk_window_set_child(window_, page_->widget());
    gtk_window_present(window_);
    gtk_widget_grab_focus(page_->widget());
  }

  ~LinuxPage() override {
    page_.reset();
    gtk_window_destroy(window_);
  }

  void stop() override { page_->end(); }
  void post(const std::string& message) override { page_->post(message); }
  void post_streams(const std::vector<float>& values, const Json& layout) override {
    const std::string text = to_json(Json::object().set("streams", layout));
    page_->post_streams(values, &text, [] {});
  }

  void eval(const std::string& script, std::function<void(Json, std::string)> done) override {
    // An exception comes with its place, like in Chromium.
    const std::string body = "try { return JSON.stringify({ value: await (" + script +
                             "\n) }); } catch (e) { return JSON.stringify({ error: "
                              "e instanceof Error ? `${e.name}: ${e.message}\\n${e.stack}` : String(e) }); }";
    page_->run_in_page(body, [this, script, done = std::move(done)](const Json& answer, const std::string& error) {
      if (!error.empty()) return page_->run_program(script, done);  // it isn't an expression
      Json r;
      if (answer.is_string()) parse_json(answer.string(), r);
      if (const Json* e = r.find("error")) return done({}, e->is_string() ? e->string() : "the script threw");
      const Json* value = r.find("value");
      done(value ? *value : Json(), "");
    });
  }

  void mouse(const Mouse& m, Done done) override {
    const bool press = m.type == Mouse::Type::kDown;
    if (press && m.clicks == 1 && m.buttons == m.button) forget_clicks();
    screen_.ask([&](Display& d) {
      d.hold(held_keys(m.modifiers));
      d.move_mouse(m.x, m.y);
      if (press || m.type == Mouse::Type::kUp) d.press_button(m.button & 1 ? BTN_LEFT : m.button & 2 ? BTN_RIGHT : BTN_MIDDLE, press);
      if (m.type == Mouse::Type::kWheel) d.turn_wheel(m.dx / kScrollFactor, m.dy / kScrollFactor);
    });
    // WebKit scrolls in a thread of its own, and the page knows about it with the next frame.
    if (m.type == Mouse::Type::kWheel) arrive([this, done = std::move(done)] { page_->after_paint([done] { done(""); }); });
    else settle(std::move(done));
  }

  void key(const KeyStroke& s, Done done) override {
    const auto code = std::find_if(std::begin(kCodes), std::end(kCodes), [&](const Code& c) { return c.name == s.key.code; });
    if (code == std::end(kCodes)) return s.down && !s.key.text.empty() ? type(s.key.text, std::move(done)) : settle(std::move(done));
    const char c = s.key.text.size() == 1 ? s.key.text[0] : 0;
    const bool shifted = c && ((c >= 'A' && c <= 'Z') || std::string_view("!@#$%^&*():+<_>?~{|}\"").find(c) != std::string_view::npos);
    screen_.ask([&](Display& d) {
      d.hold(held_keys(s.modifiers) | (shifted ? Display::kShift : 0u));
      d.press_key(code->number, s.down);
    });
    settle(std::move(done));
  }

  void type(const std::string& text, Done done) override {
    webkit_web_view_execute_editing_command_with_argument(WEBKIT_WEB_VIEW(page_->widget()), "InsertText", text.c_str());
    settle(std::move(done));
  }

  void capture(const std::filesystem::path& file, const std::optional<std::array<double, 4>>& clip, Done done) override {
    // What the last request changed has to be drawn first, by the page and then by GTK.
    page_->after_paint([this, file, clip, done = std::move(done)] {
      arrive([this, file, clip, done] {
        Picture picture;
        screen_.ask([&](Display& d) { picture = d.picture(); });
        done(picture.width ? save(picture, file, clip, scale_) : "the page isn't on screen");
      });
    });
  }

 private:
  // GTK counts clicks itself, by time and distance. Here the script says which ones belong together.
  void forget_clicks() {
    const gtk::Ref<GListModel> controllers(gtk_widget_observe_controllers(page_->widget()));
    for (guint i = 0; i < g_list_model_get_n_items(controllers.get()); ++i) {
      const gtk::Ref<GtkEventController> c(GTK_EVENT_CONTROLLER(g_list_model_get_item(controllers.get(), i)));
      if (GTK_IS_GESTURE_CLICK(c.get())) gtk_event_controller_reset(c.get());
    }
  }

  // Calls back when GTK has handled everything that the display has sent until now, and has drawn what was left to draw.
  void arrive(std::function<void()> done) {
    gdk_display_sync(gtk_widget_get_display(page_->widget()));
    struct Waiting {
      std::weak_ptr<gtk::WebPage> page;
      std::function<void()> done;
      int frames = 0;
    };
    // GTK holds the mouse's moves back until the next frame begins. The one after that has seen it all.
    gtk_widget_add_tick_callback(
        page_->widget(),
        [](GtkWidget* widget, GdkFrameClock*, gpointer data) -> gboolean {
          auto* const waiting = static_cast<Waiting*>(data);
          if (++waiting->frames < 2) return G_SOURCE_CONTINUE;
          gdk_display_sync(gtk_widget_get_display(widget));
          // Not right here: the next request may destroy this widget.
          g_idle_add_once(
              [](gpointer d) {
                const std::unique_ptr<Waiting> w(static_cast<Waiting*>(d));
                if (!w->page.expired()) w->done();
              },
              new Waiting(*waiting));
          return G_SOURCE_REMOVE;
        },
        new Waiting{page_, std::move(done)}, [](gpointer data) { delete static_cast<Waiting*>(data); });
  }

  // Input is on its way to the page's process. A script sent after it arrives after it.
  void settle(Done done) {
    arrive([this, done = std::move(done)] {
      page_->run_script("0", [done](const Json&, const std::string&) { done(""); });
    });
  }

  void page_loading() override { client_.page_loading(); }
  void page_message(std::string text) override { client_.page_message(std::move(text)); }
  void page_lost(std::string why) override { client_.page_lost(std::move(why)); }

  Screen& screen_;
  Client& client_;
  const double scale_;
  GtkWindow* const window_;
  std::shared_ptr<gtk::WebPage> page_;
};

class LinuxHost final : public Host {
 public:
  explicit LinuxHost(Screen& screen)
      : screen_(screen),
        tasks_wait_(gtk::new_wake_up([](void* self) { static_cast<LinuxHost*>(self)->run_tasks(); }, this)),
        timer_(gtk::new_wake_up([](void* self) { static_cast<LinuxHost*>(self)->driver_.time_is_up(); }, this)) {}

  void run() {
    driver_.start();
    g_main_loop_run(loop_);
    driver_.close_page();
  }

 private:
  std::unique_ptr<Page> open_page(const Page::Options& options, Page::Client& client) override {
    if (!browser_) browser_ = gtk::Browser::get();
    return std::make_unique<LinuxPage>(screen_, browser_, options, client);
  }
  double patience() override { return browser_->patience(); }
  void end_browser() override {}  // every page has a process of its own

  void post(std::function<void()> task) override {
    {
      std::lock_guard lock(mutex_);
      tasks_.push_back(std::move(task));
    }
    gtk::wake_up(tasks_wait_);
  }
  void run_tasks() {
    std::vector<std::function<void()>> tasks;
    {
      std::lock_guard lock(mutex_);
      tasks.swap(tasks_);
    }
    for (const auto& t : tasks) t();
  }

  void start_timer(double ms) override {
    if (ms > 0) gtk::wake_up_after(timer_, ms);
    else gtk::dont_wake_up(timer_);
  }
  double now() override { return static_cast<double>(g_get_monotonic_time()) / 1000; }
  void quit() override { g_main_loop_quit(loop_); }

  Screen& screen_;
  std::shared_ptr<gtk::Browser> browser_;
  GMainLoop* const loop_ = g_main_loop_new(nullptr, FALSE);
  GSource *const tasks_wait_, *const timer_;
  std::mutex mutex_;
  std::vector<std::function<void()>> tasks_;
  Driver driver_{*this};
};

}  // namespace

}  // namespace dia::preview

int main() {
  // Never the user's own display, and nothing of the user's settings either: pictures should look the same everywhere.
  g_unsetenv("DISPLAY");
  g_unsetenv("WAYLAND_DISPLAY");
  g_setenv("GTK_A11Y", "none", TRUE);
  auto* const screen = new dia::preview::Screen;
  if (!screen->start() || !gtk_init_check()) {
    std::fprintf(stderr, "GTK doesn't start. It needs its Wayland backend\n");
    return 1;
  }
  // The user's wish for larger text comes with the size, and the scripts say which clicks are double clicks.
  g_object_set(gtk_settings_get_default(), "gtk-xft-dpi", 96 * 1024, "gtk-double-click-time", 5000, nullptr);
  dia::preview::LinuxHost(*screen).run();
  std::fflush(stdout);
  _exit(0);  // the display's thread is still at work, and GTK holds on to it
}
