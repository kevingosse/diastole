#include "color_glyph.h"
#include "area.h"
#include "outline.h"
#include <d2d1.h>
#include <wrl/client.h>

namespace dia {
namespace {

using Microsoft::WRL::ComPtr;

struct Point { float x, y; };

// Coefficients in the order of CSS matrix().
struct Matrix {
    float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

    Point apply(Point p) const { return { a * p.x + c * p.y + e, b * p.x + d * p.y + f }; }
    Matrix after(const Matrix& first) const {
        const Point origin = apply({ first.e, first.f });
        return { a * first.a + c * first.b, b * first.a + d * first.b, a * first.c + c * first.d, b * first.c + d * first.d,
                 origin.x, origin.y };
    }
    bool invert(Matrix& result) const {
        const float determinant = a * d - b * c;
        if (!(std::abs(determinant) > 1e-12f))
            return false;
        const float s = 1 / determinant;
        result = { d * s, -b * s, -c * s, a * s, (c * f - d * e) * s, (b * e - a * f) * s };
        return true;
    }
};

struct Color { float r = 0, g = 0, b = 0, a = 0; };

Color operator*(const Color& c, float f) { return { c.r * f, c.g * f, c.b * f, c.a * f }; }
Color operator*(const Color& c, const Color& d) { return { c.r * d.r, c.g * d.g, c.b * d.b, c.a * d.a }; }
Color operator+(const Color& c, const Color& d) { return { c.r + d.r, c.g + d.g, c.b + d.b, c.a + d.a }; }
Color premultiplied(const DWRITE_COLOR_F& c) { return { c.r * c.a, c.g * c.a, c.b * c.a, c.a }; }

// Something for each pixel of an area.
template <typename Value> struct Grid {
    Area area;
    std::vector<Value> values;

    explicit Grid(const Area& area) : area(area), values(size_t(area.width()) * size_t(area.height())) {}
    Value* row(int32_t y) { return values.data() + size_t(y - area.top) * size_t(area.width()); }
    const Value* row(int32_t y) const { return const_cast<Grid*>(this)->row(y); }
};
using Mask = Grid<float>;               // coverage, 0 outside
using Surface = Grid<Color>;            // premultiplied

// ---------------------------------------------------------------------------------------------- shapes

// Computes which part of each pixel a shape covers, exactly, from the area to the right of each of its edges.
class Rasterizer {
public:
    Rasterizer(const Outline& outline, const Matrix& matrix) {
        const float* p = outline.points.data();
        Point start{}, pen{};
        auto next = [&] {
            const Point point = matrix.apply({ p[0], p[1] });
            p += 2;
            return point;
        };
        for (const uint8_t verb : outline.verbs) {
            if (verb == Outline::MOVE) {
                start = pen = next();
            } else if (verb == Outline::LINE) {
                const Point to = next();
                edges_.push_back({ pen, to });
                pen = to;
            } else if (verb == Outline::CUBIC) {
                const Point p1 = next(), p2 = next(), p3 = next();
                add_curve(pen, p1, p2, p3);
                pen = p3;
            } else if (verb == Outline::CLOSE) {
                edges_.push_back({ pen, start });
                pen = start;
            }
        }
    }

    Mask fill(const Area& limits) const {
        float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
        for (const Edge& edge : edges_) {
            left = std::min({ left, edge.from.x, edge.to.x });
            top = std::min({ top, edge.from.y, edge.to.y });
            right = std::max({ right, edge.from.x, edge.to.x });
            bottom = std::max({ bottom, edge.from.y, edge.to.y });
        }
        Mask mask(intersect(limits, cover({ left, top, right - left, bottom - top })));
        if (mask.area.empty())
            return mask;
        // Two columns more, because an edge also changes the pixel after the last one it touches.
        const size_t stride = size_t(mask.area.width()) + 2;
        std::vector<float> changes(stride * size_t(mask.area.height()));
        for (const Edge& edge : edges_)
            add_edge(edge, mask.area, changes, stride);
        for (int32_t y = 0; y < mask.area.height(); y++) {
            const float* change = changes.data() + stride * size_t(y);
            float* coverage = mask.row(mask.area.top + y);
            float sum = 0;
            for (int32_t x = 0; x < mask.area.width(); x++) {
                sum += change[x];
                coverage[x] = std::min(std::abs(sum), 1.0f);
            }
        }
        return mask;
    }

private:
    struct Edge { Point from, to; };

