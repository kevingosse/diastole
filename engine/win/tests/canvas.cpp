#include "canvas.h"
#include <windows.h>
#include <wincrypt.h>
#include <DirectXPackedVector.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <format>
#include <numbers>
#include <utility>

namespace test {
namespace {

constexpr float DEGREE = std::numbers::pi_v<float> / 180;
constexpr uint32_t IDENTITY = 1;            // number of the transform that changes nothing

using Contours = std::vector<std::vector<Point>>;

// ---------------------------------------------------------------------------------------------- numbers

void to_half(const float* from, uint16_t* to, int count) {
    for (int i = 0; i < count; i++)
        to[i] = DirectX::PackedVector::XMConvertFloatToHalf(from[i]);
}

Point apply(const dia_xform& t, Point p) {
    return { t.m[0] * p.x + t.m[2] * p.y + t.m[4], t.m[1] * p.x + t.m[3] * p.y + t.m[5] };
}

// First inner, then outer.
dia_xform combine(const dia_xform& outer, const Matrix& inner) {
    const Point x{ outer.m[0] * inner.a + outer.m[2] * inner.b, outer.m[1] * inner.a + outer.m[3] * inner.b };
    const Point y{ outer.m[0] * inner.c + outer.m[2] * inner.d, outer.m[1] * inner.c + outer.m[3] * inner.d };
    const Point origin = apply(outer, { inner.e, inner.f });
    return { { x.x, x.y, y.x, y.y, origin.x, origin.y } };
}

void invert(const dia_xform& t, float (&inverse)[6]) {
    const auto& m = t.m;
    const float s = 1 / (m[0] * m[3] - m[1] * m[2]);
    const float result[6] = { m[3] * s, -m[1] * s, -m[2] * s, m[0] * s, (m[2] * m[5] - m[3] * m[4]) * s,
                              (m[1] * m[4] - m[0] * m[5]) * s };
    std::ranges::copy(result, inverse);
}

float to_linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

// Oklab instead of red, green and blue.
Color to_oklab(Color c) {
    const float r = to_linear(c.r), g = to_linear(c.g), b = to_linear(c.b);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return { 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s, 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
             0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s, c.a };
}

// Where the points of a tilted sheet are on screen: (x, y, 1) becomes (x', y', 1) * w.
using View = std::array<std::array<double, 3>, 3>;

View view_of(const Tilt& tilt, const Rect& sheet) {
    using Rows = std::array<std::array<double, 4>, 4>;
    const auto times = [](const Rows& a, const Rows& b) {
        Rows product{};
        for (size_t row = 0; row < 4; row++)
            for (size_t column = 0; column < 4; column++)
                for (size_t i = 0; i < 4; i++)
                    product[row][column] += a[row][i] * b[i][column];
        return product;
    };
    const auto move = [](double x, double y, double z) { return Rows{ { { 1, 0, 0, x }, { 0, 1, 0, y }, { 0, 0, 1, z }, { 0, 0, 0, 1 } } }; };
    const double sx = std::sin(tilt.x * DEGREE), cx = std::cos(tilt.x * DEGREE), sy = std::sin(tilt.y * DEGREE),
                 cy = std::cos(tilt.y * DEGREE), sz = std::sin(tilt.z * DEGREE), cz = std::cos(tilt.z * DEGREE);
    const double middle_x = sheet.x + sheet.w / 2, middle_y = sheet.y + sheet.h / 2;
    Rows m = move(middle_x, middle_y, 0);
    m = times(m, { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, -1.0 / tilt.perspective, 1 } } });
    m = times(m, { { { 1, 0, 0, 0 }, { 0, cx, -sx, 0 }, { 0, sx, cx, 0 }, { 0, 0, 0, 1 } } });
    m = times(m, { { { cy, 0, sy, 0 }, { 0, 1, 0, 0 }, { -sy, 0, cy, 0 }, { 0, 0, 0, 1 } } });
    m = times(m, { { { cz, -sz, 0, 0 }, { sz, cz, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } } });
    m = times(times(m, move(0, 0, tilt.closer)), move(-middle_x, -middle_y, 0));
    // z is 0 everywhere on the sheet, and doesn't matter on screen.
    View view;
    for (size_t row = 0; row < 3; row++)
        view[row] = { m[row < 2 ? row : 3][0], m[row < 2 ? row : 3][1], m[row < 2 ? row : 3][3] };
    return view;
}

View inverse(const View& m) {
    const auto minor = [&](size_t row, size_t column) {
        const size_t r1 = (row + 1) % 3, r2 = (row + 2) % 3, c1 = (column + 1) % 3, c2 = (column + 2) % 3;
        return m[r1][c1] * m[r2][c2] - m[r1][c2] * m[r2][c1];
    };
    const double determinant = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
    View result;
    for (size_t row = 0; row < 3; row++)
        for (size_t column = 0; column < 3; column++)
            result[row][column] = minor(column, row) / determinant;
    return result;
}

// Where a point of the sheet appears. Nothing if it's behind the viewer.
std::optional<Point> project(const View& view, Point p) {
    const auto row = [&](size_t i) { return view[i][0] * p.x + view[i][1] * p.y + view[i][2]; };
    if (row(2) <= 0)
        return {};
    return Point{ float(row(0) / row(2)), float(row(1) / row(2)) };
}

// The bounds of a rectangle on screen. Nothing if some of it is behind the viewer.
std::optional<Rect> project(const View& view, const Rect& r) {
    float left = FLT_MAX, top = FLT_MAX, right = -FLT_MAX, bottom = -FLT_MAX;
    for (const Point corner : { Point{ r.x, r.y }, { r.x + r.w, r.y }, { r.x, r.y + r.h }, { r.x + r.w, r.y + r.h } }) {
        const std::optional<Point> on_screen = project(view, corner);
        if (!on_screen)
            return {};
        left = std::min(left, on_screen->x);
        right = std::max(right, on_screen->x);
        top = std::min(top, on_screen->y);
        bottom = std::max(bottom, on_screen->y);
    }
    return Rect{ left, top, right - left, bottom - top };
}

// Chromium draws a tilted layer larger when it's magnified, by a whole number: how large a pixel in its top left corner
// becomes, rounded. The limit are five of its tiles of 254 device pixels, across or down.
float raster_scale(const View& view, const Rect& sheet, float device_scale) {
    const Rect pixel = project(view, Rect{ sheet.x, sheet.y, 1, 1 }).value_or(Rect{});
    const float most = 5 * 254 / (std::max(sheet.w, sheet.h) * device_scale);
    return std::max(std::round(std::min(std::max(pixel.w, pixel.h), most)), 1.0f);
}

