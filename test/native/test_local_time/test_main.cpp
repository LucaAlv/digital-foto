#include <unity.h>
#include "local_time.h"

void setUp() {}
void tearDown() {}

static const char* const kGermany = "CET-1CEST,M3.5.0,M10.5.0/3";

// Expected values are known dates: each comment gives UTC, then the clock on
// the wall in Germany.

void test_in_winter_germany_is_one_hour_ahead() {
    // 2027-01-15 08:00:00 UTC, 09:00 in Germany
    TEST_ASSERT_EQUAL_INT64(1800000000 + 3600, local_time::toLocal(1800000000, kGermany));
}

void test_summer_time_starts_on_the_last_sunday_of_march() {
    // 2026-03-29 00:59:59 UTC, 01:59:59 in Germany; a second later it is 03:00
    TEST_ASSERT_EQUAL_INT64(1774745999 + 3600, local_time::toLocal(1774745999, kGermany));
    TEST_ASSERT_EQUAL_INT64(1774746000 + 7200, local_time::toLocal(1774746000, kGermany));
}

void test_summer_time_ends_on_the_last_sunday_of_october() {
    // 2026-10-25 00:59:59 UTC, 02:59:59 in Germany; a second later it is 02:00
    TEST_ASSERT_EQUAL_INT64(1792889999 + 7200, local_time::toLocal(1792889999, kGermany));
    TEST_ASSERT_EQUAL_INT64(1792890000 + 3600, local_time::toLocal(1792890000, kGermany));
}

void test_leap_years_count_their_extra_day() {
    // 2028-02-29 and 2028-12-31, both 12:00 UTC, 13:00 in Germany
    TEST_ASSERT_EQUAL_INT64(1835438400 + 3600, local_time::toLocal(1835438400, kGermany));
    TEST_ASSERT_EQUAL_INT64(1861876800 + 3600, local_time::toLocal(1861876800, kGermany));
}

void test_the_time_zone_is_the_one_the_server_sent() {
    // 2027-01-15 08:00:00 UTC, 10:00 in Finland
    local_time::toLocal(1800000000, kGermany);
    TEST_ASSERT_EQUAL_INT64(1800000000 + 7200,
                            local_time::toLocal(1800000000, "EET-2EEST,M3.5.0/3,M10.5.0/4"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_in_winter_germany_is_one_hour_ahead);
    RUN_TEST(test_summer_time_starts_on_the_last_sunday_of_march);
    RUN_TEST(test_summer_time_ends_on_the_last_sunday_of_october);
    RUN_TEST(test_leap_years_count_their_extra_day);
    RUN_TEST(test_the_time_zone_is_the_one_the_server_sent);
    return UNITY_END();
}