    void add_curve(Point p0, Point p1, Point p2, Point p3) {
        constexpr float TOLERANCE = 0.05f;      // pixels
        const float bend = std::max(std::hypot(p0.x - 2 * p1.x + p2.x, p0.y - 2 * p1.y + p2.y),
                                    std::hypot(p1.x - 2 * p2.x + p3.x, p1.y - 2 * p2.y + p3.y));
        const int steps = std::clamp(int(std::ceil(std::sqrt(0.75f * bend / TOLERANCE))), 1, 100);
        Point from = p0;
        for (int i = 1; i <= steps; i++) {
            const float t = float(i) / float(steps), s = 1 - t;
            const float w0 = s * s * s, w1 = 3 * s * s * t, w2 = 3 * s * t * t, w3 = t * t * t;
            const Point to{ w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x, w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y };
            edges_.push_back({ from, to });
            from = to;
        }
    }

    // changes: how much more each pixel is covered than the one to its left.
    static void add_edge(const Edge& edge, const Area& area, std::vector<float>& changes, size_t stride) {
        if (edge.from.y == edge.to.y)
            return;
        const float direction = edge.from.y < edge.to.y ? 1.0f : -1.0f;
        const Point high = direction > 0 ? edge.from : edge.to, low = direction > 0 ? edge.to : edge.from;
        const float slope = (low.x - high.x) / (low.y - high.y);
        const float width = float(area.width());
        const int32_t first = std::max(int32_t(std::floor(high.y)), area.top);
        const int32_t end = std::min(int32_t(std::ceil(low.y)), area.bottom);
        for (int32_t y = first; y < end; y++) {
            const float from_y = std::max(float(y), high.y), to_y = std::min(float(y + 1), low.y);
            const float height = (to_y - from_y) * direction;
            const float x0 = std::clamp(high.x + (from_y - high.y) * slope - float(area.left), 0.0f, width);
            const float x1 = std::clamp(high.x + (to_y - high.y) * slope - float(area.left), 0.0f, width);
            const float left = std::min(x0, x1), right = std::max(x0, x1);
            float* row = changes.data() + stride * size_t(y - area.top);
            const int32_t first_x = int32_t(left), last_x = std::max(int32_t(std::ceil(right)) - 1, first_x);
            if (first_x == last_x) {
                const float uncovered = (left + right) / 2 - float(first_x);
                row[first_x] += height * (1 - uncovered);
                row[first_x + 1] += height * uncovered;
                continue;
            }
            // Within the row, covered(x) is the area of a trapezium that starts at the left end of the edge.
            const float steepness = 1 / (right - left);
            float before = 0;
            for (int32_t x = first_x; x <= last_x; x++) {
                const float a = std::max(left, float(x)), b = std::min(right, float(x + 1));
                const float average = ((a - left) + (b - left)) / 2 * steepness;
                const float covered = average * (b - a) + (float(x + 1) - b);
                row[x] += height * (covered - before);
                before = covered;
            }
            row[last_x + 1] += height * (1 - before);
        }
    }

    std::vector<Edge> edges_;
};

Outline rectangle(const D2D_RECT_F& r) {
    return { { Outline::MOVE, Outline::LINE, Outline::LINE, Outline::LINE, Outline::CLOSE },
             { r.left, r.top, r.right, r.top, r.right, r.bottom, r.left, r.bottom } };
}

// ---------------------------------------------------------------------------------------------- colours

class ColorLine {
public:
    ColorLine(IDWritePaintReader& reader, uint32_t count, uint32_t extend) : stops_(count), extend_(extend) {
        if (FAILED(reader.GetGradientStops(0, count, stops_.data())))
            stops_.clear();
    }
    bool empty() const { return stops_.empty(); }

