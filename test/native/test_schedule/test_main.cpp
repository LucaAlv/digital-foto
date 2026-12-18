#include <unity.h>
#include <initializer_list>
#include "schedule.h"

using schedule::Power;
using schedule::Seconds;

void setUp() {}
void tearDown() {}

// Local time on some day, in local seconds.
static Seconds at(int day, int hour, int minute) {
    return Seconds(day) * 86400 + hour * 3600 + minute * 60;
}

static const schedule::Values defaults{};

void test_on_mains_in_the_daytime_the_frame_checks_every_15_minutes() {
    Seconds lastCheck = at(10, 12, 0);

    auto early = schedule::planWake(at(10, 12, 14), Power::Mains, defaults, lastCheck, lastCheck);
    auto due = schedule::planWake(at(10, 12, 15), Power::Mains, defaults, lastCheck, lastCheck);

    TEST_ASSERT_FALSE(early.check);
    TEST_ASSERT_TRUE(due.check);
}

void test_at_night_the_frame_stays_still_until_7_in_the_morning() {
    Seconds longAgo = at(9, 12, 0);

    for (Seconds now : {at(10, 22, 0), at(10, 23, 30), at(11, 3, 0), at(11, 6, 59)}) {
        auto plan = schedule::planWake(now, Power::Mains, defaults, longAgo, longAgo);

        TEST_ASSERT_FALSE(plan.check);
        TEST_ASSERT_FALSE(plan.mayRedraw);
        TEST_ASSERT_EQUAL_INT64(at(11, 7, 0), plan.wakeAt);
    }
}

void test_the_day_starts_at_7() {
    Seconds longAgo = at(9, 12, 0);

    auto plan = schedule::planWake(at(11, 7, 0), Power::Mains, defaults, longAgo, longAgo);

    TEST_ASSERT_TRUE(plan.check);
    TEST_ASSERT_TRUE(plan.changeSlideshow);
    TEST_ASSERT_TRUE(plan.mayRedraw);
}

void test_on_mains_the_slideshow_changes_3_hours_after_the_last_change() {
    Seconds lastChange = at(10, 9, 55);
    Seconds lastCheck = at(10, 12, 50);

    auto early = schedule::planWake(at(10, 12, 54), Power::Mains, defaults, lastCheck, lastChange);
    auto due = schedule::planWake(at(10, 12, 55), Power::Mains, defaults, lastCheck, lastChange);

    TEST_ASSERT_FALSE(early.changeSlideshow);
    TEST_ASSERT_TRUE(due.changeSlideshow);
}

void test_on_battery_the_frame_checks_every_2_hours_and_never_changes() {
    Seconds lastCheck = at(10, 9, 0);
    Seconds longAgo = at(9, 12, 0);

    auto early = schedule::planWake(at(10, 10, 59), Power::Battery, defaults, lastCheck, longAgo);
    auto due = schedule::planWake(at(10, 11, 0), Power::Battery, defaults, lastCheck, longAgo);

    TEST_ASSERT_FALSE(early.check);
    TEST_ASSERT_TRUE(due.check);
    TEST_ASSERT_FALSE(early.changeSlideshow);
    TEST_ASSERT_FALSE(due.changeSlideshow);
    TEST_ASSERT_TRUE(due.mayRedraw);
}

void test_on_mains_the_frame_wakes_for_whatever_comes_first() {
    Seconds lastChange = at(10, 10, 0);  // next change at 13:00

    auto checkFirst = schedule::planWake(at(10, 12, 0), Power::Mains, defaults, at(10, 11, 50), lastChange);
    auto checkNow = schedule::planWake(at(10, 12, 15), Power::Mains, defaults, at(10, 12, 0), lastChange);
    auto changeFirst = schedule::planWake(at(10, 12, 58), Power::Mains, defaults, at(10, 12, 50), lastChange);
    auto changeNow = schedule::planWake(at(10, 13, 0), Power::Mains, defaults, at(10, 12, 55), lastChange);

    TEST_ASSERT_EQUAL_INT64(at(10, 12, 5), checkFirst.wakeAt);
    TEST_ASSERT_EQUAL_INT64(at(10, 12, 30), checkNow.wakeAt);
    TEST_ASSERT_EQUAL_INT64(at(10, 13, 0), changeFirst.wakeAt);
    TEST_ASSERT_EQUAL_INT64(at(10, 13, 10), changeNow.wakeAt);
}

