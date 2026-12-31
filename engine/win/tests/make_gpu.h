#pragma once
#include "gpu.h"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>

namespace test {

struct DestroyGpu { void operator()(dia_gpu* gpu) const { dia_gpu_destroy(gpu); } };
using Gpu = std::unique_ptr<dia_gpu, DestroyGpu>;

// Waits until the driver is loaded, and ends the program if there is none. window NULL: off screen. No adapter: the one
// that drives the monitor.
inline Gpu make_gpu(std::optional<uint32_t> adapter, void* window, uint32_t width, uint32_t height) {
    Gpu gpu(adapter ? dia_gpu_create_on_adapter(*adapter, window, width, height) : dia_gpu_create(window, width, height));
    dia_gpu_info info;
    dia_gpu_get_info(gpu.get(), &info);
    if (!info.adapter[0]) {
        std::puts("There is no Direct3D 11.");
        std::exit(1);
    }
    return gpu;
}

}  // namespace test
