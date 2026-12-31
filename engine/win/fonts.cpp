#include "fonts.h"
#include "com.h"
#include "unicode.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace dia {
namespace {

std::wstring to_utf16(std::string_view text) {
    std::wstring result(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), result.data(), int(result.size()));
    return result;
}

std::wstring lower_case(std::wstring_view text) {
    std::wstring result(text);
    std::ranges::transform(result, result.begin(), [](wchar_t c) { return c < 128 ? wchar_t(std::towlower(c)) : c; });
    return result;
}

struct FamilyName {
    std::wstring name;
    bool quoted;        // then it's never a keyword like sans-serif
};

// Splits a CSS font-family list.
std::vector<FamilyName> parse_families(std::string_view list) {
    std::vector<FamilyName> result;
    std::string name;
    bool quoted = false;
    auto finish = [&] {
        while (!quoted && !name.empty() && name.back() == ' ')
            name.pop_back();
        if (!name.empty())
            result.push_back({ to_utf16(name), quoted });
        name.clear();
        quoted = false;
    };
    for (size_t i = 0; i < list.size(); i++) {
        const char c = list[i];
        if (c == '"' || c == '\'') {
            quoted = true;
            name.clear();
            for (i++; i < list.size() && list[i] != c; i++)
                name += list[i];
        } else if (c == ',') {
            finish();
        } else if (!quoted && !((c == ' ' || c == '\t' || c == '\n') && (name.empty() || name.back() == ' '))) {
            name += c == '\t' || c == '\n' ? ' ' : c;
        }
    }
    finish();
    return result;
}

// Names that belong to no installed family, with what they stand for. Chromium knows the same ones.
std::wstring_view alias(std::wstring_view family) {
    constexpr std::pair<std::wstring_view, std::wstring_view> ALIASES[] = {
        { L"helvetica", L"Arial" }, { L"times", L"Times New Roman" }, { L"courier", L"Courier New" } };
    for (const auto& [name, other] : ALIASES) {
        if (name == family)
            return other;
    }
    return {};
}

std::wstring_view generic_family(std::wstring_view keyword) {
    constexpr std::pair<std::wstring_view, std::wstring_view> FAMILIES[] = {
        { L"sans-serif", L"Arial" }, { L"serif", L"Times New Roman" }, { L"monospace", L"Consolas" },
        { L"cursive", L"Comic Sans MS" }, { L"fantasy", L"Impact" } };
    for (const auto& [name, family] : FAMILIES) {
        if (name == keyword)
            return family;
    }
    return {};
}

DWRITE_FONT_STRETCH to_stretch(float percent) {
    // Chromium takes the semi condensed face for everything narrow, even for 50 %. A UI has to look the same there.
    return percent <= 87.5f ? DWRITE_FONT_STRETCH_SEMI_CONDENSED
        : percent >= 200 ? DWRITE_FONT_STRETCH_ULTRA_EXPANDED : percent >= 150 ? DWRITE_FONT_STRETCH_EXTRA_EXPANDED
        : percent >= 125 ? DWRITE_FONT_STRETCH_EXPANDED : percent >= 112.5f ? DWRITE_FONT_STRETCH_SEMI_EXPANDED
        : DWRITE_FONT_STRETCH_NORMAL;
}

// Windows sees "Segoe UI Semibold" as a weight of the family "Segoe UI", but people write it as a family.
struct NameSuffix {
    std::wstring_view text;
    DWRITE_FONT_WEIGHT weight;          // 0: none
    DWRITE_FONT_STRETCH stretch;        // 0: none
};
constexpr NameSuffix SUFFIXES[] = {
    { L" thin", DWRITE_FONT_WEIGHT_THIN }, { L" extralight", DWRITE_FONT_WEIGHT_EXTRA_LIGHT },
    { L" ultralight", DWRITE_FONT_WEIGHT_EXTRA_LIGHT }, { L" light", DWRITE_FONT_WEIGHT_LIGHT },
    { L" regular", DWRITE_FONT_WEIGHT_NORMAL }, { L" medium", DWRITE_FONT_WEIGHT_MEDIUM },
    { L" demibold", DWRITE_FONT_WEIGHT_SEMI_BOLD }, { L" semibold", DWRITE_FONT_WEIGHT_SEMI_BOLD },
    { L" extrabold", DWRITE_FONT_WEIGHT_EXTRA_BOLD }, { L" ultrabold", DWRITE_FONT_WEIGHT_EXTRA_BOLD },
    { L" black", DWRITE_FONT_WEIGHT_BLACK }, { L" heavy", DWRITE_FONT_WEIGHT_BLACK },
    { L" ultracondensed", {}, DWRITE_FONT_STRETCH_ULTRA_CONDENSED }, { L" extracondensed", {}, DWRITE_FONT_STRETCH_EXTRA_CONDENSED },
    { L" condensed", {}, DWRITE_FONT_STRETCH_CONDENSED }, { L" narrow", {}, DWRITE_FONT_STRETCH_CONDENSED },
    { L" semicondensed", {}, DWRITE_FONT_STRETCH_SEMI_CONDENSED }, { L" semiexpanded", {}, DWRITE_FONT_STRETCH_SEMI_EXPANDED },
    { L" expanded", {}, DWRITE_FONT_STRETCH_EXPANDED }, { L" extraexpanded", {}, DWRITE_FONT_STRETCH_EXTRA_EXPANDED },
    { L" ultraexpanded", {}, DWRITE_FONT_STRETCH_ULTRA_EXPANDED } };

