#include <unity.h>
#include <cstdint>
#include <string>
#include <vector>
#include "canvas.h"
#include "caption_strip.h"
#include "crop_format.h"
#include "bitmap_font.h"
#include "strip_font.h"

using canvas::Canvas;
using canvas::Colour;
using canvas::Orientation;

// A box font: every glyph a solid 8 x 10 block on the baseline, 10 pixels apart.
static const std::uint8_t kBoxBits[10] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                          0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const bitmap_font::Glyph kBoxGlyphs[] = {
    {U' ', 0, 0, 0, 0, 0, 10},
    {U'A', 0, 8, 10, 0, 10, 10},
    {U'B', 0, 8, 10, 0, 10, 10},
    {U'\u2026', 0, 8, 10, 0, 10, 10},  // ellipsis
};
static const bitmap_font::Font kBox{kBoxBits, kBoxGlyphs, 4, 10, 0};

// A Crop that is black everywhere, so the strip's white band shows.
static std::vector<std::uint8_t> blackFrame() {
    return std::vector<std::uint8_t>(crop_format::kBytes, 0xFF);
}

void setUp() {}
void tearDown() {}

void test_the_text_names_the_sender_and_the_caption() {
    TEST_ASSERT_EQUAL_STRING("Von Luca · Weihnachten zu Hause",
                             caption_strip::text(bitmap_font::kStripFont, "Luca", "Weihnachten zu Hause").c_str());
}

void test_without_a_caption_the_text_only_names_the_sender() {
    TEST_ASSERT_EQUAL_STRING("Von Oma", caption_strip::text(bitmap_font::kStripFont, "Oma", "").c_str());
}

void test_a_caption_of_only_spaces_counts_as_no_caption() {
    TEST_ASSERT_EQUAL_STRING("Von Oma", caption_strip::text(bitmap_font::kStripFont, "Oma", "   ").c_str());
}

void test_a_caption_the_font_cannot_draw_counts_as_no_caption() {
    TEST_ASSERT_EQUAL_STRING("Von Oma",
                             caption_strip::text(bitmap_font::kStripFont, "Oma", "❤️ 🎄").c_str());
}

void test_emoji_around_a_caption_leave_no_spaces_behind() {
    TEST_ASSERT_EQUAL_STRING(
        "Von Oma · Frohe Weihnachten",
        caption_strip::text(bitmap_font::kStripFont, "Oma 🎅", "🎄 Frohe Weihnachten 🎁").c_str());
}

void test_a_sender_the_font_cannot_draw_leaves_only_the_caption() {
    TEST_ASSERT_EQUAL_STRING("Hallo",
                             caption_strip::text(bitmap_font::kStripFont, "🎅", "Hallo").c_str());
    TEST_ASSERT_EQUAL_STRING("", caption_strip::text(bitmap_font::kStripFont, "🎅", "").c_str());
}

void test_the_strip_is_a_white_band_along_the_bottom_in_landscape() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    caption_strip::draw(c, kBox, "", "");

    int top = 480 - caption_strip::kHeight;
    for (int x = 0; x < 800; ++x) {
        TEST_ASSERT_EQUAL(Colour::Black, c.get(x, top - 1));
        for (int y = top; y < 480; ++y) TEST_ASSERT_EQUAL(Colour::White, c.get(x, y));
    }
}

void test_the_strip_is_a_white_band_along_the_bottom_in_portrait() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    caption_strip::draw(c, kBox, "", "");

    int top = 800 - caption_strip::kHeight;
    for (int x = 0; x < 480; ++x) {
        TEST_ASSERT_EQUAL(Colour::Black, c.get(x, top - 1));
        for (int y = top; y < 800; ++y) TEST_ASSERT_EQUAL(Colour::White, c.get(x, y));
    }
}

void test_the_text_is_black_from_the_left_margin_in_the_middle_of_the_strip() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    caption_strip::draw(c, kBox, "A", "");

    int middle = 480 - caption_strip::kHeight / 2;
    TEST_ASSERT_EQUAL(Colour::White, c.get(15, middle));
    TEST_ASSERT_EQUAL(Colour::Black, c.get(16, middle));
    TEST_ASSERT_EQUAL(Colour::Black, c.get(23, middle));
    TEST_ASSERT_EQUAL(Colour::White, c.get(24, middle));
}

void test_text_that_fits_is_kept_whole() {
    TEST_ASSERT_EQUAL_STRING("AAAA", caption_strip::fit(kBox, "AAAA", 40).c_str());
}

void test_text_that_is_too_wide_is_cut_with_an_ellipsis() {
    TEST_ASSERT_EQUAL_STRING("AA\u2026", caption_strip::fit(kBox, "AAAA", 39).c_str());
}

void test_a_cut_never_ends_in_a_space_before_the_ellipsis() {
    TEST_ASSERT_EQUAL_STRING("A\u2026", caption_strip::fit(kBox, "A AAA", 39).c_str());
}