    Color at(float t) const {
        const float first = stops_.front().position, length = stops_.back().position - first;
        if (extend_ != D2D1_EXTEND_MODE_CLAMP) {
            if (length <= 0)
                return {};
            float turns = (t - first) / length;
            if (extend_ == D2D1_EXTEND_MODE_MIRROR)
                turns = 1 - std::abs(turns - 2 * std::floor(turns / 2) - 1);
            else
                turns -= std::floor(turns);
            t = first + turns * length;
        }
        size_t next = 0;
        while (next < stops_.size() && stops_[next].position <= t)
            next++;
        if (next == 0 || next == stops_.size())
            return premultiplied(next == 0 ? stops_.front().color : stops_.back().color);
        const D2D1_GRADIENT_STOP &a = stops_[next - 1], &b = stops_[next];
        const float f = (t - a.position) / (b.position - a.position);
        return premultiplied({ a.color.r + (b.color.r - a.color.r) * f, a.color.g + (b.color.g - a.color.g) * f,
                               a.color.b + (b.color.b - a.color.b) * f, a.color.a + (b.color.a - a.color.a) * f });
    }

private:
    std::vector<D2D1_GRADIENT_STOP> stops_;
    uint32_t extend_;
};

// Both premultiplied. The modes that no known font uses (overlay, hue...) are drawn like SRC_OVER.
Color combine(DWRITE_COLOR_COMPOSITE_MODE mode, const Color& source, const Color& below) {
    const float s = source.a, d = below.a;
    switch (mode) {
    case DWRITE_COLOR_COMPOSITE_CLEAR: return {};
    case DWRITE_COLOR_COMPOSITE_SRC: return source;
    case DWRITE_COLOR_COMPOSITE_DEST: return below;
    case DWRITE_COLOR_COMPOSITE_DEST_OVER: return source * (1 - d) + below;
    case DWRITE_COLOR_COMPOSITE_SRC_IN: return source * d;
    case DWRITE_COLOR_COMPOSITE_DEST_IN: return below * s;
    case DWRITE_COLOR_COMPOSITE_SRC_OUT: return source * (1 - d);
    case DWRITE_COLOR_COMPOSITE_DEST_OUT: return below * (1 - s);
    case DWRITE_COLOR_COMPOSITE_SRC_ATOP: return source * d + below * (1 - s);
    case DWRITE_COLOR_COMPOSITE_DEST_ATOP: return source * (1 - d) + below * s;
    case DWRITE_COLOR_COMPOSITE_XOR: return source * (1 - d) + below * (1 - s);
    case DWRITE_COLOR_COMPOSITE_PLUS: return source + below;
    case DWRITE_COLOR_COMPOSITE_SCREEN: return source + below + (source * below) * -1;
    case DWRITE_COLOR_COMPOSITE_MULTIPLY: return source * (1 - d) + below * (1 - s) + source * below;
    default: return source + below * (1 - s);
    }
}

// ---------------------------------------------------------------------------------------------- painting

// Puts color_at(x, y) over the target, where the clip allows it. No clip: everywhere.
template <typename ColorAt> void fill(Surface& target, const Mask* clip, ColorAt color_at) {
    const Area area = clip ? intersect(clip->area, target.area) : target.area;
    for (int32_t y = area.top; y < area.bottom; y++) {
        Color* below = target.row(y) + (area.left - target.area.left);
        const float* coverage = clip ? clip->row(y) + (area.left - clip->area.left) : nullptr;
        for (int32_t x = area.left; x < area.right; x++, below++) {
            const float visible = coverage ? *coverage++ : 1;
            if (visible > 0) {
                const Color color = color_at(x, y) * visible;
                *below = color + *below * (1 - color.a);
            }
        }
    }
}

// Follows the tree of paints that a COLR version 1 table holds for a glyph. All its coordinates are in em, y down.
class PaintTree {
public:
    PaintTree(IDWritePaintReader& reader, IDWriteFontFace* face) : reader_(reader), face_(face) {}