// A table of the font file. Numbers in it are big endian.
class FontTable {
public:
    FontTable(IDWriteFontFace* face, const char (&tag)[5]) : face_(face) {
        BOOL exists = FALSE;
        if (FAILED(face->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG(tag[0], tag[1], tag[2], tag[3]), &data_, &size_, &context_,
                                         &exists)) || !exists)
            size_ = 0;
    }
    ~FontTable() { if (context_) face_->ReleaseFontTable(context_); }
    FontTable(const FontTable&) = delete;

    uint32_t size() const { return size_; }
    uint16_t u16(uint32_t at) const {
        const auto* bytes = static_cast<const uint8_t*>(data_);
        return at + 2 <= size_ ? uint16_t(bytes[at] << 8 | bytes[at + 1]) : uint16_t(0);
    }

private:
    IDWriteFontFace* face_;
    const void* data_ = nullptr;
    UINT32 size_ = 0;
    void* context_ = nullptr;
};

bool has_glyphs(const Face& face, std::u32string_view cluster) {
    for (const char32_t c : cluster) {
        const UINT32 character = c;
        UINT16 glyph = 0;
        if (!is_invisible(c) && (FAILED(face.face->GetGlyphIndices(&character, 1, &glyph)) || glyph == 0))
            return false;
    }
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------------------------- faces

// The rules of Skia. Smoothing in both directions, except where the font says that its hints do a better job.
DWRITE_RENDERING_MODE Face::rendering_mode(float& size) const {
    const long rounded = std::lround(std::round(size * 64) / 64);
    for (const Smoothing& range : smoothing) {
        if (rounded <= range.max_size)
            return range.vertical ? DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC : DWRITE_RENDERING_MODE_NATURAL;
    }
    if (size > 20 || !hinted)
        return DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
    size = std::max(std::round(size * 64) / 64, 1.0f / 64);
    return DWRITE_RENDERING_MODE_NATURAL;
}

uint32_t Fonts::add_face(IDWriteFont* font) {
    ComPtr<IDWriteFont3> compared;
    font->QueryInterface(IID_PPV_ARGS(&compared));
    for (size_t i = 0; i < faces_.size(); i++) {
        if (compared && compared->Equals(faces_[i].font.Get()))
            return uint32_t(i);
    }
    ComPtr<IDWriteFontFace> plain;
    Face face;
    face.font = font;
    if (FAILED(font->CreateFontFace(&plain)) || FAILED(plain.As(&face.face)))
        return NONE;

    DWRITE_FONT_METRICS m;
    plain->GetMetrics(&m);
    const float em = std::max<float>(m.designUnitsPerEm, 1);
    const UINT32 characters[] = { '0', ' ', 'x' };
    UINT16 glyphs[3] = {};
    DWRITE_GLYPH_METRICS zero{}, average{};
    face.face->GetGlyphIndices(characters, 3, glyphs);
    face.face->GetDesignGlyphMetrics(glyphs, 1, &zero, FALSE);
    face.face->GetDesignGlyphMetrics(glyphs + 2, 1, &average, FALSE);
    DWRITE_FONT_METRICS1 box{};
    face.face->GetMetrics(&box);
    face.space = glyphs[1];
    face.units_per_em = m.designUnitsPerEm;
    face.metrics = { m.ascent / em, m.descent / em, m.lineGap / em, m.xHeight / em, m.capHeight / em, zero.advanceWidth / em,
                     -m.underlinePosition / em, m.underlineThickness / em, m.ascent / em, m.descent / em,
                     average.advanceWidth / em, (box.glyphBoxRight - box.glyphBoxLeft) / em };
    const FontTable sizes(face.face.Get(), "OS/2");
    if (sizes.u16(68) != 0) {                                       // sTypoAscender and sTypoDescender
        face.metrics.typo_ascent = int16_t(sizes.u16(68)) / em;
        face.metrics.typo_descent = -int16_t(sizes.u16(70)) / em;
    }
    face.colored = face.face->IsColorFont();
    face.kerning_table = face.face->HasKerningPairs();

    constexpr uint16_t VERTICAL_SMOOTHING = 8;
    const FontTable wishes(face.face.Get(), "gasp"), profile(face.face.Get(), "maxp");
    if (wishes.u16(0) == 1) {
        for (uint32_t i = 0; i < wishes.u16(2) && 4 + i * 4 < wishes.size(); i++)
            face.smoothing.push_back({ wishes.u16(4 + i * 4), (wishes.u16(6 + i * 4) & VERTICAL_SMOOTHING) != 0 });
    }
    face.hinted = profile.u16(0) == 1 && profile.u16(26) != 0;      // version 1.0, maxSizeOfInstructions
    faces_.push_back(std::move(face));
    return uint32_t(faces_.size() - 1);
}

// ---------------------------------------------------------------------------------------------- finding

Fonts::Fonts() {
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
                        reinterpret_cast<IUnknown**>(factory_.GetAddressOf()));
    if (IDWriteFactory* factory = factory_.Get())
        factory->GetSystemFontCollection(&collection_, FALSE);
    NONCLIENTMETRICSW metrics{ sizeof metrics };
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0))
        interface_font_ = metrics.lfMenuFont.lfFaceName;
}

