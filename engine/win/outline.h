#pragma once
#include <dwrite_3.h>
#include <cstdint>
#include <vector>

namespace dia {

// A path. The verbs are those of dia_platform.glyph_outline.
struct Outline {
    enum Verb : uint8_t { MOVE = 0, LINE = 1, QUADRATIC = 2, CUBIC = 3, CLOSE = 4 };
    std::vector<uint8_t> verbs;
    std::vector<float> points;      // x, y pairs, y down
};

// Of one glyph, with its pen position at 0, 0.
Outline glyph_outline(IDWriteFontFace* face, uint16_t glyph, float size);

}  // namespace dia
