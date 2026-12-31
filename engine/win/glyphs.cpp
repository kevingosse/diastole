#include "glyphs.h"
#include "color_glyph.h"
#include "outline.h"
#include <algorithm>
#include <bit>

namespace dia {

const dia_slot* SlotTable::find(uint64_t key) const {
    if (entries_.empty())
        return nullptr;
    for (size_t i = start(key); entries_[i].key != 0; i = (i + 1) & (entries_.size() - 1)) {
        if (entries_[i].key == key)
            return &entries_[i].slot;
    }
    return nullptr;
}

void SlotTable::insert(uint64_t key, const dia_slot& slot) {
    if ((count_ + 1) * 2 > entries_.size()) {
        std::vector<Entry> old(std::max<size_t>(entries_.size() * 2, 512));
        old.swap(entries_);
        count_ = 0;
        for (const Entry& entry : old) {
            if (entry.key != 0)
                insert(entry.key, entry.slot);
        }
    }
    size_t i = start(key);
    while (entries_[i].key != 0)
        i = (i + 1) & (entries_.size() - 1);
    entries_[i] = { key, slot };
    count_++;
}

void SlotTable::clear() {
    std::ranges::fill(entries_, Entry{});
    count_ = 0;
}

dia_slot Glyphs::slot(uint32_t font, uint32_t glyph, float size, uint32_t quarter) {
    if (!(size > 0 && size <= LARGEST) || glyph > UINT16_MAX)
        return {};
    if (generation_ != atlas_.generation()) {
        slots_.clear();
        generation_ = atlas_.generation();
    }
    const uint32_t face = fonts_.face_handle(font) & 0x3FFF;
    quarter &= 3;
    const uint64_t key = uint64_t(face) << 50 | uint64_t(glyph) << 34 | uint64_t(quarter) << 32 | std::bit_cast<uint32_t>(size);
    if (const dia_slot* known = slots_.find(key))
        return *known;

    dia_slot slot = draw(fonts_.face(font), uint16_t(glyph), size, quarter);
    constexpr uint16_t NO_ROOM = 2;
    if (slot.valid == NO_ROOM)
        return {};                              // not remembered, there may be room in the next frame
    if (generation_ != atlas_.generation()) {   // room was made by throwing away all others
        slots_.clear();
        generation_ = atlas_.generation();
    }
    slots_.insert(key, slot);
    return slot;
}

dia_slot Glyphs::draw(const Face& face, uint16_t glyph, float size, uint32_t quarter) {
    constexpr dia_slot BLANK{}, NO_ROOM{ .valid = 2 };
    if (!face.face)
        return BLANK;
    if (face.colored) {
        ColorGlyph picture;
        if (draw_color_glyph(fonts_.factory(), face.face.Get(), glyph, size, quarter * 0.25f, picture)) {
            if (picture.width == 0)
                return BLANK;
            dia_slot slot = atlas_.add(Atlas::COLOR, picture.width, picture.height, picture.pixels.data(), true);
            slot.left = int16_t(picture.left);
            slot.top = int16_t(picture.top);
            return slot.valid ? slot : NO_ROOM;
        }
    }

    const DWRITE_RENDERING_MODE mode = face.rendering_mode(size);
    const FLOAT advance = 0;
    const DWRITE_GLYPH_OFFSET offset{};
    const DWRITE_GLYPH_RUN run{ face.face.Get(), size, 1, &glyph, &advance, &offset, FALSE, 0 };
    const DWRITE_MATRIX transform{ 1, 0, 0, 1, quarter * 0.25f, 0 };
    IDWriteFactory* factory = fonts_.factory();
    ComPtr<IDWriteGlyphRunAnalysis> analysis;
    RECT bounds;
    if (FAILED(factory->CreateGlyphRunAnalysis(&run, 1, &transform, mode, DWRITE_MEASURING_MODE_NATURAL, 0, 0, &analysis))
        || FAILED(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds)))
        return BLANK;
    const uint32_t width = uint32_t(std::max(bounds.right - bounds.left, 0L)), height = uint32_t(std::max(bounds.bottom - bounds.top, 0L));
    if (width == 0 || height == 0)
        return BLANK;
    subpixels_.resize(size_t(width) * height * 3);
    if (FAILED(analysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds, subpixels_.data(), UINT32(subpixels_.size()))))
        return BLANK;
    // Chromium takes the average of the three subpixels when it can't or doesn't want to use them.
    coverage_.resize(size_t(width) * height);
    for (size_t i = 0; i < coverage_.size(); i++)
        coverage_[i] = uint8_t((subpixels_[i * 3] + subpixels_[i * 3 + 1] + subpixels_[i * 3 + 2]) / 3);
    dia_slot slot = atlas_.add(Atlas::COVERAGE, width, height, coverage_.data(), true);
    slot.left = int16_t(bounds.left);
    slot.top = int16_t(bounds.top);
    return slot.valid ? slot : NO_ROOM;
}

size_t Glyphs::outline(uint32_t font, uint32_t glyph, uint8_t* verbs, size_t verb_capacity, float* values, size_t value_capacity,
                       size_t* value_count) const {
    const Face& face = fonts_.face(font);
    Outline outline;
    if (face.face && glyph <= UINT16_MAX)
        outline = glyph_outline(face.face.Get(), uint16_t(glyph), 1);
    *value_count = outline.points.size();
    if (outline.verbs.size() <= verb_capacity && outline.points.size() <= value_capacity) {
        std::ranges::copy(outline.verbs, verbs);
        std::ranges::copy(outline.points, values);
    }
    return outline.verbs.size();
}

}  // namespace dia
