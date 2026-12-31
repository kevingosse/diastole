#pragma once
#include "device.h"

namespace dia {

// How long the GPU works on a frame. The answer arrives some frames later.
class GpuTimer {
public:
    void begin(const Device& device);
    void end(const Device& device);
    double milliseconds() const { return milliseconds_; }       // of a recent frame, 0 if there is none yet

private:
    struct Measurement {
        ComPtr<ID3D11Query> clock, start, stop;
        bool running = false;
    };
    static constexpr int COUNT = 6;     // frames that can be on their way at the same time
    Measurement measurements_[COUNT];
    int current_ = 0;
    double milliseconds_ = 0;
};

}  // namespace dia
