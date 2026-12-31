#include "scenes.h"
#include <cmath>
#include <numbers>
#include <string>

namespace test {
namespace {

constexpr Color BLUE = rgb(0x3b82f6), RED = rgb(0xef4444), GREEN = rgb(0x22c55e), AMBER = rgb(0xf59e0b), VIOLET = rgb(0x8b5cf6),
                INK = rgb(0x111827), GRAY = rgb(0x6b7280), PALE = rgb(0xe5e7eb);

std::vector<Point> star(float x, float y, float outer, float inner, int tips) {
    std::vector<Point> points;
    for (int i = 0; i < tips * 2; i++) {
        const float angle = std::numbers::pi_v<float> * float(i) / float(tips), r = i % 2 ? inner : outer;
        points.push_back({ std::round((x + r * std::sin(angle)) * 100) / 100, std::round((y - r * std::cos(angle)) * 100) / 100 });
    }
    return points;
}

// Lines that cross themselves, for the fill rules.
std::vector<Point> pentagram(float x, float y, float radius) {
    std::vector<Point> points;
    for (int i = 0; i < 5; i++) {
        const float angle = std::numbers::pi_v<float> * 4 * float(i) / 5;
        points.push_back({ std::round((x + radius * std::sin(angle)) * 100) / 100, std::round((y - radius * std::cos(angle)) * 100) / 100 });
    }
    return points;
}

Bitmap photo(uint32_t width, uint32_t height) {
    Bitmap bitmap = make_bitmap(width, height);
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            const float u = float(x) / float(width), v = float(y) / float(height);
            const float wave = 0.5f + 0.5f * std::sin(u * 23 + 5 * std::sin(v * 9)), rings = 0.5f + 0.5f * std::cos(40 * std::hypot(u - 0.6f, v - 0.4f));
            uint8_t* pixel = bitmap.at(x, y);
            pixel[0] = uint8_t(255 * (0.2f + 0.8f * wave * v));
            pixel[1] = uint8_t(255 * (0.1f + 0.6f * rings));
            pixel[2] = uint8_t(255 * (1 - 0.7f * u));
            pixel[3] = 255;
        }
    }
    return bitmap;
}

// Hard edges and transparent parts.
Bitmap icon(uint32_t size) {
    Bitmap bitmap = make_bitmap(size, size);
    for (uint32_t y = 0; y < size; y++) {
        for (uint32_t x = 0; x < size; x++) {
            const float dx = float(x) + 0.5f - float(size) / 2, dy = float(y) + 0.5f - float(size) / 2, r = std::hypot(dx, dy) / float(size);
            const bool ring = r < 0.48f && r > 0.3f, bar = std::abs(dx) < float(size) * 0.08f && r < 0.3f;
            const Color c = ring ? RED : bar ? BLUE : NONE;
            uint8_t* pixel = bitmap.at(x, y);
            pixel[0] = uint8_t(c.r * 255);
            pixel[1] = uint8_t(c.g * 255);
            pixel[2] = uint8_t(c.b * 255);
            pixel[3] = uint8_t(c.a * 255);
        }
    }
    return bitmap;
}

// ---------------------------------------------------------------------------------------------- boxes

void boxes(Canvas& c) {
    c.box({ 10, 10, 60, 40 }, { .fill = BLUE });
    c.box({ 80, 10, 60, 40 }, { .fill = BLUE, .radius = 4 });
    c.box({ 150, 10, 60, 40 }, { .fill = BLUE, .radius = 12 });
    c.box({ 220, 10, 60, 40 }, { .fill = BLUE, .radius = 100 });
    c.box({ 290, 10, 40, 40 }, { .fill = BLUE, .radius = 20 });
    c.box({ 340, 10, 60, 40 }, { .fill = BLUE, .radius = { 30, 20 } });
    c.box({ 10, 60, 60, 40 }, { .fill = RED, .radius = { { 0, 8, 16, 24 } } });
    c.box({ 80, 60, 60, 40 }, { .fill = RED, .radius = { { 30, 5, 30, 5 }, { 10, 30, 10, 30 } } });
    c.box({ 150, 60, 60, 40 }, { .fill = rgb(0xef4444, 0.5f), .radius = 12 });
    c.box({ 220, 60, 60, 40 }, { .fill = RED, .radius = 12, .opacity = 0.3f });
    c.box({ 290, 60, 1, 40 }, { .fill = INK });
    c.box({ 295, 60, 40, 1 }, { .fill = INK });
    c.box({ 295, 65, 3, 3 }, { .fill = INK, .radius = 1.5f });
    c.box({ 303, 65, 4, 4 }, { .fill = INK, .radius = 2 });
    c.box({ 312, 65, 6, 6 }, { .fill = INK, .radius = 3 });
    c.box({ 322, 65, 9, 9 }, { .fill = INK, .radius = 4.5f });
    c.box({ 340, 60, 60, 40 }, { .fill = INK, .radius = 1 });
    // Neighbours must not show the background between them.
    for (int i = 0; i < 20; i++)
        c.box({ 10 + float(i) * 7, 110, 7, 30 }, { .fill = GREEN, .hard = i % 2 == 0 });
    for (int i = 0; i < 6; i++)
        c.box({ 160, 110 + float(i) * 5, 60, 5 }, { .fill = i % 2 ? AMBER : VIOLET });
    c.box({ 230, 110, 170, 30 }, { .fill = PALE, .radius = 6 });
    c.box({ 231, 111, 168, 28 }, { .fill = WHITE, .radius = 5 });
}

void transformed(Canvas& c) {
    c.push_transform(rotate(15, 70, 60));
    c.box({ 30, 30, 80, 60 }, { .fill = BLUE });
    c.pop();
    c.push_transform(rotate(15, 180, 60));
    c.box({ 140, 30, 80, 60 }, { .fill = RED, .radius = 14, .border = { 4, INK } });
    c.pop();
    c.push_transform(rotate(45, 290, 60));
    c.box({ 260, 30, 60, 60 }, { .fill = GREEN, .radius = { 30, 12 }, .border = { 1, INK } });
    c.pop();
    c.push_transform({ 1.5f, 0, 0, 0.75f, 330, 20 });
    c.box({ 10, 10, 50, 80 }, { .fill = AMBER, .radius = 12, .border = { 3, INK } });
    c.pop();
    c.push_transform({ 1, 0.2f, -0.5f, 1, 60, 120 });
    c.box({ 10, 10, 80, 50 }, { .fill = VIOLET, .radius = 8 });
    c.pop();
    c.push_transform({ 0.1f, 0, 0, 0.1f, 160, 130 });
    c.box({ 0, 0, 600, 500 }, { .fill = BLUE, .radius = 100, .border = { 20, INK } });
    c.pop();
    c.push_transform({ 1, 0, 0, 1, 0.5f, 0.25f });
    c.box({ 240, 130, 60, 50 }, { .fill = RED });
    c.box({ 310, 130, 60, 50 }, { .fill = RED, .radius = 10, .border = { 1, INK } });
    c.pop();
    c.push_transform({ -1, 0, 0, 1, 460, 0 });
    c.box({ 20, 130, 60, 50 }, { .fill = GREEN, .radius = { { 25, 0, 10, 0 } } });
    c.pop();
}

