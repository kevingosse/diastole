// Draws frames with random numbers in the wrong places, and calls the functions for fonts, glyphs, masks and images with
// nonsense. Nothing may crash, fail or hang, whatever a UI makes the core calculate. Only in software: a shader that never
// ends makes Windows reset the graphics card, for all apps.
//
//   dia_win_fuzz [first seed] [frames]
#include "make_gpu.h"
#include "scenes.h"
#include <windows.h>
#include <crtdbg.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <random>
#include <thread>

using namespace test;

namespace {

constexpr uint32_t WIDTH = 560, HEIGHT = 400;
constexpr auto TOO_LONG = std::chrono::seconds(20);

std::optional<uint32_t> software_adapter() {
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return {};
    for (uint32_t i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; i++) {
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            return i;
    }
    return {};
}

constexpr float ODD_NUMBERS[] = { NAN, INFINITY, -INFINITY, 0, -1, 0.5f, 1e5f, 1e9f, -1e9f, 1e30f, 1e-30f };

float odd_number(std::minstd_rand& random) { return ODD_NUMBERS[random() % std::size(ODD_NUMBERS)]; }

// A copy of a frame that can be changed
class LooseFrame {
public:
    explicit LooseFrame(const dia_frame& frame)
        : frame_(frame), insts_(frame.insts, frame.insts + frame.inst_count), xforms_(frame.xforms, frame.xforms + frame.xform_count),
          clips_(frame.clips, frame.clips + frame.clip_count), paints_(frame.paints, frame.paints + frame.paint_count),
          stops_(frame.stops, frame.stops + frame.stop_count), points_(frame.points, frame.points + 2 * frame.point_count),
          cmds_(frame.cmds, frame.cmds + frame.cmd_count), filters_(frame.filters, frame.filters + frame.filter_count) {}

    void break_something(std::minstd_rand& random) {
        const std::span<uint32_t> arrays[] = { words(insts_), words(xforms_), words(clips_), words(paints_), words(stops_),
                                               words(points_), words(cmds_), words(filters_) };
        const std::span<uint32_t> array = arrays[random() % std::size(arrays)];
        if (array.empty())
            return;
        uint32_t& word = array[random() % array.size()];
        switch (random() % 5) {
            case 0: word = std::bit_cast<uint32_t>(odd_number(random)); break;
            case 1: word = random() % 8; break;
            case 2: word = UINT32_MAX - random() % 3; break;
            case 3: word = random() ^ random() << 16; break;
            case 4: word ^= 1u << random() % 32; break;
        }
    }

    dia_frame frame(const float (&damage)[4]) const {
        dia_frame result = frame_;
        result.insts = insts_.data();
        result.xforms = xforms_.data();
        result.clips = clips_.data();
        result.paints = paints_.data();
        result.stops = stops_.data();
        result.points = points_.data();
        result.cmds = cmds_.data();
        result.filters = filters_.data();
        std::copy(std::begin(damage), std::end(damage), result.damage);
        return result;
    }

private:
    template <typename T> static std::span<uint32_t> words(std::vector<T>& items) {
        return { reinterpret_cast<uint32_t*>(items.data()), items.size() * sizeof(T) / sizeof(uint32_t) };
    }

