#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dia {

// A rectangle of whole pixels, up to but not including right and bottom.
struct Area {
    int32_t left = 0, top = 0, right = 0, bottom = 0;

    bool empty() const { return right <= left || bottom <= top; }
    int32_t width() const { return right - left; }
    int32_t height() const { return bottom - top; }
    bool operator==(const Area&) const = default;
};

inline Area intersect(Area a, Area b) {
    Area both{ std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom) };
    return both.empty() ? Area{} : both;
}

// The smallest area around both.
inline Area unite(Area a, Area b) {
    if (a.empty() || b.empty())
        return a.empty() ? b : a;
    return { std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom) };
}

inline Area grow(Area a, int32_t by) {
    return a.empty() ? Area{} : Area{ a.left - by, a.top - by, a.right + by, a.bottom + by };
}

// The smallest area around x, y, w, h. Whatever the numbers are, NaN and infinity included, the result is harmless.
inline Area cover(const float (&rect)[4]) {
    static constexpr float FAR_AWAY = 1 << 20;
    auto pixel = [](float value) { return value > -FAR_AWAY ? int32_t(std::min(value, FAR_AWAY)) : -int32_t(FAR_AWAY); };
    if (!(rect[2] > 0 && rect[3] > 0))
        return {};
    return { pixel(std::floor(rect[0])), pixel(std::floor(rect[1])),
             pixel(std::ceil(rect[0] + rect[2])), pixel(std::ceil(rect[1] + rect[3])) };
}

}  // namespace dia
