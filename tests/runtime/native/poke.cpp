// dia-poke: lets the scripts use a running demo app.
//
//   dia-poke <process id> click <x> <y>     in CSS pixels of the page
//   dia-poke <process id> double <x> <y>    a double click
//   dia-poke <process id> type <text>       plain letters, to the field that was clicked last
//   dia-poke <process id> press <key>       a letter, a digit, Tab, Enter, Escape, Space, Up, Down, Left, Right, Home, End, PageUp, PageDown
//   dia-poke <process id> key               the reserved key, sent to the page
//   dia-poke <process id> leave | return    the page's window loses the keyboard, or gets it back
//   dia-poke <process id> minimize | restore | close
//   dia-poke <process id> shape             says whether the window is normal, maximized or minimized

#include "window_tools.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (argc < 3) return 2;
  const HWND app = find_app_window(std::strtoul(argv[1], nullptr, 10), L"DiastolePlayer");
  if (!app) {
    std::fprintf(stderr, "the app has no window\n");
    return 1;
  }
  const auto is = [&](const char* name) { return std::strcmp(argv[2], name) == 0; };
  if (is("click") && argc == 5) click_page(app, std::atof(argv[3]), std::atof(argv[4]));
  else if (is("double") && argc == 5)
    for (int i = 0; i < 2; i++) click_page(app, std::atof(argv[3]), std::atof(argv[4]));
  else if (is("shape")) std::fputs(IsIconic(app) ? "minimized" : IsZoomed(app) ? "maximized" : "normal", stdout);
  else if (is("type") && argc == 4) type_text(app, argv[3]);
  else if (is("press") && argc == 4) return press_key(app, argv[3]) ? 0 : 2;
  else if (is("key")) press_f12(find_page_window(app), true);
  else if (is("leave")) PostMessageW(find_page_window(app), WM_KILLFOCUS, 0, 0);
  else if (is("return")) PostMessageW(find_page_window(app), WM_SETFOCUS, 0, 0);
  else if (is("minimize")) ShowWindowAsync(app, SW_SHOWMINNOACTIVE);
  else if (is("restore")) ShowWindowAsync(app, SW_SHOWNOACTIVATE);
  else if (is("close")) PostMessageW(app, WM_CLOSE, 0, 0);
  else return 2;
  return 0;
}
