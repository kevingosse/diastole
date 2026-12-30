// Measures dia_win with a scene of many small cards. Nothing appears on the screen.
//
//   dia_win_bench speed [adapter]       CPU time of dia_gpu_render, and GPU time of a frame
//   dia_win_bench memory [adapter]      private memory of the process, step by step
//   dia_win_bench animate [seconds]     whether anything grows while an animation runs
#include "hidden_window.h"
#include "make_gpu.h"
#include "scenes.h"
#include <intrin.h>
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace test;

namespace {

constexpr uint32_t WIDTH = 2400, HEIGHT = 1600;

// Private working set: the memory that this process alone takes from the PC. The number in Task Manager.
double megabytes() {
    PROCESS_MEMORY_COUNTERS_EX2 counters{};
    counters.cb = sizeof counters;
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
    return double(counters.PrivateWorkingSetSize) / (1 << 20);
}

// 300 cards with a shadow, a border, a gradient, lines of text and a progress ring: 5,100 instances. All of them move.
class Cards {
public:
    explicit Cards(const dia_platform& platform) : canvas_(platform, WIDTH, HEIGHT, 1, rgb(0xf3f4f6)) {
        const Gradient avatar{ .angle = 135, .stops = { { rgb(0x3b82f6), 0 }, { rgb(0x8b5cf6), 1 } } };
        for (int i = 0; i < 300; i++) {
            const float x = 12 + float(i % 20) * 119, y = 12 + float(i / 20) * 105;
            canvas_.box({ x, y, 108, 92 }, { .fill = WHITE, .radius = 10, .border = { 1, rgb(0xe5e7eb) }, .shadows = { { 0, 4, 12, 0, rgb(0, 0.12f) } } });
            canvas_.box({ x + 10, y + 10, 24, 24 }, { .gradient = &avatar, .radius = 12 });
            canvas_.text(x + 42, y + 12, "Card" + std::to_string(100 + i), { .size = 12, .weight = 600 });
            canvas_.text(x + 10, y + 46, "ready", { .size = 11, .color = rgb(0x6b7280) });
            canvas_.arc({ x + 88, y + 70 }, 8, -90, 270, { rgb(0x22c55e), 3, 1 });
            canvas_.box({ x + 10, y + 74, 60, 4 }, { .fill = rgb(0xe5e7eb), .radius = 2 });
        }
        frame_ = canvas_.frame();
        instances_.assign(frame_.insts, frame_.insts + frame_.inst_count);
        frame_.insts = instances_.data();
    }