void test_with_no_room_even_for_the_ellipsis_nothing_is_left() {
    // The ellipsis is 10 wide, so 9 pixels hold nothing at all.
    TEST_ASSERT_EQUAL_STRING("", caption_strip::fit(kBox, "AA", 9).c_str());
    TEST_ASSERT_EQUAL_STRING("", caption_strip::fit(kBox, "AA", -50).c_str());
}

void test_a_very_long_caption_is_cut_like_a_short_one() {
    std::string text = "A A" + std::string(20000, 'B');
    TEST_ASSERT_EQUAL_STRING("A\u2026", caption_strip::fit(kBox, text, 29).c_str());
    TEST_ASSERT_EQUAL_STRING("A ABB\u2026", caption_strip::fit(kBox, text, 60).c_str());
}

void test_long_text_stops_at_the_right_margin() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    caption_strip::draw(c, kBox, std::string(100, 'A'), "");

    int middle = 480 - caption_strip::kHeight / 2;
    for (int x = 784; x < 800; ++x) TEST_ASSERT_EQUAL(Colour::White, c.get(x, middle));
}

void test_a_notice_is_red_at_the_right_margin() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    caption_strip::draw(c, kBox, "A", "B");

    int middle = 480 - caption_strip::kHeight / 2;
    // "B" is 10 wide, so its pen starts at 800 - 16 - 10 = 774.
    TEST_ASSERT_EQUAL(Colour::White, c.get(773, middle));
    TEST_ASSERT_EQUAL(Colour::Red, c.get(774, middle));
    TEST_ASSERT_EQUAL(Colour::Red, c.get(781, middle));
}

void test_with_a_notice_long_text_is_cut_before_it() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    caption_strip::draw(c, kBox, std::string(100, 'A'), "B");

    int middle = 480 - caption_strip::kHeight / 2;
    // Text may run to 774 - 16 (gap) = 758; nothing black between it and the notice.
    for (int x = 758; x < 774; ++x) TEST_ASSERT_EQUAL(Colour::White, c.get(x, middle));
}

void test_a_notice_too_wide_for_any_text_is_never_drawn_over() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    // 44 "B"s are 440 wide: the notice starts at 480 - 16 - 440 = 24, over the text.
    caption_strip::draw(c, kBox, "A", std::string(44, 'B'));

    for (int y = 800 - caption_strip::kHeight; y < 800; ++y) {
        for (int x = 0; x < 480; ++x) TEST_ASSERT_NOT_EQUAL(Colour::Black, c.get(x, y));
    }
}

void test_a_notice_wider_than_the_strip_is_cut_at_its_end() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    // Between the margins there are 448 pixels: 43 "B"s and the ellipsis, 440 wide,
    // from 480 - 16 - 440 = 24.
    caption_strip::draw(c, kBox, "", std::string(60, 'B'));

    int middle = 800 - caption_strip::kHeight / 2;
    for (int x = 0; x < 24; ++x) TEST_ASSERT_EQUAL(Colour::White, c.get(x, middle));
    TEST_ASSERT_EQUAL(Colour::Red, c.get(24, middle));
    for (int x = 464; x < 480; ++x) TEST_ASSERT_EQUAL(Colour::White, c.get(x, middle));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_text_names_the_sender_and_the_caption);
    RUN_TEST(test_without_a_caption_the_text_only_names_the_sender);
    RUN_TEST(test_a_caption_of_only_spaces_counts_as_no_caption);
    RUN_TEST(test_a_caption_the_font_cannot_draw_counts_as_no_caption);
    RUN_TEST(test_emoji_around_a_caption_leave_no_spaces_behind);
    RUN_TEST(test_a_sender_the_font_cannot_draw_leaves_only_the_caption);
    RUN_TEST(test_the_strip_is_a_white_band_along_the_bottom_in_landscape);
    RUN_TEST(test_the_strip_is_a_white_band_along_the_bottom_in_portrait);
    RUN_TEST(test_the_text_is_black_from_the_left_margin_in_the_middle_of_the_strip);
    RUN_TEST(test_text_that_fits_is_kept_whole);
    RUN_TEST(test_text_that_is_too_wide_is_cut_with_an_ellipsis);
    RUN_TEST(test_a_cut_never_ends_in_a_space_before_the_ellipsis);
    RUN_TEST(test_with_no_room_even_for_the_ellipsis_nothing_is_left);
    RUN_TEST(test_a_very_long_caption_is_cut_like_a_short_one);
    RUN_TEST(test_long_text_stops_at_the_right_margin);
    RUN_TEST(test_a_notice_is_red_at_the_right_margin);
    RUN_TEST(test_with_a_notice_long_text_is_cut_before_it);
    RUN_TEST(test_a_notice_too_wide_for_any_text_is_never_drawn_over);
    RUN_TEST(test_a_notice_wider_than_the_strip_is_cut_at_its_end);
    return UNITY_END();
}
