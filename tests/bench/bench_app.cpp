// Shows any UI in the real runtime, for measurements and for trials with agents:
//
//   diastole-bench <package> <contract.json> <web|engine> [options] [member=json]...
//
//   --app=<id>               accept UIs from the agent's tools, under this name
//   --data=<folder>          where to keep them
//   --moves=<stream>:<n>     the n numbers of this stream change ten times a second
//   --background             the window stays off screen
//   --resume                 begin with the UI that was there last time
//
// The app does nothing by itself. What the UI calls only gets printed.

#include <windows.h>
#include <shellapi.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "diastole.h"

namespace {

dia_view* g_view = nullptr;

struct Stream {
  std::string name;
  std::vector<float> values;
};
std::vector<Stream> g_moving;

void move_streams() {
  static double t = 0;
  t += 0.1;
  double shift = 0;
  for (Stream& s : g_moving) {
    for (size_t i = 0; i < s.values.size(); ++i) s.values[i] = static_cast<float>(0.5 + 0.4 * std::sin(t + shift + 0.31 * static_cast<double>(i)));
    dia_stream(g_view, s.name.c_str(), s.values.data(), s.values.size());
    shift += 2;
  }
}

std::string to_utf8(const std::wstring& wide) {
  std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr);
  return out;
}

std::string read(const wchar_t* path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM w, LPARAM l) {
  switch (message) {
    case WM_SIZE:
      if (!g_view) break;
      dia_set_visible(g_view, w != SIZE_MINIMIZED);
      if (w != SIZE_MINIMIZED) dia_set_bounds(g_view, 0, 0, LOWORD(l), HIWORD(l));
      return 0;
    case WM_TIMER:
      move_streams();
      return 0;
    case WM_DESTROY:
      dia_close(g_view);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(window, message, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int) {
  int count = 0;
  wchar_t** const args = CommandLineToArgvW(GetCommandLineW(), &count);
  if (count < 4) return 2;
  const std::string ui = to_utf8(args[1]), contract = read(args[2]);
  std::string app, data;
  bool background = false, resume = false;
  std::vector<std::string> members;
  for (int i = 4; i < count; ++i) {
    const std::string arg = to_utf8(args[i]);
    const auto value = [&](std::string_view name) { return arg.starts_with(name) ? arg.substr(name.size()) : std::string(); };
    if (const std::string id = value("--app="); !id.empty()) app = id;
    else if (const std::string folder = value("--data="); !folder.empty()) data = folder;
    else if (const std::string stream = value("--moves="); !stream.empty()) g_moving.push_back({stream.substr(0, stream.find(':')), std::vector<float>(std::stoul(stream.substr(stream.find(':') + 1)))});
    else if (arg == "--background") background = true;
    else if (arg == "--resume") resume = true;
    else members.push_back(arg);
  }

  WNDCLASSW c{};
  c.lpfnWndProc = on_message;
  c.hInstance = instance;
  c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  c.lpszClassName = L"DiastoleBench";
  RegisterClassW(&c);
  const HWND window = CreateWindowExW(background ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0, c.lpszClassName, L"Diastole bench", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1200, 800, nullptr, nullptr, instance, nullptr);
  const UINT dpi = GetDpiForWindow(window);
  RECT r{0, 0, MulDiv(1200, static_cast<int>(dpi), 96), MulDiv(800, static_cast<int>(dpi), 96)};
  AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

  dia_config config{};
  config.struct_size = sizeof config;
  config.flags = (resume ? 0u : DIA_FRESH_START) | (app.empty() ? 0u : DIA_ALLOW_PUSH);
  config.app_id = app.empty() ? "com.example.bench" : app.c_str();
  config.data_dir = data.empty() ? nullptr : data.c_str();
  config.contract = contract.c_str();
  config.builtin_ui = ui.c_str();
  config.parent = window;
  config.backend = std::wstring(args[3]) == L"engine" ? DIA_BACKEND_ENGINE : DIA_BACKEND_WEB;
  config.on_event = [](void*, dia_view*, const dia_event* e) { std::printf("%d %s %s\n", int(e->type), e->name ? e->name : "", e->json ? e->json : ""); std::fflush(stdout); };
  g_view = dia_open(&config);
  if (!g_view) { std::fprintf(stderr, "%s\n", dia_last_error()); return 1; }
  for (const std::string& member : members) {
    const size_t at = member.find('=');
    if (at == std::string::npos || !dia_set(g_view, member.substr(0, at).c_str(), member.c_str() + at + 1)) std::fprintf(stderr, "%s: %s\n", member.c_str(), dia_last_error());
  }
  SetWindowPos(window, nullptr, background ? GetSystemMetrics(SM_XVIRTUALSCREEN) - (r.right - r.left) - 2000 : 0, 0, r.right - r.left, r.bottom - r.top,
               (background ? 0u : SWP_NOMOVE) | SWP_NOZORDER | SWP_NOACTIVATE);
  if (!g_moving.empty()) SetTimer(window, 1, 100, nullptr);
  ShowWindow(window, SW_SHOWNOACTIVATE);

  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
  return 0;
}
