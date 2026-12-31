#include "tooltip_win.h"

#include <dwmapi.h>

#include <algorithm>
#include <utility>

namespace dia {

namespace {

constexpr wchar_t kClass[] = L"DiastoleTooltip";
constexpr UINT kFirstAfter = 500, kNextAfter = 100;  // ms. The next one comes sooner if one was there just now
constexpr ULONGLONG kJustNow = 300;
constexpr int kWidest = 360, kAcross = 8, kDown = 5, kBelowPointer = 20;  // in px at 96 dpi
constexpr UINT kText = DT_NOPREFIX | DT_WORDBREAK | DT_EXPANDTABS;

// The colours of Windows 11's own.
struct Colors { COLORREF back, text, frame; };
constexpr Colors kLight{RGB(249, 249, 249), RGB(27, 27, 27), RGB(229, 229, 229)}, kDark{RGB(44, 44, 44), RGB(255, 255, 255), RGB(69, 69, 69)};

bool windows_is_dark() {
  DWORD light = 1, size = sizeof light;
  RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  return !light;
}

HINSTANCE this_module() {
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&this_module), &module);
  return module;
}

}  // namespace

void Tooltip::over(HWND owner, std::string element, std::wstring text) {
  const bool same = element == element_;
  element_ = std::move(element);
  if (same && shown_ && !text.empty()) {
    text_ = std::move(text);
    return show();
  }
  const bool soon = shown_ || GetTickCount64() - hidden_at_ < kJustNow;
  hide();
  owner_ = owner;
  text_ = std::move(text);
  if (!text_.empty()) wait(soon ? kNextAfter : kFirstAfter);
}

void Tooltip::moved(POINT at) {
  if (at.x == at_.x && at.y == at_.y) return;  // Windows also says so when only something below the pointer has moved
  at_ = at;
  if (!text_.empty() && !shown_) wait(kFirstAfter);
}

void Tooltip::dismiss() {
  hide();
  hidden_at_ = 0;
  text_.clear();
}

void Tooltip::close() {
  if (window_) DestroyWindow(window_);
  if (font_) DeleteObject(std::exchange(font_, nullptr));
}

void Tooltip::wait(UINT ms) {
  if (!window_) {
    static const ATOM registered = [] {
      WNDCLASSEXW c{sizeof c};
      c.style = CS_DROPSHADOW;
      c.lpfnWndProc = procedure;
      c.hInstance = this_module();
      c.lpszClassName = kClass;
      return RegisterClassExW(&c);
    }();
    (void)registered;
    // Clicks go through it. It belongs to the owner's top window and ends with that one, if not before.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TRANSPARENT, kClass, nullptr, WS_POPUP, 0, 0, 0, 0, owner_, nullptr, this_module(), this);
    // Windows 11 rounds the corners and draws the frame. Before that, we draw it.
    const DWM_WINDOW_CORNER_PREFERENCE round = DWMWCP_ROUNDSMALL;
    has_frame_ = SUCCEEDED(DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round));
  }
  SetTimer(window_, 1, ms, nullptr);
}

void Tooltip::show() {
  if (text_.empty() || !IsWindowVisible(owner_)) return;
  if (!shown_) shown_at_ = at_;
  POINT at = shown_at_;
  ClientToScreen(owner_, &at);
  if (const UINT dpi = GetDpiForWindow(owner_); dpi != dpi_ || !font_) {
    dpi_ = dpi;
    NONCLIENTMETRICSW metrics{sizeof metrics};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi);
    if (font_) DeleteObject(font_);
    font_ = CreateFontIndirectW(&metrics.lfStatusFont);
  }
  const auto px = [&](int size) { return MulDiv(size, int(dpi_), 96); };
  dark_ = windows_is_dark();
  if (has_frame_) DwmSetWindowAttribute(window_, DWMWA_BORDER_COLOR, dark_ ? &kDark.frame : &kLight.frame, sizeof(COLORREF));

  RECT text{0, 0, px(kWidest), 0};
  const HDC screen = GetDC(window_);
  const HGDIOBJ before = SelectObject(screen, font_);
  DrawTextW(screen, text_.c_str(), int(text_.size()), &text, kText | DT_CALCRECT);
  SelectObject(screen, before);
  ReleaseDC(window_, screen);

  // Under the pointer, or above it if there's no room.
  const int w = text.right + 2 * px(kAcross), h = text.bottom + 2 * px(kDown);
  MONITORINFO monitor{sizeof monitor};
  GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &monitor);
  const RECT& room = monitor.rcWork;
  const int x = std::max<int>(room.left, std::min<int>(at.x, room.right - w));
  const int below = at.y + px(kBelowPointer), y = below + h <= room.bottom ? below : std::max<int>(room.top, at.y - h - px(kDown));
  SetWindowTextW(window_, text_.c_str());  // for screen readers
  SetWindowPos(window_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  shown_ = true;
  RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);  // by itself it would wait until the app has nothing else to do, and be black
}

void Tooltip::hide() {
  if (!window_) return;
  KillTimer(window_, 1);
  if (!std::exchange(shown_, false)) return;
  ShowWindow(window_, SW_HIDE);
  hidden_at_ = GetTickCount64();
}

void Tooltip::paint(HDC to) {
  const Colors& colors = dark_ ? kDark : kLight;
  RECT all;
  GetClientRect(window_, &all);
  const auto fill = [&](const RECT& r, COLORREF color) {
    SetDCBrushColor(to, color);
    FillRect(to, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
  };
  if (!has_frame_) {
    fill(all, colors.frame);
    InflateRect(&all, -1, -1);
  }
  fill(all, colors.back);
  GetClientRect(window_, &all);
  InflateRect(&all, -MulDiv(kAcross, int(dpi_), 96), -MulDiv(kDown, int(dpi_), 96));
  const HGDIOBJ before = SelectObject(to, font_);
  SetBkMode(to, TRANSPARENT);
  SetTextColor(to, colors.text);
  DrawTextW(to, text_.c_str(), int(text_.size()), &all, kText);
  SelectObject(to, before);
}

LRESULT CALLBACK Tooltip::procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
  auto* const self = reinterpret_cast<Tooltip*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  switch (message) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
      KillTimer(window, 1);
      self->show();
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT p;
      self->paint(BeginPaint(window, &p));
      EndPaint(window, &p);
      return 0;
    }
    case WM_NCDESTROY:
      self->window_ = nullptr;
      self->shown_ = false;
      break;
  }
  return DefWindowProcW(window, message, w, l);
}

}  // namespace dia
