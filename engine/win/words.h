#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dia {

// Where the words of a UTF-8 text end, by Unicode's rules (UAX #29): spaces and punctuation are words, too, and Chinese,
// Japanese and Thai are looked up in dictionaries. Returns how many there are, and writes nothing if they don't fit.
// 0 if the system can't tell.
size_t find_words(std::string_view text, uint32_t* out, size_t capacity);

}  // namespace dia