    const dia_frame& at(double seconds) {
        const dia_inst* resting = canvas_.frame().insts;
        const float dy = 6 * float(std::sin(seconds * 3));
        for (size_t i = 0; i < instances_.size(); i++)
            instances_[i].rect[1] = resting[i].rect[1] + dy;
        return frame_;
    }

private:
    Canvas canvas_;
    dia_frame frame_;
    std::vector<dia_inst> instances_;
};

double seconds() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

// Time that this thread has really been running, without what other programs took in between.
double thread_microseconds() {
    static const double ticks_per_second = [] {
        const double start = seconds();
        const uint64_t ticks = __rdtsc();
        Sleep(100);
        return double(__rdtsc() - ticks) / (seconds() - start);
    }();
    ULONG64 ticks = 0;
    QueryThreadCycleTime(GetCurrentThread(), &ticks);
    return double(ticks) * 1e6 / ticks_per_second;
}

// Percentile
double at(std::vector<double> values, double part) {
    std::ranges::sort(values);
    return values.empty() ? 0 : values[std::min(values.size() - 1, size_t(double(values.size()) * part))];
}

void wait_for_frame(dia_gpu* gpu) {
    if (void* event = dia_gpu_frame_event(gpu))
        WaitForSingleObject(event, 1000);
    HiddenWindow::handle_messages();
}

int speed(std::optional<uint32_t> adapter) {
    HiddenWindow window(WIDTH, HEIGHT);
    const Gpu gpu = make_gpu(adapter, window.handle(), WIDTH, HEIGHT);
    auto render = [&](const dia_frame& frame) {
        const double before = thread_microseconds();
        dia_gpu_render(gpu.get(), &frame);
        return thread_microseconds() - before;
    };
    auto run = [&](const char* name, auto&& frame_at) {
        constexpr int FRAMES = 300, WARM_UP = 60;
        dia_gpu_info info{};
        size_t instances = 0;
        // Clearing one pixel and presenting it is what Direct3D and Windows take for any frame. It depends a lot on what
        // else the PC is doing, so such frames are measured in between.
        const dia_frame empty{ .width = WIDTH, .height = HEIGHT, .clear = { 1, 1, 1, 1 }, .damage = { 0, 0, 1, 1 } };
        std::vector<double> cpu, cpu_empty, graphics;
        for (int i = 0; i < FRAMES; i++) {
            wait_for_frame(gpu.get());
            const double time = render(frame_at(seconds()));
            wait_for_frame(gpu.get());
            const double time_empty = render(empty);
            if (i >= WARM_UP) {
                cpu.push_back(time);
                cpu_empty.push_back(time_empty);
            }
        }
        // Separately, because the queries cost CPU time as well.
        dia_gpu_measure(gpu.get(), true);
        const double start = seconds();
        for (int i = 0; i < FRAMES; i++) {
            wait_for_frame(gpu.get());
            const dia_frame& frame = frame_at(seconds());
            dia_gpu_render(gpu.get(), &frame);
            dia_gpu_get_info(gpu.get(), &info);
            instances = frame.inst_count;
            if (i >= WARM_UP)
                graphics.push_back(info.gpu_ms);
        }
        dia_gpu_measure(gpu.get(), false);
        std::printf("%-24s %6zu instances %3u draws   CPU best %4.0f us, median %4.0f us (empty frame %4.0f, %4.0f)   "
                    "GPU median %6.3f ms, 99%% %6.3f ms   %.0f frames/s\n",
                    name, instances, info.draw_calls, at(cpu, 0.05), at(cpu, 0.5), at(cpu_empty, 0.05), at(cpu_empty, 0.5),
                    at(graphics, 0.5), at(graphics, 0.99), FRAMES / (seconds() - start));
        std::fflush(stdout);
    };

    dia_gpu_info info;
    dia_gpu_get_info(gpu.get(), &info);
    std::printf("%s, %u x %u\n", info.adapter, WIDTH, HEIGHT);
    Cards cards(*dia_gpu_platform(gpu.get()));
    run("cards, all moving", [&](double time) -> const dia_frame& { return cards.at(time); });
    dia_frame small;
    run("cards, one area changes", [&](double time) -> const dia_frame& {
        small = cards.at(0);
        const float area[] = { 800 + 100 * float(std::sin(time)), 600, 250, 40 };
        std::ranges::copy(area, small.damage);
        return small;
    });
    for (const Scene& scene : scenes()) {
        const std::string name = scene.name;
        if (name != "screen" && name != "filters" && name != "backdrops")
            continue;
        const float scale = std::min(WIDTH / scene.width, HEIGHT / scene.height);
        Canvas canvas(*dia_gpu_platform(gpu.get()), scene.width, scene.height, scale, scene.background);
        scene.draw(canvas);
        const dia_frame frame = canvas.frame();
        run(scene.name, [&](double) -> const dia_frame& { return frame; });
    }
    return 0;
}

int memory(std::optional<uint32_t> adapter) {
    double last = megabytes();
    std::printf("%-44s %6.1f MB\n", "empty process", last);
    auto step = [&](const char* name) {
        const double now = megabytes();
        std::printf("%-44s %6.1f MB  %+5.1f\n", name, now, now - last);
        last = now;
    };
    HiddenWindow window(WIDTH, HEIGHT);
    step("a window");
    const Gpu gpu = make_gpu(adapter, window.handle(), WIDTH, HEIGHT);
    step("dia_gpu_create, driver loaded");
    const dia_platform& platform = *dia_gpu_platform(gpu.get());
    {
        dia_frame empty{ WIDTH, HEIGHT, { 1, 1, 1, 1 } };
        for (int i = 0; i < 10; i++) {
            dia_gpu_render(gpu.get(), &empty);
            wait_for_frame(gpu.get());
        }
        step("empty frames");
    }
    {
        Canvas text(platform, WIDTH, HEIGHT, 1);
        text.text(10, 10, "The quick brown fox jumps over the lazy dog", { .size = 14 });
        const dia_frame frame = text.frame();
        dia_gpu_render(gpu.get(), &frame);
        wait_for_frame(gpu.get());
        step("a line of text");
    }
    {
        const Scene& scene = scenes().back();
        for (int i = 0; i < 20; i++) {
            Canvas screen(platform, scene.width, scene.height, 2, scene.background);
            scene.draw(screen);
            const dia_frame frame = screen.frame();
            dia_gpu_render(gpu.get(), &frame);
            wait_for_frame(gpu.get());
        }
        step("a realistic screen");
    }
    {
        Cards cards(platform);
        for (int i = 0; i < 20; i++) {
            dia_gpu_render(gpu.get(), &cards.at(i));
            wait_for_frame(gpu.get());
        }
        step("300 cards");
    }
    step("their data given back");
    dia_gpu_trim(gpu.get());
    step("dia_gpu_trim");
    Sleep(1000);
    step("a second later");
    dia_gpu_info info;
    dia_gpu_get_info(gpu.get(), &info);
    std::printf("%s. Textures: atlas %.1f MB, layers %.1f MB\n", info.adapter, double(info.atlas_bytes) / (1 << 20), double(info.layer_bytes) / (1 << 20));
    return 0;
}

int animate(double duration) {
    HiddenWindow window(WIDTH, HEIGHT);
    const Gpu gpu = make_gpu(std::nullopt, window.handle(), WIDTH, HEIGHT);
    const dia_platform& platform = *dia_gpu_platform(gpu.get());
    const uint32_t generation = platform.atlas_generation(platform.self);
    const double start = seconds();
    double next_report = 1, waiting = 0, rendering = 0;
    uint32_t frames = 0, reported = 0;
    while (seconds() - start < duration) {
        const double before_wait = seconds();
        wait_for_frame(gpu.get());
        waiting += seconds() - before_wait;
        const float time = float(seconds() - start);
        platform.begin_frame(platform.self);
        // Text that counts, a chart that is a new mask in every frame, and a layer that changes its size.
        Canvas canvas(platform, WIDTH, HEIGHT, 1);
        canvas.text(20, 20, "Frame " + std::to_string(frames), { .size = 40, .features = TABULAR });
        std::vector<Point> chart{ { 20, 400 } };
        for (int x = 0; x <= 60; x++)
            chart.push_back({ 20 + float(x) * 10, 250 + 80 * std::sin(float(x) * 0.2f + time * 2) });
        chart.push_back({ 620, 400 });
        canvas.path(chart, rgb(0x3b82f6));
        const float size = 200 + 100 * std::sin(time);
        canvas.push_layer({ 700, 100, size, size }, { .opacity = 0.5f, .filters = { blur(8) } });
        canvas.box({ 700, 100, size, size }, { .fill = rgb(0xef4444), .radius = 20 });
        canvas.pop();
        const dia_frame frame = canvas.frame();
        const double before_render = seconds();
        dia_gpu_render(gpu.get(), &frame);
        rendering += seconds() - before_render;
        frames++;
        if (seconds() - start >= next_report) {
            dia_gpu_info info;
            dia_gpu_get_info(gpu.get(), &info);
            DWORD handles = 0;
            GetProcessHandleCount(GetCurrentProcess(), &handles);
            std::printf("%3.0f s %6u frames  %6.1f MB  %lu handles  atlas %.1f MB, cleaned %u times  layers %.1f MB  waiting %4.1f ms, rendering %4.2f ms\n",
                        next_report, frames, megabytes(), handles, double(info.atlas_bytes) / (1 << 20),
                        platform.atlas_generation(platform.self) - generation, double(info.layer_bytes) / (1 << 20),
                        waiting * 1e3 / (frames - reported), rendering * 1e3 / (frames - reported));
            std::fflush(stdout);
            next_report += duration >= 20 ? 10 : 1;
            waiting = rendering = 0;
            reported = frames;
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "";
    const std::optional<uint32_t> number = argc > 2 ? std::optional(uint32_t(std::stoul(argv[2]))) : std::nullopt;
    if (what == "speed")
        return speed(number);
    if (what == "memory")
        return memory(number);
    if (what == "animate")
        return animate(number.value_or(60));
    std::puts("dia_win_bench speed [adapter] | memory [adapter] | animate [seconds]");
    return 1;
}