// CSS makes all radii smaller by the same factor when two of them don't fit on a side.
Radii fit(const Rect& rect, Radii r) {
    float factor = 1;
    auto limit = [&](float length, float sum) { factor = sum > length ? std::min(factor, length / sum) : factor; };
    limit(rect.w, r.x[0] + r.x[1]);
    limit(rect.w, r.x[2] + r.x[3]);
    limit(rect.h, r.y[1] + r.y[2]);
    limit(rect.h, r.y[3] + r.y[0]);
    for (int i = 0; i < 4; i++) {
        r.x[i] *= factor;
        r.y[i] *= factor;
    }
    return r;
}

// Moves each side of a box inwards by a part of its border's width.
void shrink(Rect& rect, Radii& r, const std::array<Side, 4>& sides, float part) {
    const float top = sides[0].width * part, right = sides[1].width * part, bottom = sides[2].width * part, left = sides[3].width * part;
    rect = { rect.x + left, rect.y + top, rect.w - left - right, rect.h - top - bottom };
    const float across[] = { left, right, right, left }, down[] = { top, top, bottom, bottom };
    for (int i = 0; i < 4; i++) {
        r.x[i] = std::max(r.x[i] - across[i], 0.0f);
        r.y[i] = std::max(r.y[i] - down[i], 0.0f);
    }
}

// ---------------------------------------------------------------------------------------------- paths

struct Coverage {
    int32_t left = 0, top = 0;
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> values;
};

// Many lines per pixel, each covered exactly. Slow, and independent of what the library does.
Coverage rasterize(const Contours& contours) {
    constexpr int LINES = 32;
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
    for (const auto& contour : contours) {
        for (const Point& p : contour) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
    }
    Coverage result;
    if (left >= right)
        return result;
    result.left = int32_t(std::floor(left));
    result.top = int32_t(std::floor(top));
    result.width = uint32_t(int32_t(std::ceil(right)) - result.left);
    result.height = uint32_t(int32_t(std::ceil(bottom)) - result.top);
    std::vector<float> row(result.width);
    std::vector<std::pair<float, int>> crossings;
    for (uint32_t y = 0; y < result.height; y++) {
        std::ranges::fill(row, 0.0f);
        for (int line = 0; line < LINES; line++) {
            const float at = float(result.top) + float(y) + (float(line) + 0.5f) / LINES;
            crossings.clear();
            for (const auto& contour : contours) {
                for (size_t i = 0; i < contour.size(); i++) {
                    const Point a = contour[i], b = contour[(i + 1) % contour.size()];
                    if ((a.y <= at) != (b.y <= at))
                        crossings.push_back({ a.x + (b.x - a.x) * (at - a.y) / (b.y - a.y) - float(result.left), a.y < b.y ? 1 : -1 });
                }
            }
            std::ranges::sort(crossings);
            int winding = 0;
            for (size_t i = 0; i + 1 < crossings.size(); i++) {
                winding += crossings[i].second;
                const float from = crossings[i].first, to = crossings[i + 1].first;
                for (uint32_t x = uint32_t(std::max(from, 0.0f)); winding != 0 && x < result.width && float(x) < to; x++)
                    row[x] += std::max(0.0f, std::min(to, float(x + 1)) - std::max(from, float(x)));
            }
        }
        for (const float sum : row)
            result.values.push_back(uint8_t(std::min(sum / LINES, 1.0f) * 255 + 0.5f));
    }
    return result;
}

std::string svg_path(const std::vector<Point>& corners) {
    std::string result;
    for (const Point& p : corners)
        result += std::format("{}{} {}", result.empty() ? 'M' : 'L', p.x, p.y);
    return result + "Z";
}

// ---------------------------------------------------------------------------------------------- CSS

std::string css(Color c) {
    auto byte = [](float v) { return int(std::lround(v * 255)); };
    return std::format("rgba({},{},{},{})", byte(c.r), byte(c.g), byte(c.b), c.a);
}

std::string css(const Radii& r) {
    if (r.x == Radii().x && r.y == Radii().y)
        return {};
    return std::format("border-radius:{}px {}px {}px {}px/{}px {}px {}px {}px;", r.x[0], r.x[1], r.x[2], r.x[3], r.y[0], r.y[1],
                       r.y[2], r.y[3]);
}

std::string css(const Gradient& g) {
    std::string result = g.repeating ? "repeating-" : "";
    if (g.shape == Gradient::LINEAR)
        result += std::format("linear-gradient({}deg", g.angle);
    else if (g.shape == Gradient::RADIAL)
        result += std::format("radial-gradient({}px {}px at {}px {}px", g.radius.x, g.radius.y, g.center.x, g.center.y);
    else
        result += std::format("conic-gradient(from {}deg at {}px {}px", g.angle, g.center.x, g.center.y);
    if (g.oklab)
        result += " in oklab";
    for (const Stop& stop : g.stops)
        result += std::format(",{} {}%", css(stop.color), stop.at * 100);
    result += ")";
    return result;
}

std::string css_background(const Gradient& g) {
    std::string result = "background-image:" + css(g) + ";";
    if (g.tile.w > 0) {
        constexpr const char* REPEAT[] = { "repeat", "repeat-x", "no-repeat", "space" };
        result += std::format("background-size:{}px {}px;background-position:{}px {}px;background-repeat:{};", g.tile.w, g.tile.h,
                              g.tile.x, g.tile.y, REPEAT[g.repeat]);
    }
    return result;
}

std::string css(const std::vector<Filter>& filters) {
    std::string result;
    for (const Filter& filter : filters)
        result += filter.css + " ";
    return result;
}

std::string css(const Tilt& t) {
    return std::format("transform:perspective({}px) rotateX({}deg) rotateY({}deg) rotateZ({}deg) translateZ({}px);", t.perspective, t.x,
                       t.y, t.z, t.closer);
}

const char* css_blend(uint32_t blend) {
    constexpr const char* NAMES[] = { "normal", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn",
        "hard-light", "soft-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity", "plus-lighter" };
    return blend < std::size(NAMES) ? NAMES[blend] : "normal";      // DEST_IN and DEST_OUT have no name in CSS
}

std::string escape(std::string_view text) {
    std::string result;
    for (const char c : text) {
        if (c == '<')
            result += "&lt;";
        else if (c == '&')
            result += "&amp;";
        else
            result += c;
    }
    return result;
}

