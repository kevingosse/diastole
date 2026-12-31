#include "contrast.h"
#include <algorithm>
#include <cmath>

namespace dia {
namespace {

// Chromium's constants for Windows, checked against its pixels. With these its text on white is a little bolder than
// what DirectWrite computes, and white text on black a little finer.
constexpr float CONTRAST = 1.0f;

float to_linear(float srgb) {
    return srgb <= 0.04045f ? srgb / 12.92f : std::pow((srgb + 0.055f) / 1.055f, 2.4f);
}

float to_srgb(float linear) {
    return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1 / 2.4f) - 0.055f;
}

}  // namespace

// The same table as Skia's SkTMaskGamma: assumes that the background is the opposite of the text colour, blends the
// two in linear light, and looks for the coverage that gives this result with ordinary blending.
std::array<uint8_t, 256 * CONTRAST_ROWS> text_contrast() {
    std::array<uint8_t, 256 * CONTRAST_ROWS> table;
    for (uint32_t row = 0; row < CONTRAST_ROWS; row++) {
        const uint32_t luminance = row << 5 | row << 2 | row >> 1;      // three bits, repeated to fill eight
        const float text = luminance / 255.0f, behind = 1 - text;
        const float linear_text = to_linear(text), linear_behind = to_linear(behind);
        const float contrast = CONTRAST * linear_behind;
        for (uint32_t i = 0; i < 256; i++) {
            float coverage = i / 255.0f;
            coverage += (1 - coverage) * contrast * coverage;
            const float mixed = to_srgb(linear_text * coverage + linear_behind * (1 - coverage));
            const float corrected = (mixed - behind) / (text - behind);
            table[row * 256 + i] = uint8_t(std::lround(255 * std::clamp(corrected, 0.0f, 1.0f)));
        }
    }
    return table;
}

}  // namespace dia