void borders(Canvas& c) {
    c.box({ 10, 10, 80, 50 }, { .border = { 1, INK } });
    c.box({ 100, 10, 80, 50 }, { .radius = 8, .border = { 1, INK } });
    c.box({ 190, 10, 80, 50 }, { .fill = PALE, .radius = 10, .border = { 5, BLUE } });
    c.box({ 280, 10, 80, 50 }, { .fill = PALE, .radius = 10, .border = { 5, rgb(0x3b82f6, 0.5f) } });
    c.box({ 370, 10, 80, 50 }, { .fill = PALE, .radius = 4, .border = { 10, RED } });
    using enum Line;
    c.box({ 10, 70, 80, 50 }, { .fill = PALE, .border = { { { { 1, INK }, { 4, INK }, { 8, INK }, { 12, INK } } } } });
    c.box({ 100, 70, 80, 50 }, { .fill = PALE, .radius = 20, .border = { { { { 1, INK }, { 4, INK }, { 8, INK }, { 12, INK } } } } });
    c.box({ 190, 70, 80, 50 }, { .fill = PALE, .border = { { { { 8, BLUE }, { 8, RED }, { 8, GREEN }, { 8, AMBER } } } } });
    c.box({ 280, 70, 80, 50 }, { .fill = PALE, .radius = 16, .border = { { { { 8, BLUE }, { 8, RED }, { 8, GREEN }, { 8, AMBER } } } } });
    c.box({ 370, 70, 80, 50 }, { .fill = PALE, .radius = 16, .border = { { { { 2, BLUE }, { 6, RED }, { 10, GREEN }, { 4, AMBER } } } } });
    c.box({ 10, 130, 80, 50 }, { .border = { { { {}, {}, { 1, GRAY }, {} } } } });
    c.box({ 100, 130, 80, 50 }, { .fill = PALE, .radius = 8, .border = { { { {}, {}, {}, { 4, BLUE } } } } });
    c.box({ 190, 130, 80, 50 }, { .fill = PALE, .radius = 25, .border = { { { { 3, BLUE }, {}, {}, {} } } } });
    c.box({ 280, 130, 50, 50 }, { .radius = 25, .border = { { { { 5, BLUE }, { 5, PALE }, { 5, PALE }, { 5, PALE } } } } });
    c.box({ 370, 130, 80, 50 }, { .fill = PALE, .border = { { { { 6, rgb(0xef4444, 0.5f) }, { 6, BLUE }, { 6, rgb(0xef4444, 0.5f) }, { 6, BLUE } } } } });
}

void dashes(Canvas& c) {
    using enum Line;
    int x = 0;
    for (const Line line : { DASHED, DOTTED, DOUBLE }) {
        const float left = 10 + float(x++) * 150;
        c.box({ left, 10, 60, 40 }, { .border = { 1, INK, line } });
        c.box({ left + 70, 10, 60, 40 }, { .border = { 2, INK, line } });
        c.box({ left, 60, 60, 40 }, { .border = { 3, INK, line } });
        c.box({ left + 70, 60, 60, 40 }, { .border = { 5, INK, line } });
        c.box({ left, 110, 60, 40 }, { .radius = 12, .border = { 1, BLUE, line } });
        c.box({ left + 70, 110, 60, 40 }, { .radius = 12, .border = { 2, BLUE, line } });
        c.box({ left, 160, 60, 40 }, { .radius = 12, .border = { 4, BLUE, line } });
        c.box({ left + 70, 160, 60, 40 }, { .radius = 20, .border = { 6, BLUE, line } });
        c.box({ left, 210, 130, 30 }, { .fill = PALE, .border = { { { {}, {}, { 3, RED, line }, {} } } } });
    }
}

void shadows(Canvas& c) {
    c.box({ 20, 20, 60, 40 }, { .fill = WHITE, .shadows = { { 0, 0, 10, 0, BLACK } } });
    c.box({ 120, 20, 60, 40 }, { .fill = WHITE, .radius = 10, .shadows = { { 0, 4, 12, 0, rgb(0, 0.5f) } } });
    c.box({ 220, 20, 60, 40 }, { .fill = WHITE, .radius = 20, .shadows = { { 5, 5, 0, 0, RED } } });
    c.box({ 320, 20, 60, 40 }, { .fill = WHITE, .radius = 8, .shadows = { { 0, 0, 0, 4, BLUE } } });
    c.box({ 420, 20, 60, 40 }, { .fill = WHITE, .radius = 8, .shadows = { { 0, 0, 0, 2, WHITE }, { 0, 0, 0, 4, BLUE } } });
    // Tailwind's shadow-md, shadow-xl
    c.box({ 20, 90, 60, 40 }, { .fill = WHITE, .radius = 6, .shadows = { { 0, 4, 6, -1, rgb(0, 0.1f) }, { 0, 2, 4, -2, rgb(0, 0.1f) } } });
    c.box({ 120, 90, 60, 40 }, { .fill = WHITE, .radius = 6, .shadows = { { 0, 20, 25, -5, rgb(0, 0.4f) }, { 0, 8, 10, -6, rgb(0, 0.4f) } } });
    c.box({ 220, 90, 60, 40 }, { .fill = WHITE, .radius = { 30, 12 }, .shadows = { { 0, 4, 14, 3, BLACK } } });
    c.box({ 320, 90, 60, 40 }, { .fill = WHITE, .radius = { { 0, 20, 5, 12 } }, .shadows = { { 0, 0, 16, 0, BLACK } } });
    c.box({ 420, 90, 40, 40 }, { .fill = WHITE, .radius = 20, .shadows = { { 0, 0, 30, 5, VIOLET } } });
    // Nothing is drawn under a translucent box
    c.box({ 20, 170, 60, 40 }, { .fill = rgb(0x3b82f6, 0.3f), .radius = 10, .shadows = { { 0, 4, 10, 0, BLACK } } });
    c.box({ 120, 170, 60, 40 }, { .radius = 10, .border = { 2, RED }, .shadows = { { 6, 6, 4, 0, BLACK } } });
    // Inside
    c.box({ 220, 170, 60, 40 }, { .fill = WHITE, .shadows = { { 0, 0, 10, 0, BLACK, true } } });
    c.box({ 320, 170, 60, 40 }, { .fill = AMBER, .radius = 14, .shadows = { { 0, 3, 5, 0, rgb(0, 0.6f), true } } });
    c.box({ 420, 170, 60, 40 }, { .fill = PALE, .radius = 14, .border = { 3, GRAY }, .shadows = { { 4, 4, 0, 2, RED, true } } });
    c.box({ 20, 240, 60, 40 }, { .fill = PALE, .radius = 14, .shadows = { { 0, 1, 0, 0, rgb(0xffffff, 0.9f), true }, { 0, 2, 6, 0, rgb(0, 0.5f) } } });
    c.box({ 120, 240, 160, 60 }, { .fill = WHITE, .radius = 16, .shadows = { { 0, 0, 80, 0, rgb(0, 0.5f) } } });
    c.box({ 320, 240, 160, 60 }, { .fill = PALE, .radius = 30, .shadows = { { 0, 0, 40, 0, rgb(0, 0.8f), true } } });
}

