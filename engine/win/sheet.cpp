#include "sheet.h"

#include <cfloat>
#include <cmath>
#include <iterator>

namespace dia {
namespace {

// Nothing is further away than this, so that coordinates always fit.
constexpr double FAR_AWAY = 1 << 20;

// The matrix maps (x, y, 1) to (x', y', 1) * w. Points with w <= 0 are behind the viewer.
Area project(const double (&m)[9], Area area) {
    if (area.empty())
        return {};
    struct Corner { double x, y, w; };
    const auto corner = [&](double x, double y) {
        return Corner{ m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5], m[6] * x + m[7] * y + m[8] };
    };
    const Corner corners[] = { corner(area.left, area.top), corner(area.right, area.top), corner(area.right, area.bottom),
                               corner(area.left, area.bottom) };
    double nearest = 0;                         // what is closer to the viewer than this counts as behind
    for (const Corner& c : corners)
        nearest = std::max(nearest, std::abs(c.w) * 1e-6);

    double left = DBL_MAX, top = DBL_MAX, right = -DBL_MAX, bottom = -DBL_MAX;
    const auto add = [&](double x, double y, double w) {
        left = std::min(left, x / w);
        right = std::max(right, x / w);
        top = std::min(top, y / w);
        bottom = std::max(bottom, y / w);
    };
    for (size_t i = 0; i < std::size(corners); i++) {
        const Corner &from = corners[i], &to = corners[(i + 1) % std::size(corners)];
        if (from.w > nearest)
            add(from.x, from.y, from.w);
        if ((from.w > nearest) != (to.w > nearest)) {
            const double t = (nearest - from.w) / (to.w - from.w);
            add(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, nearest);
        }
    }
    if (!(left < right && top < bottom))
        return {};
    const auto pixel = [](double value) { return int32_t(std::clamp(value, -FAR_AWAY, FAR_AWAY)); };
    return { pixel(std::floor(left)), pixel(std::floor(top)), pixel(std::ceil(right)), pixel(std::ceil(bottom)) };
}

}  // namespace

Sheet::Sheet(const dia_filter& filter) {
    std::copy_n(filter.m, 9, to_sheet_);
    const double (&m)[9] = to_sheet_;
    const double inverse[] = {
        m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
        m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
        m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3] };
    const double determinant = m[0] * inverse[0] + m[1] * inverse[3] + m[2] * inverse[6];
    for (size_t i = 0; i < std::size(inverse); i++)
        to_screen_[i] = determinant != 0 ? inverse[i] / determinant : 0;
}

Area Sheet::on_screen(Area on_sheet) const { return project(to_screen_, on_sheet); }

Area Sheet::on_sheet(Area on_screen) const { return project(to_sheet_, on_screen); }

int32_t Sheet::magnification(Area on_screen) const {
    // One step on the sheet moves the point x, y on the screen by (m[0] - x m[6]) * q, (m[3] - y m[6]) * q, and by the same with
    // the second column when it goes down. q is what the other matrix gives for x, y: large where the sheet is close.
    const double (&m)[9] = to_screen_;
    double step = 0, q = 0;
    for (const double x : { on_screen.left, on_screen.right }) {
        for (const double y : { on_screen.top, on_screen.bottom }) {
            step = std::max({ step, std::abs(m[0] - x * m[6]) + std::abs(m[1] - x * m[7]),
                              std::abs(m[3] - y * m[6]) + std::abs(m[4] - y * m[7]) });
            q = std::max(q, to_sheet_[6] * x + to_sheet_[7] * y + to_sheet_[8]);
        }
    }
    return int32_t(std::min(std::ceil(step * q), FAR_AWAY));
}

}  // namespace dia
