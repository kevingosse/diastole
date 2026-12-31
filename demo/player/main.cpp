// A music player whose whole UI is drawn by Diastole. This file is what any app needs: a window, a view and an event handler.
//
//   diastole-player [--ui <package>] [--backend web|engine] [--fresh] [--background] [--paused] [--data <folder>] [--id <app id>]
//
//   --ui          the UI that comes with the app, instead of player.dia next to the program
//   --backend     what draws the UI: the system's web view, or Diastole's own engine
//   --fresh       begin with that UI, even if another one was pushed last time
//   --background  for tests: the window stays off screen and never gets the focus
//   --paused      for measurements: don't play at the start
//   --data        where to keep pushed UIs, instead of the user's own folder
//   --id          how the agent's tools tell it from other apps, so that tests don't get mixed up with a player that's in use

#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "diastole.h"
#include "player.h"
#include "resource.h"
#include "ticker.h"

namespace {

constexpr UINT kTick = WM_APP + 1;
constexpr int kWidth = 1200, kHeight = 800;  // at 100 %

struct Options {
  std::string ui, data, backend, id = "com.example.player";
  bool fresh = false, background = false, paused = false;
};

struct App {
  Options options;
  dia_view* view = nullptr;
  std::unique_ptr<Player> player;
  std::unique_ptr<Ticker> ticker;
  std::chrono::steady_clock::time_point last_tick;
} g_app;

std::string to_utf8(const std::wstring& wide) {
  std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr);
  return out;
}

// The compiler of app.host.ts wrote it, the build put it into the program.
std::string contract() {
  const HRSRC place = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_CONTRACT), RT_RCDATA);
  return {static_cast<const char*>(LockResource(LoadResource(nullptr, place))), SizeofResource(nullptr, place)};
}

std::string default_ui() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring folder = path;
  folder.resize(folder.find_last_of(L'\\') + 1);
  return to_utf8(folder + L"player.dia");
}

// Time starts now, whatever happened before.
void start_moving() {
  g_app.last_tick = std::chrono::steady_clock::now();
  g_app.ticker->run(true);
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

bool open_view(HWND window) {
  const std::string json = contract(), ui = g_app.options.ui.empty() ? default_ui() : g_app.options.ui;
  dia_config config{};
  config.struct_size = sizeof config;
  config.flags = DIA_ALLOW_PUSH | (g_app.options.fresh ? DIA_FRESH_START : 0u);
  config.app_id = g_app.options.id.c_str();
  config.contract = json.c_str();
  config.builtin_ui = ui.c_str();
  config.data_dir = g_app.options.data.empty() ? nullptr : g_app.options.data.c_str();
  config.parent = window;
  config.background = 0x101014;
  config.backend = g_app.options.backend == "engine" ? DIA_BACKEND_ENGINE : g_app.options.backend == "web" ? DIA_BACKEND_WEB : DIA_BACKEND_AUTO;
  config.on_event = on_event;
  g_app.view = dia_open(&config);
  if (!g_app.view) return false;
  g_app.player = std::make_unique<Player>(!g_app.options.paused);
  g_app.player->connect(g_app.view);
  g_app.ticker = std::make_unique<Ticker>(window, kTick);
  if (g_app.player->is_playing()) start_moving();
  return true;
}

LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM w, LPARAM l) {
  switch (message) {
    case kTick: {
      const auto now = std::chrono::steady_clock::now();
      const double passed = std::chrono::duration<double>(now - g_app.last_tick).count();
      g_app.last_tick = now;
      if (!g_app.player->advance(passed)) g_app.ticker->run(false);
      g_app.ticker->done();
      return 0;
    }
    case WM_SIZE:
      // A minimized window needs no pictures. The view doesn't notice that by itself.
      dia_set_visible(g_app.view, w != SIZE_MINIMIZED);
      if (w != SIZE_MINIMIZED) dia_set_bounds(g_app.view, 0, 0, LOWORD(l), HIWORD(l));
      return 0;
    case WM_SETFOCUS:
      dia_focus(g_app.view);
      return 0;
    case WM_MOUSEACTIVATE:
      if (g_app.options.background) return MA_NOACTIVATE;
      break;
    case WM_DPICHANGED: {
      const RECT& r = *reinterpret_cast<const RECT*>(l);
      SetWindowPos(window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_DESTROY:
      g_app.ticker.reset();
      dia_close(g_app.view);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(window, message, w, l);
}

HWND create_window(HINSTANCE instance) {
  WNDCLASSW c{};
  c.lpfnWndProc = on_message;
  c.hInstance = instance;
  c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  c.hbrBackground = CreateSolidBrush(RGB(0x10, 0x10, 0x14));
  c.lpszClassName = L"DiastolePlayer";
  RegisterClassW(&c);

  const bool background = g_app.options.background;
  const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, ex_style = background ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0;
  const HWND window = CreateWindowExW(ex_style, c.lpszClassName, L"Diastole Player", style, CW_USEDEFAULT, CW_USEDEFAULT, kWidth, kHeight,
                                      nullptr, nullptr, instance, nullptr);
  const UINT dpi = GetDpiForWindow(window);
  RECT r{0, 0, MulDiv(kWidth, static_cast<int>(dpi), 96), MulDiv(kHeight, static_cast<int>(dpi), 96)};
  AdjustWindowRectExForDpi(&r, style, FALSE, ex_style, dpi);
  const int width = r.right - r.left, height = r.bottom - r.top;
  if (background) SetWindowPos(window, nullptr, GetSystemMetrics(SM_XVIRTUALSCREEN) - width - 2000, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
  else SetWindowPos(window, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  return window;
}

Options read_options() {
  Options o;
  int count = 0;
  wchar_t** const args = CommandLineToArgvW(GetCommandLineW(), &count);
  for (int i = 1; i < count; ++i) {
    const std::wstring name = args[i];
    if (name == L"--fresh") o.fresh = true;
    if (name == L"--background") o.background = true;
    if (name == L"--paused") o.paused = true;
    if (name == L"--ui" && i + 1 < count) o.ui = to_utf8(args[++i]);
    if (name == L"--data" && i + 1 < count) o.data = to_utf8(args[++i]);
    if (name == L"--id" && i + 1 < count) o.id = to_utf8(args[++i]);
    if (name == L"--backend" && i + 1 < count) o.backend = to_utf8(args[++i]);
  }
  LocalFree(args);
  return o;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int show) {
  g_app.options = read_options();
  const HWND window = create_window(instance);
  if (!window || !open_view(window)) {
    std::fprintf(stderr, "%s\n", dia_last_error());
    if (!g_app.options.background) MessageBoxA(nullptr, dia_last_error(), "Diastole Player", MB_ICONERROR);
    return 1;
  }
  ShowWindow(window, g_app.options.background ? SW_SHOWNOACTIVATE : show);

  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  return 0;
}
