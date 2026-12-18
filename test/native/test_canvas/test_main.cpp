#include <unity.h>
#include <cstdint>
#include <vector>
#include "canvas.h"
#include "crop_format.h"

using canvas::Canvas;
using canvas::Colour;
using canvas::Orientation;

void setUp() {}
void tearDown() {}

// A blank panel frame buffer: every pixel white (colour code 0x0).
static std::vector<std::uint8_t> blankFrame() {
    return std::vector<std::uint8_t>(crop_format::kBytes, 0x00);
}

void test_in_landscape_the_left_pixel_of_a_pair_is_the_high_nibble() {
    auto frame = blankFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    c.set(0, 0, Colour::Black);
    c.set(3, 0, Colour::Red);
    c.set(0, 1, Colour::Blue);

    TEST_ASSERT_EQUAL_HEX8(0xF0, frame[0]);
    TEST_ASSERT_EQUAL_HEX8(0x06, frame[1]);
    TEST_ASSERT_EQUAL_HEX8(0xD0, frame[400]);  // 400 bytes per row
}

void test_a_portrait_canvas_is_480_wide_and_800_tall() {
    auto frame = blankFrame();
    Canvas landscape(frame.data(), Orientation::Landscape);
    Canvas portrait(frame.data(), Orientation::Portrait);

    TEST_ASSERT_EQUAL(800, landscape.width());
    TEST_ASSERT_EQUAL(480, landscape.height());
    TEST_ASSERT_EQUAL(480, portrait.width());
    TEST_ASSERT_EQUAL(800, portrait.height());
}

// docs/api.md: a portrait Crop is turned clockwise onto the panel, so its top
// edge runs down the panel's right edge.
void test_the_portrait_top_edge_runs_down_the_panels_right_edge() {
    auto frame = blankFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    c.set(0, 0, Colour::Black);    // portrait top-left  -> panel top-right (799, 0)
    c.set(479, 0, Colour::Green);  // portrait top-right -> panel bottom-right (799, 479)

    TEST_ASSERT_EQUAL_HEX8(0x0F, frame[399]);
    TEST_ASSERT_EQUAL_HEX8(0x02, frame[479 * 400 + 399]);
}

void test_the_portrait_bottom_edge_runs_down_the_panels_left_edge() {
    auto frame = blankFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    c.set(0, 799, Colour::Yellow);  // portrait bottom-left -> panel top-left (0, 0)

    TEST_ASSERT_EQUAL_HEX8(0xB0, frame[0]);
}

void test_reading_a_pixel_back_gives_the_colour_written() {
    auto frame = blankFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    c.set(10, 20, Colour::Red);

    TEST_ASSERT_EQUAL(Colour::Red, c.get(10, 20));
    TEST_ASSERT_EQUAL(Colour::White, c.get(11, 20));
}

void test_pixels_outside_the_canvas_are_ignored() {
    auto frame = blankFrame();
    Canvas c(frame.data(), Orientation::Portrait);

    c.set(-1, 0, Colour::Black);
    c.set(480, 0, Colour::Black);
    c.set(0, 800, Colour::Black);

    for (std::uint8_t byte : frame) TEST_ASSERT_EQUAL_HEX8(0x00, byte);
}

void test_fill_rect_paints_a_block_in_canvas_coordinates() {
    auto frame = blankFrame();
    Canvas c(frame.data(), Orientation::Landscape);

    c.fillRect(2, 1, 2, 2, Colour::Black);  // x 2..3, y 1..2

    TEST_ASSERT_EQUAL_HEX8(0xFF, frame[400 + 1]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, frame[800 + 1]);
    TEST_ASSERT_EQUAL_HEX8(0x00, frame[400]);
    TEST_ASSERT_EQUAL_HEX8(0x00, frame[1]);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_in_landscape_the_left_pixel_of_a_pair_is_the_high_nibble);
    RUN_TEST(test_a_portrait_canvas_is_480_wide_and_800_tall);
    RUN_TEST(test_the_portrait_top_edge_runs_down_the_panels_right_edge);
    RUN_TEST(test_the_portrait_bottom_edge_runs_down_the_panels_left_edge);
    RUN_TEST(test_reading_a_pixel_back_gives_the_colour_written);
    RUN_TEST(test_pixels_outside_the_canvas_are_ignored);
    RUN_TEST(test_fill_rect_paints_a_block_in_canvas_coordinates);
    return UNITY_END();
}
