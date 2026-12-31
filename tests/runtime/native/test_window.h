// The runtime tests' own windows, what they press, and the processes behind web views. Each system has its own version:
// test_window_win.cpp and test_window_mac.mm.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

using AppWindow = void*;  // what dia_open takes as a parent: an HWND, or an NSView*
using ProcessId = uint32_t;

// Before anything else.
void prepare_windows();

// Whether the screens are off or the computer is locked. The system takes only a few frames per second then.
bool screens_asleep();

// ---- windows --------------------------------------------------------------------------------------------------------

// 1000 x 700 in the units of dia_set_bounds. Nobody sees it, and nobody loses the focus to it. It has no title bar, so that a
// picture of the window is a picture of the view. `keys` counts what the window itself hears from the keyboard.
AppWindow open_window(int& keys);
void close_window(AppWindow window);

// What a picture of the window shows where there's no view.
#ifdef _WIN32
constexpr uint32_t kNothing = 0;  // Windows doesn't paint outside the monitors, so off screen every background stays black
#else
constexpr uint32_t kNothing = 0xFF00FF;
#endif

double units_per_css_pixel(AppWindow window);  // of dia_set_bounds
double pixel_ratio(AppWindow window);          // what the page calls devicePixelRatio

bool take_focus(AppWindow window);  // away from the UI. False if it can't have it
bool page_has_focus(AppWindow window);
bool is_in_front(AppWindow window);  // of all programs

// ---- the message loop -----------------------------------------------------------------------------------------------

// Handles one thing that has arrived for this thread. Returns how many ms that took, or -1 if there was nothing.
double run_message();
void wait_for_message(double ms);

// ---- keys -----------------------------------------------------------------------------------------------------------

enum class Target { kPage, kApp };
// The reserved key, or F12 alone. The keys stay down for 0.1 s, or until `seen`: on a busy computer it may take a while until
// somebody looks at them.
void press_f12(AppWindow window, Target target, bool reserved, const std::function<bool()>& seen = nullptr);

// ---- processes ------------------------------------------------------------------------------------------------------

// On Windows, the web views of an app share one browser process that everything goes through. WebKit has nothing like it.
#ifdef _WIN32
constexpr bool kSharedBrowser = true;
#else
constexpr bool kSharedBrowser = false;
#endif
// Those that belong to this program, the newest first.
std::vector<ProcessId> browser_processes();
std::vector<ProcessId> page_processes();  // one for each UI
std::vector<ProcessId> graphics_processes();

bool end_process(ProcessId id);
// Stops all threads of a process, like a system that writes its memory to disk after a crash, or has no time for it.
bool freeze_process(ProcessId id);
bool is_running(ProcessId id);
double cpu_time(ProcessId id);           // in ms, since it started
size_t private_memory(ProcessId id);     // in bytes
ProcessId own_process();
size_t count_engine_uis();  // of Diastole's own engine
