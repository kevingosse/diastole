// A Wayland display that nobody sees, for one program: previews and tests need a real window that is drawn and gets real
// input, but neither GTK nor Wayland can put one out of sight. It keeps the last picture of the window and hands out frames
// 60 times a second, like a screen would.
//
// Only what GTK 4 needs is here: windows, popups, a mouse, a keyboard, pictures in shared memory. No graphics card is used, so
// the program has to draw with GSK_RENDERER=cairo.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dia::display {

struct Picture {
  int width = 0, height = 0;     // physical pixels
  std::vector<uint32_t> pixels;  // 0xAARRGGBB
};

// Use it from one thread. Only post() is for all others.
class Display {
 public:
  Display();
  ~Display();
  Display(const Display&) = delete;
  Display& operator=(const Display&) = delete;

  // Either an end of a connection for WAYLAND_SOCKET, or a name for WAYLAND_DISPLAY. Empty or -1 if it fails.
  int connect();
  std::string listen();

  // Runs until quit(), or until the program that was connected is gone.
  void run();
  void quit();
  void post(std::function<void()> task);  // any thread
  // Calls back whenever there is something to read.
  void watch(int fd, std::function<void()> ready);

  // For the next window, or the one there is. 0: the program decides about the size.
  void set_size(int width, int height);
  // Physical pixels per unit, for windows from now on.
  void set_scale(double scale);

  // The window's picture without shadows around it, with open popups.
  Picture picture() const;
  // After every new picture of the window or a popup.
  std::function<void()> on_picture;

  // Coordinates are those of the window, in its own units. Buttons and keys have the numbers of linux/input-event-codes.h.
  void move_mouse(double x, double y);
  void press_button(uint32_t button, bool down);
  void turn_wheel(double dx, double dy);
  void press_key(uint32_t key, bool down);
  // Counts as held down, without a key press that anybody sees.
  enum Modifier : uint32_t { kShift = 1, kControl = 2, kAlt = 4, kMeta = 8 };
  void hold(uint32_t modifiers);

  void set_active(bool active);        // the window has the keyboard, or not
  void set_minimized(bool minimized);  // Wayland calls it "suspended": it gets no frames
  bool has_window() const;
  bool is_maximized() const;
  bool is_minimized() const;
  bool has_followed() const;  // the program has drawn the window with the last size and state it was told
  int moves() const;  // how often the program wanted to be moved with the mouse
  void close_window();

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};

}  // namespace dia::display
