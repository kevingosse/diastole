// Draws every scene off screen and compares it with what Chromium made of the same scene.
//
//   dia_win_tests [--adapter n] [scene...]     compares, and writes the pictures to "pictures" next to the program
//   dia_win_tests html <folder>                writes the scenes as HTML, for capture.js
#include "make_gpu.h"
#include "scenes.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace test;
namespace fs = std::filesystem;

namespace {

bool draw(dia_gpu* gpu, const Scene& scene, float scale, Bitmap& out) {
    const dia_platform& platform = *dia_gpu_platform(gpu);
    const uint32_t width = uint32_t(scene.width * scale), height = uint32_t(scene.height * scale);
    dia_gpu_resize(gpu, width, height);
    for (int attempt = 0; attempt < 3; attempt++) {
        platform.begin_frame(platform.self);
        const uint32_t generation = platform.atlas_generation(platform.self);
        Canvas canvas(platform, scene.width, scene.height, scale, scene.background);
        scene.draw(canvas);
        const dia_frame frame = canvas.frame();
        if (platform.atlas_generation(platform.self) == generation && dia_gpu_render(gpu, &frame) == DIA_GPU_DRAWN) {
            out = make_bitmap(width, height);
            return dia_gpu_read_pixels(gpu, out.rgba.data()) != 0;
        }
    }
    return false;
}

struct Difference {
    double mean = 0;            // of all colour values, 0 to 255
    int max = 0;
    double visible = 0;         // percentage of pixels that differ by more than 16
};

Difference compare(const Bitmap& a, const Bitmap& b, Bitmap& picture) {
    Difference result;
    picture = make_bitmap(a.width, a.height);
    uint64_t sum = 0, visible = 0;
    for (size_t i = 0; i < a.rgba.size(); i += 4) {
        int worst = 0;
        for (size_t c = 0; c < 3; c++) {
            const int difference = std::abs(a.rgba[i + c] - b.rgba[i + c]);
            sum += uint64_t(difference);
            worst = std::max(worst, difference);
            picture.rgba[i + c] = uint8_t(255 - std::min(difference * 8, 255));
        }
        picture.rgba[i + 3] = 255;
        result.max = std::max(result.max, worst);
        visible += worst > 16;
    }
    const double pixels = double(a.rgba.size()) / 4;
    result.mean = double(sum) / pixels / 3;
    result.visible = double(visible) * 100 / pixels;
    return result;
}

int write_html(dia_gpu* gpu, const fs::path& folder) {
    fs::create_directories(folder);
    std::ofstream list(folder / "scenes.json");
    list << "[";
    for (const Scene& scene : scenes()) {
        Canvas canvas(*dia_gpu_platform(gpu), scene.width, scene.height, 1, scene.background);
        scene.draw(canvas);
        std::ofstream(folder / (std::string(scene.name) + ".html"), std::ios::binary) << canvas.html();
        list << (&scene == scenes().data() ? "" : ",") << "\n{\"name\":\"" << scene.name << "\",\"width\":" << scene.width
             << ",\"height\":" << scene.height << "}";
    }
    list << "\n]\n";
    return list.good() ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> arguments(argv + 1, argv + argc);
    std::optional<uint32_t> adapter;
    if (arguments.size() >= 2 && arguments[0] == "--adapter") {
        adapter = uint32_t(std::stoul(arguments[1]));
        arguments.erase(arguments.begin(), arguments.begin() + 2);
    }
    const Gpu gpu = make_gpu(adapter, nullptr, 64, 64);
    if (arguments.size() == 2 && arguments[0] == "html")
        return write_html(gpu.get(), arguments[1]);

    dia_gpu_info info;
    dia_gpu_get_info(gpu.get(), &info);
    std::printf("%s\n%-16s %6s %8s %5s %9s\n", info.adapter, "scene", "scale", "mean", "max", "visible");
    const fs::path references = DIA_REFERENCE_FOLDER, pictures = fs::path(argv[0]).parent_path() / "pictures";
    fs::create_directories(pictures);
    int failures = 0;
    for (const Scene& scene : scenes()) {
        if (!arguments.empty() && std::ranges::find(arguments, scene.name) == arguments.end())
            continue;
        for (const int scale : { 1, 2 }) {
            const std::string name = std::string(scene.name) + "@" + std::to_string(scale) + "x";
            Bitmap picture, difference;
            if (!draw(gpu.get(), scene, float(scale), picture)) {
                std::printf("%-16s %5dx  not drawn\n", scene.name, scale);
                failures++;
                continue;
            }
            write_png(pictures / (name + ".png"), picture);
            const Bitmap reference = read_png(references / (name + ".png"));
            if (reference.width != picture.width || reference.height != picture.height) {
                std::printf("%-16s %5dx  no reference of this size\n", scene.name, scale);
                failures++;
                continue;
            }
            const Difference d = compare(picture, reference, difference);
            write_png(pictures / (name + "_difference.png"), difference);
            const bool close = d.mean <= scene.mean && d.visible <= scene.visible;
            std::printf("%-16s %5dx %8.3f %5d %8.2f%%%s\n", scene.name, scale, d.mean, d.max, d.visible, close ? "" : "  too far off");
            failures += !close;
        }
    }
    std::printf(failures ? "%d failed\n" : "All passed\n", failures);
    return failures ? 1 : 0;
}