// ---------------------------------------------------------------------------------------------- gradients

void gradients(Canvas& c) {
    using G = Gradient;
    auto show = [&](float x, float y, const Gradient& gradient, float w = 90, float h = 60) {
        c.box({ x, y, w, h }, { .gradient = &gradient, .radius = 8 });
    };
    show(10, 10, { .angle = 90, .stops = { { BLUE, 0 }, { RED, 1 } } });
    show(110, 10, { .angle = 45, .stops = { { BLUE, 0 }, { WHITE, 0.3f }, { RED, 1 } } });
    show(210, 10, { .angle = 200, .stops = { { BLUE, 0 }, { rgb(0x3b82f6, 0), 1 } } });
    show(310, 10, { .angle = 90, .stops = { { BLUE, 0 }, { BLUE, 0.4f }, { AMBER, 0.4f }, { RED, 0.7f }, { GREEN, 0.7f }, { GREEN, 1 } } });
    show(410, 10, { .angle = 135, .stops = { { rgb(0x000000, 0.15f), 0 }, { rgb(0x000000, 0.15f), 0.05f }, { NONE, 0.05f }, { NONE, 0.1f } }, .repeating = true });
    show(10, 80, { .shape = G::RADIAL, .center = { 45, 30 }, .radius = { 45, 30 }, .stops = { { WHITE, 0 }, { BLUE, 1 } } });
    show(110, 80, { .shape = G::RADIAL, .center = { 20, 10 }, .radius = { 80, 80 }, .stops = { { AMBER, 0 }, { RED, 0.5f }, { INK, 1 } } });
    show(210, 80, { .shape = G::RADIAL, .center = { 45, 30 }, .radius = { 20, 20 }, .stops = { { WHITE, 0 }, { WHITE, 0.5f }, { VIOLET, 0.5f }, { VIOLET, 1 } }, .repeating = true });
    show(310, 80, { .shape = G::CONIC, .angle = 0, .center = { 45, 30 }, .stops = { { RED, 0 }, { AMBER, 0.33f }, { BLUE, 0.66f }, { RED, 1 } } });
    show(410, 80, { .shape = G::CONIC, .angle = 45, .center = { 30, 30 }, .stops = { { PALE, 0 }, { PALE, 0.25f }, { GRAY, 0.25f }, { GRAY, 0.5f } }, .repeating = true });
    show(10, 150, { .angle = 90, .stops = { { rgb(0x0000ff), 0 }, { rgb(0xffff00), 1 } }, .oklab = true });
    show(110, 150, { .shape = G::RADIAL, .center = { 45, 30 }, .radius = { 50, 50 }, .stops = { { rgb(0xff0000), 0 }, { rgb(0x00ff00, 0.5f), 1 } }, .oklab = true });
    show(210, 150, { .angle = 0, .stops = { { BLUE, 0 }, { WHITE, 1 } }, .tile = { 0, 0, 15, 15 } });
    show(310, 150, { .shape = G::RADIAL, .center = { 8, 8 }, .radius = { 6, 6 }, .stops = { { INK, 0 }, { INK, 0.2f }, { NONE, 0.2f } }, .tile = { 4, 4, 16, 16 } });
    show(410, 150, { .angle = 90, .stops = { { RED, 0 }, { BLUE, 1 } }, .tile = { 10, 10, 30, 40 }, .repeat = G::ONLY_X });
    show(10, 220, { .angle = 90, .stops = { { RED, 0 }, { BLUE, 1 } }, .tile = { 10, 10, 50, 40 }, .repeat = G::NEITHER });
    show(110, 220, { .angle = 90, .stops = { { GREEN, 0 }, { INK, 1 } }, .tile = { 0, 0, 20, 16 }, .repeat = G::SPACE });
    // A long dark ramp shows banding first
    show(210, 220, { .angle = 90, .stops = { { rgb(0x0b0f19), 0 }, { rgb(0x1c2333), 1 } } }, 290, 60);
}

// ---------------------------------------------------------------------------------------------- text

constexpr const char* PANGRAM = "Sphinx of black quartz, judge my vow 0123456789";

void text_sizes(Canvas& c) {
    float y = 6;
    for (const float size : { 9.f, 10.f, 11.f, 12.f, 13.f, 14.f, 15.f, 16.f, 18.f, 20.f, 22.f, 24.f, 28.f }) {
        c.text(10, y, PANGRAM, { .size = size });
        y += std::round(size * 1.5f);
    }
    c.text(10, y, "Large 48", { .size = 48, .weight = 600 });
    c.text(250, y, "72 px", { .size = 72, .weight = 300, .line_height = 72 });
    c.text(450, 230, "g&", { .size = 300, .weight = 700, .color = rgb(0x3b82f6, 0.5f), .line_height = 300 });
}

