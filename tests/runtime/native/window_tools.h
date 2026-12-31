// Uses a view the way a person would, without touching the real mouse, keyboard or focus: all input goes straight to the
// windows as messages. Works on windows of other processes, too.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "test_window.h"

// The app's window of a process, by its class name. Null if there is none.
HWND find_app_window(DWORD process, const wchar_t* window_class);

// The window that gets the input of the UI on screen: one of the browser, or the engine's.
HWND find_page_window(HWND app_window);

// Device pixels per CSS pixel: the window's screen has that scale, or DIASTOLE_SCALE pretends that it has another one.
double scale_of(HWND window);

// Coordinates in CSS pixels of the page.
void click_page(HWND app_window, double x, double y, bool shift = false);
// Presses the button at the first place and lets it go at the second.
void drag_page(HWND app_window, double x, double y, double to_x, double to_y, bool shift = false);

// The pointer goes there and stays. Without the real mouse, Windows says at once that it has left, so our loop drops that.
void hover_page(HWND app_window, double x, double y);
inline bool g_pointer_stays = false;

void type_text(HWND app_window, const char* text);

// A key by its name: a small letter, a digit, or Tab, Enter, Escape, Space, Up, Down, Left, Right, Home, End, PageUp, PageDown.
// False for other names. Unlike type_text, that's a real key press, which Windows turns into a character by itself.
bool press_key(HWND app_window, const char* name, bool ctrl = false, bool shift = false);

// True on the desktop of dia-hidden, where nobody can be disturbed.
bool on_hidden_desktop();

// A list or another popup that belongs to the app's window. Null if there is none.
HWND find_popup(HWND app_window);

// Ctrl+Shift+F12, or F12 alone. `target` is where the focus would be: a page's window, or the app's own. The keys stay down
// for 0.1 s, or until `seen`: on a busy PC the browser may take longer to look at them.
void press_f12(HWND target, bool ctrl_and_shift, const std::function<bool()>& seen = nullptr);

// The processes of the WebView2 browser that `app` started. The newest first. `type` is like "renderer", or empty for
// the browser process itself.
std::vector<ProcessId> find_browser_processes(DWORD app, const std::string& type);

// The threads of this process that have this name.
int count_threads(const wchar_t* name);
