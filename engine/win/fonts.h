#pragma once
#include "device.h"
#include "dia_gpu.h"
#include <dwrite_3.h>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace dia {

// One face of a font file, as DirectWrite draws it.
struct Face {
    ComPtr<IDWriteFont> font;
    ComPtr<IDWriteFontFace3> face;
    dia_font_metrics metrics{};
    uint16_t units_per_em = 0;
    uint16_t space = 0;                 // glyph
    bool colored = false;               // some glyphs are in colour
    bool hinted = false;
    bool kerning_table = false;         // the old kind, from before OpenType
    struct Smoothing { uint16_t max_size; bool vertical; };
    std::vector<Smoothing> smoothing;   // what the font wishes for, by size in pixels

    // How Chromium lets DirectWrite draw it, for a size in device pixels. May round the size.
    DWRITE_RENDERING_MODE rendering_mode(float& size) const;
};

// Finds installed fonts the way Chromium on Windows does.
//
// There are two kinds of handles. One for each request, which remembers the whole family list for characters that the
// first family doesn't have. And one for each face, which shaped glyphs carry.
class Fonts {
public:
    Fonts();

    IDWriteFactory3* factory() const { return factory_.Get(); }

    uint32_t find(std::string_view families, float weight, float stretch, bool italic);
    const Face& face(uint32_t handle) const;            // of either kind
    uint32_t face_handle(uint32_t handle) const;

    // The face for some characters that belong together, when the first family of the request doesn't have them.
    // used: the system's fonts that earlier characters of the same run needed. They are preferred, and a new one is added.
    uint32_t fallback(uint32_t handle, std::u32string_view cluster, bool emoji, std::vector<uint32_t>& used);

private:
    static constexpr uint32_t FACE = 1u << 31;          // in handles

    struct Style {
        DWRITE_FONT_WEIGHT weight;
        DWRITE_FONT_STRETCH stretch;
        DWRITE_FONT_STYLE slant;
        bool operator==(const Style&) const = default;
    };
    struct Request {
        std::string families;
        Style style;
        uint32_t face;                                  // index
        std::wstring family;                            // that it was found in
        std::vector<std::wstring> others;               // families after the first one that was found
        std::unordered_map<std::u32string, uint32_t> listed, system;    // faces by characters, NONE if there isn't one
    };

    static constexpr uint32_t NONE = UINT32_MAX;
    // All of these return the index of a face, or NONE.
    uint32_t find_face(std::wstring_view family, Style style);
    uint32_t find_face(std::wstring_view families, Style style, std::u32string_view cluster);   // which has these characters
    uint32_t add_face(IDWriteFont* font);
    uint32_t search_list(const Request& request, std::u32string_view cluster, bool emoji);
    uint32_t search_system(const Request& request, std::u32string_view cluster);
    uint32_t ask_directwrite(const Request& request, std::u32string_view cluster, const wchar_t* language);

    ComPtr<IDWriteFactory3> factory_;
    ComPtr<IDWriteFontCollection> collection_;
    ComPtr<IDWriteFontFallback> system_fallback_;
    std::wstring interface_font_ = L"Segoe UI";         // of Windows' own menus: system-ui
    std::vector<Request> requests_;
    std::vector<Face> faces_;
};

}  // namespace dia