void text_weights(Canvas& c) {
    float y = 6;
    for (const float weight : { 100.f, 300.f, 400.f, 500.f, 600.f, 700.f, 800.f, 900.f }) {
        c.text(10, y, "Quick brown fox", { .size = 15, .weight = weight });
        c.text(170, y, "Quick brown fox", { .size = 15, .weight = weight, .italic = true });
        c.text(330, y, "Quick brown fox", { .family = "Bahnschrift", .size = 15, .weight = weight });
        y += 24;
    }
    const char* families[] = { "system-ui", "sans-serif", "serif", "monospace", "'Cascadia Code'", "Consolas", "Georgia", "Verdana",
                               "'Segoe UI Semibold'", "'Segoe UI Variable Text'", "Nonexistent, Calibri", "'Courier New'" };
    for (int i = 0; i < 12; i++) {
        c.text(10 + float(i % 2) * 240, y, "Family 1234 != fi", { .family = families[i], .size = 14 });
        y += i % 2 ? 24.f : 0.f;
    }
}

void text_colors(Canvas& c) {
    const Color backgrounds[] = { WHITE, PALE, BLUE, rgb(0x1f2937), BLACK };
    const Color colors[] = { BLACK, INK, GRAY, RED, BLUE, rgb(0x9ca3af), PALE, WHITE };
    for (int column = 0; column < 5; column++) {
        const float x = float(column) * 100;
        c.box({ x, 0, 100, 200 }, { .fill = backgrounds[column] });
        for (int row = 0; row < 8; row++)
            c.text(x + 8, 4 + float(row) * 24, "Handgloves", { .size = 13, .color = colors[row] });
    }
    const Gradient gradient{ .angle = 90, .stops = { { BLUE, 0 }, { VIOLET, 0.5f }, { RED, 1 } } };
    c.text(8, 200, "Gradient text", { .size = 36, .weight = 700, .gradient = &gradient, .width = 260 });
    c.text(280, 206, "Half transparent", { .size = 20, .color = rgb(0x111827, 0.5f) });
    c.text(280, 232, "Translucent on white", { .size = 13, .color = rgb(0x000000, 0.6f) });
}

void text_features(Canvas& c) {
    const char* figures = "10:47 $1,911.70";
    c.text(10, 6, figures, { .size = 18 });
    c.text(200, 6, figures, { .size = 18, .features = TABULAR });
    c.text(390, 6, figures, { .size = 18, .features = OLDSTYLE });
    c.text(10, 36, "0O slashed", { .family = "'Cascadia Code'", .size = 16, .features = SLASHED_ZERO });
    c.text(200, 36, "a != b => fi", { .family = "'Cascadia Code'", .size = 16 });
    c.text(390, 36, "a != b => fi", { .family = "'Cascadia Code'", .size = 16, .features = NO_LIGATURES });
    c.text(10, 66, "AVATAR To Ty We.", { .size = 20 });
    c.text(200, 66, "AVATAR To Ty We.", { .size = 20, .features = NO_KERNING });
    c.text(390, 66, "office fluffy", { .family = "Calibri", .size = 20 });
    c.text(10, 100, "Small Caps", { .family = "Calibri", .size = 20, .features = SMALL_CAPS });
    c.text(200, 100, "123 lining", { .family = "Georgia", .size = 20, .features = LINING });
    c.text(390, 100, "123 default", { .family = "Georgia", .size = 20 });
}

void text_fallback(Canvas& c) {
    c.text(10, 6, "Mixed \u4e2d\u6587 \u65e5\u672c\u8a9e \ud55c\uad6d\uc5b4 \u0395\u03bb\u03bb\u03b7\u03bd\u03b9\u03ba\u03ac \u0420\u0443\u0441\u0441\u043a\u0438\u0439", { .size = 16 });
    c.text(10, 36, "\u2192 \u2713 \u2717 \u2605 \u25cf \u25b2 \u221e \u2248 \u2318 \u23ce \u260e", { .size = 18 });
    c.text(10, 66, "e\u0301 n\u0303 a\u030a \u1ec7 z\u0306\u0308 \u0e44\u0e17\u0e22 \u0939\u093f\u0928\u094d\u0926\u0940", { .size = 18 });
    c.text(260, 36, "Consolas \u4e2d\u6587 \u2500\u2502\u250c\u2510", { .family = "Consolas", .size = 16 });
    c.text(260, 66, "Bold \u4e2d\u6587 \u0420\u0443\u0441", { .size = 16, .weight = 700 });
}

void emoji(Canvas& c) {
    const char* row = "\U0001F600\U0001F680\U0001F44D\U0001F3FD\u2764\uFE0F\U0001F468\u200D\U0001F469\u200D\U0001F467\U0001F1EB\U0001F1F7\u2B50\U0001F355";
    c.text(10, 6, row, { .size = 16 });
    c.text(220, 6, row, { .size = 24 });
    c.text(10, 40, row, { .size = 40 });
    c.text(10, 110, "\u2764 \u2764\uFE0E \u2764\uFE0F \u260E \u260E\uFE0F 1\uFE0F\u20E3", { .size = 28 });
    c.text(280, 110, "Text \U0001F389 here", { .size = 20, .color = rgb(0x111827, 0.5f) });
}

void text_scaled(Canvas& c) {
    c.push_transform({ 1.25f, 0, 0, 1.25f, 0, 0 });
    c.text(10, 6, "Scaled by a transform", { .size = 13 });
    c.pop();
    c.push_transform({ 0.8f, 0, 0, 0.8f, 0, 40 });
    c.text(10, 6, "Smaller than designed", { .size = 16 });
    c.pop();
    c.push_transform(rotate(-10, 0, 0));
    c.text(0, 90, "Turned text as a path", { .size = 20 });
    c.pop();
}

// ---------------------------------------------------------------------------------------------- clips

