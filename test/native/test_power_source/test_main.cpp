#include <unity.h>
#include <cstdint>
#include <string>
#include <vector>
#include "power_source.h"

using power_source::Reading;
using power_source::Record;
using schedule::Power;

void setUp() {}
void tearDown() {}

struct Measured {
    const char* when;
    Reading reading;
};

// Measured on our board from 23 to 25 December 2026. From every situation the five
// measurements in a row that come closest to the other side.
static const std::vector<Measured> kOnMains = {
    {"on the laptop", {{4131, 4130, 4128, 4130, 4130, 4133, 4130, 4130, 4134, 4130},
                       {4129, 4131, 4131, 4131, 4131, 4129, 4131, 4131, 4129, 4131}}},
    {"on the laptop, two days later", {{4014, 4015, 4016, 4017, 4020, 4016, 4022, 4020, 4017, 4017},
                                       {4015, 4014, 4014, 4015, 4017, 4017, 4013, 4019, 4014, 4014}}},
    {"charging, nearly empty", {{3589, 3589, 3586, 3587, 3589, 3589, 3584, 3589, 3591, 3591},
                                {3587, 3587, 3587, 3583, 3590, 3589, 3588, 3589, 3588, 3589}}},
    {"charging, half full", {{3853, 3854, 3854, 3861, 3848, 3856, 3856, 3859, 3852, 3855},
                             {3853, 3854, 3852, 3856, 3855, 3852, 3856, 3855, 3855, 3853}}},
    {"charging, nearly full", {{4167, 4167, 4169, 4167, 4169, 4168, 4168, 4172, 4166, 4169},
                               {4166, 4168, 4168, 4169, 4167, 4166, 4171, 4167, 4168, 4170}}},
    {"full", {{4129, 4129, 4129, 4130, 4129, 4129, 4129, 4128, 4130, 4129},
              {4131, 4131, 4130, 4130, 4130, 4131, 4131, 4130, 4130, 4130}}},
};
// Without a battery the voltage jumps about: here it seems to drop by 75 mV.
static const Reading kNoBattery{{3444, 4177, 3455, 4177, 3459, 4180, 3450, 4179, 4185, 2566},
                                {3625, 4179, 3156, 4177, 3029, 4179, 3373, 4183, 2645, 3979}};

static const std::vector<Measured> kOnBattery = {
    {"just unplugged", {{4108, 4109, 4109, 4109, 4108, 4109, 4111, 4111, 4109, 4108},
                        {4097, 4097, 4098, 4097, 4098, 4099, 4098, 4098, 4097, 4098}}},
    {"an hour later", {{4113, 4113, 4111, 4112, 4112, 4111, 4111, 4111, 4111, 4111},
                       {4101, 4102, 4102, 4102, 4102, 4102, 4101, 4101, 4101, 4101}}},
    {"after a night", {{4112, 4113, 4112, 4112, 4111, 4111, 4111, 4111, 4112, 4112},
                       {4100, 4097, 4098, 4099, 4100, 4099, 4098, 4098, 4102, 4100}}},
    {"running down", {{3559, 3558, 3553, 3553, 3550, 3550, 3549, 3548, 3543, 3545},
                      {3544, 3543, 3541, 3542, 3541, 3540, 3534, 3533, 3532, 3530}}},
    {"with the largest drop", {{3474, 3474, 3466, 3467, 3457, 3458, 3443, 3444, 3444, 3445},
                               {3452, 3432, 3445, 3443, 3436, 3436, 3421, 3420, 3412, 3411}}},
    {"almost empty", {{3397, 3396, 3384, 3384, 3373, 3373, 3359, 3359, 3354, 3348},
                      {3375, 3375, 3363, 3365, 3353, 3351, 3340, 3339, 3330, 3330}}},
};

// A battery at this voltage at rest, which drops by this much.
static Reading reading(int restMv, int dropMv) { return {{restMv, restMv}, {restMv - dropMv}}; }
static const Reading kMains = reading(4129, -1);
static const Reading kBattery = reading(4110, 12);
static const Reading kUnclear = reading(4110, 6);

// Judges by these readings, in this order; the last one repeats.
static int judge(Record& record, const std::vector<Reading>& readings) {
    int taken = 0;
    power_source::judge(record, [&] {
        const std::size_t next = taken++;
        return next < readings.size() ? readings[next] : readings.back();
    });
    return taken;
}

static Record onBattery(int restMv = 4110) {
    Record record;
    judge(record, {reading(restMv, 12)});
    TEST_ASSERT_TRUE(record.power == Power::Battery);
    return record;
}

// --- Mains or battery ---

void test_every_situation_measured_on_mains_is_judged_as_mains() {
    for (const Measured& measured : kOnMains) {
        for (Record record : {Record{}, onBattery()}) {
            judge(record, {measured.reading});
            TEST_ASSERT_TRUE_MESSAGE(record.power == Power::Mains, measured.when);
        }
    }
}

void test_every_situation_measured_on_battery_is_judged_as_battery() {
    for (const Measured& measured : kOnBattery) {
        Record record;
        judge(record, {measured.reading});
        TEST_ASSERT_TRUE_MESSAGE(record.power == Power::Battery, measured.when);
    }
}

