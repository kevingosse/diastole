#pragma once
#include "fonts.h"
#include "glyphs.h"
#include "shaper.h"

namespace dia {

// Everything that dia_platform offers for text.
class Text {
public:
    explicit Text(Atlas& atlas) : shaper_(fonts_), glyphs_(fonts_, atlas) {}

    uint32_t font(std::string_view families, float weight, float stretch, bool italic) {
        return fonts_.find(families, weight, stretch, italic);
    }
    dia_font_metrics metrics(uint32_t font) const { return fonts_.face(font).metrics; }
    size_t shape(uint32_t font, float size, uint32_t features, std::string_view text, dia_glyph* out, size_t capacity) {
        return shaper_.shape(font, size, features, text, out, capacity);
    }
    dia_slot slot(uint32_t font, uint32_t glyph, float size, uint32_t quarter) { return glyphs_.slot(font, glyph, size, quarter); }
    size_t outline(uint32_t font, uint32_t glyph, uint8_t* verbs, size_t verb_capacity, float* points, size_t point_capacity,
                   size_t* point_count) const {
        return glyphs_.outline(font, glyph, verbs, verb_capacity, points, point_capacity, point_count);
    }

private:
    Fonts fonts_;
    Shaper shaper_;
    Glyphs glyphs_;
};

}  // namespace dia
