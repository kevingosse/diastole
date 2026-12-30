#include "shaper.h"
#include "com.h"
#include "unicode.h"
#include <algorithm>

namespace dia {
namespace {

// Bits of dom.Features
enum Feature : uint32_t {
    TABULAR = 1, NO_LIGATURES = 2, NO_KERNING = 4, SMALL_CAPS = 8, SLASHED_ZERO = 16, LINING = 32, OLDSTYLE = 64
};

// Decodes one character and moves on. Anything invalid becomes U+FFFD.
char32_t next_character(std::string_view text, size_t& at) {
    const auto byte = [&](size_t i) { return i < text.size() ? uint8_t(text[i]) : uint8_t(0); };
    const uint8_t lead = byte(at);
    const int length = lead < 0x80 ? 1 : lead >= 0xF0 && lead < 0xF5 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC2 ? 2 : 0;
    char32_t c = length == 1 ? lead : lead & (0xFF >> (length + 1));
    bool valid = length != 0 && lead < 0xF5;
    for (int i = 1; valid && i < length; i++) {
        valid = (byte(at + i) & 0xC0) == 0x80;
        c = c << 6 | (byte(at + i) & 0x3F);
    }
    valid = valid && !(length == 3 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) && !(length == 4 && (c < 0x10000 || c > 0x10FFFF));
    at += valid ? length : 1;
    return valid ? c : U'\uFFFD';
}

// Collects what AnalyzeScript finds.
template <typename Run> class ScriptSink : public StackObject<IDWriteTextAnalysisSink> {
public:
    explicit ScriptSink(std::vector<Run>& runs) : runs_(runs) {}

    HRESULT STDMETHODCALLTYPE SetScriptAnalysis(UINT32 position, UINT32 length, const DWRITE_SCRIPT_ANALYSIS* script) override {
        runs_.push_back({ position, position + length, *script });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetLineBreakpoints(UINT32, UINT32, const DWRITE_LINE_BREAKPOINT*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetBidiLevel(UINT32, UINT32, UINT8, UINT8) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetNumberSubstitution(UINT32, UINT32, IDWriteNumberSubstitution*) override { return S_OK; }

private:
    std::vector<Run>& runs_;
};

// As soon as DirectWrite gets a list of features, it drops those that are on by default. So a list has to name them too.
struct FeatureList {
    DWRITE_FONT_FEATURE features[16];
    DWRITE_TYPOGRAPHIC_FEATURES set{ features, 0 };

    explicit FeatureList(uint32_t bits) {
        if (bits == 0)
            return;
        add(DWRITE_FONT_FEATURE_TAG_GLYPH_COMPOSITION_DECOMPOSITION);
        add(DWRITE_FONT_FEATURE_TAG_LOCALIZED_FORMS);
        add(DWRITE_FONT_FEATURE_TAG_REQUIRED_LIGATURES);
        add(DWRITE_FONT_FEATURE_TAG_MARK_POSITIONING);
        add(DWRITE_FONT_FEATURE_TAG_MARK_TO_MARK_POSITIONING);
        // Letter-spacing and font-variant-ligatures: none turn off all three in Chromium. The arrows of programming fonts
        // are contextual alternates.
        if (!(bits & NO_LIGATURES)) {
            add(DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES);
            add(DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES);
            add(DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_ALTERNATES);
        }
        if (!(bits & NO_KERNING))
            add(DWRITE_FONT_FEATURE_TAG_KERNING);
        if (bits & TABULAR)
            add(DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES);
        if (bits & SMALL_CAPS)
            add(DWRITE_FONT_FEATURE_TAG_SMALL_CAPITALS);
        if (bits & SLASHED_ZERO)
            add(DWRITE_FONT_FEATURE_TAG_SLASHED_ZERO);
        if (bits & LINING)
            add(DWRITE_FONT_FEATURE_TAG_LINING_FIGURES);
        if (bits & OLDSTYLE)
            add(DWRITE_FONT_FEATURE_TAG_OLD_STYLE_FIGURES);
    }
    void add(DWRITE_FONT_FEATURE_TAG tag) { features[set.featureCount++] = { tag, 1 }; }
};

bool is_regional_indicator(char32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }

}  // namespace

Shaper::Shaper(Fonts& fonts) : fonts_(fonts) {
    if (!fonts.factory())
        return;
    fonts.factory()->CreateTextAnalyzer(&analyzer_);
    std::vector<ScriptRun> runs;
    ScriptSink<ScriptRun> sink(runs);
    TextSource source(L"a");
    if (analyzer_ && SUCCEEDED(analyzer_->AnalyzeScript(&source, 0, 1, &sink)) && !runs.empty())
        latin_ = runs[0].script;
}

void Shaper::decode(std::string_view text) {
    characters_.clear();
    first_unit_.clear();
    units_.clear();
    byte_.clear();
    for (size_t at = 0; at < text.size();) {
        const uint32_t start = uint32_t(at);
        char32_t c = next_character(text, at);
        if (c < 0x20)
            c = ' ';                        // tabs and line ends are the layout's business
        characters_.push_back(c);
        first_unit_.push_back(uint32_t(units_.size()));
        if (c >= 0x10000) {
            units_ += wchar_t(0xD800 + ((c - 0x10000) >> 10));
            units_ += wchar_t(0xDC00 + ((c - 0x10000) & 0x3FF));
            byte_.push_back(start);
        } else {
            units_ += wchar_t(c);
        }
        byte_.push_back(start);
    }
    first_unit_.push_back(uint32_t(units_.size()));
}

// Splits the text where the font changes. Emoji look for their own font first, everything else starts with the family
// that was asked for. Characters of one script stay with the system fonts that were already needed for it.
void Shaper::find_fonts(uint32_t font) {
    static_assert(sizeof(char32_t) == sizeof(UINT32));
    font_runs_.clear();
    const uint32_t main = fonts_.face_handle(font);
    const Face& main_face = fonts_.face(font);
    const size_t count = characters_.size();
    nominal_.resize(count);
    if (FAILED(main_face.face->GetGlyphIndices(reinterpret_cast<const UINT32*>(characters_.data()), UINT32(count), nominal_.data())))
        std::ranges::fill(nominal_, UINT16(0));

    size_t script = 0;
    bool was_emoji = false;
    used_fonts_.clear();
    for (size_t first = 0, end; first < count; first = end) {
        const char32_t c = characters_[first];
        const bool flag = is_regional_indicator(c) && first + 1 < count && is_regional_indicator(characters_[first + 1]);
        bool supported = nominal_[first] != 0 || is_invisible(c);
        end = first + (flag ? 2 : 1);
        while (end < count && (joins_previous(characters_[end]) || (characters_[end - 1] == 0x200D && !is_invisible(characters_[end])))) {
            supported = supported && (nominal_[end] != 0 || is_invisible(characters_[end]));
            end++;
        }
        constexpr char32_t AS_TEXT = 0xFE0E, AS_EMOJI = 0xFE0F;
        const std::u32string_view cluster(&characters_[first], end - first);
        const auto has = [&](char32_t selector) { return cluster.find(selector) != cluster.npos; };
        const bool emoji = is_regional_indicator(c) ? flag : (is_emoji(c) && !has(AS_TEXT)) || has(AS_EMOJI);
        const size_t before = script;
        while (script + 1 < scripts_.size() && scripts_[script].end <= first_unit_[first])
            script++;
        if (script != before || emoji != was_emoji)
            used_fonts_.clear();
        was_emoji = emoji;
        const uint32_t face = supported && !emoji ? main : fonts_.fallback(font, cluster, emoji, used_fonts_);
        if (font_runs_.empty() || font_runs_.back().face != face)
            font_runs_.push_back({ first_unit_[first], first_unit_[end], face });
        else
            font_runs_.back().end = first_unit_[end];
    }
}

void Shaper::find_scripts() {
    scripts_.clear();
    const uint32_t count = uint32_t(units_.size());
    const bool simple = std::ranges::all_of(units_, [](wchar_t c) { return c < 0x300 || (c >= 0x2000 && c < 0x2070); });
    if (!simple) {
        TextSource source(units_);
        ScriptSink<ScriptRun> sink(scripts_);
        if (FAILED(analyzer_->AnalyzeScript(&source, 0, count, &sink)))
            scripts_.clear();
    }
    if (scripts_.empty())
        scripts_.push_back({ 0, count, latin_ });
}

// DirectWrite only looks at OpenType kerning. Some fonts, like Segoe UI Italic, just have the old table.
bool Shaper::needs_kerning_table(uint32_t handle, const DWRITE_SCRIPT_ANALYSIS& script) {
    const Face& face = fonts_.face(handle);
    if (!face.kerning_table)
        return false;
    const auto [known, is_new] = needs_kerning_table_.try_emplace(uint64_t(script.script) << 32 | handle, false);
    if (is_new) {
        ComPtr<IDWriteTextAnalyzer2> analyzer;
        DWRITE_FONT_FEATURE_TAG tags[256];
        UINT32 count = 0;
        known->second = SUCCEEDED(analyzer_.As(&analyzer))
            && SUCCEEDED(analyzer->GetTypographicFeatures(face.face.Get(), script, nullptr, 256, &count, tags))
            && std::find(tags, tags + count, DWRITE_FONT_FEATURE_TAG_KERNING) == tags + count;
    }
    return known->second;
}

bool Shaper::shape_run(const FontRun& run, const ScriptRun& script, float size, uint32_t features) {
    const uint32_t first = std::max(run.first, script.first), length = std::min(run.end, script.end) - first;
    const Face& face = fonts_.face(run.face);
    const wchar_t* text = units_.data() + first;
    const FeatureList list(features);
    const DWRITE_TYPOGRAPHIC_FEATURES* sets[] = { &list.set };
    const UINT32 set_count = list.set.featureCount ? 1 : 0;

    clusters_.resize(std::max<size_t>(clusters_.size(), length));
    text_properties_.resize(std::max<size_t>(text_properties_.size(), length));
    UINT32 count = 0;
    size_t room = std::max<size_t>(glyphs_.size(), length * 3 / 2 + 16);
    HRESULT result;
    for (;;) {
        glyphs_.resize(room);
        glyph_properties_.resize(room);
        result = analyzer_->GetGlyphs(text, length, face.face.Get(), FALSE, FALSE, &script.script, nullptr, nullptr,
                                      set_count ? sets : nullptr, set_count ? &length : nullptr, set_count, UINT32(room),
                                      clusters_.data(), text_properties_.data(), glyphs_.data(), glyph_properties_.data(), &count);
        if (result != E_NOT_SUFFICIENT_BUFFER || room > 65536 * 8)
            break;
        room *= 2;
    }
    if (FAILED(result))
        return false;
    advances_.resize(std::max<size_t>(advances_.size(), count));
    offsets_.resize(std::max<size_t>(offsets_.size(), count));
    if (FAILED(analyzer_->GetGlyphPlacements(text, clusters_.data(), text_properties_.data(), length, glyphs_.data(),
                                             glyph_properties_.data(), count, face.face.Get(), size, FALSE, FALSE, &script.script,
                                             nullptr, set_count ? sets : nullptr, set_count ? &length : nullptr, set_count,
                                             advances_.data(), offsets_.data())))
        return false;
    if (count > 1 && !(features & NO_KERNING) && needs_kerning_table(run.face, script.script)) {
        kerning_.resize(std::max<size_t>(kerning_.size(), count));
        if (SUCCEEDED(face.face->GetKerningPairAdjustments(count, glyphs_.data(), kerning_.data()))) {
            const float unit = size / float(std::max<UINT16>(face.units_per_em, 1));
            for (UINT32 glyph = 0; glyph < count; glyph++)
                advances_[glyph] += float(kerning_[glyph]) * unit;
        }
    }

    // clusters_ holds the first glyph of each unit's cluster. A cluster can have several units and several glyphs.
    for (uint32_t unit = 0, next; unit < length; unit = next) {
        bool invisible = true;
        for (next = unit; next < length && clusters_[next] == clusters_[unit]; next++)
            invisible = invisible && is_invisible(text[next]);
        const uint32_t end = next < length ? clusters_[next] : count;
        for (uint32_t glyph = clusters_[unit]; glyph < end; glyph++) {
            result_.push_back({ run.face, invisible ? face.space : glyphs_[glyph], byte_[first + unit],
                                invisible ? 0 : advances_[glyph], offsets_[glyph].advanceOffset, -offsets_[glyph].ascenderOffset });
        }
    }
    return true;
}

size_t Shaper::shape(uint32_t font, float size, uint32_t features, std::string_view text, dia_glyph* out, size_t capacity) {
    constexpr size_t LONGEST = 1u << 24;                    // the layout works in paragraphs
    result_.clear();
    if (!analyzer_ || text.empty() || !fonts_.face(font).face)
        return 0;
    decode(text.substr(0, LONGEST));
    find_scripts();
    find_fonts(font);
    size_t script = 0;
    for (const FontRun& run : font_runs_) {
        while (script + 1 < scripts_.size() && scripts_[script].end <= run.first)
            script++;
        for (size_t i = script; i < scripts_.size() && scripts_[i].first < run.end; i++)
            shape_run(run, scripts_[i], size, features);
    }
    if (result_.size() <= capacity)
        std::ranges::copy(result_, out);
    return result_.size();
}

}  // namespace dia
