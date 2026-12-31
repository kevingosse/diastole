#pragma once
#include <array>
#include <cstdint>

namespace dia {

// Text gets stronger or lighter depending on its own colour: 256 coverage values for each of 8 luminances.
constexpr uint32_t CONTRAST_ROWS = 8;
std::array<uint8_t, 256 * CONTRAST_ROWS> text_contrast();

}  // namespace dia
