#pragma once
#include "fonts.h"

namespace dia {

// Turns text into positioned glyphs with DirectWrite's OpenType engine.
class Shaper {
public:
    explicit Shaper(Fonts& fonts);

    // Returns the number of glyphs. Writes nothing if they don't fit.
    size_t shape(uint32_t font, float size, uint32_t features, std::string_view text, dia_glyph* out, size_t capacity);

private:
    struct FontRun { uint32_t first, end, face; };                              // in UTF-16 units
    struct ScriptRun { uint32_t first, end; DWRITE_SCRIPT_ANALYSIS script; };

    void decode(std::string_view text);
    void find_fonts(uint32_t font);
    void find_scripts();
    bool shape_run(const FontRun& run, const ScriptRun& script, float size, uint32_t features);
    bool needs_kerning_table(uint32_t face, const DWRITE_SCRIPT_ANALYSIS& script);

    Fonts& fonts_;
    ComPtr<IDWriteTextAnalyzer> analyzer_;
    DWRITE_SCRIPT_ANALYSIS latin_{};
    std::unordered_map<uint64_t, bool> needs_kerning_table_;    // by script and face

    // Kept from call to call, so that shaping rarely allocates.
    std::vector<char32_t> characters_;
    std::vector<uint32_t> first_unit_;      // of each character, and one more for the end
    std::wstring units_;
    std::vector<uint32_t> byte_;            // where each unit comes from in the UTF-8 text
    std::vector<UINT16> nominal_;           // glyph of each character in the first font
    std::vector<FontRun> font_runs_;
    std::vector<uint32_t> used_fonts_;      // of the system, in this run
    std::vector<ScriptRun> scripts_;
    std::vector<UINT16> clusters_, glyphs_;
    std::vector<DWRITE_SHAPING_TEXT_PROPERTIES> text_properties_;
    std::vector<DWRITE_SHAPING_GLYPH_PROPERTIES> glyph_properties_;
    std::vector<FLOAT> advances_;
    std::vector<DWRITE_GLYPH_OFFSET> offsets_;
    std::vector<INT32> kerning_;
    std::vector<dia_glyph> result_;
};

}  // namespace dia