std::string data_url(const std::vector<uint8_t>& png) {
    DWORD length = 0;
    CryptBinaryToStringA(png.data(), DWORD(png.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &length);
    std::string text(length, '\0');
    CryptBinaryToStringA(png.data(), DWORD(png.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, text.data(), &length);
    text.resize(length);
    return "data:image/png;base64," + text;
}

Filter color_matrix(std::array<float, 20> matrix, std::string css) {
    Filter result{ {}, std::move(css) };
    result.values.kind = DIA_COLOR_MATRIX;
    std::ranges::copy(matrix, result.values.m);
    return result;
}

}  // namespace

Rect seen(const Rect& part, const Rect& sheet, const Tilt& tilt) { return project(view_of(tilt, sheet), part).value(); }

Matrix rotate(float degrees, float cx, float cy) {
    const float s = std::sin(degrees * DEGREE), c = std::cos(degrees * DEGREE);
    return { c, s, -s, c, cx - c * cx + s * cy, cy - s * cx - c * cy };
}

// ---------------------------------------------------------------------------------------------- filters

Filter blur(float radius) {
    Filter result{ {}, std::format("blur({}px)", radius) };
    result.values.kind = DIA_BLUR;
    result.values.sigma = radius;
    return result;
}

Filter drop_shadow(float dx, float dy, float blur, Color color) {
    Filter result{ {}, std::format("drop-shadow({}px {}px {}px {})", dx, dy, blur, css(color)) };
    // Unlike the blur of box-shadow, this one is the standard deviation itself.
    result.values = { DIA_DROP_SHADOW, blur, dx, dy, { color.r, color.g, color.b, color.a } };
    return result;
}

// These matrices are from the Filter Effects specification.
Filter grayscale(float amount) {
    const float s = 1 - amount;
    return color_matrix({ 0.2126f + 0.7874f * s, 0.7152f - 0.7152f * s, 0.0722f - 0.0722f * s, 0, 0,
                          0.2126f - 0.2126f * s, 0.7152f + 0.2848f * s, 0.0722f - 0.0722f * s, 0, 0,
                          0.2126f - 0.2126f * s, 0.7152f - 0.7152f * s, 0.0722f + 0.9278f * s, 0, 0, 0, 0, 0, 1, 0 },
                        std::format("grayscale({})", amount));
}

Filter sepia(float amount) {
    const float s = 1 - amount;
    return color_matrix({ 0.393f + 0.607f * s, 0.769f - 0.769f * s, 0.189f - 0.189f * s, 0, 0,
                          0.349f - 0.349f * s, 0.686f + 0.314f * s, 0.168f - 0.168f * s, 0, 0,
                          0.272f - 0.272f * s, 0.534f - 0.534f * s, 0.131f + 0.869f * s, 0, 0, 0, 0, 0, 1, 0 },
                        std::format("sepia({})", amount));
}

Filter saturate(float s) {
    return color_matrix({ 0.213f + 0.787f * s, 0.715f - 0.715f * s, 0.072f - 0.072f * s, 0, 0,
                          0.213f - 0.213f * s, 0.715f + 0.285f * s, 0.072f - 0.072f * s, 0, 0,
                          0.213f - 0.213f * s, 0.715f - 0.715f * s, 0.072f + 0.928f * s, 0, 0, 0, 0, 0, 1, 0 },
                        std::format("saturate({})", s));
}

Filter hue_rotate(float degrees) {
    const float s = std::sin(degrees * DEGREE), c = std::cos(degrees * DEGREE);
    return color_matrix({ 0.213f + c * 0.787f - s * 0.213f, 0.715f - c * 0.715f - s * 0.715f, 0.072f - c * 0.072f + s * 0.928f, 0, 0,
                          0.213f - c * 0.213f + s * 0.143f, 0.715f + c * 0.285f + s * 0.140f, 0.072f - c * 0.072f - s * 0.283f, 0, 0,
                          0.213f - c * 0.213f - s * 0.787f, 0.715f - c * 0.715f + s * 0.715f, 0.072f + c * 0.928f + s * 0.072f, 0, 0,
                          0, 0, 0, 1, 0 },
                        std::format("hue-rotate({}deg)", degrees));
}

Filter invert(float amount) {
    const float scale = 1 - 2 * amount;
    return color_matrix({ scale, 0, 0, 0, amount, 0, scale, 0, 0, amount, 0, 0, scale, 0, amount, 0, 0, 0, 1, 0 },
                        std::format("invert({})", amount));
}

Filter brightness(float amount) {
    return color_matrix({ amount, 0, 0, 0, 0, 0, amount, 0, 0, 0, 0, 0, amount, 0, 0, 0, 0, 0, 1, 0 },
                        std::format("brightness({})", amount));
}

Filter contrast(float amount) {
    const float offset = (1 - amount) / 2;
    return color_matrix({ amount, 0, 0, 0, offset, 0, amount, 0, 0, offset, 0, 0, amount, 0, offset, 0, 0, 0, 1, 0 },
                        std::format("contrast({})", amount));
}

// ---------------------------------------------------------------------------------------------- the frame

Canvas::Canvas(const dia_platform& platform, float width, float height, float scale, Color background)
    : platform_(platform), width_(width), height_(height), scale_(scale), background_(background) {
    xforms_ = { { { scale, 0, 0, scale, 0, 0 } }, { { 1, 0, 0, 1, 0, 0 } } };
    clips_.resize(1);
    paints_.resize(1);
    platform_.begin_frame(platform_.self);
}

Canvas::~Canvas() {
    for (const uint32_t texture : textures_)
        platform_.image_free(platform_.self, texture);
}

dia_frame Canvas::frame() const {
    dia_frame frame{};
    frame.width = uint32_t(width_ * scale_);
    frame.height = uint32_t(height_ * scale_);
    const float clear[] = { background_.r, background_.g, background_.b, background_.a };
    std::ranges::copy(clear, frame.clear);
    frame.insts = insts_.data();
    frame.inst_count = insts_.size();
    frame.xforms = xforms_.data();
    frame.xform_count = xforms_.size();
    frame.clips = clips_.data();
    frame.clip_count = clips_.size();
    frame.paints = paints_.data();
    frame.paint_count = paints_.size();
    frame.stops = stops_.data();
    frame.stop_count = stops_.size();
    frame.points = points_.empty() ? nullptr : &points_[0].x;
    frame.point_count = points_.size();
    frame.cmds = cmds_.data();
    frame.cmd_count = cmds_.size();
    frame.filters = filters_.data();
    frame.filter_count = filters_.size();
    return frame;
}

std::string Canvas::html() const {
    return std::format("<!doctype html><meta charset=utf-8><style>html,body{{margin:0;overflow:hidden;background:{}}}"
                       "div,img,svg{{position:absolute;box-sizing:border-box;background-origin:border-box}}</style>\n{}",
                       css(background_), html_);
}

dia_inst& Canvas::add(uint32_t kind, const Rect& rect, Color color) {
    dia_inst inst{};
    const float values[] = { rect.x, rect.y, rect.w, rect.h };
    std::ranges::copy(values, inst.rect);
    to_half(&color.r, inst.color, 4);
    inst.kind = kind;
    inst.xform = transform_;
    inst.clip = clip_;
    inst.opacity = 1;
    if (cmds_.empty() || cmds_.back().op != DIA_DRAW || cmds_.back().blend != blend_)
        cmds_.push_back({ DIA_DRAW, uint32_t(insts_.size()), 0, blend_ });
    cmds_.back().count++;
    insts_.push_back(inst);
    return insts_.back();
}

uint32_t Canvas::add_paint(const Gradient& g, const Rect& box, float scale) {
    dia_paint paint{};
    paint.kind = g.shape == Gradient::LINEAR ? DIA_LINEAR : g.shape == Gradient::RADIAL ? DIA_RADIAL : DIA_CONIC;
    paint.flags = (g.repeating ? DIA_REPEATING : 0) | (g.oklab ? DIA_OKLAB : 0);
    paint.first = uint32_t(stops_.size());
    paint.count = uint32_t(g.stops.size());
    for (const Stop& stop : g.stops) {
        const Color c = g.oklab ? to_oklab(stop.color) : stop.color;
        stops_.push_back({ { c.r * c.a, c.g * c.a, c.b * c.a, c.a }, stop.at });
    }
    Rect tile = g.tile;
    if (tile.w == 0) {
        tile = { 0, 0, box.w, box.h };
    } else {
        auto space = [](float length, float tile_length) {
            const float count = std::floor(length / tile_length);
            return count > 1 ? (length - count * tile_length) / (count - 1) : -1;
        };
        const bool spaced = g.repeat == Gradient::SPACE;
        paint.gap[0] = spaced ? space(box.w, tile.w) * scale : g.repeat == Gradient::NEITHER ? -1.0f : 0.0f;
        paint.gap[1] = spaced ? space(box.h, tile.h) * scale : g.repeat == Gradient::BOTH ? 0.0f : -1.0f;
        const float values[] = { (box.x + tile.x) * scale, (box.y + tile.y) * scale, tile.w * scale, tile.h * scale };
        std::ranges::copy(values, paint.tile);
    }
    const Point corner{ box.x + tile.x, box.y + tile.y };
    if (g.shape == Gradient::LINEAR) {
        const float s = std::sin(g.angle * DEGREE), c = std::cos(g.angle * DEGREE);
        const float half = (std::abs(tile.w * s) + std::abs(tile.h * c)) / 2;
        const Point center{ corner.x + tile.w / 2, corner.y + tile.h / 2 };
        const float values[] = { center.x - s * half, center.y + c * half, center.x + s * half, center.y - c * half };
        std::ranges::transform(values, paint.p, [&](float v) { return v * scale; });
    } else {
        const bool radial = g.shape == Gradient::RADIAL;
        const float values[] = { (corner.x + g.center.x) * scale, (corner.y + g.center.y) * scale,
                                 radial ? g.radius.x * scale : g.angle * DEGREE, g.radius.y * scale };
        std::ranges::copy(values, paint.p);
    }
    paints_.push_back(paint);
    return uint32_t(paints_.size() - 1);
}

bool Canvas::only_scaled() const {
    const auto& m = xforms_[transform_].m;
    return std::abs(m[1]) < 1e-6f && std::abs(m[2]) < 1e-6f && m[0] > 0 && std::abs(m[0] - m[3]) < 1e-6f;
}

Rect Canvas::to_device(const Rect& r) const {
    const dia_xform& t = xforms_[transform_];
    const Point corners[] = { apply(t, { r.x, r.y }), apply(t, { r.x + r.w, r.y }), apply(t, { r.x, r.y + r.h }),
                              apply(t, { r.x + r.w, r.y + r.h }) };
    const auto [left, right] = std::ranges::minmax(corners, {}, &Point::x);
    const auto [top, bottom] = std::ranges::minmax(corners, {}, &Point::y);
    return { left.x, top.y, right.x - left.x, bottom.y - top.y };
}

std::string Canvas::position(const Rect& r) const {
    return std::format("left:{}px;top:{}px;width:{}px;height:{}px;", r.x, r.y, r.w, r.h);
}

std::string Canvas::blend_css() const {
    return blend_ == DIA_NORMAL ? "" : std::format("mix-blend-mode:{};", css_blend(blend_));
}

// ---------------------------------------------------------------------------------------------- shapes

void Canvas::box(const Rect& rect, const BoxStyle& style) {
    auto sides = style.border.sides;
    const bool bordered = std::ranges::any_of(sides, [](const Side& side) { return side.width > 0; });
    const bool uniform = std::ranges::all_of(sides, [&](const Side& side) {
        return side.line == sides[0].line && css(side.color) == css(sides[0].color);
    });

    html_ += "<div style=\"" + position(rect) + css(style.radius) + blend_css();
    if (style.fill.a > 0)
        html_ += "background-color:" + css(style.fill) + ";";
    if (style.gradient)
        html_ += css_background(*style.gradient);
    if (bordered) {
        constexpr const char* LINES[] = { "solid", "dashed", "dotted", "double" };
        constexpr const char* NAMES[] = { "top", "right", "bottom", "left" };
        for (int i = 0; i < 4; i++)
            html_ += std::format("border-{}:{}px {} {};", NAMES[i], sides[i].width, LINES[int(sides[i].line)], css(sides[i].color));
    }
    for (size_t i = 0; i < style.shadows.size(); i++) {
        const Shadow& s = style.shadows[i];
        html_ += std::format("{}{}{}px {}px {}px {}px {}{}", i ? "," : "box-shadow:", s.inset ? "inset " : "", s.dx, s.dy, s.blur,
                             s.spread, css(s.color), i + 1 == style.shadows.size() ? ";" : "");
    }
    if (style.opacity < 1)
        html_ += std::format("opacity:{};", style.opacity);
    html_ += "\"></div>\n";

    // CSS rounds borders down to whole device pixels, but not to zero.
    for (Side& side : sides) {
        if (side.width > 0)
            side.width = std::max(std::floor(side.width * scale_), 1.0f) / scale_;
    }
    const Radii radii = fit(rect, style.radius);
    auto add_box = [&](uint32_t kind, const Rect& r, const Radii& corners, Color color) -> dia_inst& {
        dia_inst& inst = add(kind, r, color);
        to_half(corners.x.data(), inst.rx, 4);
        to_half(corners.y.data(), inst.ry, 4);
        inst.opacity = style.opacity;
        return inst;
    };
    auto set_border = [&](dia_inst& inst, int from) {
        constexpr uint32_t LINES[] = { 0, DIA_DASHED, DIA_DOTTED, DIA_DOUBLE };
        for (int i = 0; i < 4; i++)
            inst.a[i] = sides[i].width;
        to_half(&sides[from].color.r, inst.color2, 4);
        inst.kind |= LINES[int(sides[from].line)];
        if (sides[from].line == Line::SOLID || inst.paint)
            return;
        // Where dashes are is decided in the box's own pixels. In the engine, those are pixels of the screen, unless a
        // transform comes on top.
        Radii corners = radii;
        for (auto* values : { &corners.x, &corners.y })
            for (float& v : *values)
                v *= scale_;
        to_half(corners.x.data(), inst.rx, 4);
        to_half(corners.y.data(), inst.ry, 4);
        for (int i = 0; i < 4; i++) {
            inst.rect[i] *= scale_;
            inst.a[i] *= scale_;
        }
        dia_xform t = xforms_[transform_];
        for (int i = 0; i < 4; i++)
            t.m[i] /= scale_;
        inst.xform = uint32_t(xforms_.size());
        xforms_.push_back(t);
    };

    // The first shadow in the list is on top.
    const bool opaque = style.fill.a >= 1;
    bool inner_shadows = false;
    for (auto s = style.shadows.rbegin(); s != style.shadows.rend(); ++s) {
        inner_shadows = inner_shadows || s->inset;
        if (s->inset)
            continue;
        dia_inst& inst = add_box(DIA_SHADOW, rect, radii, s->color);
        const float values[] = { s->dx, s->dy, s->blur / 2, s->spread };
        std::ranges::copy(values, inst.a);
        inst.b[0] = opaque ? 1.0f : 0.0f;
    }
    const uint32_t paint = style.gradient ? add_paint(*style.gradient, rect, 1) : 0;
    const bool at_once = bordered && uniform && !inner_shadows;
    // Under rounded borders that hide it, the background ends halfway through them. It would shine through their soft
    // outer edge otherwise. Borders in the same instance as the background don't have this problem.
    Rect back = rect;
    Radii back_radii = radii;
    const bool hidden = std::ranges::all_of(sides, [](const Side& s) { return s.width > 0 && s.color.a >= 1 && s.line == Line::SOLID; });
    if (hidden && !at_once)
        shrink(back, back_radii, sides, 0.5f);
    if (style.fill.a > 0 && paint)
        add_box(DIA_BOX, back, back_radii, style.fill);
    if (style.fill.a > 0 || paint || at_once) {
        dia_inst& inst = add_box(DIA_BOX | (style.hard ? DIA_NO_AA : 0), back, back_radii, style.fill);
        inst.paint = paint;
        if (style.fill.a == 0 && !paint)
            inst.kind |= DIA_NO_FILL;
        if (at_once)
            set_border(inst, 0);
    }
    if (inner_shadows) {
        Rect inner = rect;
        Radii corners = radii;
        shrink(inner, corners, sides, 1);
        for (auto s = style.shadows.rbegin(); s != style.shadows.rend(); ++s) {
            if (!s->inset)
                continue;
            const float values[] = { s->dx, s->dy, s->blur / 2, s->spread };
            std::ranges::copy(values, add_box(DIA_INSET, inner, corners, s->color).a);
        }
    }
    if (bordered && !at_once) {
        // One instance for each side that looks different, in this order.
        const bool all_opaque = std::ranges::all_of(sides, [](const Side& side) { return side.width == 0 || side.color.a >= 1; });
        for (int i = 0; i < (uniform ? 1 : 4); i++) {
            if (sides[i].width == 0 && !uniform)
                continue;
            dia_inst& inst = add_box(uint32_t(DIA_NO_FILL) | (uniform ? 0 : DIA_SIDE_TOP << i), rect, radii, NONE);
            set_border(inst, i);
            inst.b[0] = all_opaque ? 1.0f : 0.0f;
        }
    }
}

void Canvas::image(const Rect& rect, const Bitmap& picture, const ImageStyle& style) {
    const Rect part = style.part.w > 0 ? style.part : Rect{ 0, 0, float(picture.width), float(picture.height) };
    const std::vector<uint8_t> png = encode_png(picture);
    const float scale_x = rect.w / part.w, scale_y = rect.h / part.h;
    html_ += std::format("<div style=\"{}{}{}background:url({}) {}px {}px/{}px {}px no-repeat;opacity:{}\"></div>\n",
                         position(rect), css(style.radius), style.nearest ? "image-rendering:pixelated;" : "", data_url(png),
                         -part.x * scale_x, -part.y * scale_y, float(picture.width) * scale_x, float(picture.height) * scale_y,
                         style.opacity);

    uint32_t width, height;
    const uint32_t texture = platform_.image(platform_.self, png.data(), png.size(), &width, &height);
    textures_.push_back(texture);
    const Radii radii = fit(rect, style.radius);
    dia_inst& inst = add(DIA_IMAGE, rect, WHITE);
    const float values[] = { part.x, part.y, part.w, part.h };
    std::ranges::copy(values, inst.a);
    inst.b[0] = float(texture);
    inst.b[1] = style.nearest ? 1.0f : 0.0f;
    inst.opacity = style.opacity;
    to_half(radii.x.data(), inst.rx, 4);
    to_half(radii.y.data(), inst.ry, 4);
}

void Canvas::line(Point from, Point to, const StrokeStyle& style) {
    constexpr const char* CAPS[] = { "butt", "round", "square" };
    html_ += std::format("<svg style=\"left:0;top:0;width:{}px;height:{}px\"><path d=\"M{} {}L{} {}\" stroke=\"{}\" stroke-width=\"{}\" "
                         "stroke-linecap=\"{}\"/></svg>\n", width_, height_, from.x, from.y, to.x, to.y, css(style.color), style.width,
                         CAPS[style.cap]);
    dia_inst& inst = add(DIA_LINE, { from.x, from.y, to.x, to.y }, style.color);
    inst.a[0] = style.width / 2;
    inst.b[0] = float(style.cap);
}

void Canvas::arc(Point center, float radius, float start, float sweep, const StrokeStyle& style) {
    constexpr const char* CAPS[] = { "butt", "round", "square" };
    auto at = [&](float degrees) {
        return Point{ center.x + radius * std::cos(degrees * DEGREE), center.y + radius * std::sin(degrees * DEGREE) };
    };
    const Point from = at(start), to = at(start + sweep);
    const std::string shape = sweep >= 360 ? std::format("<circle cx=\"{}\" cy=\"{}\" r=\"{}\"", center.x, center.y, radius)
        : std::format("<path d=\"M{} {}A{} {} 0 {} 1 {} {}\"", from.x, from.y, radius, radius, sweep > 180 ? 1 : 0, to.x, to.y);
    html_ += std::format("<svg style=\"left:0;top:0;width:{}px;height:{}px\">{} fill=\"none\" stroke=\"{}\" stroke-width=\"{}\" "
                         "stroke-linecap=\"{}\"/></svg>\n", width_, height_, shape, css(style.color), style.width, CAPS[style.cap]);
    dia_inst& inst = add(DIA_ARC, { center.x, center.y, 0, 0 }, style.color);
    const float values[] = { radius, style.width / 2, (start + sweep / 2) * DEGREE, sweep / 2 * DEGREE };
    std::ranges::copy(values, inst.a);
    inst.b[0] = float(style.cap);
}

void Canvas::add_mask(dia_kind kind, const Contours& contours, Color color, uint32_t paint, float raster) {
    Contours device = contours;
    for (auto& contour : device) {
        for (Point& p : contour) {
            p = apply(xforms_[transform_], p);
            p = { p.x * raster, p.y * raster };
        }
    }
    const Coverage shape = rasterize(device);
    dia_slot slot;
    platform_.mask_slot(platform_.self, shape.width, shape.height, shape.values.data(), shape.values.size(), &slot, 0);
    if (!slot.valid)
        return;
    dia_inst& inst = add(kind, { float(shape.left) / raster, float(shape.top) / raster, float(shape.width) / raster,
                                 float(shape.height) / raster }, color);
    inst.xform = IDENTITY;
    const float values[] = { float(slot.x), float(slot.y), float(slot.w), float(slot.h) };
    std::ranges::copy(values, inst.a);
    inst.paint = paint;
}

void Canvas::path(const std::vector<Point>& corners, Color color, const Gradient* gradient, float raster) {
    const Rect all{ 0, 0, width_, height_ };
    if (gradient) {
        html_ += std::format("<div style=\"{}{}clip-path:path('{}')\"></div>\n", position(all), css_background(*gradient), svg_path(corners));
        add_mask(DIA_MASK, { corners }, BLACK, add_paint(*gradient, all, scale_), raster);
    } else {
        html_ += std::format("<svg style=\"left:0;top:0;width:{}px;height:{}px;{}\"><path d=\"{}\" fill=\"{}\"/></svg>\n", width_, height_,
                             blend_css(), svg_path(corners), css(color));
        add_mask(DIA_MASK, { corners }, color, 0, raster);
    }
}

// ---------------------------------------------------------------------------------------------- text

void Canvas::add_glyph_path(uint32_t font, uint32_t glyph, float size, float x, float y, Color color) {
    std::vector<uint8_t> verbs(4096);
    std::vector<Point> points(16384);
    size_t point_count = 0;
    const size_t count = platform_.glyph_outline(platform_.self, font, glyph, verbs.data(), verbs.size(), &points[0].x, points.size(),
                                                 &point_count);
    if (count == 0 || count > verbs.size() || point_count > points.size())
        return;
    Contours contours;
    const Point* next = points.data();
    auto place = [&] {
        const Point p = *next++;
        return Point{ x + p.x * size, y + p.y * size };
    };
    for (size_t i = 0; i < count; i++) {
        if (verbs[i] == 0) {
            contours.push_back({ place() });
        } else if (verbs[i] == 1) {
            contours.back().push_back(place());
        } else if (verbs[i] == 3) {
            const Point p0 = contours.back().back(), p1 = place(), p2 = place(), p3 = place();
            constexpr int STEPS = 24;
            for (int s = 1; s <= STEPS; s++) {
                const float t = float(s) / STEPS, u = 1 - t;
                contours.back().push_back({ u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x,
                                            u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y });
            }
        }
    }
    add_mask(DIA_GLYPH, contours, color, 0);     // not DIA_MASK, for the weight and contrast of text
}

void Canvas::text(float x, float y, std::string_view text, const TextStyle& style) {
    const float line_height = style.line_height > 0 ? style.line_height : std::round(style.size * 1.5f);
    html_ += std::format("<div style=\"left:{}px;top:{}px;white-space:pre;font-family:{};font-size:{}px;font-weight:{};line-height:{}px;",
                         x, y, style.family, style.size, style.weight, line_height);
    if (style.italic)
        html_ += "font-style:italic;";
    if (style.stretch != 100)
        html_ += std::format("font-stretch:{}%;", style.stretch);
    std::string numeric;
    for (const auto& [bit, name] : { std::pair{ TABULAR, "tabular-nums " }, { SLASHED_ZERO, "slashed-zero " }, { LINING, "lining-nums " },
                                     { OLDSTYLE, "oldstyle-nums " } }) {
        if (style.features & bit)
            numeric += name;
    }
    if (!numeric.empty())
        html_ += "font-variant-numeric:" + numeric + ";";
    if (style.features & NO_LIGATURES)
        html_ += "font-variant-ligatures:none;";
    if (style.features & NO_KERNING)
        html_ += "font-kerning:none;";
    if (style.features & SMALL_CAPS)
        html_ += "font-variant-caps:small-caps;";
    if (style.gradient)
        html_ += std::format("width:{}px;{}-webkit-background-clip:text;color:transparent", style.width, css_background(*style.gradient));
    else
        html_ += "color:" + css(style.color);
    html_ += "\">" + escape(text) + "</div>\n";

    const auto* bytes = [](const char* s) { return reinterpret_cast<const uint8_t*>(s); }(style.family);
    const uint32_t font = platform_.font(platform_.self, bytes, std::string_view(style.family).size(), style.weight, style.stretch,
                                         style.italic);
    dia_font_metrics metrics;
    platform_.font_metrics(platform_.self, font, &metrics);
    // Layout happens in device pixels before any CSS transform, like in Chromium.
    const float size = style.size * scale_;
    const float ascent = std::round(metrics.ascent * size), descent = std::round(metrics.descent * size);
    const float baseline = y * scale_ + std::floor((line_height * scale_ - ascent - descent) / 2) + ascent;

    std::vector<dia_glyph> glyphs(text.size() * 2 + 16);
    const auto* utf8 = reinterpret_cast<const uint8_t*>(text.data());
    size_t count = platform_.shape(platform_.self, font, size, style.features, utf8, text.size(), glyphs.data(), glyphs.size());
    if (count > glyphs.size()) {
        glyphs.resize(count);
        count = platform_.shape(platform_.self, font, size, style.features, utf8, text.size(), glyphs.data(), glyphs.size());
    }
    const bool upright = only_scaled();
    const float zoom = upright ? xforms_[transform_].m[0] / scale_ : 1;
    const uint32_t paint = style.gradient ? add_paint(*style.gradient, { x, y, style.width, line_height }, scale_) : 0;
    float pen = x * scale_;
    for (size_t i = 0; i < count; i++) {
        const dia_glyph& glyph = glyphs[i];
        const Point origin{ (pen + glyph.dx) / scale_, (baseline + glyph.dy) / scale_ };
        pen += glyph.advance;
        dia_slot slot{};
        const Point device = apply(xforms_[transform_], origin);
        const float quarters = std::floor((device.x + 0.125f) * 4);
        const float whole = std::floor(quarters / 4);
        if (upright && size * zoom <= 256) {
            const bool scaled = style.raster != 1;
            platform_.glyph_slot(platform_.self, glyph.font, glyph.id, size * zoom * style.raster,
                                 scaled ? 0 : uint32_t(quarters - whole * 4), &slot);
            if (!slot.valid)
                continue;
            const Point at = scaled ? device : Point{ whole, std::floor(device.y + 0.5f) };
            dia_inst& inst = add(DIA_GLYPH | (slot.page ? DIA_COLOR_PAGE : 0),
                                 { at.x + float(slot.left) / style.raster, at.y + float(slot.top) / style.raster,
                                   float(slot.w) / style.raster, float(slot.h) / style.raster }, style.color);
            const float values[] = { float(slot.x), float(slot.y), float(slot.w), float(slot.h) };
            std::ranges::copy(values, inst.a);
            inst.paint = slot.page ? 0 : paint;
        } else {
            add_glyph_path(glyph.font, glyph.id, style.size, origin.x, origin.y, style.color);
        }
    }
}

// ---------------------------------------------------------------------------------------------- groups

void Canvas::push_transform(const Matrix& m) {
    html_ += std::format("<div style=\"left:0;top:0;width:0;height:0;transform-origin:0 0;transform:matrix({},{},{},{},{},{})\">\n", m.a,
                         m.b, m.c, m.d, m.e, m.f);
    open_.push_back({ Group::TRANSFORM, transform_, clip_ });
    xforms_.push_back(combine(xforms_[transform_], m));
    transform_ = uint32_t(xforms_.size() - 1);
}

uint32_t Canvas::add_clip(const Rect& rect) {
    dia_clip clip{};
    invert(xforms_[transform_], clip.inverse);
    clip.parent = clip_;
    const float values[] = { rect.x, rect.y, rect.w, rect.h };
    std::ranges::copy(values, clip.rect);
    clips_.push_back(clip);
    return uint32_t(clips_.size() - 1);
}

void Canvas::push_clip(const Rect& rect, const Radii& radius) {
    html_ += std::format("<div style=\"{}{}overflow:hidden\"><div style=\"left:{}px;top:{}px;width:0;height:0\">\n", position(rect),
                         css(radius), -rect.x, -rect.y);
    open_.push_back({ Group::CLIP, transform_, clip_ });
    clip_ = add_clip(rect);
    const Radii radii = fit(rect, radius);
    to_half(radii.x.data(), clips_.back().rx, 4);
    to_half(radii.y.data(), clips_.back().ry, 4);
}

uint32_t Canvas::add_clip_polygon(const std::vector<Point>& corners, bool even_odd) {
    const auto [left, right] = std::ranges::minmax(corners, {}, &Point::x);
    const auto [top, bottom] = std::ranges::minmax(corners, {}, &Point::y);
    const uint32_t clip = add_clip({ left.x, top.y, right.x - left.x, bottom.y - top.y });
    clips_.back().kind = DIA_CLIP_POLYGON;
    clips_.back().first = uint32_t(points_.size());
    clips_.back().count = uint32_t(corners.size()) | (even_odd ? 1u << 31 : 0);
    points_.insert(points_.end(), corners.begin(), corners.end());
    return clip;
}

void Canvas::push_clip_polygon(const std::vector<Point>& corners, bool even_odd) {
    std::string list;
    for (const Point& p : corners)
        list += std::format("{}{}px {}px", list.empty() ? "" : ",", p.x, p.y);
    html_ += std::format("<div style=\"{}clip-path:polygon({}{})\"><div style=\"left:0;top:0;width:0;height:0\">\n",
                         position({ 0, 0, width_, height_ }), even_odd ? "evenodd," : "", list);
    open_.push_back({ Group::CLIP, transform_, clip_ });
    clip_ = add_clip_polygon(corners, even_odd);
}

void Canvas::push_clip_path(const std::vector<Point>& corners) {
    html_ += std::format("<div style=\"{}clip-path:path('{}')\"><div style=\"left:0;top:0;width:0;height:0\">\n",
                         position({ 0, 0, width_, height_ }), svg_path(corners));
    open_.push_back({ Group::CLIP, transform_, clip_ });
    std::vector<Point> device;
    for (const Point& p : corners)
        device.push_back(apply(xforms_[transform_], p));
    const Coverage shape = rasterize({ device });
    dia_slot slot;
    platform_.mask_slot(platform_.self, shape.width, shape.height, shape.values.data(), shape.values.size(), &slot, 1);
    dia_clip clip{ { 1, 0, 0, 1, 0, 0 }, DIA_CLIP_MASK, clip_,
                   { float(shape.left), float(shape.top), float(shape.width), float(shape.height) } };
    clip.uv[0] = float(slot.x);
    clip.uv[1] = float(slot.y);
    clips_.push_back(clip);
    clip_ = uint32_t(clips_.size() - 1);
}

void Canvas::command(const dia_cmd& command) { cmds_.push_back(command); }

void Canvas::add_filters(dia_cmd& command, const std::vector<Filter>& filters, float raster) {
    command.first = uint32_t(filters_.size());
    command.count = uint32_t(filters.size());
    for (const Filter& filter : filters) {
        dia_filter values = filter.values;
        values.sigma *= scale_ * raster;
        values.dx *= scale_ * raster;
        values.dy *= scale_ * raster;
        filters_.push_back(values);
    }
}

void Canvas::push_layer(const Rect& bounds, const LayerStyle& style) {
    html_ += "<div style=\"" + position({ 0, 0, width_, height_ });
    html_ += std::format("isolation:isolate;opacity:{};mix-blend-mode:{};", style.opacity, css_blend(style.blend));
    if (!style.filters.empty())
        html_ += "filter:" + css(style.filters);
    html_ += "\">\n";
    open_.push_back({ Group::LAYER, transform_, clip_, cmds_.size(), style });
    clip_ = 0;          // applied when the layer is blended back
    const Rect device = to_device(bounds);
    command({ DIA_PUSH, 0, 0, 0, { device.x, device.y, device.w, device.h } });
}

void Canvas::push_sheet(const Rect& rect, const Tilt& tilt, const LayerStyle& style) {
    html_ += std::format("<div style=\"{}{}opacity:{};mix-blend-mode:{};", position(rect), css(tilt), style.opacity, css_blend(style.blend));
    if (!style.filters.empty())
        html_ += "filter:" + css(style.filters);
    html_ += std::format("\"><div style=\"left:{}px;top:{}px;width:0;height:0\">\n", -rect.x, -rect.y);

    const View view = view_of(tilt, rect), back = inverse(view);
    const float screen = xforms_[transform_].m[0], raster = raster_scale(view, rect, screen);
    const double to_layer[] = { screen * raster, screen * raster, 1 }, from_screen[] = { 1 / screen, 1 / screen, 1 };
    dia_filter sheet{ .kind = DIA_SHEET };
    for (size_t row = 0; row < 3; row++)
        for (size_t column = 0; column < 3; column++)
            sheet.m[row * 3 + column] = float(to_layer[row] * back[row][column] * from_screen[column]);
    open_.push_back({ Group::SHEET, transform_, clip_, cmds_.size(), style, sheet, raster });
    clip_ = 0;
    xforms_.push_back(combine(xforms_[transform_], { .a = raster, .d = raster }));
    transform_ = uint32_t(xforms_.size() - 1);
    // With a transparent pixel around it, so that its edges are smooth.
    const Rect layer = to_device(rect);
    const float left = std::floor(layer.x) - 1, top = std::floor(layer.y) - 1;
    command({ DIA_PUSH, 0, 0, 0, { left, top, std::ceil(layer.x + layer.w) + 1 - left, std::ceil(layer.y + layer.h) + 1 - top } });
}

void Canvas::push_mask(const Rect& rect, const Gradient& gradient, bool cut_out) {
    Gradient kept = gradient;
    if (cut_out) {
        for (Stop& stop : kept.stops)
            stop.color.a = 1 - stop.color.a;
    }
    html_ += std::format("<div style=\"{}-webkit-mask-image:{}\"><div style=\"left:{}px;top:{}px;width:0;height:0\">\n", position(rect),
                         css(kept), -rect.x, -rect.y);
    open_.push_back({ Group::MASK, transform_, clip_, cmds_.size(), {}, {}, 1, rect, gradient, cut_out });
    clip_ = 0;
    const Rect device = to_device(rect);
    command({ DIA_PUSH, 0, 0, 0, { device.x, device.y, device.w, device.h } });
}

void Canvas::pop() {
    const Open group = open_.back();
    open_.pop_back();
    html_ += group.group == Group::TRANSFORM || group.group == Group::LAYER ? "</div>\n" : "</div></div>\n";
    transform_ = group.transform;
    if (group.group == Group::MASK) {
        const uint32_t before = std::exchange(blend_, uint32_t(group.cut_out ? DIA_DEST_OUT : DIA_DEST_IN));
        add(DIA_BOX, group.mask, BLACK).paint = add_paint(group.gradient, group.mask, 1);
        blend_ = before;
    }
    clip_ = group.clip;
    if (group.group == Group::MASK || group.group == Group::LAYER || group.group == Group::SHEET) {
        dia_cmd pop{ DIA_POP };
        if (group.sheet)                    // somewhere on the screen
            std::ranges::copy(std::array{ 0.0f, 0.0f, width_ * scale_, height_ * scale_ }, pop.bounds);
        else
            std::ranges::copy(cmds_[group.push].bounds, pop.bounds);
        pop.blend = group.layer.blend;
        pop.opacity = group.layer.opacity;
        pop.clip = clip_;
        add_filters(pop, group.layer.filters, group.raster);
        if (group.sheet) {
            filters_.push_back(*group.sheet);
            pop.count++;
        }
        command(pop);
    }
}

void Canvas::backdrop(const Rect& rect, const Radii& radius, const std::vector<Filter>& filters) {
    html_ += std::format("<div style=\"{}{}backdrop-filter:{}\"></div>\n", position(rect), css(radius), css(filters));
    const uint32_t clip = add_clip(rect);
    const Radii radii = fit(rect, radius);
    to_half(radii.x.data(), clips_.back().rx, 4);
    to_half(radii.y.data(), clips_.back().ry, 4);
    const Rect device = to_device(rect);
    dia_cmd filter{ DIA_BACKDROP, 0, 0, 0, { device.x, device.y, device.w, device.h }, 1, clip };
    add_filters(filter, filters);
    command(filter);
}

// Glass on a tilted sheet: the backdrop filter works on screen, clipped to where the outline of the sheet appears.
void Canvas::tilted_backdrop(const Rect& rect, float radius, const Tilt& tilt, const std::vector<Filter>& filters) {
    html_ += std::format("<div style=\"{}{}{}backdrop-filter:{}\"></div>\n", position(rect), css(Radii(radius)), css(tilt), css(filters));
    const View view = view_of(tilt, rect);
    std::vector<Point> outline;
    constexpr int STEPS = 8;                // for each corner
    for (int i = 0; i < 4 * (STEPS + 1); i++) {
        const int corner = i / (STEPS + 1);
        const float angle = (180 + 90 * (float(corner) + float(i % (STEPS + 1)) / STEPS)) * DEGREE;
        const Point middle{ corner == 0 || corner == 3 ? rect.x + radius : rect.x + rect.w - radius,
                            corner < 2 ? rect.y + radius : rect.y + rect.h - radius };
        outline.push_back(project(view, Point{ middle.x + radius * std::cos(angle), middle.y + radius * std::sin(angle) }).value());
    }
    float area = 0;
    for (size_t i = 0; i < outline.size(); i++) {
        const Point a = outline[i], b = outline[(i + 1) % outline.size()];
        area += (a.x * b.y - a.y * b.x) / 2;
    }
    const uint32_t clip = add_clip_polygon(outline);
    const Rect device = to_device(seen(rect, rect, tilt));
    dia_cmd filter{ DIA_BACKDROP, 0, 0, 0, { device.x, device.y, device.w, device.h }, 1, clip };
    // Chromium blurs in the plane of the sheet, so a tilted blur is narrower. This is as wide on average.
    add_filters(filter, filters, std::sqrt(std::abs(area) / (rect.w * rect.h)));
    command(filter);
}

}  // namespace test
