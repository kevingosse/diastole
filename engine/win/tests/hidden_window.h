#pragma once
#include <windows.h>

namespace test {

// A real window that nobody sees: it lies beyond all monitors, never gets the focus and isn't in the taskbar.
class HiddenWindow {
public:
    HiddenWindow(int width, int height, HWND parent = nullptr) {
        WNDCLASSW type{};
        type.lpfnWndProc = DefWindowProcW;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = L"dia_win_test";
        RegisterClassW(&type);
        const int beyond = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 500;
        const DWORD extended = parent ? 0 : WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
        handle_ = CreateWindowExW(extended | WS_EX_NOREDIRECTIONBITMAP, type.lpszClassName, L"", parent ? WS_CHILD : WS_POPUP,
                                  parent ? 0 : beyond, 0, width, height, parent, nullptr, type.hInstance, nullptr);
        ShowWindow(handle_, SW_SHOWNOACTIVATE);
    }
    ~HiddenWindow() { DestroyWindow(handle_); }
    HiddenWindow(const HiddenWindow&) = delete;

    HWND handle() const { return handle_; }
    void resize(int width, int height) {
        SetWindowPos(handle_, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    static void handle_messages() {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);
    }

private:
    HWND handle_ = nullptr;
};

}  // namespace test
