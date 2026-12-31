#include "unicode.h"
#include <windows.h>
#include <algorithm>
#include <iterator>
#include <string>

namespace dia {
namespace {

struct Range { uint32_t first, last; };

template <size_t N> bool contains(const Range (&ranges)[N], char32_t c) {
    const Range* range = std::ranges::lower_bound(ranges, uint32_t(c), {}, &Range::last);
    return range != std::end(ranges) && c >= range->first;
}

// The properties Emoji_Presentation and Emoji_Modifier_Base. Where only unassigned characters lie between two ranges, they
// are joined.
constexpr Range EMOJI[] = {
    { 0x231A, 0x231B }, { 0x23E9, 0x23EC }, { 0x23F0, 0x23F0 }, { 0x23F3, 0x23F3 }, { 0x25FD, 0x25FE }, { 0x2614, 0x2615 },
    { 0x261D, 0x261D }, { 0x2648, 0x2653 }, { 0x267F, 0x267F }, { 0x2693, 0x2693 }, { 0x26A1, 0x26A1 }, { 0x26AA, 0x26AB }, { 0x26BD, 0x26BE },
    { 0x26C4, 0x26C5 }, { 0x26CE, 0x26CE }, { 0x26D4, 0x26D4 }, { 0x26EA, 0x26EA }, { 0x26F2, 0x26F3 }, { 0x26F5, 0x26F5 },
    { 0x26F9, 0x26FA }, { 0x26FD, 0x26FD }, { 0x2705, 0x2705 }, { 0x270A, 0x270D }, { 0x2728, 0x2728 }, { 0x274C, 0x274C },
    { 0x274E, 0x274E }, { 0x2753, 0x2755 }, { 0x2757, 0x2757 }, { 0x2795, 0x2797 }, { 0x27B0, 0x27B0 }, { 0x27BF, 0x27BF },
    { 0x2B1B, 0x2B1C }, { 0x2B50, 0x2B50 }, { 0x2B55, 0x2B55 }, { 0x1F004, 0x1F004 }, { 0x1F0CF, 0x1F0CF },
    { 0x1F18E, 0x1F18E }, { 0x1F191, 0x1F19A }, { 0x1F1E6, 0x1F1FF }, { 0x1F201, 0x1F201 }, { 0x1F21A, 0x1F21A },
    { 0x1F22F, 0x1F22F }, { 0x1F232, 0x1F236 }, { 0x1F238, 0x1F23A }, { 0x1F250, 0x1F251 }, { 0x1F300, 0x1F320 },
    { 0x1F32D, 0x1F335 }, { 0x1F337, 0x1F37C }, { 0x1F37E, 0x1F393 }, { 0x1F3A0, 0x1F3CC }, { 0x1F3CF, 0x1F3D3 },
    { 0x1F3E0, 0x1F3F0 }, { 0x1F3F4, 0x1F3F4 }, { 0x1F3F8, 0x1F3FA }, { 0x1F400, 0x1F43E }, { 0x1F440, 0x1F440 }, { 0x1F442, 0x1F4FC },
    { 0x1F4FF, 0x1F53D }, { 0x1F54B, 0x1F54E }, { 0x1F550, 0x1F567 }, { 0x1F574, 0x1F575 }, { 0x1F57A, 0x1F57A },
    { 0x1F590, 0x1F590 }, { 0x1F595, 0x1F596 },
    { 0x1F5A4, 0x1F5A4 }, { 0x1F5FB, 0x1F64F }, { 0x1F680, 0x1F6C5 }, { 0x1F6CC, 0x1F6CC }, { 0x1F6D0, 0x1F6D2 },
    { 0x1F6D5, 0x1F6DF }, { 0x1F6EB, 0x1F6EC }, { 0x1F6F4, 0x1F6FC }, { 0x1F7E0, 0x1F7F0 }, { 0x1F90C, 0x1F93A },
    { 0x1F93C, 0x1F945 }, { 0x1F947, 0x1F9FF }, { 0x1FA70, 0x1FAF8 } };

constexpr Range JOINS[] = {
    { 0x0300, 0x036F }, { 0x0483, 0x0489 }, { 0x0591, 0x05BD }, { 0x0610, 0x061A }, { 0x064B, 0x065F }, { 0x0E31, 0x0E31 },
    { 0x0E34, 0x0E3A }, { 0x0E47, 0x0E4E }, { 0x1AB0, 0x1AFF }, { 0x1DC0, 0x1DFF }, { 0x200C, 0x200D }, { 0x20D0, 0x20FF },
    { 0x302A, 0x302F }, { 0x3099, 0x309A }, { 0xFE00, 0xFE0F }, { 0xFE20, 0xFE2F }, { 0x1F3FB, 0x1F3FF },
    { 0xE0020, 0xE007F }, { 0xE0100, 0xE01EF } };

constexpr Range INVISIBLE[] = {
    { 0x0000, 0x001F }, { 0x007F, 0x009F }, { 0x00AD, 0x00AD }, { 0x034F, 0x034F }, { 0x061C, 0x061C }, { 0x115F, 0x1160 },
    { 0x17B4, 0x17B5 }, { 0x180B, 0x180F }, { 0x200B, 0x200F }, { 0x2028, 0x202E }, { 0x2060, 0x206F }, { 0x3164, 0x3164 },
    { 0xFE00, 0xFE0F }, { 0xFEFF, 0xFEFF }, { 0xFFF9, 0xFFFB }, { 0xE0000, 0xE0FFF } };

// Chromium chooses by block and script, with other families for those characters that can also be emoji.
constexpr wchar_t TIMES[] = L"Times New Roman", MATH[] = L"Cambria Math", SYMBOL[] = L"Segoe UI Symbol",
    ARABIC[] = L"Tahoma,Segoe UI", HEBREW[] = L"David,Segoe UI", NIRMALA[] = L"Nirmala UI", HISTORIC[] = L"Segoe UI Historic",
    LEELAWADEE[] = L"Leelawadee UI", ETHIOPIC[] = L"Nyala,Ebrima", GEORGIAN[] = L"Sylfaen,Segoe UI",
    HANGUL[] = L"Noto Sans KR,Noto Sans CJK KR,Malgun Gothic,Gulim",
    KANA[] = L"Noto Sans JP,Noto Sans CJK JP,Meiryo,Yu Gothic,MS PGothic,Microsoft YaHei",
    SIMPLIFIED_HAN[] = L"Noto Sans SC,Noto Sans CJK SC,Microsoft YaHei,simsun",
    TRADITIONAL_HAN[] = L"Noto Sans TC,Noto Sans CJK TC,Microsoft JhengHei,pmingliu",
    HAN[] = L"",        // depends on the user's language
    ANYTHING[] = L"Lucida Sans Unicode";

struct Fallback {
    uint32_t first, last;
    const wchar_t* families;
};
constexpr Fallback FALLBACKS[] = {
    { 0x00AA, 0x02B8, TIMES }, { 0x0370, 0x03E1, TIMES }, { 0x03E2, 0x03EF, SYMBOL }, { 0x03F0, 0x052F, TIMES },
    { 0x0531, 0x058F, L"Segoe UI,Sylfaen" }, { 0x0591, 0x05F4, HEBREW }, { 0x0600, 0x06FF, ARABIC },
    { 0x0750, 0x077F, ARABIC }, { 0x0780, 0x07B1, L"MV Boli" }, { 0x07C0, 0x07FF, L"Ebrima" }, { 0x0870, 0x08FF, ARABIC },
    { 0x0900, 0x0AFF, NIRMALA }, { 0x0B00, 0x0B77, L"Kalinga,Nirmala UI" }, { 0x0B82, 0x0C7F, NIRMALA },
    { 0x0C80, 0x0CF3, L"Tunga,Nirmala UI" }, { 0x0D00, 0x0D7F, NIRMALA }, { 0x0D81, 0x0DF4, L"Iskoola Pota,Nirmala UI" },
    { 0x0E01, 0x0E5B, L"Tahoma,Leelawadee UI" }, { 0x0E81, 0x0EDF, LEELAWADEE }, { 0x0F00, 0x0FDA, L"Microsoft Himalaya" },
    { 0x1000, 0x109F, L"Myanmar Text" }, { 0x10A0, 0x10FF, GEORGIAN }, { 0x1100, 0x11FF, HANGUL }, { 0x1200, 0x1399, ETHIOPIC },
    { 0x13A0, 0x167F, L"Gadugi" }, { 0x1680, 0x16F8, HISTORIC }, { 0x1780, 0x17F9, LEELAWADEE },
    { 0x1800, 0x18AA, L"Mongolian Baiti" }, { 0x18B0, 0x18F5, L"Gadugi" }, { 0x1C90, 0x1CBF, GEORGIAN },
    { 0x1D00, 0x1DBF, TIMES }, { 0x1E00, 0x1FFE, TIMES }, { 0x203C, 0x203C, SYMBOL }, { 0x2049, 0x2049, SYMBOL },
    { 0x2071, 0x209C, TIMES }, { 0x2122, 0x2122, SYMBOL }, { 0x2126, 0x212B, TIMES }, { 0x2139, 0x2139, SYMBOL },
    { 0x2160, 0x2188, TIMES }, { 0x2190, 0x2193, MATH }, { 0x2194, 0x2199, SYMBOL }, { 0x219A, 0x21A8, MATH },
    { 0x21A9, 0x21AA, SYMBOL }, { 0x21AB, 0x2327, MATH }, { 0x2328, 0x2328, SYMBOL }, { 0x2329, 0x23CE, MATH },
    { 0x23CF, 0x23CF, SYMBOL }, { 0x23D0, 0x23EC, MATH }, { 0x23ED, 0x23EF, SYMBOL }, { 0x23F0, 0x23F0, MATH },
    { 0x23F1, 0x23F2, SYMBOL }, { 0x23F3, 0x23F7, MATH }, { 0x23F8, 0x23FA, SYMBOL }, { 0x23FB, 0x23FF, MATH },
    { 0x24C2, 0x24C2, SYMBOL }, { 0x25A0, 0x25A9, MATH }, { 0x25AA, 0x25AB, SYMBOL }, { 0x25AC, 0x25B5, MATH },
    { 0x25B6, 0x25B6, SYMBOL }, { 0x25B7, 0x25BF, MATH }, { 0x25C0, 0x25C0, SYMBOL }, { 0x25C1, 0x25FA, MATH },
    { 0x25FB, 0x25FE, SYMBOL }, { 0x25FF, 0x25FF, MATH }, { 0x2600, 0x27BF, SYMBOL }, { 0x27C0, 0x27FF, MATH },
    { 0x2800, 0x28FF, SYMBOL }, { 0x2900, 0x2933, MATH }, { 0x2934, 0x2935, SYMBOL }, { 0x2936, 0x2AFF, MATH },
    { 0x2B00, 0x2BFF, SYMBOL }, { 0x2C00, 0x2C5F, HISTORIC }, { 0x2C60, 0x2C7F, TIMES }, { 0x2C80, 0x2CFF, SYMBOL },
    { 0x2D00, 0x2D2D, GEORGIAN }, { 0x2D30, 0x2D7F, L"Ebrima" }, { 0x2D80, 0x2DDE, ETHIOPIC }, { 0x2E80, 0x2FD5, HAN },
    { 0x3000, 0x302F, HAN }, { 0x3030, 0x3030, SYMBOL }, { 0x3031, 0x303C, HAN }, { 0x303D, 0x303D, SYMBOL },
    { 0x303E, 0x303F, HAN }, { 0x3041, 0x30FF, KANA }, { 0x3105, 0x312F, TRADITIONAL_HAN }, { 0x3131, 0x318E, HANGUL },
    { 0x31A0, 0x31BF, TRADITIONAL_HAN }, { 0x31F0, 0x31FF, KANA }, { 0x3200, 0x321E, HANGUL }, { 0x3260, 0x327E, HANGUL },
    { 0x3297, 0x3297, SYMBOL }, { 0x3299, 0x3299, SYMBOL }, { 0x32D0, 0x32FE, KANA }, { 0x3300, 0x3357, KANA },
    { 0x3400, 0x4DBF, HAN }, { 0x4E00, 0x9FFF, HAN }, { 0xA000, 0xA4C6, L"Microsoft Yi Baiti" }, { 0xA640, 0xA69F, TIMES },
    { 0xA722, 0xA7FF, TIMES }, { 0xA960, 0xA97C, HANGUL }, { 0xAB30, 0xAB69, TIMES }, { 0xABC0, 0xABF9, NIRMALA },
    { 0xAC00, 0xD7FB, HANGUL }, { 0xF900, 0xFAD9, HAN }, { 0xFB00, 0xFB06, TIMES }, { 0xFB1D, 0xFB4F, HEBREW },
    { 0xFB50, 0xFDFF, ARABIC }, { 0xFE70, 0xFEFC, ARABIC }, { 0xFF01, 0xFF5E, HAN }, { 0xFF66, 0xFF6F, KANA },
    { 0xFF71, 0xFF9D, KANA }, { 0xFFA0, 0xFFDC, HANGUL }, { 0x1D400, 0x1D7FF, MATH }, { 0x1F0A0, 0x1F1FF, SYMBOL },
    { 0x1F202, 0x1F202, SYMBOL }, { 0x1F237, 0x1F237, SYMBOL }, { 0x1F300, 0x1F64F, SYMBOL }, { 0x1F680, 0x1F77F, SYMBOL },
    { 0x1F780, 0x1F7FF, MATH }, { 0x20000, 0x2EBEF, L"simsun-extb" }, { 0x2EBF0, 0x323AF, L"simsun-extg" } };

// Fonts with many characters, for those that the families above don't have.
constexpr wchar_t WIDE[] = L"Tahoma,Arial Unicode MS,Lucida Sans Unicode,Microsoft Sans Serif,Palatino Linotype,MS PGothic,"
                           L"simsun,Gulim,pmingliu",
    WIDE_HAN[] = L"Arial Unicode MS,MS PGothic,simsun,Gulim,pmingliu";

// Name of the language that Windows talks to the user in, like "en-US".
const wchar_t* user_language() {
    static const std::wstring name = [] {
        ULONG count = 0, length = 0;
        GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length);
        std::wstring names(length, L'\0');                 // each ends with a zero
        return GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &length) ? names : std::wstring();
    }();
    return name.c_str();
}

