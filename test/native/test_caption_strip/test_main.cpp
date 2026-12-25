#include <unity.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <vector>
#include "canvas.h"
#include "caption_strip.h"
#include "crop_format.h"
#include "bitmap_font.h"
#include "setup_mode.h"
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

// --- The battery icon ---

// The columns of the strip that hold this colour, from first to last.
static std::pair<int, int> columnsOf(const Canvas& c, Colour colour) {
    std::pair<int, int> columns{c.width(), -1};
    for (int x = 0; x < c.width(); ++x) {
        for (int y = c.height() - caption_strip::kHeight; y < c.height(); ++y) {
            if (c.get(x, y) != colour) continue;
            columns.first = std::min(columns.first, x);
            columns.second = std::max(columns.second, x);
        }
    }
    return columns;
}

static std::uint32_t checksum(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t sum = 2166136261u;  // FNV-1a
    for (const std::uint8_t byte : bytes) sum = (sum ^ byte) * 16777619u;
    return sum;
}

void test_the_battery_icon_is_red_at_the_right_margin_in_both_orientations() {
    for (const Orientation orientation : {Orientation::Landscape, Orientation::Portrait}) {
        auto frame = blackFrame();
        Canvas c(frame.data(), orientation);
        caption_strip::draw(c, kBox, "", "", /*batteryLow=*/true);

        // 42 pixels wide, up to the 16 pixels of the margin.
        const auto [first, last] = columnsOf(c, Colour::Red);
        TEST_ASSERT_EQUAL_INT(c.width() - 16 - 42, first);
        TEST_ASSERT_EQUAL_INT(c.width() - 17, last);

        // An outline with one bar at its left end, so mostly empty.
        const int middle = c.height() - caption_strip::kHeight / 2;
        std::string row;
        for (int x = first; x <= last; ++x) row += c.get(x, middle) == Colour::Red ? '#' : '.';
        TEST_ASSERT_EQUAL_STRING("###...#######......................#######", row.c_str());
        // Nothing sticks out of the strip.
        TEST_ASSERT_EQUAL(Colour::Black, c.get(first, c.height() - caption_strip::kHeight - 1));
    }
}

void test_the_notice_and_the_text_make_room_for_the_icon() {
    for (const Orientation orientation : {Orientation::Landscape, Orientation::Portrait}) {
        auto frame = blackFrame();
        Canvas c(frame.data(), orientation);
        // One "B" is 10 wide and ends 16 pixels before the icon; so does the text
        // before the notice.
        caption_strip::draw(c, kBox, std::string(100, 'A'), "B", /*batteryLow=*/true);

        const int icon = c.width() - 16 - 42;
        const int notice = icon - 16 - 10;
        TEST_ASSERT_EQUAL_INT(notice, columnsOf(c, Colour::Red).first);
        TEST_ASSERT_TRUE(columnsOf(c, Colour::Black).second < notice - 16);
        const int middle = c.height() - caption_strip::kHeight / 2;
        for (int x = icon - 16; x < icon; ++x) TEST_ASSERT_EQUAL(Colour::White, c.get(x, middle));
    }
}

void test_without_a_notice_long_text_stops_before_the_icon() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Portrait);
    caption_strip::draw(c, kBox, std::string(100, 'A'), "", /*batteryLow=*/true);
    TEST_ASSERT_TRUE(columnsOf(c, Colour::Black).second < 480 - 16 - 42 - 16);
}

// A session opened by a hold goes on when the battery gets low.
void test_the_notice_of_a_session_opened_by_a_hold_fits_beside_the_icon() {
    auto frame = blackFrame();
    Canvas c(frame.data(), Orientation::Portrait);
    const auto& font = bitmap_font::kStripFont;
    const std::string notice = setup_mode::noticeText(setup_mode::Entry::Hold);
    TEST_ASSERT_EQUAL_STRING(notice.c_str(),
                             caption_strip::fit(font, notice, 480 - 3 * 16 - 42).c_str());
}

// The checksums are from before there was an icon.
void test_without_the_icon_the_strip_is_as_it_always_was() {
    for (const auto& [orientation, expected] : {std::pair{Orientation::Landscape, 0xEB544718u},
                                                std::pair{Orientation::Portrait, 0x0A3B7790u}}) {
        auto frame = blackFrame();
        Canvas c(frame.data(), orientation);
        caption_strip::draw(c, bitmap_font::kStripFont, "Von Luca · Weihnachten zu Hause",
                            "WLAN einrichten", /*batteryLow=*/false);
        TEST_ASSERT_EQUAL_HEX32(expected, checksum(frame));
    }
}

// --- The QR code's panel ---

static const std::vector<std::string> kLogin = {"WLAN Bilderrahmen", "Passwort:", "mmmmmmmmmm",
                                                "192.168.4.1"};

