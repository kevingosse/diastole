// The music player on Linux: a GTK 4 window, a view and an event handler. The options are the same as in main.cpp.
//
//   diastole-player [--ui <package>] [--backend web|engine] [--fresh] [--background] [--paused] [--data <folder>] [--id <app id>]
//
//   --background  nothing on Linux: tests bring a display of their own, see tests/runtime

#include <gtk/gtk.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "diastole.h"
#include "player.h"

extern const char kContract[];  // the compiler of app.host.ts wrote it, the build put it into the program

namespace {

constexpr int kWidth = 1200, kHeight = 800;  // without the title bar

struct Options {
  std::string ui, data, backend, id = "com.example.player";
  bool fresh = false, paused = false;
};

struct App {
  Options options;
  dia_view* view = nullptr;
  std::unique_ptr<Player> player;
  guint ticker = 0;
  std::chrono::steady_clock::time_point last_tick;
  GMainLoop* loop = nullptr;
} g_app;

std::string default_ui() { return std::filesystem::read_symlink("/proc/self/exe").parent_path() / "player.dia"; }

// About 60 times a second while something moves, and never while nothing does.
void start_moving() {
  if (g_app.ticker) return;
  g_app.last_tick = std::chrono::steady_clock::now();
  g_app.ticker = g_timeout_add_full(
      G_PRIORITY_DEFAULT, 1000 / 60,
      [](gpointer) -> gboolean {
        const auto now = std::chrono::steady_clock::now();
        const double passed = std::chrono::duration<double>(now - g_app.last_tick).count();
        g_app.last_tick = now;
        if (g_app.player->advance(passed)) return G_SOURCE_CONTINUE;
        g_app.ticker = 0;
        return G_SOURCE_REMOVE;
      },
      nullptr, nullptr);
}

void on_event(void*, dia_view*, const dia_event* e) {
  switch (e->type) {
    case DIA_EVENT_CALL:
      g_app.player->run(e->name, e->json);
      if (g_app.player->is_playing()) start_moving();
      break;
    case DIA_EVENT_SWAPPED: std::printf("swapped %s %s\n", e->name, e->json); break;
    case DIA_EVENT_REJECTED: std::printf("rejected %s %s\n", e->name, e->json); break;
    case DIA_EVENT_ROLLED_BACK: std::printf("rolled back %s %s\n", e->name, e->json); break;
    case DIA_EVENT_LOG: std::printf("%s %s\n", e->name, e->json); break;
  }
  std::fflush(stdout);
}

bool open_view(GtkWidget* parent) {
  const std::string ui = g_app.options.ui.empty() ? default_ui() : g_app.options.ui;
  dia_config config{};
  config.struct_size = sizeof config;
  config.flags = DIA_ALLOW_PUSH | (g_app.options.fresh ? static_cast<uint32_t>(DIA_FRESH_START) : 0);
  config.app_id = g_app.options.id.c_str();
  config.contract = kContract;
  config.builtin_ui = ui.c_str();
  config.data_dir = g_app.options.data.empty() ? nullptr : g_app.options.data.c_str();
  config.parent = parent;
  config.background = 0x101014;
  config.backend = g_app.options.backend == "engine" ? DIA_BACKEND_ENGINE
                   : g_app.options.backend == "web"  ? DIA_BACKEND_WEB
                                                     : DIA_BACKEND_AUTO;
  config.on_event = on_event;
  g_app.view = dia_open(&config);
  if (!g_app.view) return false;
  g_app.player = std::make_unique<Player>(!g_app.options.paused);
  g_app.player->connect(g_app.view);
  if (g_app.player->is_playing()) start_moving();
  return true;
}

Options read_options(int count, char** args) {
  Options o;
  for (int i = 1; i < count; ++i) {
    const std::string name = args[i];
    if (name == "--fresh") o.fresh = true;
    if (name == "--paused") o.paused = true;
    if (name == "--ui" && i + 1 < count) o.ui = args[++i];
    if (name == "--data" && i + 1 < count) o.data = args[++i];
    if (name == "--id" && i + 1 < count) o.id = args[++i];
    if (name == "--backend" && i + 1 < count) o.backend = args[++i];
  }
  return o;
}

GtkWidget* create_window() {
  GtkWidget* const window = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(window), "Diastole Player");
  // Windows of GTK bring their own title bar, and it's part of their size.
  GtkWidget* const title_bar = gtk_header_bar_new();
  gtk_window_set_titlebar(GTK_WINDOW(window), title_bar);
  int height = 0;
  gtk_widget_measure(title_bar, GTK_ORIENTATION_VERTICAL, -1, nullptr, &height, nullptr, nullptr);
  gtk_window_set_default_size(GTK_WINDOW(window), kWidth, kHeight + height);
  // A minimized window needs no pictures. The view doesn't notice that by itself.
  g_signal_connect(window, "notify::suspended",
                   G_CALLBACK(+[](GtkWindow* w, GParamSpec*, gpointer) { dia_set_visible(g_app.view, !gtk_window_is_suspended(w)); }),
                   nullptr);
  g_signal_connect(window, "close-request", G_CALLBACK(+[](GtkWindow*, gpointer) -> gboolean {
                     if (g_app.ticker) g_source_remove(g_app.ticker);
                     dia_close(g_app.view);
                     g_main_loop_quit(g_app.loop);
                     return FALSE;
                   }),
                   nullptr);
  return window;
}

}  // namespace

int main(int count, char** args) {
  g_app.options = read_options(count, args);
  if (!gtk_init_check()) {
    std::fprintf(stderr, "GTK finds no display\n");
    return 1;
  }
  g_app.loop = g_main_loop_new(nullptr, FALSE);
  GtkWidget* const window = create_window();
  if (!open_view(window)) {
    std::fprintf(stderr, "%s\n", dia_last_error());
    return 1;
  }
  gtk_window_present(GTK_WINDOW(window));
  dia_focus(g_app.view);
  g_main_loop_run(g_app.loop);
  return 0;
}
