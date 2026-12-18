#include <unity.h>
#include "button_press.h"

using button_press::Button;
using button_press::Detector;
using button_press::Press;
using button_press::ReleaseWait;

void setUp() {}
void tearDown() {}

static void assertPress(Press expected, std::optional<Press> actual) {
    TEST_ASSERT_TRUE(actual.has_value());
    TEST_ASSERT_TRUE(*actual == expected);
}

void test_next_and_back_act_at_once_without_waiting_for_the_release() {
    assertPress(Press::Short, Detector(Button::Next, 1000).update(1000, true));
    assertPress(Press::Short, Detector(Button::Back, 1000).update(1000, true));
}

void test_a_tap_released_before_the_frame_woke_still_counts() {
    assertPress(Press::Short, Detector(Button::Next, 1000).update(1000, false));

    Detector orientation(Button::Orientation, 1000);
    orientation.update(1000, false);
    assertPress(Press::Short, orientation.update(1100, false));
}

void test_orientation_is_a_short_press_once_released() {
    Detector detector(Button::Orientation, 1000);
    TEST_ASSERT_FALSE(detector.update(1000, true).has_value());
    TEST_ASSERT_FALSE(detector.update(5400, true).has_value());
    detector.update(5410, false);
    assertPress(Press::Short, detector.update(5510, false));
}

// The Frame's clock starts up to half a second after the key went down.
void test_orientation_held_for_5_seconds_is_a_hold_despite_the_time_to_wake() {
    Detector detector(Button::Orientation, 1000);
    TEST_ASSERT_FALSE(detector.update(5499, true).has_value());
    assertPress(Press::Hold, detector.update(5500, true));
}

void test_a_bouncing_contact_does_not_end_a_hold() {
    Detector detector(Button::Orientation, 1000);
    detector.update(1000, true);
    TEST_ASSERT_FALSE(detector.update(3000, false).has_value());
    TEST_ASSERT_FALSE(detector.update(3010, true).has_value());
    TEST_ASSERT_FALSE(detector.update(3500, false).has_value());
    TEST_ASSERT_FALSE(detector.update(3510, true).has_value());
    assertPress(Press::Hold, detector.update(6000, true));
}

void test_a_hold_is_timed_across_the_millisecond_clock_wrapping_round() {
    Detector detector(Button::Orientation, 0xFFFFFF00u);
    TEST_ASSERT_FALSE(detector.update(0x00000000u, true).has_value());
    assertPress(Press::Hold, detector.update(5000, true));
}

static void assertJammed(std::uint64_t expected, std::optional<std::uint64_t> actual) {
    TEST_ASSERT_TRUE(actual.has_value());
    TEST_ASSERT_TRUE(*actual == expected);
}

void test_the_frame_may_sleep_once_the_keys_stay_released() {
    ReleaseWait wait(1000, /*knownJammed=*/0);
    TEST_ASSERT_FALSE(wait.update(1000, 0b01).has_value());
    TEST_ASSERT_FALSE(wait.update(2000, 0).has_value());
    TEST_ASSERT_FALSE(wait.update(2010, 0b01).has_value());
    TEST_ASSERT_FALSE(wait.update(2020, 0).has_value());
    TEST_ASSERT_FALSE(wait.update(2040, 0).has_value());
    assertJammed(0, wait.update(2050, 0));
}

void test_a_key_still_down_after_30_seconds_is_jammed() {
    ReleaseWait wait(1000, /*knownJammed=*/0);
    TEST_ASSERT_FALSE(wait.update(30999, 0b01).has_value());
    assertJammed(0b01, wait.update(31000, 0b01));
}

void test_a_known_jammed_key_does_not_keep_the_frame_awake() {
    ReleaseWait wait(1000, /*knownJammed=*/0b01);
    TEST_ASSERT_FALSE(wait.update(1000, 0b01).has_value());
    assertJammed(0b01, wait.update(1030, 0b01));
}

void test_another_key_is_still_waited_for_while_one_is_jammed() {
    ReleaseWait wait(1000, /*knownJammed=*/0b01);
    TEST_ASSERT_FALSE(wait.update(1000, 0b11).has_value());
    TEST_ASSERT_FALSE(wait.update(5000, 0b11).has_value());
    TEST_ASSERT_FALSE(wait.update(5010, 0b01).has_value());
    assertJammed(0b01, wait.update(5040, 0b01));
}

void test_a_jammed_key_that_came_free_is_no_longer_jammed() {
    ReleaseWait wait(1000, /*knownJammed=*/0b01);
    TEST_ASSERT_FALSE(wait.update(1000, 0).has_value());
    assertJammed(0, wait.update(1030, 0));
}

void test_a_key_pressed_late_in_the_wait_is_not_jammed() {
    ReleaseWait wait(1000, /*knownJammed=*/0);
    for (std::uint32_t now = 1000; now < 30900; now += 5) wait.update(now, 0b01);
    for (std::uint32_t now = 30900; now < 30925; now += 5) wait.update(now, 0);

    TEST_ASSERT_FALSE(wait.update(31000, 0b10).has_value());
    TEST_ASSERT_FALSE(wait.update(31500, 0).has_value());
    assertJammed(0, wait.update(31530, 0));
}

void test_a_jammed_key_counts_as_free_only_once_it_stays_released() {
    ReleaseWait wait(1000, /*knownJammed=*/0b01);
    wait.update(1000, 0b01);
    wait.update(1025, 0b01);
    assertJammed(0b01, wait.update(1030, 0));
}

// A loose contact must not keep the Frame awake and empty the battery.
void test_a_key_that_never_stays_released_is_jammed_after_30_seconds() {
    ReleaseWait wait(1000, /*knownJammed=*/0);
    for (std::uint32_t now = 1000; now < 31000; now += 20) {
        TEST_ASSERT_FALSE(wait.update(now, 0b01).has_value());
        TEST_ASSERT_FALSE(wait.update(now + 10, 0).has_value());
    }
    assertJammed(0b01, wait.update(31000, 0b01));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_next_and_back_act_at_once_without_waiting_for_the_release);
    RUN_TEST(test_a_tap_released_before_the_frame_woke_still_counts);
    RUN_TEST(test_orientation_is_a_short_press_once_released);
    RUN_TEST(test_orientation_held_for_5_seconds_is_a_hold_despite_the_time_to_wake);
    RUN_TEST(test_a_bouncing_contact_does_not_end_a_hold);
    RUN_TEST(test_a_hold_is_timed_across_the_millisecond_clock_wrapping_round);
    RUN_TEST(test_the_frame_may_sleep_once_the_keys_stay_released);
    RUN_TEST(test_a_key_still_down_after_30_seconds_is_jammed);
    RUN_TEST(test_a_known_jammed_key_does_not_keep_the_frame_awake);
    RUN_TEST(test_another_key_is_still_waited_for_while_one_is_jammed);
    RUN_TEST(test_a_jammed_key_that_came_free_is_no_longer_jammed);
    RUN_TEST(test_a_key_pressed_late_in_the_wait_is_not_jammed);
    RUN_TEST(test_a_jammed_key_counts_as_free_only_once_it_stays_released);
    RUN_TEST(test_a_key_that_never_stays_released_is_jammed_after_30_seconds);
    return UNITY_END();
}