    dia_frame frame_;
    std::vector<dia_inst> insts_;
    std::vector<dia_xform> xforms_;
    std::vector<dia_clip> clips_;
    std::vector<dia_paint> paints_;
    std::vector<dia_stop> stops_;
    std::vector<float> points_;
    std::vector<dia_cmd> cmds_;
    std::vector<dia_filter> filters_;
};

void call_with_nonsense(const dia_platform& p, std::minstd_rand& random) {
    const auto bytes = [&](size_t most) {
        std::vector<uint8_t> result(random() % most);
        const bool readable = random() % 2 != 0;
        for (uint8_t& byte : result)
            byte = uint8_t(readable ? ' ' + random() % 95 : random() >> 8);
        return result;
    };
    const auto number = [&](float most) { return random() % 3 == 0 ? odd_number(random) : float(random() % 1000) / 1000 * most; };
    static const std::vector<uint8_t> PICTURE = encode_png(make_bitmap(40, 30));

    const std::vector<uint8_t> families = bytes(60), text = bytes(300);
    const uint32_t font = random() % 4 == 0 ? random() : p.font(p.self, families.data(), families.size(), number(1000), number(200), random() % 2);
    dia_font_metrics metrics;
    p.font_metrics(p.self, font, &metrics);
    std::vector<dia_glyph> glyphs(random() % 400);
    const size_t count = p.shape(p.self, font, number(300), random(), text.data(), text.size(), glyphs.data(), glyphs.size());
    dia_slot slot;
    for (size_t i = 0; i < count && count <= glyphs.size() && i < 5; i++)
        p.glyph_slot(p.self, glyphs[i].font, glyphs[i].id, number(300), random() % 6, &slot);
    p.glyph_slot(p.self, font, random() % 70000, number(300), random(), &slot);
    std::vector<uint8_t> verbs(random() % 300);
    std::vector<float> points(random() % 600);
    size_t point_count = 0;
    p.glyph_outline(p.self, font, random() % 70000, verbs.data(), verbs.size(), points.data(), points.size() / 2, &point_count);

    const std::vector<uint8_t> coverage = bytes(20000);
    const uint32_t width = random() % 5000, height = random() % 4 == 0 ? random() : uint32_t(coverage.size()) / std::max(width, 1u);
    p.mask_slot(p.self, width, height, coverage.data(), coverage.size(), &slot, random() % 2);
    std::vector<dia_piece> pieces(random() % 200);
    for (dia_piece& piece : pieces) {
        piece = { number(300), number(300), number(1), number(1), number(100), number(20), number(5), number(5) };
        piece.ends = random() % 4 == 0 ? random() : random() % 6 | random() % 6 << 8;
    }
    p.line_slot(p.self, random() % 600, random() % 4 == 0 ? random() : random() % 600, pieces.data(), pieces.size(), &slot, random() % 2);

    std::vector<uint8_t> picture = random() % 4 == 0 ? bytes(500) : PICTURE;
    for (uint32_t i = random() % 4; i > 0 && !picture.empty(); i--)
        picture[random() % picture.size()] = uint8_t(random());
    uint32_t w = 0, h = 0;
    const uint32_t image = p.image(p.self, picture.data(), random() % 4 == 0 ? picture.size() / 2 : picture.size(), &w, &h);
    p.image_free(p.self, random() % 4 == 0 ? random() : image);
}

}  // namespace

int main(int argc, char** argv) {
    // Failed checks of the Debug build go to the console, not to a message box.
    for ([[maybe_unused]] const int kind : { _CRT_ASSERT, _CRT_ERROR }) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
    const uint32_t first = argc > 1 ? uint32_t(std::atoi(argv[1])) : 1, frames = argc > 2 ? uint32_t(std::atoi(argv[2])) : 400;
    const std::optional<uint32_t> adapter = software_adapter();
    if (!adapter) {
        std::puts("Windows' software renderer is missing");
        return 1;
    }
    const Gpu gpu = make_gpu(adapter, nullptr, WIDTH, HEIGHT);
    const dia_platform& platform = *dia_gpu_platform(gpu.get());

    using Clock = std::chrono::steady_clock;
    std::atomic<Clock::time_point> started = Clock::now();
    std::atomic<uint32_t> seed = first;
    std::jthread watch([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if (Clock::now() - started.load() > TOO_LONG) {
                std::printf("seed %u never ends\n", seed.load());
                std::fflush(stdout);
                std::_Exit(1);
            }
        }
    });

    int failures = 0;
    std::vector<uint8_t> pixels(size_t(WIDTH) * HEIGHT * 4);
    for (; seed < first + frames; seed++) {
        started = Clock::now();
        std::minstd_rand random(seed);
        const Scene& scene = scenes()[random() % scenes().size()];
        platform.begin_frame(platform.self);
        call_with_nonsense(platform, random);
        Canvas canvas(platform, WIDTH, HEIGHT, 1, scene.background);
        scene.draw(canvas);
        LooseFrame loose(canvas.frame());
        for (uint32_t i = 0, count = 1 + random() % 30; i < count; i++)
            loose.break_something(random);
        const float part[4] = { float(random() % WIDTH), float(random() % HEIGHT), float(random() % WIDTH), float(random() % HEIGHT) };
        const float everything[4] = {};
        const dia_frame frame = loose.frame(random() % 3 == 0 ? part : everything);
        if (dia_gpu_render(gpu.get(), &frame) != DIA_GPU_DRAWN || !dia_gpu_read_pixels(gpu.get(), pixels.data())) {
            std::printf("seed %u (%s) isn't drawn\n", seed.load(), scene.name);
            failures++;
        }
    }
    if (failures == 0)
        std::puts("All passed");
    return failures != 0;
}
