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
  // `look` runs for every frame, on a thread of its own. `ms` is on the clock of now_ms().
  using Look = std::function<void(double ms, const FrameView& frame)>;
  FrameWatch(AppWindow window, Look look);
  ~FrameWatch();
  bool running() const;
  static double now_ms();

 private:
  struct State;
  std::shared_ptr<State> state_;
};