// Black modules everywhere, so that its edges show.
static std::vector<bool> blackModules(int size) { return std::vector<bool>(size * size, true); }

struct Box {
    int left, top, right, bottom;  // the last pixels inside
};

// The pixels of this colour above the strip.
static Box boxOf(const Canvas& c, Colour colour) {
    Box box{c.width(), c.height(), -1, -1};
    for (int y = 0; y < c.height() - caption_strip::kHeight; ++y) {
        for (int x = 0; x < c.width(); ++x) {
            if (c.get(x, y) != colour) continue;
            box = {std::min(box.left, x), std::min(box.top, y), std::max(box.right, x),
                   std::max(box.bottom, y)};
        }
    }
    return box;
}

static std::vector<std::uint8_t> blueFrame() {
    return std::vector<std::uint8_t>(crop_format::kBytes, 0xDD);
}

void test_the_qr_panel_sits_at_the_right_on_top_of_the_strip_in_both_orientations() {
    for (const Orientation orientation : {Orientation::Landscape, Orientation::Portrait}) {
        auto frame = blueFrame();
        Canvas c(frame.data(), orientation);
        caption_strip::drawQr(c, blackModules(29), 29, kLogin);

        // 361 x 377, its bottom on the strip's top.
        const Box white = boxOf(c, Colour::White);
        const int stripTop = c.height() - caption_strip::kHeight;
        TEST_ASSERT_EQUAL_INT(c.width() - 361, white.left);
        TEST_ASSERT_EQUAL_INT(c.width() - 1, white.right);
        TEST_ASSERT_EQUAL_INT(stripTop - 377, white.top);
        TEST_ASSERT_EQUAL_INT(stripTop - 1, white.bottom);
        TEST_ASSERT_TRUE(white.left >= 0 && white.top >= 0);
        // Nothing of the picture shows through.
        for (int y = white.top; y <= white.bottom; ++y) {
            for (int x = white.left; x <= white.right; ++x) {
                TEST_ASSERT_NOT_EQUAL(Colour::Blue, c.get(x, y));
            }
        }
    }
}

void test_the_qr_panel_leaves_the_strip_alone() {
    auto frame = blueFrame();
    Canvas c(frame.data(), Orientation::Portrait);
    caption_strip::drawQr(c, blackModules(29), 29, kLogin);

    for (int y = 800 - caption_strip::kHeight; y < 800; ++y) {
        for (int x = 0; x < 480; ++x) TEST_ASSERT_EQUAL(Colour::Blue, c.get(x, y));
    }
}

// Scanners need four white modules around the code.
void test_the_qr_code_has_5_pixel_modules_and_a_white_border_of_four() {
    for (const auto& [size, whole] : {std::pair{29, 185}, std::pair{33, 205}}) {
        auto frame = blueFrame();
        Canvas c(frame.data(), Orientation::Landscape);
        caption_strip::drawQr(c, blackModules(size), size, {});

        const Box white = boxOf(c, Colour::White);
        const Box black = boxOf(c, Colour::Black);
        TEST_ASSERT_EQUAL_INT(whole, white.right - white.left + 1);
        TEST_ASSERT_EQUAL_INT(20, black.left - white.left);
        TEST_ASSERT_EQUAL_INT(20, black.top - white.top);
        TEST_ASSERT_EQUAL_INT(size * 5, black.right - black.left + 1);
        TEST_ASSERT_EQUAL_INT(size * 5, black.bottom - black.top + 1);
    }
}

void test_each_module_is_where_the_code_has_it() {
    auto frame = blueFrame();
    Canvas c(frame.data(), Orientation::Landscape);
    std::vector<bool> modules(29 * 29, false);
    modules[2 * 29 + 7] = true;  // third row, eighth column

    caption_strip::drawQr(c, modules, 29, {});

    const Box white = boxOf(c, Colour::White);
    const Box black = boxOf(c, Colour::Black);
    TEST_ASSERT_EQUAL_INT(20 + 7 * 5, black.left - white.left);
    TEST_ASSERT_EQUAL_INT(20 + 2 * 5, black.top - white.top);
    TEST_ASSERT_EQUAL_INT(5, black.right - black.left + 1);
    TEST_ASSERT_EQUAL_INT(5, black.bottom - black.top + 1);
}

void test_the_login_lines_stand_under_the_code_in_order() {
    auto frame = blueFrame();
    Canvas c(frame.data(), Orientation::Landscape);
    caption_strip::drawQr(c, std::vector<bool>(29 * 29, false), 29, kLogin);

    // The same lines drawn by hand: from the edge of the code, one under another.
    auto expected = blueFrame();
    Canvas e(expected.data(), Orientation::Landscape);
    const auto& font = bitmap_font::kStripFont;
    const int left = 800 - 361;
    const int top = 480 - 56 - 377;
    e.fillRect(left, top, 361, 377, Colour::White);
    for (int i = 0; i < 4; ++i) {
        bitmap_font::drawText(e, font, left + 20,
                              top + 185 + i * (font.ascent + font.descent) + font.ascent,
                              kLogin[i], Colour::Black);
    }
    TEST_ASSERT_TRUE(frame == expected);
}