void test_no_battery_means_mains_and_never_low() {
    for (Record record : {Record{}, onBattery()}) {
        judge(record, {kNoBattery});
        TEST_ASSERT_TRUE(record.power == Power::Mains);
        TEST_ASSERT_FALSE(record.low);
    }
}

// The three-second reading, tried on the board on 25 December: -2.2 to -0.5 mV on
// mains, 11.4 to 14.1 mV on battery.
void test_the_thresholds() {
    for (const int drop : {-3, 0, 2, 4}) {
        Record record = onBattery();
        judge(record, {reading(4110, drop)});
        TEST_ASSERT_TRUE(record.power == Power::Mains);
    }
    for (const int drop : {9, 11, 14, 27}) {
        Record record;
        judge(record, {reading(4110, drop)});
        TEST_ASSERT_TRUE(record.power == Power::Battery);
    }
}

void test_between_the_thresholds_the_judgement_stays() {
    for (const int drop : {5, 6, 7, 8}) {
        Record mains;
        Record battery = onBattery();
        judge(mains, {reading(4110, drop)});
        judge(battery, {reading(4110, drop)});
        TEST_ASSERT_TRUE(mains.power == Power::Mains);
        TEST_ASSERT_TRUE(battery.power == Power::Battery);
    }
}

void test_a_hotspot_that_does_not_start_changes_nothing() {
    const Reading noHotspot{{4110, 4110}, {}};
    Record mains;
    Record battery = onBattery();
    judge(mains, {noHotspot});
    judge(battery, {noHotspot});
    TEST_ASSERT_TRUE(mains.power == Power::Mains);
    TEST_ASSERT_TRUE(battery.power == Power::Battery);
}

void test_one_odd_battery_reading_changes_nothing() {
    for (const Reading& second : {kMains, kUnclear, kNoBattery}) {
        Record record;
        TEST_ASSERT_EQUAL_INT(2, judge(record, {kBattery, second}));
        TEST_ASSERT_TRUE(record.power == Power::Mains);
    }
}

// Each takes three seconds.
void test_a_second_reading_is_taken_only_before_going_to_battery() {
    Record mains;
    TEST_ASSERT_EQUAL_INT(1, judge(mains, {kMains}));
    TEST_ASSERT_EQUAL_INT(1, judge(mains, {kUnclear}));
    TEST_ASSERT_EQUAL_INT(2, judge(mains, {kBattery}));
    TEST_ASSERT_EQUAL_INT(1, judge(mains, {kBattery}));
    TEST_ASSERT_EQUAL_INT(1, judge(mains, {kMains}));
}

// 4 mV of noise, more than any reading had.
void test_a_drop_that_changes_slowly_flips_the_judgement_once_each_way() {
    Record record;
    int noise = 0;
    int changes = 0;
    const auto pass = [&](int drop) {
        const Power before = record.power;
        noise = (noise + 3) % 5;
        judge(record, {reading(4110, drop + noise - 2)});
        if (record.power != before) ++changes;
    };
    for (int step = -20; step <= 140; ++step) pass(step / 10);
    TEST_ASSERT_TRUE(record.power == Power::Battery);
    TEST_ASSERT_EQUAL_INT(1, changes);
    for (int step = 140; step >= -20; --step) pass(step / 10);
    TEST_ASSERT_TRUE(record.power == Power::Mains);
    TEST_ASSERT_EQUAL_INT(2, changes);
}

// --- Low ---

void test_a_battery_is_low_from_3_55_volts() {
    TEST_ASSERT_FALSE(onBattery(3551).low);
    TEST_ASSERT_TRUE(onBattery(3550).low);
    TEST_ASSERT_TRUE(onBattery(3350).low);
}

void test_on_mains_nothing_is_low() {
    Record record;
    judge(record, {reading(3400, 0)});
    TEST_ASSERT_FALSE(record.low);
}

void test_a_low_battery_that_recovers_a_little_stays_low() {
    Record record = onBattery(3560);
    int changes = 0;
    for (const int mv : {3556, 3549, 3552, 3548, 3560, 3590, 3551}) {
        const bool before = record.low;
        judge(record, {reading(mv, 12)});
        if (record.low != before) ++changes;
    }
    TEST_ASSERT_TRUE(record.low);
    TEST_ASSERT_EQUAL_INT(1, changes);
}

void test_a_battery_becomes_low_even_if_the_drop_is_unclear() {
    Record record = onBattery(3600);
    judge(record, {reading(3500, 6)});
    TEST_ASSERT_TRUE(record.power == Power::Battery);
    TEST_ASSERT_TRUE(record.low);
}

void test_back_on_mains_the_battery_is_not_low() {
    Record record = onBattery(3500);
    judge(record, {reading(3520, 0)});
    TEST_ASSERT_FALSE(record.low);
}

// --- Cold start ---

void test_after_a_cold_start_an_unclear_reading_means_mains() {
    Record record = onBattery(3500);
    power_source::onColdStart(record);
    judge(record, {kUnclear});
    TEST_ASSERT_TRUE(record.power == Power::Mains);
    TEST_ASSERT_FALSE(record.low);
}