    // matrix leads from the element's space to pixels.
    void draw(const DWRITE_PAINT_ELEMENT& element, const Matrix& matrix, const Mask* clip, Surface& target, int depth = 0) {
        constexpr int DEEPEST = 64;             // a broken font could go round in circles
        if (depth >= DEEPEST)
            return;
        auto draw_child = [&](const DWRITE_PAINT_ELEMENT& child, const Matrix& child_matrix, const Mask* child_clip) {
            draw(child, child_matrix, child_clip, target, depth + 1);
        };
        const auto& paint = element.paint;
        switch (element.paintType) {
        case DWRITE_PAINT_TYPE_LAYERS:
            each_child(paint.layers.childCount, [&](const DWRITE_PAINT_ELEMENT& child) { draw_child(child, matrix, clip); });
            break;
        case DWRITE_PAINT_TYPE_SOLID_GLYPH: {
            const Mask shape = clip_to(glyph(paint.solidGlyph.glyphIndex), matrix, clip, target.area);
            fill(target, &shape, [color = premultiplied(paint.solidGlyph.color.value)](int32_t, int32_t) { return color; });
            break;
        }
        case DWRITE_PAINT_TYPE_GLYPH: {
            const Mask shape = clip_to(glyph(paint.glyph.glyphIndex), matrix, clip, target.area);
            each_child(1, [&](const DWRITE_PAINT_ELEMENT& child) { draw_child(child, matrix, &shape); });
            break;
        }
        case DWRITE_PAINT_TYPE_COLOR_GLYPH: {
            const D2D_RECT_F& box = paint.colorGlyph.clipBox;
            if (box.right > box.left && box.bottom > box.top) {
                const Mask shape = clip_to(rectangle(box), matrix, clip, target.area);
                each_child(1, [&](const DWRITE_PAINT_ELEMENT& child) { draw_child(child, matrix, &shape); });
            } else {
                each_child(1, [&](const DWRITE_PAINT_ELEMENT& child) { draw_child(child, matrix, clip); });
            }
            break;
        }
        case DWRITE_PAINT_TYPE_TRANSFORM: {
            const DWRITE_MATRIX& m = paint.transform;
            const Matrix inner = matrix.after({ m.m11, m.m12, m.m21, m.m22, m.dx, m.dy });
            each_child(1, [&](const DWRITE_PAINT_ELEMENT& child) { draw_child(child, inner, clip); });
            break;
        }
        case DWRITE_PAINT_TYPE_COMPOSITE: {
            Surface source(target.area), below(target.area);
            Surface* const surfaces[] = { &source, &below };        // in the order of the children
            int i = 0;
            each_child(2, [&](const DWRITE_PAINT_ELEMENT& child) { draw(child, matrix, nullptr, *surfaces[i++], depth + 1); });
            for (size_t p = 0; p < source.values.size(); p++)
                source.values[p] = combine(paint.composite.mode, source.values[p], below.values[p]);
            fill(target, clip, [&](int32_t x, int32_t y) { return source.row(y)[x - source.area.left]; });
            break;
        }
        case DWRITE_PAINT_TYPE_SOLID:
            fill(target, clip, [color = premultiplied(paint.solid.value)](int32_t, int32_t) { return color; });
            break;
        case DWRITE_PAINT_TYPE_LINEAR_GRADIENT: draw_linear(paint.linearGradient, matrix, clip, target); break;
        case DWRITE_PAINT_TYPE_RADIAL_GRADIENT: draw_radial(paint.radialGradient, matrix, clip, target); break;
        case DWRITE_PAINT_TYPE_SWEEP_GRADIENT: draw_sweep(paint.sweepGradient, matrix, clip, target); break;
        default: break;
        }
    }

private:
    using Paint = DWRITE_PAINT_ELEMENT::PAINT_UNION;

    template <typename Visit> void each_child(uint32_t count, Visit visit) {
        DWRITE_PAINT_ELEMENT child;
        if (count == 0 || FAILED(reader_.MoveToFirstChild(&child)))
            return;
        visit(child);
        for (uint32_t i = 1; i < count && SUCCEEDED(reader_.MoveToNextSibling(&child)); i++)
            visit(child);
        reader_.MoveToParent();
    }

    Outline glyph(uint32_t index) const { return glyph_outline(face_, uint16_t(index), 1); }

