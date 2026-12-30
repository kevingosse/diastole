// Shows any UI in the real runtime, for measurements:
//
//   diastole-bench <package> <contract.json> <web|engine> [member=json]...

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "diastole.h"

namespace {

dia_view* g_view = nullptr;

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

  WNDCLASSW c{};
  c.lpfnWndProc = on_message;
  c.hInstance = instance;
  c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  c.lpszClassName = L"DiastoleBench";
  RegisterClassW(&c);
  const HWND window = CreateWindowExW(0, c.lpszClassName, L"Diastole bench", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1200, 800, nullptr, nullptr, instance, nullptr);
  const UINT dpi = GetDpiForWindow(window);
  RECT r{0, 0, MulDiv(1200, static_cast<int>(dpi), 96), MulDiv(800, static_cast<int>(dpi), 96)};
  AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

  dia_config config{};
  config.struct_size = sizeof config;
  config.flags = DIA_FRESH_START;
  config.app_id = "com.example.bench";
  config.contract = contract.c_str();
  config.builtin_ui = ui.c_str();
  config.parent = window;
  config.backend = std::wstring(args[3]) == L"engine" ? DIA_BACKEND_ENGINE : DIA_BACKEND_WEB;
  config.on_event = [](void*, dia_view*, const dia_event* e) { std::printf("%d %s %s\n", int(e->type), e->name ? e->name : "", e->json ? e->json : ""); std::fflush(stdout); };
  g_view = dia_open(&config);
  if (!g_view) { std::fprintf(stderr, "%s\n", dia_last_error()); return 1; }
  for (int i = 4; i < count; ++i) {
    const std::string member = to_utf8(args[i]);
    const size_t at = member.find('=');
    if (at == std::string::npos || !dia_set(g_view, member.substr(0, at).c_str(), member.c_str() + at + 1)) std::fprintf(stderr, "%s: %s\n", member.c_str(), dia_last_error());
  }
  SetWindowPos(window, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  ShowWindow(window, SW_SHOWNOACTIVATE);

  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
  return 0;
}
