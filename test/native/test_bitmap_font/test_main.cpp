#include <unity.h>
#include <cstdint>
#include <vector>
#include "canvas.h"
#include "crop_format.h"
#include "bitmap_font.h"
#include "strip_font.h"

using canvas::Canvas;
using canvas::Colour;
using canvas::Orientation;

void setUp() {}
void tearDown() {}

// A box font: every glyph a solid 8 × 10 block standing on the baseline,
// 10 pixels apart. Each glyph row is one byte, 8 pixels set.
static const std::uint8_t kBoxBits[10] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                          0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const bitmap_font::Glyph kBoxGlyphs[] = {
    {U' ', 0, 0, 0, 0, 0, 10},
    {U'A', 0, 8, 10, 0, 10, 10},
    {U'B', 0, 8, 10, 0, 10, 10},
    {U'ü', 0, 8, 10, 0, 10, 10},
};
static const bitmap_font::Font kBox{kBoxBits, kBoxGlyphs, 4, 10, 0};

void test_text_width_adds_up_the_glyph_advances() {
    TEST_ASSERT_EQUAL(0, bitmap_font::textWidth(kBox, ""));
    TEST_ASSERT_EQUAL(30, bitmap_font::textWidth(kBox, "A B"));
}

void test_a_two_byte_utf8_character_is_one_glyph() {
    TEST_ASSERT_EQUAL(10, bitmap_font::textWidth(kBox, "ü"));
}

void test_characters_the_font_lacks_are_skipped() {
    TEST_ASSERT_EQUAL(20, bitmap_font::textWidth(kBox, "A❤B"));
}

void test_drawable_keeps_only_the_characters_the_font_has() {
    TEST_ASSERT_EQUAL_STRING("A üB", bitmap_font::drawable(kBox, "A❤ ü🎄B").c_str());
    TEST_ASSERT_EQUAL_STRING("", bitmap_font::drawable(kBox, "❤️").c_str());
}

void test_draw_text_puts_glyphs_on_the_baseline_from_x() {
    std::vector<std::uint8_t> frame(crop_format::kBytes, 0x00);
    Canvas c(frame.data(), Orientation::Landscape);

    bitmap_font::drawText(c, kBox, 100, 50, "AB", Colour::Black);

    TEST_ASSERT_EQUAL(Colour::Black, c.get(100, 40));  // top-left of A
    TEST_ASSERT_EQUAL(Colour::Black, c.get(107, 49));  // bottom-right of A
    TEST_ASSERT_EQUAL(Colour::White, c.get(108, 45));  // gap between A and B
    TEST_ASSERT_EQUAL(Colour::Black, c.get(110, 45));  // B
    TEST_ASSERT_EQUAL(Colour::White, c.get(100, 50));  // below the baseline
    TEST_ASSERT_EQUAL(Colour::White, c.get(100, 39));  // above the glyph
}

void test_the_strip_font_has_every_character_german_text_needs() {
    const char32_t needed[] = U"ÄÖÜäöüß€…·–„“‚‘»«éèàçñ0123456789?!,.:;-()&@";
    for (const char32_t* c = needed; *c; ++c) {
        TEST_ASSERT_NOT_NULL_MESSAGE(bitmap_font::find(bitmap_font::kStripFont, *c), "missing glyph");
    }
}

void test_the_strip_font_has_the_letters_of_neighbouring_languages() {
    const char32_t needed[] = U"ŁłŻżŹźĄąĘęŚśĆćŃńČčŘřŠšŽžĚěŮůŐőŰűĞğıŞşȘșȚț";
    for (const char32_t* c = needed; *c; ++c) {
        TEST_ASSERT_NOT_NULL_MESSAGE(bitmap_font::find(bitmap_font::kStripFont, *c), "missing glyph");
    }
}

void test_an_umlaut_is_drawn_taller_than_its_plain_letter() {
    // The dots sit above the capital, so Ä reaches higher than A.
    const bitmap_font::Glyph* plain = bitmap_font::find(bitmap_font::kStripFont, U'A');
    const bitmap_font::Glyph* umlaut = bitmap_font::find(bitmap_font::kStripFont, U'Ä');
    TEST_ASSERT_GREATER_THAN(plain->top, umlaut->top);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_text_width_adds_up_the_glyph_advances);
    RUN_TEST(test_a_two_byte_utf8_character_is_one_glyph);
    RUN_TEST(test_characters_the_font_lacks_are_skipped);
    RUN_TEST(test_drawable_keeps_only_the_characters_the_font_has);
    RUN_TEST(test_draw_text_puts_glyphs_on_the_baseline_from_x);
    RUN_TEST(test_the_strip_font_has_every_character_german_text_needs);
    RUN_TEST(test_the_strip_font_has_the_letters_of_neighbouring_languages);
    RUN_TEST(test_an_umlaut_is_drawn_taller_than_its_plain_letter);
    return UNITY_END();
}