// The same Chinese character looks different in each of these languages.
struct HanStyle { const wchar_t* families; const wchar_t* language; };
HanStyle han_style() {
    static const HanStyle style = [] {
        const std::wstring_view name = user_language();
        if (name.starts_with(L"ja"))
            return HanStyle{ KANA, L"ja" };
        if (name.starts_with(L"ko"))
            return HanStyle{ HANGUL, L"ko" };
        const bool traditional = name.starts_with(L"zh-Hant") || name == L"zh-TW" || name == L"zh-HK" || name == L"zh-MO";
        return traditional ? HanStyle{ TRADITIONAL_HAN, L"zh-Hant" } : HanStyle{ SIMPLIFIED_HAN, L"zh-Hans" };
    }();
    return style;
}

}  // namespace

bool is_emoji(char32_t c) { return contains(EMOJI, c); }
bool joins_previous(char32_t c) { return contains(JOINS, c); }
bool is_invisible(char32_t c) { return contains(INVISIBLE, c); }

FallbackPlan plan_fallback(char32_t c) {
    const Fallback* found = std::ranges::lower_bound(FALLBACKS, uint32_t(c), {}, &Fallback::last);
    if (found == std::end(FALLBACKS) || c < found->first)
        return { ANYTHING, WIDE, user_language() };
    if (found->families == HAN)
        return { han_style().families, WIDE_HAN, han_style().language };
    return { found->families, WIDE, user_language() };
}

}  // namespace dia
