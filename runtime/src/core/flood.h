// How much a UI may ask of the app's thread. It's far more than any real one needs, but too little to keep it busy.
#pragma once

#include <cstddef>

namespace dia {

class FloodMeter {
 public:
  // The most in one second.
  explicit FloodMeter(size_t messages = 5000, size_t bytes = 64u << 20) : most_messages_(messages), most_bytes_(bytes) {}

  // Counts a message, or a request. Returns true if that's too much.
  bool add(size_t bytes, double now_ms) {
    if (now_ms - second_began_ >= 1000) {
      second_began_ = now_ms;
      messages_ = bytes_ = 0;
    }
    bytes_ += bytes;
    return ++messages_ > most_messages_ || bytes_ > most_bytes_;
  }

 private:
  size_t most_messages_, most_bytes_;
  double second_began_ = 0;
  size_t messages_ = 0, bytes_ = 0;
};

}  // namespace dia