    static Mask clip_to(const Outline& shape, const Matrix& matrix, const Mask* outer, const Area& limits) {
        Mask mask = Rasterizer(shape, matrix).fill(outer ? intersect(outer->area, limits) : limits);
        for (int32_t y = mask.area.top; outer && y < mask.area.bottom; y++) {
            float* coverage = mask.row(y);
            const float* other = outer->row(y) + (mask.area.left - outer->area.left);
            for (int32_t x = 0; x < mask.area.width(); x++)
                coverage[x] *= other[x];
        }
        return mask;
    }

    // position_at tells for a point in em where on the colour line it is. Returns false for points without colour.
    template <typename PositionAt>
    static void draw_gradient(const ColorLine& line, const Matrix& matrix, const Mask* clip, Surface& target, PositionAt position_at) {
        Matrix inverse;
        if (line.empty() || !matrix.invert(inverse))
            return;
        fill(target, clip, [&](int32_t x, int32_t y) {
            float t;
            return position_at(inverse.apply({ float(x) + 0.5f, float(y) + 0.5f }), t) ? line.at(t) : Color{};
        });
    }

    void draw_linear(const Paint::PAINT_LINEAR_GRADIENT& g, const Matrix& matrix, const Mask* clip, Surface& target) const {
        const ColorLine line(reader_, g.gradientStopCount, g.extendMode);
        // Colours are constant along the line from point 0 to point 2, so only the part of 0 to 1 across it counts.
        const float nx = g.y2 - g.y0, ny = g.x0 - g.x2;
        const float length = (g.x1 - g.x0) * nx + (g.y1 - g.y0) * ny;
        draw_gradient(line, matrix, clip, target, [&](Point p, float& t) {
            t = length != 0 ? ((p.x - g.x0) * nx + (p.y - g.y0) * ny) / length : -FLT_MAX;
            return true;
        });
    }

    // The colour line runs from one circle to another one. Of all circles between and beyond them that go through a
    // point, the last one with a radius counts.
    void draw_radial(const Paint::PAINT_RADIAL_GRADIENT& g, const Matrix& matrix, const Mask* clip, Surface& target) const {
        const ColorLine line(reader_, g.gradientStopCount, g.extendMode);
        const float dx = g.x1 - g.x0, dy = g.y1 - g.y0, dr = g.radius1 - g.radius0;
        const float a = dx * dx + dy * dy - dr * dr;
        draw_gradient(line, matrix, clip, target, [&](Point p, float& t) {
            const float x = p.x - g.x0, y = p.y - g.y0;
            const float b = x * dx + y * dy + g.radius0 * dr, c = x * x + y * y - g.radius0 * g.radius0;
            auto has_radius = [&] { return g.radius0 + t * dr >= 0; };
            if (std::abs(a) < 1e-9f) {
                t = c / (2 * b);
                return b != 0 && has_radius();
            }
            const float discriminant = b * b - a * c;
            if (discriminant < 0)
                return false;
            const float root = std::sqrt(discriminant), t0 = (b - root) / a, t1 = (b + root) / a;
            t = std::max(t0, t1);
            if (has_radius())
                return true;
            t = std::min(t0, t1);
            return has_radius();
        });
    }

    void draw_sweep(const Paint::PAINT_SWEEP_GRADIENT& g, const Matrix& matrix, const Mask* clip, Surface& target) const {
        const ColorLine line(reader_, g.gradientStopCount, g.extendMode);
        const float sweep = g.endAngle - g.startAngle;
        draw_gradient(line, matrix, clip, target, [&](Point p, float& t) {
            constexpr float DEGREES = 57.2957795f;
            const float angle = std::atan2(g.centerY - p.y, p.x - g.centerX) * DEGREES;     // counter-clockwise from +x
            const float distance = (angle < 0 ? angle + 360 : angle) - g.startAngle;
            t = sweep != 0 ? distance / sweep : distance < 0 ? -FLT_MAX : FLT_MAX;
            return true;
        });
    }