void clips(Canvas& c) {
    const Gradient stripes{ .angle = 45, .stops = { { BLUE, 0 }, { BLUE, 0.05f }, { AMBER, 0.05f }, { AMBER, 0.1f } }, .repeating = true };
    auto content = [&](float x, float y) { c.box({ x - 20, y - 20, 140, 120 }, { .gradient = &stripes }); };
    c.push_clip({ 10, 10, 90, 70 });
    content(10, 10);
    c.pop();
    c.push_clip({ 110, 10, 90, 70 }, 20);
    content(110, 10);
    c.pop();
    c.push_clip({ 210, 10, 90, 70 }, 20);
    c.push_clip({ 230, 0, 60, 60 }, 30);
    content(210, 10);
    c.pop();
    c.pop();
    // A clip inside of a turned clip
    c.push_transform(rotate(20, 360, 50));
    c.push_clip({ 320, 20, 80, 60 }, 10);
    c.push_transform(rotate(-40, 360, 50));
    c.push_clip({ 330, 20, 60, 60 }, 12);
    content(320, 10);
    c.pop();
    c.pop();
    c.pop();
    c.pop();
    c.push_clip_polygon(star(55, 135, 45, 20, 5));
    content(10, 90);
    c.pop();
    c.push_clip_polygon(pentagram(155, 135, 45), true);
    content(110, 90);
    c.pop();
    c.push_clip_polygon(pentagram(255, 135, 45), false);
    content(210, 90);
    c.pop();
    c.push_clip_path(star(355, 135, 45, 30, 9));
    content(310, 90);
    c.pop();
    c.push_transform({ 2, 0, 0, 0.5f, 400, 60 });
    c.push_clip({ 5, 60, 40, 180 }, 20);
    c.box({ 0, 50, 60, 200 }, { .fill = GREEN });
    c.pop();
    c.pop();
    c.push_clip({ 410, 10, 90, 40 }, 12);
    c.text(415, 14, "Text is cut off here", { .size = 20 });
    c.pop();
}

void masks(Canvas& c) {
    const Gradient gradient{ .angle = 90, .stops = { { BLUE, 0 }, { RED, 1 } } };
    c.path(star(50, 50, 40, 18, 5), INK);
    c.path(star(150, 50, 40, 32, 12), rgb(0x8b5cf6, 0.5f));
    c.path(star(250, 50, 40, 8, 4), INK, &gradient);
    c.path({ { 310, 10 }, { 390, 12 }, { 312, 90 } }, GREEN);
    c.push_transform(rotate(17, 450, 50));
    c.path(star(450, 50, 40, 18, 5), AMBER);
    c.pop();
    // mask-image
    const Gradient fade{ .angle = 90, .stops = { { BLACK, 0 }, { BLACK, 0.5f }, { NONE, 1 } } };
    c.push_mask({ 10, 100, 230, 60 }, fade);
    c.box({ 10, 100, 230, 60 }, { .fill = BLUE, .radius = 10 });
    c.text(20, 110, "Fades out to the right side", { .size = 18, .color = WHITE });
    c.pop();
    const Gradient spot{ .shape = Gradient::RADIAL, .center = { 60, 30 }, .radius = { 60, 30 }, .stops = { { BLACK, 0.4f }, { NONE, 1 } } };
    c.push_mask({ 260, 100, 120, 60 }, spot);
    c.box({ 260, 100, 120, 60 }, { .gradient = &gradient });
    c.pop();
}

void images(Canvas& c) {
    const Bitmap picture = photo(256, 192), sign = icon(24);
    c.image({ 10, 10, 128, 96 }, picture);
    c.image({ 150, 10, 60, 45 }, picture);
    c.image({ 150, 65, 24, 18 }, picture, { .radius = 4 });
    c.image({ 220, 10, 96, 96 }, picture, { .part = { 40, 20, 64, 64 }, .radius = 48 });
    c.image({ 330, 10, 96, 96 }, sign);
    c.image({ 440, 10, 96, 96 }, sign, { .nearest = true });
    c.image({ 10, 120, 24, 24 }, sign);
    c.image({ 44, 120, 16, 16 }, sign);
    c.image({ 70, 120, 100, 40 }, picture, { .radius = { 20, 10 }, .opacity = 0.5f });
    c.push_transform(rotate(12, 260, 150));
    c.image({ 210, 120, 100, 60 }, picture, { .radius = 8 });
    c.pop();
    c.image({ 330, 120, 200, 60 }, picture, { .part = { 0, 60, 200, 60 } });
}

void strokes(Canvas& c) {
    for (uint32_t cap = 0; cap < 3; cap++) {
        const float x = float(cap) * 160;
        c.line({ x + 20, 20 }, { x + 80, 20 }, { INK, 10, cap });
        c.line({ x + 20, 40 }, { x + 80, 70 }, { BLUE, 6, cap });
        c.line({ x + 100, 20 }, { x + 100, 70 }, { RED, 1, cap });
        c.line({ x + 110, 20 }, { x + 140, 70 }, { RED, 1, cap });
        c.line({ x + 120, 20 }, { x + 150, 70 }, { INK, 0.5f, cap });
        c.arc({ x + 50, 120 }, 30, -90, 120, { GREEN, 8, cap });
        c.arc({ x + 120, 120 }, 25, 30, 270, { VIOLET, 12, cap });
    }
    c.arc({ 40, 200 }, 20, 0, 360, { INK, 1 });
    c.arc({ 100, 200 }, 20, 0, 360, { PALE, 6 });
    c.arc({ 100, 200 }, 20, -90, 250, { BLUE, 6, 1 });
    c.push_transform({ 1.5f, 0, 0, 1.5f, 80, -100 });
    c.arc({ 80, 200 }, 15, 10, 200, { AMBER, 5, 1 });
    c.line({ 110, 190 }, { 180, 210 }, { AMBER, 5, 1 });
    c.pop();
}

// ---------------------------------------------------------------------------------------------- layers

void layers(Canvas& c) {
    auto circles = [&](float x, float y) {
        c.box({ x, y, 40, 40 }, { .fill = RED, .radius = 20 });
        c.box({ x + 25, y, 40, 40 }, { .fill = GREEN, .radius = 20 });
        c.box({ x + 12, y + 20, 40, 40 }, { .fill = BLUE, .radius = 20 });
    };
    circles(10, 10);
    c.push_layer({ 90, 10, 65, 60 }, { .opacity = 0.5f });
    circles(90, 10);
    c.pop();
    c.push_layer({ 170, 10, 65, 60 }, { .opacity = 0.7f });
    circles(170, 10);
    c.push_layer({ 170, 10, 65, 60 }, { .opacity = 0.5f });
    c.box({ 180, 20, 45, 40 }, { .fill = INK });
    c.text(184, 24, "Deep", { .size = 16, .color = WHITE });
    c.pop();
    c.pop();
    c.push_clip({ 250, 10, 60, 60 }, 20);
    c.push_layer({ 250, 10, 65, 60 }, { .opacity = 0.6f });
    circles(248, 10);
    c.pop();
    c.pop();
    // Single shapes with a blend mode, on the page and in a transparent group
    const uint32_t modes[] = { DIA_MULTIPLY, DIA_SCREEN, DIA_PLUS_LIGHTER };
    for (int i = 0; i < 3; i++) {
        const float x = 10 + float(i) * 80;
        c.box({ x, 90, 70, 30 }, { .fill = i ? INK : PALE });
        c.blend_shapes(modes[i]);
        circles(x, 85);
        c.blend_shapes(DIA_NORMAL);
        c.push_layer({ x, 160, 70, 70 }, {});
        c.box({ x, 170, 70, 25 }, { .fill = rgb(0xf59e0b, 0.5f) });
        c.blend_shapes(modes[i]);
        circles(x, 165);
        c.blend_shapes(DIA_NORMAL);
        c.pop();
    }
    // The same over a translucent box in a group with opacity
    c.push_layer({ 250, 85, 140, 60 }, { .opacity = 0.8f, .blend = DIA_MULTIPLY });
    circles(250, 85);
    c.text(320, 90, "Group", { .size = 18, .weight = 700, .color = RED });
    c.pop();
}

