// Checks shaped text by numbers. How text looks is compared with Chromium by dia_win_tests.
#include "canvas.h"
#include "make_gpu.h"
#include <algorithm>
#include <cmath>

namespace {

int failures = 0;

void check(bool ok, const char* what, const char* text) {
    if (!ok) {
        std::printf("wrong: %s, \"%s\"\n", what, text);
        failures++;
    }
}

struct Shaper {
    const dia_platform& platform;

    std::vector<dia_glyph> operator()(const char* family, float weight, uint32_t features, std::string_view text,
                                      float size = 100) const {
        const auto bytes = [](std::string_view s) { return reinterpret_cast<const uint8_t*>(s.data()); };
        const std::string_view name = family;
        const uint32_t font = platform.font(platform.self, bytes(name), name.size(), weight, 100, 0);
        std::vector<dia_glyph> glyphs(platform.shape(platform.self, font, size, features, bytes(text), text.size(), nullptr, 0));
        const size_t count = platform.shape(platform.self, font, size, features, bytes(text), text.size(), glyphs.data(), glyphs.size());
        check(count == glyphs.size(), "the same text gives another number of glyphs", name.data());
        return glyphs;
    }
};

float width(const std::vector<dia_glyph>& glyphs) {
    float sum = 0;
    for (const dia_glyph& glyph : glyphs)
        sum += glyph.advance;
    return sum;
}

bool same(const std::vector<dia_glyph>& a, const std::vector<dia_glyph>& b) {
    return std::ranges::equal(a, b, [](const dia_glyph& x, const dia_glyph& y) {
        return x.font == y.font && x.id == y.id && x.at == y.at && std::abs(x.advance - y.advance) < 0.001f
            && std::abs(x.dx - y.dx) < 0.001f && std::abs(x.dy - y.dy) < 0.001f;
    });
}

// Widths that Chromium measures at 100 px. These words have neither digits nor ligatures.
void check_widths(const Shaper& shape) {
    struct Word { const char* text; float regular, semibold, not_kerned; };     // not_kerned is semibold
    for (const Word& word : { Word{ "Voltage", 334.52f, 345.31f, 351.71f }, { "Postcards", 420.36f, 431.88f, 437.01f },
                              { "Static Bloom", 551.22f, 571.19f, 574.07f }, { "Undertow", 435.99f, 452.83f, 450.54f },
                              { "Memory", 369.97f, 385.69f, 381.69f }, { "AV", 119.78f, 125.68f, 131.30f } }) {
        const auto matches = [&](float weight, uint32_t features, float expected) {
            return std::abs(width(shape("system-ui", weight, features, word.text)) - expected) < 0.01f;
        };
        for (const uint32_t features : { 0u, uint32_t(test::TABULAR), uint32_t(test::NO_LIGATURES) }) {
            check(matches(400, features, word.regular), "width at weight 400", word.text);
            check(matches(600, features, word.semibold), "width at weight 600", word.text);
        }
        check(matches(600, test::NO_KERNING, word.not_kerned), "width without kerning", word.text);
    }
}

// Asking for a feature that a text has no use for must not change it.
void check_other_features_stay(const Shaper& shape) {
    struct Sample { const char* family; const char* text; };
    for (const Sample& sample : { Sample{ "Calibri", "office fi ffi Tj AV" }, { "Cambria", "office fi ffi Tj AV" },
                                  { "Gabriola", "office fi ffi Tj AV" }, { "Cascadia Code", "-> => != === www" },
                                  { "Times New Roman", "e\u0301 a\u0323\u0302 o\u0308\u0304" },
                                  { "system-ui", "السلام عليكم ورحمة الله مُحَمَّد" }, { "system-ui", "שָׁלוֹם עברית" },
                                  { "system-ui", "क्षत्रिय हिन्दी श्री" }, { "system-ui", "ภาษาไทย ก็ ที่นี่" },
                                  { "system-ui", "한국어 \u1112\u1161\u11ab" }, { "system-ui", "日本語。「かな」カ\u3099" },
                                  { "system-ui", "👨‍👩‍👧 🇩🇪 👍🏽 ❤️‍🔥" } }) {
        const auto plain = shape(sample.family, 400, 0, sample.text);
        check(!plain.empty() && same(plain, shape(sample.family, 400, test::TABULAR, sample.text)),
              "tabular digits change a text without digits", sample.text);
    }
}

void check_features(const Shaper& shape) {
    const auto plain = shape("Calibri", 400, 0, "office"), split = shape("Calibri", 400, test::NO_LIGATURES, "office");
    check(plain.size() < 6 && split.size() == 6, "ligatures", "office");
    std::vector<uint32_t> joined, single, alone;
    std::ranges::transform(shape("Cascadia Code", 400, 0, "=>!="), std::back_inserter(joined), &dia_glyph::id);
    std::ranges::transform(shape("Cascadia Code", 400, test::NO_LIGATURES, "=>!="), std::back_inserter(single), &dia_glyph::id);
    for (const char* text : { "=", ">", "!", "=" })
        alone.push_back(shape("Cascadia Code", 400, 0, text).at(0).id);
    check(joined != alone && single == alone, "arrows of a programming font", "=>!=");
    for (const char* family : { "Calibri", "Candara", "system-ui" }) {
        const auto digits = shape(family, 400, test::TABULAR, "0123456789");
        check(digits.size() == 10 && std::ranges::all_of(digits, [&](const dia_glyph& d) { return d.advance == digits[0].advance; }),
              "tabular digits have different widths", family);
    }
}

// An animated weight goes through many fractions. They must not become a font each.
void check_weights(const dia_platform& platform) {
    const auto font = [&](float weight) { return platform.font(platform.self, nullptr, 0, weight, 100, 0); };
    check(font(400.1f) == font(400) && font(400.7f) == font(401) && font(400) != font(401), "fractions of weights", "");
}

void check_interface(const Shaper& shape) {
    check(shape("system-ui", 400, 0, "").empty(), "glyphs for nothing", "");
    const auto broken = shape("system-ui", 400, 0, "a\xff\xc3");
    check(broken.size() == 3 && broken[0].at == 0 && broken[1].at == 1 && broken[2].at == 2, "invalid UTF-8", "a");
    const auto glyphs = shape("system-ui", 400, 0, "aé日😀b");
    const uint32_t expected[] = { 0, 1, 3, 6, 10 };
    check(std::ranges::equal(glyphs, expected, {}, &dia_glyph::at), "glyphs come from other bytes of the text", "aé日😀b");
}

}  // namespace

int main() {
    const test::Gpu gpu(dia_gpu_create(nullptr, 16, 16));
    const Shaper shape{ *dia_gpu_platform(gpu.get()) };
    check_widths(shape);
    check_other_features_stay(shape);
    check_features(shape);
    check_interface(shape);
    check_weights(shape.platform);
    if (failures == 0)
        std::puts("All passed");
    return failures != 0;
}