    IDWritePaintReader& reader_;
    IDWriteFontFace* face_;
};

void write(const Surface& surface, ColorGlyph& out) {
    Area used;
    for (int32_t y = surface.area.top; y < surface.area.bottom; y++) {
        for (int32_t x = surface.area.left; x < surface.area.right; x++) {
            if (surface.row(y)[x - surface.area.left].a >= 0.5f / 255)
                used = unite(used, { x, y, x + 1, y + 1 });
        }
    }
    out = { used.left, used.top, uint32_t(used.width()), uint32_t(used.height()) };
    out.pixels.reserve(size_t(out.width) * out.height * 4);
    for (int32_t y = used.top; y < used.bottom; y++) {
        for (int32_t x = used.left; x < used.right; x++) {
            const Color& c = surface.row(y)[x - surface.area.left];
            for (const float value : { c.r, c.g, c.b, c.a })
                out.pixels.push_back(uint8_t(std::clamp(value, 0.0f, 1.0f) * 255 + 0.5f));
        }
    }
}

// The pixels a glyph can touch: its clip box, with hard edges as in Chromium, or something generous.
Area reach(const D2D_RECT_F& box, const Matrix& matrix) {
    const bool known = box.right > box.left && box.bottom > box.top;
    const Point a = matrix.apply(known ? Point{ box.left, box.top } : Point{ -0.5f, -1.5f });
    const Point b = matrix.apply(known ? Point{ box.right, box.bottom } : Point{ 2, 1 });
    const auto nearest = [](float v) { return int32_t(std::floor(v + 0.5f)); };
    return { nearest(a.x), nearest(a.y), nearest(b.x), nearest(b.y) };
}

bool draw_paint_tree(IDWriteFontFace3* face, uint16_t glyph, const Matrix& matrix, ColorGlyph& out) {
    ComPtr<IDWriteFontFace7> tree_face;         // since Windows 11
    ComPtr<IDWritePaintReader> reader;
    DWRITE_PAINT_ELEMENT root;
    D2D_RECT_F box;
    if (FAILED(face->QueryInterface(IID_PPV_ARGS(&tree_face)))
        || FAILED(tree_face->CreatePaintReader(DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE, DWRITE_PAINT_FEATURE_LEVEL_COLR_V1, &reader))
        || FAILED(reader->SetCurrentGlyph(glyph, &root, &box)) || root.paintType == DWRITE_PAINT_TYPE_NONE)
        return false;
    reader->SetTextColor({ 0, 0, 0, 1 });
    Surface surface(reach(box, matrix));
    PaintTree(*reader.Get(), face).draw(root, matrix, nullptr, surface);
    write(surface, out);
    return true;
}

// COLR version 0: a stack of glyphs with one colour each.
bool draw_layers(IDWriteFactory3* factory, IDWriteFontFace3* face, uint16_t glyph, const Matrix& matrix, ColorGlyph& out) {
    const FLOAT advance = 0;
    const DWRITE_GLYPH_RUN run{ face, 1, 1, &glyph, &advance, nullptr, FALSE, 0 };
    ComPtr<IDWriteColorGlyphRunEnumerator> layers;
    if (FAILED(factory->TranslateColorGlyphRun(0, 0, &run, nullptr, DWRITE_MEASURING_MODE_NATURAL, nullptr, 0, &layers)))
        return false;
    Surface surface(reach({}, matrix));
    BOOL more = FALSE;
    const DWRITE_COLOR_GLYPH_RUN* layer;
    while (SUCCEEDED(layers->MoveNext(&more)) && more && SUCCEEDED(layers->GetCurrentRun(&layer))) {
        constexpr UINT16 TEXT_COLOR = 0xFFFF;
        const Color color = layer->paletteIndex == TEXT_COLOR ? Color{ 0, 0, 0, 1 } : premultiplied(layer->runColor);
        for (UINT32 i = 0; i < layer->glyphRun.glyphCount; i++) {
            const Outline outline = glyph_outline(layer->glyphRun.fontFace, layer->glyphRun.glyphIndices[i], 1);
            const Mask shape = Rasterizer(outline, matrix).fill(surface.area);
            fill(surface, &shape, [&](int32_t, int32_t) { return color; });
        }
    }
    write(surface, out);
    return true;
}

}  // namespace

bool draw_color_glyph(IDWriteFactory3* factory, IDWriteFontFace3* face, uint16_t glyph, float size, float x, ColorGlyph& out) {
    const Matrix matrix{ size, 0, 0, size, x, 0 };
    return draw_paint_tree(face, glyph, matrix, out) || draw_layers(factory, face, glyph, matrix, out);
}

}  // namespace dia