void blend_modes(Canvas& c) {
    const Gradient rainbow{ .angle = 90, .stops = { { rgb(0xff0000), 0 }, { rgb(0xffff00), 0.2f }, { rgb(0x00ff00), 0.4f },
        { rgb(0x00ffff), 0.6f }, { rgb(0x0000ff), 0.8f }, { rgb(0xff00ff), 1 } } };
    const Gradient fade{ .angle = 180, .stops = { { WHITE, 0 }, { rgb(0x808080), 0.5f }, { rgb(0x000000, 0), 1 } } };
    const Gradient tint{ .angle = 180, .stops = { { rgb(0x204080), 0 }, { rgb(0xe0a040), 0.7f }, { rgb(0xe0a040, 0.3f), 1 } } };
    for (uint32_t mode = 0; mode <= DIA_PLUS_LIGHTER; mode++) {
        const float x = 10 + float(mode % 6) * 80, y = 10 + float(mode / 6) * 70;
        c.box({ x, y, 70, 60 }, { .gradient = &rainbow });
        c.box({ x, y, 35, 60 }, { .gradient = &fade });
        c.push_layer({ x + 8, y + 8, 54, 44 }, { .blend = mode });
        c.box({ x + 8, y + 8, 54, 44 }, { .gradient = &tint, .radius = 10 });
        c.pop();
    }
}

void filters(Canvas& c) {
    const Bitmap picture = photo(120, 90);
    auto show = [&](int number, const std::vector<Filter>& list) {
        const float x = 20 + float(number % 5) * 100, y = 20 + float(number / 5) * 90;
        c.push_layer({ x, y, 70, 50 }, { .filters = list });
        c.box({ x, y, 70, 50 }, { .fill = AMBER, .radius = 8 });
        c.image({ x + 5, y + 5, 40, 30 }, picture, { .radius = 4 });
        c.text(x + 5, y + 26, "Filter", { .size = 16, .weight = 700, .color = INK });
        c.pop();
    };
    show(0, { blur(1) });
    show(1, { blur(3) });
    show(2, { blur(8) });
    show(3, { drop_shadow(0, 4, 6, rgb(0, 0.6f)) });
    show(4, { drop_shadow(4, 4, 0, RED) });
    show(5, { grayscale(1) });
    show(6, { sepia(0.8f) });
    show(7, { saturate(2) });
    show(8, { hue_rotate(90) });
    show(9, { invert(1) });
    show(10, { brightness(0.5f), contrast(1.8f) });
    show(11, { grayscale(1), blur(2) });
    show(12, { blur(0.5f), drop_shadow(0, 0, 10, BLUE) });
    show(13, { contrast(0.5f) });
    show(14, { blur(20) });
}

void backdrops(Canvas& c) {
    const Bitmap picture = photo(256, 192);
    c.image({ 0, 0, 480, 240 }, picture);
    c.text(20, 90, "Text behind the glass panels, all along the line", { .size = 20, .weight = 600, .color = WHITE });
    c.backdrop({ 20, 20, 100, 100 }, 0, { blur(4) });
    c.backdrop({ 140, 20, 100, 100 }, 20, { blur(12) });
    c.box({ 140, 20, 100, 100 }, { .fill = rgb(0xffffff, 0.3f), .radius = 20, .border = { 1, rgb(0xffffff, 0.5f) } });
    c.backdrop({ 260, 20, 100, 100 }, 50, { blur(30), saturate(1.8f) });
    c.backdrop({ 380, 20, 80, 100 }, 10, { grayscale(1) });
    c.backdrop({ 20, 140, 200, 80 }, 16, { blur(2), brightness(0.6f) });
    c.text(36, 160, "Panel", { .size = 24, .color = WHITE });
    c.push_transform(rotate(8, 340, 180));
    c.backdrop({ 260, 145, 160, 60 }, 12, { invert(1) });
    c.pop();
}

// 3D transforms
void sheets(Canvas& c) {
    const Gradient shine{ .angle = 135, .stops = { { rgb(0x4f46e5), 0 }, { rgb(0x9333ea), 1 } } };
    auto card = [&](float x, float y, const Tilt& tilt, const LayerStyle& style = {}) {
        c.push_sheet({ x, y, 160, 100 }, tilt, style);
        c.box({ x, y, 160, 100 }, { .fill = WHITE, .radius = 14, .border = { 2, INK } });
        c.box({ x + 14, y + 14, 28, 28 }, { .gradient = &shine, .radius = 8 });
        c.text(x + 52, y + 12, "Monthly report", { .size = 14, .weight = 600, .color = INK, .line_height = 18 });
        c.text(x + 52, y + 30, "12 of 31 days", { .size = 11, .color = rgb(0x6b7280), .line_height = 14 });
        c.box({ x + 14, y + 56, 132, 1 }, { .fill = rgb(0xe5e7eb) });
        c.text(x + 14, y + 66, "Total  $48,290", { .size = 13, .color = INK, .line_height = 18 });
        c.pop();
    };
    card(20, 20, { .y = 35 });
    card(200, 20, { .x = 60 });
    card(380, 20, { .y = 84 });
    card(20, 150, { .y = -30, .z = 12 });
    card(200, 150, { .x = 20, .y = 200 });          // seen from behind
    card(380, 150, { .y = -4, .closer = -900 });    // far away
    card(20, 280, { .y = 40 }, { .opacity = 0.5f, .filters = { blur(3) } });
    c.box({ 200, 280, 80, 100 }, { .fill = AMBER });
    c.push_clip({ 200, 280, 160, 100 }, 50);
    card(200, 280, { .x = 30 }, { .blend = DIA_MULTIPLY });
    c.pop();
    c.push_clip({ 370, 260, 180, 130 });
    card(380, 280, { .perspective = 70, .x = 30, .y = 66 });        // reaches behind the viewer
    c.pop();
}

