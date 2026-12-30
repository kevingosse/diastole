#pragma once
#include <cstdint>
#include <string_view>

namespace dia {

// Shown as a colour emoji unless the text asks for something else.
bool is_emoji(char32_t c);

// Belongs to the character before it, in the same font: accents, variation selectors, emoji modifiers, joiners.
bool joins_previous(char32_t c);

// Has no picture of its own, and is no reason to look for another font.
bool is_invisible(char32_t c);

// Where Chromium on Windows looks for a character that none of the CSS families has.
struct FallbackPlan {
    std::wstring_view first, second;    // families, comma separated
    const wchar_t* language;            // for DirectWrite, which is asked in the end
};
FallbackPlan plan_fallback(char32_t c);

}  // namespace dia
