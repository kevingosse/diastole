#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

namespace test {

struct Bitmap {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;          // not premultiplied

    uint8_t* at(uint32_t x, uint32_t y) { return rgba.data() + (size_t(y) * width + x) * 4; }
    const uint8_t* at(uint32_t x, uint32_t y) const { return rgba.data() + (size_t(y) * width + x) * 4; }
};

Bitmap make_bitmap(uint32_t width, uint32_t height);
Bitmap read_png(const std::filesystem::path& path);                 // width 0 if it can't be read
bool write_png(const std::filesystem::path& path, const Bitmap& bitmap);
std::vector<uint8_t> encode_png(const Bitmap& bitmap);

}  // namespace test
