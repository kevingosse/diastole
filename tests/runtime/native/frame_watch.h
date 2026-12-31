// Records what a window really looked like, frame by frame, as the system composed it. Works for windows off screen.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "test_window.h"

struct FrameView {
  const uint8_t* pixels;  // BGRA, top row first
  uint32_t stride, width, height;
  uint32_t at(uint32_t x, uint32_t y) const {  // 0xRRGGBB
    const uint8_t* p = pixels + y * stride + x * 4;
    return uint32_t{p[2]} << 16 | uint32_t{p[1]} << 8 | p[0];
  }
};

class FrameWatch {
 public:
  // `look` runs for every frame, on a thread of its own. `ms` is on the clock of now_ms(). A system that draws with the
  // processor reports a frame before it has finished it. So if something looks odd, answer false: then the same frame is
  // shown again a little later, up to kLooks times.
  using Look = std::function<bool(double ms, const FrameView& frame, int look)>;
  static constexpr int kLooks = 4;
  static constexpr int kPause = 5;  // ms
  FrameWatch(AppWindow window, Look look);
  ~FrameWatch();
  bool running() const;
  // On a virtual Mac, pictures arrive up to 0.4 s late. This waits for those from before now, and keeps the message loop going.
  void catch_up();
  static double now_ms();

 private:
  struct State;
  std::shared_ptr<State> state_;
};