uint32_t Fonts::find_face(std::wstring_view family, Style style) {
    const std::wstring name(family);
    UINT32 index;
    BOOL exists = FALSE;
    ComPtr<IDWriteFontFamily> found;
    ComPtr<IDWriteFont> font;
    if (!collection_ || FAILED(collection_->FindFamilyName(name.c_str(), &index, &exists)))
        return NONE;
    if (exists) {
        if (FAILED(collection_->GetFontFamily(index, &found))
            || FAILED(found->GetFirstMatchingFont(style.weight, style.stretch, style.slant, &font)))
            return NONE;
        return add_face(font.Get());
    }
    const std::wstring lower = lower_case(name);
    if (const std::wstring_view other = alias(lower); !other.empty())
        return find_face(other, style);
    for (const NameSuffix& suffix : SUFFIXES) {
        if (lower.size() > suffix.text.size() && lower.ends_with(suffix.text)) {
            if (suffix.weight)
                style.weight = suffix.weight;
            if (suffix.stretch)
                style.stretch = suffix.stretch;
            return find_face(std::wstring_view(name).substr(0, name.size() - suffix.text.size()), style);
        }
    }
    return NONE;
}

uint32_t Fonts::find(std::string_view families, float weight, float stretch, bool italic) {
    // Whole weights, so that an animated one doesn't leave a request behind for every frame.
    const Style style{ DWRITE_FONT_WEIGHT(std::lround(std::clamp(weight, 1.0f, 999.0f))), to_stretch(stretch),
                       italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL };
    for (size_t i = 0; i < requests_.size(); i++) {
        if (requests_[i].style == style && requests_[i].families == families)
            return uint32_t(i + 1);
    }
    Request request{ std::string(families), style, NONE };
    std::vector<FamilyName> names = parse_families(families);
    names.push_back({ L"Times New Roman", true });          // like in Chromium, at the end of every list
    for (const FamilyName& family : names) {
        const std::wstring lower = lower_case(family.name);
        std::wstring name = family.name;
        if (!family.quoted && lower == L"system-ui")
            name = interface_font_;
        else if (const std::wstring_view generic = generic_family(lower); !family.quoted && !generic.empty())
            name = generic;
        if (request.face != NONE)
            request.others.push_back(name);
        else if ((request.face = find_face(name, request.style)) != NONE)
            request.family = name;
    }
    if (request.face == NONE)
        request.face = find_face(interface_font_, request.style);
    if (request.face == NONE && collection_) {
        ComPtr<IDWriteFontFamily> any;
        ComPtr<IDWriteFont> font;
        if (SUCCEEDED(collection_->GetFontFamily(0, &any)) && SUCCEEDED(any->GetFont(0, &font)))
            request.face = add_face(font.Get());
    }
    requests_.push_back(std::move(request));
    return uint32_t(requests_.size());
}