void test_on_battery_the_frame_wakes_only_for_the_next_check() {
    Seconds longAgo = at(9, 12, 0);

    auto plan = schedule::planWake(at(10, 12, 0), Power::Battery, defaults, at(10, 11, 0), longAgo);

    TEST_ASSERT_EQUAL_INT64(at(10, 13, 0), plan.wakeAt);
}

void test_a_wake_up_that_would_fall_at_night_moves_to_the_next_morning() {
    Seconds recentChange = at(10, 20, 0);

    auto mains = schedule::planWake(at(10, 21, 50), Power::Mains, defaults, at(10, 21, 45), recentChange);
    auto battery = schedule::planWake(at(10, 21, 0), Power::Battery, defaults, at(10, 19, 0), recentChange);

    TEST_ASSERT_EQUAL_INT64(at(11, 7, 0), mains.wakeAt);
    TEST_ASSERT_EQUAL_INT64(at(11, 7, 0), battery.wakeAt);
}

void test_the_schedule_follows_the_values_from_the_server() {
    schedule::Values values;
    values.checkEveryOnMains = 30 * 60;
    values.changeEvery = 60 * 60;
    values.dayStart = 8 * 3600;
    values.dayEnd = 20 * 3600;
    Seconds longAgo = at(9, 12, 0);

    auto beforeDay = schedule::planWake(at(10, 7, 30), Power::Mains, values, longAgo, longAgo);
    auto checkSoon = schedule::planWake(at(10, 12, 0), Power::Mains, values, at(10, 11, 40), at(10, 11, 40));
    auto evening = schedule::planWake(at(10, 20, 0), Power::Mains, values, longAgo, longAgo);

    TEST_ASSERT_FALSE(beforeDay.mayRedraw);
    TEST_ASSERT_EQUAL_INT64(at(10, 8, 0), beforeDay.wakeAt);
    TEST_ASSERT_FALSE(checkSoon.check);
    TEST_ASSERT_EQUAL_INT64(at(10, 12, 10), checkSoon.wakeAt);
    TEST_ASSERT_FALSE(evening.mayRedraw);
}

void test_a_slideshow_interval_of_0_pauses_the_slideshow() {
    schedule::Values values;
    values.changeEvery = 0;

    auto plan = schedule::planWake(at(10, 12, 0), Power::Mains, values, at(10, 11, 50), at(9, 12, 0));

    TEST_ASSERT_FALSE(plan.changeSlideshow);
    TEST_ASSERT_EQUAL_INT64(at(10, 12, 5), plan.wakeAt);
}

void test_a_day_that_ends_at_midnight_lasts_until_then() {
    schedule::Values values;
    values.dayEnd = 24 * 3600;

    auto evening = schedule::planWake(at(10, 23, 55), Power::Mains, values, at(10, 23, 50), at(10, 23, 0));
    TEST_ASSERT_TRUE(evening.mayRedraw);
    TEST_ASSERT_EQUAL_INT64(at(11, 7, 0), evening.wakeAt);

    auto night = schedule::planWake(at(11, 0, 0), Power::Mains, values, at(10, 23, 50), at(10, 23, 0));
    TEST_ASSERT_FALSE(night.mayRedraw);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_on_mains_in_the_daytime_the_frame_checks_every_15_minutes);
    RUN_TEST(test_at_night_the_frame_stays_still_until_7_in_the_morning);
    RUN_TEST(test_the_day_starts_at_7);
    RUN_TEST(test_on_mains_the_slideshow_changes_3_hours_after_the_last_change);
    RUN_TEST(test_on_battery_the_frame_checks_every_2_hours_and_never_changes);
    RUN_TEST(test_on_mains_the_frame_wakes_for_whatever_comes_first);
    RUN_TEST(test_on_battery_the_frame_wakes_only_for_the_next_check);
    RUN_TEST(test_a_wake_up_that_would_fall_at_night_moves_to_the_next_morning);
    RUN_TEST(test_the_schedule_follows_the_values_from_the_server);
    RUN_TEST(test_a_slideshow_interval_of_0_pauses_the_slideshow);
    RUN_TEST(test_a_day_that_ends_at_midnight_lasts_until_then);
    return UNITY_END();
}
