#include "words.h"

#include <windows.h>
#include <icu.h>

#include <algorithm>
#include <vector>

namespace dia {

namespace {

// Browsers find words with ICU, and Windows brings that along. It's loaded when somebody first double-clicks or presses
// Ctrl and an arrow key.
struct Icu {
    decltype(&utext_openUTF8) open_text = nullptr;
    decltype(&utext_close) close_text = nullptr;
    decltype(&ubrk_open) open = nullptr;
    decltype(&ubrk_setUText) set_text = nullptr;
    decltype(&ubrk_next) next = nullptr;
    decltype(&ubrk_close) close = nullptr;
    bool complete = false;

    Icu() {
        const HMODULE library = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library)
            return;
        const auto find = [&](auto& function, const char* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(reinterpret_cast<void*>(GetProcAddress(library, name)));
            return function != nullptr;
        };
        complete = find(open_text, "utext_openUTF8") && find(close_text, "utext_close") && find(open, "ubrk_open") &&
                   find(set_text, "ubrk_setUText") && find(next, "ubrk_next") && find(close, "ubrk_close");
    }
};

}  // namespace

size_t find_words(std::string_view text, uint32_t* out, size_t capacity) {
    static const Icu icu;
    if (!icu.complete || text.empty() || text.size() > INT32_MAX)
        return 0;
    UErrorCode error = U_ZERO_ERROR;
    std::vector<uint32_t> ends;
    UText source = UTEXT_INITIALIZER;
    icu.open_text(&source, text.data(), int64_t(text.size()), &error);
    if (UBreakIterator* const words = icu.open(UBRK_WORD, "", nullptr, 0, &error)) {
        icu.set_text(words, &source, &error);
        if (U_SUCCESS(error))
            for (int32_t end; (end = icu.next(words)) != UBRK_DONE;)
                ends.push_back(uint32_t(end));
        icu.close(words);
    }
    icu.close_text(&source);
    if (ends.size() <= capacity)
        std::copy(ends.begin(), ends.end(), out);
    return ends.size();
}

}  // namespace dia
