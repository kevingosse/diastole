#pragma once
#include "atlas.h"
#include "fonts.h"

namespace dia {

// Remembers where in the atlas each glyph is. Asked for every glyph of every frame, so it's a flat hash table.
class SlotTable {
public:
    const dia_slot* find(uint64_t key) const;
    void insert(uint64_t key, const dia_slot& slot);    // the key must be new
    void clear();

private:
    struct Entry { uint64_t key; dia_slot slot; };      // key 0: empty
    size_t start(uint64_t key) const { return size_t(key * 0x9E3779B97F4A7C15u >> 32) & (entries_.size() - 1); }

    std::vector<Entry> entries_;                        // a power of two, at most half full
    size_t count_ = 0;
};

// Draws glyphs into the atlas, with the shapes that Chromium shows on Windows.
class Glyphs {
public:
    Glyphs(Fonts& fonts, Atlas& atlas) : fonts_(fonts), atlas_(atlas) {}

    // Not valid for blank glyphs and for sizes above LARGEST, for which the outline is meant.
    dia_slot slot(uint32_t font, uint32_t glyph, float size, uint32_t quarter);

    size_t outline(uint32_t font, uint32_t glyph, uint8_t* verbs, size_t verb_capacity, float* values, size_t value_capacity,
                   size_t* value_count) const;

    static constexpr float LARGEST = 256;

private:
    dia_slot draw(const Face& face, uint16_t glyph, float size, uint32_t quarter);

    Fonts& fonts_;
    Atlas& atlas_;
    SlotTable slots_;
    uint32_t generation_ = 0;
    std::vector<uint8_t> subpixels_, coverage_;
};

}  // namespace dia
