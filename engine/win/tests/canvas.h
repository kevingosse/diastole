#pragma once
#include "dia_gpu.h"
#include "png.h"
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace test {

struct Color { float r = 0, g = 0, b = 0, a = 1; };
constexpr Color rgb(uint32_t hex, float alpha = 1) {
    return { float(hex >> 16 & 255) / 255, float(hex >> 8 & 255) / 255, float(hex & 255) / 255, alpha };
}
constexpr Color NONE{ 0, 0, 0, 0 }, BLACK{}, WHITE{ 1, 1, 1 };

struct Point { float x, y; };
struct Rect { float x, y, w, h; };
struct Matrix { float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0; };      // as in CSS matrix()
Matrix rotate(float degrees, float cx, float cy);
// CSS perspective() rotateX() rotateY() rotateZ() translateZ(), in this order. Degrees and pixels.
struct Tilt { float perspective = 800, x = 0, y = 0, z = 0, closer = 0; };
// Where a part of a sheet appears that is tilted around its middle. All of it has to be in front of the viewer.
Rect seen(const Rect& part, const Rect& sheet, const Tilt& tilt);

// Corners in the order top left, top right, bottom right, bottom left.
struct Radii {
    std::array<float, 4> x{}, y{};
    Radii() = default;
    Radii(float all) { x.fill(all); y.fill(all); }
    Radii(float across, float down) { x.fill(across); y.fill(down); }
    Radii(std::array<float, 4> across, std::array<float, 4> down) : x(across), y(down) {}
    Radii(std::array<float, 4> each) : x(each), y(each) {}
};

struct Stop { Color color; float at; };

struct Gradient {
    enum Shape { LINEAR, RADIAL, CONIC } shape = LINEAR;
    float angle = 180;                      // degrees. Linear: direction, 0 is up. Conic: where it starts
    Point center{}, radius{};               // from the tile's corner
    std::vector<Stop> stops;                // at: 0 to 1 along the line, the radius or the circle
    bool repeating = false, oklab = false;
    Rect tile{};                            // from the box's corner. w 0: as large as the box
    enum Repeat { BOTH, ONLY_X, NEITHER, SPACE } repeat = BOTH;
};

enum class Line { SOLID, DASHED, DOTTED, DOUBLE };
struct Side { float width = 0; Color color; Line line = Line::SOLID; };
struct Border {
    std::array<Side, 4> sides{};            // top, right, bottom, left
    Border() = default;
    Border(float width, Color color, Line line = Line::SOLID) { sides.fill({ width, color, line }); }
    Border(std::array<Side, 4> each) : sides(each) {}
};

struct Shadow { float dx, dy, blur, spread; Color color; bool inset = false; };

struct BoxStyle {
    Color fill = NONE;
    const Gradient* gradient = nullptr;
    Radii radius;
    Border border;
    std::vector<Shadow> shadows;
    float opacity = 1;
    bool hard = false;                      // DIA_NO_AA
};

enum Feature : uint32_t {                   // as in dom.Features
    TABULAR = 1, NO_LIGATURES = 2, NO_KERNING = 4, SMALL_CAPS = 8, SLASHED_ZERO = 16, LINING = 32, OLDSTYLE = 64
};
struct TextStyle {
    const char* family = "Segoe UI";
    float size = 16, weight = 400;
    Color color;
    bool italic = false;
    float line_height = 0;                  // 0: 1.5 times the size
    uint32_t features = 0;
    const Gradient* gradient = nullptr;     // background-clip: text. Needs width
    float width = 0;
    float stretch = 100;
    float raster = 1;                       // take glyphs at this times the size from the atlas, and scale them
};

struct ImageStyle {
    Rect part{};                            // in texels. w 0: everything
    Radii radius;
    bool nearest = false;
    float opacity = 1;
};

struct StrokeStyle { Color color; float width = 1; uint32_t cap = 0; };     // 0 butt, 1 round, 2 square

struct Filter { dia_filter values; std::string css; };
Filter blur(float radius);
Filter drop_shadow(float dx, float dy, float blur, Color color);
Filter grayscale(float amount);
Filter sepia(float amount);
Filter saturate(float amount);
Filter hue_rotate(float degrees);
Filter invert(float amount);
Filter brightness(float amount);
Filter contrast(float amount);

struct LayerStyle {
    float opacity = 1;
    uint32_t blend = DIA_NORMAL;
    std::vector<Filter> filters;
};

// Describes a picture twice at the same time: as HTML for Chromium, and as the dia_frame that a painter would make of
// it. All lengths are in CSS pixels.
class Canvas {
public:
    Canvas(const dia_platform& platform, float width, float height, float scale, Color background = WHITE);
    ~Canvas();
    Canvas(const Canvas&) = delete;

    void box(const Rect& rect, const BoxStyle& style);
    void text(float x, float y, std::string_view text, const TextStyle& style);
    void image(const Rect& rect, const Bitmap& picture, const ImageStyle& style = {});
    void line(Point from, Point to, const StrokeStyle& style);
    void arc(Point center, float radius, float start, float sweep, const StrokeStyle& style);   // degrees, clockwise from +x
    // As a mask, with raster times as many texels as pixels.
    void path(const std::vector<Point>& corners, Color color, const Gradient* gradient = nullptr, float raster = 1);

    // Everything until the matching pop is drawn inside. They can be nested.
    void push_transform(const Matrix& matrix);
    void push_clip(const Rect& rect, const Radii& radius = {});
    void push_clip_polygon(const std::vector<Point>& corners, bool even_odd = false);
    void push_clip_path(const std::vector<Point>& corners);             // as a mask
    void push_layer(const Rect& bounds, const LayerStyle& style);
    // Content that fits in rect, seen at an angle: turned around the middle of rect. Not inside of turned groups.
    void push_sheet(const Rect& rect, const Tilt& tilt, const LayerStyle& style = {});
    // mask-image. cut_out: the gradient takes away instead of keeping.
    void push_mask(const Rect& rect, const Gradient& gradient, bool cut_out = false);
    void pop();

    void backdrop(const Rect& rect, const Radii& radius, const std::vector<Filter>& filters);
    void tilted_backdrop(const Rect& rect, float radius, const Tilt& tilt, const std::vector<Filter>& filters);
    void blend_shapes(uint32_t blend) { blend_ = blend; }               // boxes and paths, without a layer

    dia_frame frame() const;
    std::string html() const;

private:
    enum class Group { TRANSFORM, CLIP, LAYER, SHEET, MASK };
    struct Open {
        Group group;
        uint32_t transform, clip;           // to go back to
        size_t push = 0;                    // layers: number of the command
        LayerStyle layer;
        std::optional<dia_filter> sheet;
        float raster = 1;                   // how much larger than on screen the sheet is drawn
        Rect mask{};
        Gradient gradient;
        bool cut_out = false;
    };

    dia_inst& add(uint32_t kind, const Rect& rect, Color color);
    void command(const dia_cmd& command);
    void add_filters(dia_cmd& command, const std::vector<Filter>& filters, float raster = 1);
    uint32_t add_paint(const Gradient& gradient, const Rect& box, float scale);
    uint32_t add_clip(const Rect& rect);
    uint32_t add_clip_polygon(const std::vector<Point>& corners, bool even_odd = false);
    void add_glyph_path(uint32_t font, uint32_t glyph, float size, float x, float y, Color color);
    void add_mask(dia_kind kind, const std::vector<std::vector<Point>>& contours, Color color, uint32_t paint, float raster = 1);
    bool only_scaled() const;               // no rotation
    Rect to_device(const Rect& rect) const;
    std::string position(const Rect& rect) const;
    std::string blend_css() const;

    const dia_platform& platform_;
    float width_, height_, scale_;
    Color background_;
    std::string html_;

    std::vector<dia_inst> insts_;
    std::vector<dia_xform> xforms_;
    std::vector<dia_clip> clips_;
    std::vector<dia_paint> paints_;
    std::vector<dia_stop> stops_;
    std::vector<Point> points_;
    std::vector<dia_cmd> cmds_;
    std::vector<dia_filter> filters_;
    std::vector<uint32_t> textures_;

    std::vector<Open> open_;
    uint32_t transform_ = 0, clip_ = 0, blend_ = DIA_NORMAL;
};

}  // namespace test