void sheets_glass(Canvas& c) {
    const Gradient stripes{ .angle = 45, .stops = { { rgb(0xf97316), 0 }, { rgb(0xf97316), 0.5f }, { rgb(0x0ea5e9), 0.5f }, { rgb(0x0ea5e9), 1 } },
                            .repeating = true, .tile = { 0, 0, 40, 40 } };
    c.box({ 0, 0, 560, 160 }, { .gradient = &stripes });
    auto glass = [&](float x, const Tilt& tilt, float radius) {
        const Rect rect{ x, 30, 150, 100 };
        c.tilted_backdrop(rect, 14, tilt, { blur(radius) });
        c.push_sheet(rect, tilt);
        c.box(rect, { .fill = rgb(0xffffff, 0.35f), .radius = 14, .border = { 1, rgb(0xffffff, 0.6f) } });
        c.text(rect.x + 16, rect.y + 16, "Glass", { .size = 20, .weight = 600, .color = INK });
        c.pop();
    };
    glass(20, { .y = 35 }, 6);
    glass(205, { .x = 45, .z = 10 }, 10);
    glass(390, { .perspective = 300, .y = -40 }, 4);
}

// ---------------------------------------------------------------------------------------------- everything together

void screen(Canvas& c) {
    const Color line = rgb(0xe5e7eb), soft = rgb(0x6b7280);
    c.box({ 0, 0, 200, 480 }, { .fill = rgb(0x0f172a) });
    c.box({ 16, 16, 28, 28 }, { .fill = BLUE, .radius = 8 });
    c.path(star(30, 30, 9, 4, 5), WHITE);
    c.text(52, 18, "Northwind", { .size = 15, .weight = 600, .color = WHITE });
    const char* entries[] = { "Overview", "Orders", "Customers", "Reports", "Settings" };
    for (int i = 0; i < 5; i++) {
        const float y = 64 + float(i) * 36;
        if (i == 1)
            c.box({ 8, y, 184, 32 }, { .fill = rgb(0xffffff, 0.1f), .radius = 6 });
        c.box({ 20, y + 9, 14, 14 }, { .radius = 4, .border = { 1.5f, i == 1 ? WHITE : rgb(0x94a3b8) } });
        c.text(46, y + 6, entries[i], { .size = 13, .weight = i == 1 ? 600.f : 400.f, .color = i == 1 ? WHITE : rgb(0x94a3b8), .line_height = 20 });
    }
    c.text(224, 18, "Orders", { .size = 24, .weight = 700, .color = INK, .line_height = 32 });
    c.text(224, 50, "Last 30 days \u00b7 updated 2 minutes ago", { .size = 13, .color = soft, .line_height = 20 });
    c.box({ 612, 22, 92, 32 }, { .fill = BLUE, .radius = 6, .shadows = { { 0, 1, 2, 0, rgb(0, 0.2f) } } });
    c.text(628, 28, "New order", { .size = 13, .weight = 600, .color = WHITE, .line_height = 20 });
    const char* titles[] = { "Revenue", "Orders", "Returns" };
    const char* values[] = { "$48,290", "1,284", "2.4 %" };
    const char* changes[] = { "+12.5 %", "+3.1 %", "\u22120.4 %" };
    for (int i = 0; i < 3; i++) {
        const float x = 224 + float(i) * 164;
        c.box({ x, 86, 152, 92 }, { .fill = WHITE, .radius = 12, .border = { 1, line }, .shadows = { { 0, 1, 3, 0, rgb(0, 0.1f) }, { 0, 1, 2, -1, rgb(0, 0.1f) } } });
        c.text(x + 16, 98, titles[i], { .size = 12, .color = soft, .line_height = 16 });
        c.text(x + 16, 116, values[i], { .size = 22, .weight = 700, .color = INK, .line_height = 32, .features = TABULAR });
        c.box({ x + 16, 150, 58, 18 }, { .fill = rgb(i < 2 ? 0xdcfce7 : 0xfee2e2), .radius = 9 });
        c.text(x + 24, 151, changes[i], { .size = 11, .weight = 600, .color = rgb(i < 2 ? 0x15803d : 0xb91c1c), .line_height = 16 });
    }
    c.box({ 224, 194, 480, 270 }, { .fill = WHITE, .radius = 12, .border = { 1, line }, .shadows = { { 0, 1, 3, 0, rgb(0, 0.1f) } } });
    c.push_clip({ 225, 195, 478, 268 }, 11);
    c.box({ 225, 195, 478, 36 }, { .fill = rgb(0xf9fafb), .border = { { { {}, {}, { 1, line }, {} } } } });
    const float columns[] = { 240, 330, 480, 600 };
    const char* heads[] = { "ORDER", "CUSTOMER", "STATUS", "TOTAL" };
    for (int i = 0; i < 4; i++)
        c.text(columns[i], 205, heads[i], { .size = 11, .weight = 600, .color = soft, .line_height = 16 });
    const char* names[] = { "Ada Byron", "Kurt G\u00f6del", "Emmy Noether", "\u6797 \u5fb7\u745e", "Sophie Germain", "Alan Turing \U0001F40D" };
    const char* states[] = { "Paid", "Pending", "Paid", "Refunded", "Paid", "Pending" };
    const Color dots[] = { GREEN, AMBER, GREEN, RED, GREEN, AMBER };
    const char* totals[] = { "$1,204.00", "$86.50", "$312.75", "$1,940.20", "$59.99", "$7.10" };
    for (int i = 0; i < 6; i++) {
        const float y = 231 + float(i) * 40;
        if (i == 2)
            c.box({ 225, y, 478, 40 }, { .fill = rgb(0xeff6ff) });
        c.box({ 225, y + 39, 478, 1 }, { .fill = rgb(0xf3f4f6) });
        c.text(columns[0], y + 10, ("#10" + std::to_string(42 - i)).c_str(), { .size = 13, .color = soft, .line_height = 20, .features = TABULAR });
        const Gradient avatar{ .angle = 135, .stops = { { dots[(i + 1) % 6], 0 }, { dots[i], 1 } } };
        c.box({ columns[1], y + 8, 24, 24 }, { .gradient = &avatar, .radius = 12 });
        c.text(columns[1] + 32, y + 10, names[i], { .size = 13, .weight = 500, .color = INK, .line_height = 20 });
        c.box({ columns[2], y + 16, 8, 8 }, { .fill = dots[i], .radius = 4 });
        c.text(columns[2] + 16, y + 10, states[i], { .size = 13, .color = INK, .line_height = 20 });
        c.text(columns[3], y + 10, totals[i], { .size = 13, .color = INK, .line_height = 20, .features = TABULAR });
    }
    c.pop();
    // A menu above it
    c.box({ 520, 280, 150, 116 }, { .fill = WHITE, .radius = 8, .border = { 1, rgb(0, 0.08f) }, .shadows = { { 0, 10, 15, -3, rgb(0, 0.15f) }, { 0, 4, 6, -4, rgb(0, 0.15f) } } });
    const char* actions[] = { "Open", "Duplicate", "Delete\u2026" };
    c.box({ 525, 285, 140, 32 }, { .fill = rgb(0xf3f4f6), .radius = 5 });
    for (int i = 0; i < 3; i++)
        c.text(536, 291 + float(i) * 34, actions[i], { .size = 13, .color = i == 2 ? rgb(0xb91c1c) : INK, .line_height = 20 });
}