void test_without_a_code_the_login_lines_are_still_there() {
    auto frame = blueFrame();
    Canvas c(frame.data(), Orientation::Landscape);
    caption_strip::drawQr(c, {}, 0, kLogin);

    TEST_ASSERT_TRUE(boxOf(c, Colour::Black).right > 0);
}

// A 24-bit BMP of the canvas, which Preview opens.
static void writeBmp(const std::string& path, const Canvas& c) {
    const auto rgb = [](Colour colour) -> std::uint32_t {
        switch (colour) {
            case Colour::White: return 0xFFFFFF;
            case Colour::Green: return 0x258B5E;
            case Colour::Red: return 0xDE0000;
            case Colour::Yellow: return 0xFFFD00;
            case Colour::Blue: return 0x005CD4;
            case Colour::Black: return 0x000000;
        }
        return 0;
    };
    std::string bytes = "BM";
    const auto put = [&](std::uint32_t value, int count) {
        for (int i = 0; i < count; ++i) bytes += static_cast<char>(value >> (8 * i));
    };
    const int size = c.width() * c.height() * 3;  // both widths are multiples of 4
    put(54 + size, 4), put(0, 4), put(54, 4);     // the file's header
    put(40, 4), put(c.width(), 4), put(c.height(), 4), put(1, 2), put(24, 2);
    put(0, 4), put(size, 4), put(0, 16);
    for (int y = c.height() - 1; y >= 0; --y) {
        for (int x = 0; x < c.width(); ++x) put(rgb(c.get(x, y)), 3);
    }
    std::ofstream(path, std::ios::binary) << bytes;
}

// Not a check: writes the panel in Setup Mode for looking at it, if asked to.
// The code is made up and can't be scanned.
void test_dump_the_panel_in_setup_mode() {
    const char* folder = std::getenv("SETUP_DUMP_DIR");
    if (!folder) TEST_IGNORE_MESSAGE("SETUP_DUMP_DIR is not set");
    std::vector<bool> modules(29 * 29);
    for (int i = 0; i < 29 * 29; ++i) modules[i] = (i * i / 7 + i / 3) % 2;
    const auto& font = bitmap_font::kStripFont;
    for (const Orientation orientation : {Orientation::Landscape, Orientation::Portrait}) {
        for (const auto entry : {setup_mode::Entry::Hold, setup_mode::Entry::WifiLost}) {
            auto frame = blueFrame();
            Canvas c(frame.data(), orientation);
            caption_strip::draw(c, font, "Von Luca · Weihnachten zu Hause",
                                setup_mode::noticeText(entry));
            caption_strip::drawQr(c, modules, 29, setup_mode::loginLines("abcdefgh23"));
            writeBmp(std::string(folder) + "/" +
                         (orientation == Orientation::Landscape ? "landscape" : "portrait") +
                         (entry == setup_mode::Entry::Hold ? "-hold" : "-lost") + ".bmp",
                     c);
        }
        auto frame = blueFrame();
        Canvas c(frame.data(), orientation);
        caption_strip::draw(c, font, "Von Luca · Weihnachten zu Hause", "", /*batteryLow=*/true);
        writeBmp(std::string(folder) + "/" +
                     (orientation == Orientation::Landscape ? "landscape" : "portrait") +
                     "-battery.bmp",
                 c);
    }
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
    RUN_TEST(test_the_battery_icon_is_red_at_the_right_margin_in_both_orientations);
    RUN_TEST(test_the_notice_and_the_text_make_room_for_the_icon);
    RUN_TEST(test_without_a_notice_long_text_stops_before_the_icon);
    RUN_TEST(test_the_notice_of_a_session_opened_by_a_hold_fits_beside_the_icon);
    RUN_TEST(test_without_the_icon_the_strip_is_as_it_always_was);
    RUN_TEST(test_the_qr_panel_sits_at_the_right_on_top_of_the_strip_in_both_orientations);
    RUN_TEST(test_the_qr_panel_leaves_the_strip_alone);
    RUN_TEST(test_the_qr_code_has_5_pixel_modules_and_a_white_border_of_four);
    RUN_TEST(test_each_module_is_where_the_code_has_it);
    RUN_TEST(test_the_login_lines_stand_under_the_code_in_order);
    RUN_TEST(test_without_a_code_the_login_lines_are_still_there);
    RUN_TEST(test_dump_the_panel_in_setup_mode);
    return UNITY_END();
}