uint32_t Fonts::face_handle(uint32_t handle) const {
    if (handle & FACE)
        return handle;
    return handle >= 1 && handle <= requests_.size() ? FACE | requests_[handle - 1].face : FACE;
}

const Face& Fonts::face(uint32_t handle) const {
    static const Face nothing;
    const uint32_t index = face_handle(handle) & ~FACE;
    return index < faces_.size() ? faces_[index] : nothing;
}

// ---------------------------------------------------------------------------------------------- fallback

uint32_t Fonts::fallback(uint32_t handle, std::u32string_view cluster, bool emoji, std::vector<uint32_t>& used) {
    if (handle & FACE || handle == 0 || handle > requests_.size())
        return face_handle(handle);
    Request& request = requests_[handle - 1];
    std::u32string key(cluster);
    key += emoji ? U'e' : U't';
    const auto [listed, new_listed] = request.listed.try_emplace(key, NONE);
    if (new_listed)
        listed->second = search_list(request, cluster, emoji);
    if (listed->second != NONE)
        return FACE | listed->second;

    for (const uint32_t face : used) {
        if (has_glyphs(faces_[face & ~FACE], cluster))
            return face;
    }
    const auto [system, new_system] = request.system.try_emplace(std::move(key), NONE);
    if (new_system)
        system->second = search_system(request, cluster);
    if (system->second == NONE)
        return FACE | request.face;
    used.push_back(FACE | system->second);
    return used.back();
}

uint32_t Fonts::find_face(std::wstring_view families, Style style, std::u32string_view cluster) {
    while (!families.empty()) {
        const size_t comma = std::min(families.find(L','), families.size());
        const uint32_t face = find_face(families.substr(0, comma), style);
        if (face != NONE && has_glyphs(faces_[face], cluster))
            return face;
        families.remove_prefix(std::min(comma + 1, families.size()));
    }
    return NONE;
}

// Looks where the CSS says, and for emoji in the emoji font before that.
uint32_t Fonts::search_list(const Request& request, std::u32string_view cluster, bool emoji) {
    if (emoji) {
        if (const uint32_t face = find_face(L"Segoe UI Emoji,Segoe UI Symbol", request.style, cluster); face != NONE)
            return face;
        if (has_glyphs(faces_[request.face], cluster))
            return request.face;
    }
    for (const std::wstring& family : request.others) {
        if (const uint32_t face = find_face(family, request.style, cluster); face != NONE)
            return face;
    }
    return NONE;
}

uint32_t Fonts::search_system(const Request& request, std::u32string_view cluster) {
    if (request.style.slant != DWRITE_FONT_STYLE_NORMAL || request.style.weight >= DWRITE_FONT_WEIGHT_BOLD) {
        const Style plain{ DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL };
        if (const uint32_t face = find_face(request.family, plain, cluster); face != NONE)
            return face;
    }
    const FallbackPlan plan = plan_fallback(cluster[0]);
    for (const std::wstring_view families : { plan.first, plan.second }) {
        if (const uint32_t face = find_face(families, request.style, cluster); face != NONE)
            return face;
    }
    return ask_directwrite(request, cluster, plan.language);
}

uint32_t Fonts::ask_directwrite(const Request& request, std::u32string_view cluster, const wchar_t* language) {
    ComPtr<IDWriteFactory2> factory;
    if (!system_fallback_ && (FAILED(factory_.As(&factory)) || FAILED(factory->GetSystemFontFallback(&system_fallback_))))
        return NONE;
    std::wstring text;
    for (const char32_t c : cluster) {
        if (c >= 0x10000) {
            text += wchar_t(0xD800 + ((c - 0x10000) >> 10));
            text += wchar_t(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            text += wchar_t(c);
        }
    }
    TextSource source(text, language);
    UINT32 length = 0;
    FLOAT scale = 1;
    ComPtr<IDWriteFont> font;
    if (FAILED(system_fallback_->MapCharacters(&source, 0, UINT32(text.size()), collection_.Get(), request.family.c_str(),
                                               request.style.weight, request.style.slant, request.style.stretch, &length, &font,
                                               &scale)) || !font)
        return NONE;
    return add_face(font.Get());
}

}  // namespace dia