// What the other scenes leave out.
void details(Canvas& c) {
    using enum Line;
    // Boxes that layout has not put on whole pixels
    for (int i = 0; i < 9; i++)
        c.box({ 10.25f + float(i) * 13.375f, 10.75f, 13.375f, 20.875f }, { .fill = i % 2 ? BLUE : PALE, .hard = true });
    // Quarter turns and mirror images
    const Gradient gradient{ .angle = 90, .stops = { { BLUE, 0 }, { RED, 1 } } };
    c.push_transform({ 0, 1, -1, 0, 210, 0 });
    c.box({ 10, 10, 60, 40 }, { .gradient = &gradient, .radius = { { 20, 0, 5, 10 } }, .border = { { { { 2, INK }, { 4, GREEN }, { 6, INK }, { 8, GREEN } } } } });
    c.pop();
    c.push_transform({ -1, 0, 0, -1, 290, 80 });
    c.push_clip({ 10, 10, 60, 60 }, { { 30, 0, 10, 0 } });
    c.box({ 5, 5, 60, 60 }, { .fill = AMBER, .shadows = { { 6, 6, 0, 0, RED, true } } });
    c.pop();
    c.pop();
    // Borders of several styles
    c.box({ 300, 10, 70, 50 }, { .border = { { { { 6, BLUE, DOUBLE }, { 6, RED, DOUBLE }, { 9, BLUE, DOUBLE }, { 9, RED, DOUBLE } } } } });
    c.box({ 380, 10, 70, 50 }, { .fill = PALE, .radius = 12, .border = { { { { 3, INK }, { 3, INK, DASHED }, { 3, INK }, { 3, INK, DOTTED } } } } });
    // Masks and glyphs that are scaled on the way to the screen
    c.path(star(45, 85, 35, 15, 5), INK, nullptr, 1.3f);
    c.path(star(125, 85, 35, 15, 5), VIOLET, nullptr, 0.7f);
    c.text(180, 80, "Halfway through", { .size = 20, .raster = 1.2f });
    c.text(180, 105, "\U0001F680 an animation", { .size = 20, .raster = 0.8f });
    // Erasing with DEST_OUT
    const Gradient spot{ .shape = Gradient::RADIAL, .center = { 60, 30 }, .radius = { 60, 30 }, .stops = { { BLACK, 0.2f }, { NONE, 1 } } };
    c.push_mask({ 350, 70, 120, 60 }, spot, true);
    c.box({ 350, 70, 120, 60 }, { .fill = GREEN, .radius = 8 });
    c.pop();
}

constexpr Scene SCENES[] = {
    { "boxes", 410, 150, WHITE, boxes, 0.1f, 0.05f },
    { "transformed", 470, 200, WHITE, transformed, 0.13f, 0.35f },
    { "borders", 460, 190, WHITE, borders, 0.07f, 0.16f },
    { "dashes", 450, 250, WHITE, dashes, 0.12f, 0.42f },
    { "shadows", 500, 320, WHITE, shadows, 0.5f, 0.05f },
    { "gradients", 510, 290, WHITE, gradients, 0.22f, 0.3f },
    { "text_sizes", 800, 560, WHITE, text_sizes, 0.18f, 0.36f },
    { "text_weights", 490, 350, WHITE, text_weights, 0.02f, 0.05f },
    { "text_colors", 500, 260, WHITE, text_colors, 0.03f, 0.05f },
    { "text_features", 560, 140, WHITE, text_features, 0.02f, 0.05f },
    { "text_fallback", 480, 100, WHITE, text_fallback, 0.02f, 0.05f },
    { "text_scaled", 300, 110, WHITE, text_scaled, 0.8f, 2.1f },
    { "emoji", 480, 160, WHITE, emoji, 0.33f, 0.65f },
    { "clips", 510, 190, WHITE, clips, 0.4f, 0.8f },
    { "masks", 510, 170, WHITE, masks, 0.18f, 0.3f },
    { "images", 550, 200, WHITE, images, 0.18f, 0.05f },
    { "strokes", 480, 240, WHITE, strokes, 0.19f, 0.75f },
    { "layers", 400, 240, WHITE, layers, 0.08f, 0.05f },
    { "blend_modes", 490, 220, WHITE, blend_modes, 0.1f, 0.05f },
    { "filters", 520, 280, WHITE, filters, 0.36f, 0.05f },
    { "backdrops", 480, 240, WHITE, backdrops, 0.24f, 0.27f },
    { "sheets", 560, 400, WHITE, sheets, 0.6f, 1.1f },
    { "sheets_glass", 560, 160, WHITE, sheets_glass, 1.5f, 2 },
    { "details", 480, 140, WHITE, details, 1.5f, 3.7f },
    { "screen", 720, 480, rgb(0xf3f4f6), screen, 0.05f, 0.05f },
};

}  // namespace

std::span<const Scene> scenes() { return SCENES; }

}  // namespace test
