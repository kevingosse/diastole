#include "test_window.h"

#include <algorithm>

#include "../../../runtime/src/win/processes.h"
#include "frame_watch.h"
#include "window_tools.h"

namespace {

HWND as_hwnd(AppWindow window) { return static_cast<HWND>(window); }

LRESULT CALLBACK on_message(HWND w, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (m == WM_KEYDOWN)
    if (auto* const keys = reinterpret_cast<int*>(GetWindowLongPtrW(w, GWLP_USERDATA))) ++*keys;
  return DefWindowProcW(w, m, wp, lp);
}

}  // namespace

void prepare_windows() { SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); }

bool screens_asleep() { return dia::win::screens_asleep(); }

AppWindow open_window(int& keys) {
  static const ATOM window_class = [] {
    WNDCLASSW c{};
    c.lpfnWndProc = on_message;
    c.hInstance = GetModuleHandleW(nullptr);
    c.hbrBackground = CreateSolidBrush(RGB(255, 0, 255));  // neither a UI nor the view
    c.lpszClassName = L"DiastoleTests";
    return RegisterClassW(&c);
  }();
  // Left of all monitors.
  const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, MAKEINTATOM(window_class), L"Diastole tests", WS_POPUP | WS_CLIPCHILDREN,
                                      GetSystemMetrics(SM_XVIRTUALSCREEN) - 3000, 0, 1000, 700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&keys));
  ShowWindow(window, SW_SHOWNOACTIVATE);
  return window;
}

void close_window(AppWindow window) {
  SetWindowLongPtrW(as_hwnd(window), GWLP_USERDATA, 0);
  DestroyWindow(as_hwnd(window));
}

double units_per_css_pixel(AppWindow window) { return GetDpiForWindow(as_hwnd(window)) / 96.0; }
double pixel_ratio(AppWindow window) { return units_per_css_pixel(window); }

bool take_focus(AppWindow window) {
  SetFocus(as_hwnd(window));
  return GetFocus() == window;
}
bool page_has_focus(AppWindow window) { return GetFocus() == find_page_window(as_hwnd(window)); }
bool is_in_front(AppWindow window) { return GetForegroundWindow() == window; }

double run_message() {
  MSG m;
  if (!PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) return -1;
  if (m.message == WM_MOUSELEAVE && g_pointer_stays) return 0;
  TranslateMessage(&m);
  const double began = FrameWatch::now_ms();
  DispatchMessageW(&m);
  return FrameWatch::now_ms() - began;
}

void wait_for_message(double ms) { MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(ms) + 1, QS_ALLINPUT); }

void press_f12(AppWindow window, Target target, bool reserved, const std::function<bool()>& seen) {
  press_f12(target == Target::kPage ? find_page_window(as_hwnd(window)) : as_hwnd(window), reserved, seen);
}

std::vector<ProcessId> browser_processes() { return find_browser_processes(GetCurrentProcessId(), ""); }
std::vector<ProcessId> page_processes() { return find_browser_processes(GetCurrentProcessId(), "renderer"); }
std::vector<ProcessId> graphics_processes() { return find_browser_processes(GetCurrentProcessId(), "gpu-process"); }
ProcessId own_process() { return GetCurrentProcessId(); }
size_t count_engine_uis() { return static_cast<size_t>(count_threads(L"Diastole script")); }
