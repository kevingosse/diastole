#pragma once
#include <dwrite_3.h>
#include <cstdint>
#include <vector>

namespace dia {

struct ColorGlyph {
    int32_t left = 0, top = 0;          // from the pen position to the top left pixel, y down
    uint32_t width = 0, height = 0;     // 0: blank
    std::vector<uint8_t> pixels;        // RGBA, premultiplied
};

// Draws glyphs that have their own colours (COLR tables, version 0 and 1), like emoji. x is the horizontal position of
// the pen within its pixel. Returns false if the glyph has no colours.
//
// Direct2D could do this too, but its device costs 13 MB as long as it exists, and 5 MB after that.
bool draw_color_glyph(IDWriteFactory3* factory, IDWriteFontFace3* face, uint16_t glyph, float size, float x, ColorGlyph& out);

}  // namespace dia