void test_after_a_cold_start_a_fresh_battery_is_not_low() {
    Record record = onBattery(3500);
    power_source::onColdStart(record);
    judge(record, {kBattery});
    TEST_ASSERT_TRUE(record.power == Power::Battery);
    TEST_ASSERT_FALSE(record.low);
}

// --- The icon ---

void test_the_icon_needs_one_redraw_to_come_and_one_to_go() {
    Record record = onBattery();
    TEST_ASSERT_FALSE(power_source::needsIconRedraw(record));

    judge(record, {reading(3500, 12)});
    TEST_ASSERT_TRUE(power_source::needsIconRedraw(record));
    power_source::onDrawn(record);
    TEST_ASSERT_FALSE(power_source::needsIconRedraw(record));

    judge(record, {kMains});
    TEST_ASSERT_TRUE(power_source::needsIconRedraw(record));
    power_source::onDrawn(record);
    TEST_ASSERT_FALSE(power_source::needsIconRedraw(record));
}

// E-ink keeps its picture without power.
void test_an_icon_on_the_panel_is_still_known_after_a_cold_start() {
    Record record = onBattery(3500);
    power_source::onDrawn(record);
    power_source::onColdStart(record);
    judge(record, {kMains});
    TEST_ASSERT_TRUE(power_source::needsIconRedraw(record));
}

void test_after_a_crash_on_a_low_battery_the_icon_is_given_up_until_the_mains_are_back() {
    Record record = onBattery(3500);
    power_source::onCrash(record);
    judge(record, {reading(3500, 12)});
    TEST_ASSERT_FALSE(power_source::needsIconRedraw(record));

    judge(record, {kMains});
    judge(record, {reading(3500, 12)});
    TEST_ASSERT_TRUE(power_source::needsIconRedraw(record));
}

void test_a_crash_on_a_good_battery_gives_nothing_up() {
    Record record = onBattery();
    power_source::onCrash(record);
    judge(record, {reading(3500, 12)});
    TEST_ASSERT_TRUE(power_source::needsIconRedraw(record));
}

// --- What is kept in flash ---

void test_the_record_survives_in_flash() {
    const Record none = power_source::restore(power_source::save({}));
    TEST_ASSERT_TRUE(none.power == Power::Mains && !none.low && !none.iconOnPanel && !none.iconGivenUp);
    const Record all =
        power_source::restore(power_source::save({Power::Battery, true, true, true}));
    TEST_ASSERT_TRUE(all.power == Power::Battery && all.low && all.iconOnPanel && all.iconGivenUp);
    const Record some =
        power_source::restore(power_source::save({Power::Battery, false, true, false}));
    TEST_ASSERT_TRUE(some.power == Power::Battery && !some.low && some.iconOnPanel && !some.iconGivenUp);
}

void test_a_damaged_or_missing_record_means_mains() {
    auto bytes = power_source::save({Power::Battery, true, false, false});
    TEST_ASSERT_TRUE(bytes.size() > 5);
    bytes[5] ^= 1;
    for (const auto& saved : {bytes, std::vector<std::uint8_t>{}}) {
        TEST_ASSERT_TRUE(power_source::restore(saved).power == Power::Mains);
        TEST_ASSERT_FALSE(power_source::restore(saved).low);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_situation_measured_on_mains_is_judged_as_mains);
    RUN_TEST(test_every_situation_measured_on_battery_is_judged_as_battery);
    RUN_TEST(test_no_battery_means_mains_and_never_low);
    RUN_TEST(test_the_thresholds);
    RUN_TEST(test_between_the_thresholds_the_judgement_stays);
    RUN_TEST(test_a_hotspot_that_does_not_start_changes_nothing);
    RUN_TEST(test_one_odd_battery_reading_changes_nothing);
    RUN_TEST(test_a_second_reading_is_taken_only_before_going_to_battery);
    RUN_TEST(test_a_drop_that_changes_slowly_flips_the_judgement_once_each_way);
    RUN_TEST(test_a_battery_is_low_from_3_55_volts);
    RUN_TEST(test_on_mains_nothing_is_low);
    RUN_TEST(test_a_low_battery_that_recovers_a_little_stays_low);
    RUN_TEST(test_a_battery_becomes_low_even_if_the_drop_is_unclear);
    RUN_TEST(test_back_on_mains_the_battery_is_not_low);
    RUN_TEST(test_after_a_cold_start_an_unclear_reading_means_mains);
    RUN_TEST(test_after_a_cold_start_a_fresh_battery_is_not_low);
    RUN_TEST(test_the_icon_needs_one_redraw_to_come_and_one_to_go);
    RUN_TEST(test_an_icon_on_the_panel_is_still_known_after_a_cold_start);
    RUN_TEST(test_after_a_crash_on_a_low_battery_the_icon_is_given_up_until_the_mains_are_back);
    RUN_TEST(test_a_crash_on_a_good_battery_gives_nothing_up);
    RUN_TEST(test_the_record_survives_in_flash);
    RUN_TEST(test_a_damaged_or_missing_record_means_mains);
    return UNITY_END();
}
