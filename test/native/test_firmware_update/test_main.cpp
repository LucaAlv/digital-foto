#include <unity.h>
#include <cstdint>
#include <string>
#include <vector>
#include "firmware_update.h"

using namespace firmware_update;

void setUp() {}
void tearDown() {}

constexpr std::int64_t kHour = 3600;
constexpr std::int64_t kNoon = 1797591600;  // 18 December 2026, 12:00 in Germany
constexpr std::int64_t kNight = kNoon + 15 * kHour;  // 3:00 the next morning
static const std::string kGermany = "CET-1CEST,M3.5.0,M10.5.0/3";
static const std::string kOld(64, 'a');
static const std::string kNew(64, 'b');
static const std::string kNewer(64, 'c');

static Record lookedAt(std::int64_t time) {
    Record record;
    record.lastLook = time;
    return record;
}

// When to look

static void test_it_looks_once_a_night_at_3() {
    const Record record = lookedAt(kNoon);
    TEST_ASSERT_FALSE(isDue(kNight - 1, record, kGermany));
    TEST_ASSERT_TRUE(isDue(kNight, record, kGermany));
    TEST_ASSERT_FALSE(isDue(kNight + 1, lookedAt(kNight), kGermany));
}

static void test_a_frame_without_power_at_3_looks_later() {
    TEST_ASSERT_TRUE(isDue(kNoon + 24 * kHour, lookedAt(kNoon), kGermany));
}

static void test_it_wakes_for_3() {
    TEST_ASSERT_EQUAL_INT64(15 * kHour, secondsUntilDue(kNoon, lookedAt(kNoon), kGermany));
    TEST_ASSERT_EQUAL_INT64(24 * kHour, secondsUntilDue(kNight, lookedAt(kNight), kGermany));
    TEST_ASSERT_EQUAL_INT64(1, secondsUntilDue(kNight + 5, lookedAt(kNoon), kGermany));
}

static void test_it_wakes_for_3_on_the_nights_the_clocks_change() {
    // 12:00 UTC on the days before. 3:00 is then 1:00 UTC in summer time and
    // 2:00 UTC in winter time.
    const std::int64_t spring = 1774699200;  // 28 March 2026
    const std::int64_t autumn = 1792843200;  // 24 October 2026
    TEST_ASSERT_EQUAL_INT64(13 * kHour, secondsUntilDue(spring, lookedAt(spring), kGermany));
    TEST_ASSERT_EQUAL_INT64(14 * kHour, secondsUntilDue(autumn, lookedAt(autumn), kGermany));
}

static void test_without_the_time_nothing_is_due() {
    TEST_ASSERT_FALSE(isDue(5, Record{}, kGermany));
}

// What the server answers

static void test_a_published_version_is_read() {
    const auto published = parse("{\"version\":\"" + kNew + "\",\"size\":1297456}");
    TEST_ASSERT_TRUE(published.has_value());
    TEST_ASSERT_EQUAL_STRING(kNew.c_str(), published->version.c_str());
    TEST_ASSERT_EQUAL_UINT32(1297456, published->size);
}

static void test_anything_else_is_refused() {
    for (const std::string& json : {
             std::string(""), std::string("{}"), std::string("Not found"),
             "{\"version\":\"" + kNew + "\"}",
             "{\"version\":\"" + kNew + "\",\"size\":0}",
             "{\"version\":\"" + kNew + "\",\"size\":-5}",
             std::string("{\"version\":\"../photos\",\"size\":5}"),
             "{\"version\":\"" + std::string(64, 'x') + "\",\"size\":5}",
         }) {
        TEST_ASSERT_FALSE_MESSAGE(parse(json).has_value(), json.c_str());
    }
}

// What the Frame remembers

static void test_the_record_survives() {
    const Record record = restore(save({kNoon, kNew, 2}));
    TEST_ASSERT_EQUAL_INT64(kNoon, record.lastLook);
    TEST_ASSERT_EQUAL_STRING(kNew.c_str(), record.tried.c_str());
    TEST_ASSERT_EQUAL_UINT32(2, record.tries);
}

static void test_a_damaged_record_starts_afresh() {
    auto bytes = save({kNoon, kNew, 2});
    TEST_ASSERT_FALSE(bytes.empty());
    bytes[5] ^= 1;
    TEST_ASSERT_EQUAL_INT64(0, restore(bytes).lastLook);
    TEST_ASSERT_EQUAL_INT64(0, restore({}).lastLook);
}

// Looking

struct FakeFrame : Hardware {
    std::int64_t time = kNight;
    std::string running = kOld;
    std::optional<Published> onServer = Published{kNew, 1000};
    bool flashWorks = true;
    bool downloadWorks = true;
    bool batteryLow = false;

    std::vector<std::uint8_t> flash;
    std::vector<std::string> installed;
    bool asked = false;
    bool connected = false;

    // One night, starting from what is in flash.
    bool lookAgain() {
        Record record = restore(flash);
        const bool restart = look(record, *this);
        TEST_ASSERT_FALSE_MESSAGE(connected, "left the Wi-Fi on");
        time += 24 * kHour;
        return restart;
    }

    std::int64_t now() override { return time; }
    std::string runningVersion() override { return running; }
    bool saveRecord(const std::vector<std::uint8_t>& bytes) override {
        if (flashWorks) flash = bytes;
        return flashWorks;
    }
    bool isBatteryLow() override { return batteryLow; }
    std::optional<Published> published() override {
        TEST_ASSERT_EQUAL_INT64_MESSAGE(time, restore(flash).lastLook, "a crash now would repeat the look at once");
        asked = connected = true;
        return onServer;
    }
    bool install(const Published& firmware) override {
        if (downloadWorks) installed.push_back(firmware.version);
        return downloadWorks;
    }
    void disconnect() override { connected = false; }
};

static void test_another_version_is_installed() {
    FakeFrame frame;
    TEST_ASSERT_TRUE(frame.lookAgain());
    TEST_ASSERT_EQUAL_size_t(1, frame.installed.size());
    TEST_ASSERT_EQUAL_STRING(kNew.c_str(), frame.installed[0].c_str());
}

static void test_the_running_version_is_not_installed_again() {
    FakeFrame frame;
    frame.running = kNew;
    TEST_ASSERT_FALSE(frame.lookAgain());
    TEST_ASSERT_TRUE(frame.installed.empty());
}

static void test_without_an_answer_everything_stays() {
    FakeFrame frame;
    frame.onServer.reset();
    TEST_ASSERT_FALSE(frame.lookAgain());
    TEST_ASSERT_TRUE(frame.asked);
    TEST_ASSERT_TRUE(frame.installed.empty());
}

static void test_a_version_that_keeps_failing_is_tried_on_3_nights() {
    FakeFrame frame;  // keeps running the old version, as after a rollback
    for (int night = 0; night < 3; ++night) TEST_ASSERT_TRUE(frame.lookAgain());
    TEST_ASSERT_FALSE(frame.lookAgain());
    TEST_ASSERT_EQUAL_size_t(3, frame.installed.size());
}

static void test_another_version_gets_its_own_tries() {
    FakeFrame frame;
    for (int night = 0; night < 4; ++night) frame.lookAgain();
    frame.onServer = Published{kNewer, 1000};
    for (int night = 0; night < 3; ++night) TEST_ASSERT_TRUE(frame.lookAgain());
    TEST_ASSERT_FALSE(frame.lookAgain());
}

static void test_a_failed_download_does_not_use_up_a_try() {
    FakeFrame frame;
    frame.downloadWorks = false;
    for (int night = 0; night < 5; ++night) TEST_ASSERT_FALSE(frame.lookAgain());
    frame.downloadWorks = true;
    TEST_ASSERT_TRUE(frame.lookAgain());
}

static void test_if_the_flash_takes_no_record_it_does_not_look() {
    FakeFrame frame;
    frame.flashWorks = false;
    Record record = lookedAt(kNoon);
    TEST_ASSERT_FALSE(look(record, frame));
    TEST_ASSERT_FALSE(frame.asked);
    // Or the Frame would wake for it every second.
    TEST_ASSERT_FALSE(isDue(frame.time, record, kGermany));
}

static void test_on_a_low_battery_nothing_is_installed_until_the_next_night() {
    FakeFrame frame;
    frame.batteryLow = true;
    TEST_ASSERT_FALSE(frame.lookAgain());
    TEST_ASSERT_FALSE(frame.asked);
    TEST_ASSERT_TRUE(frame.installed.empty());
    // Or the Frame would wake for it every second.
    TEST_ASSERT_EQUAL_INT64(24 * kHour, secondsUntilDue(kNight, restore(frame.flash), kGermany));

    frame.batteryLow = false;
    TEST_ASSERT_TRUE(frame.lookAgain());
}

// The trial

struct FakeTrial : Trial {
    bool flashReadable = true;
    int serverFailures = 0;
    int waits = 0;

    bool canReadFlash() override { return flashReadable; }
    bool canReachServer() override { return serverFailures-- <= 0; }
    void waitBeforeRetry() override { ++waits; }
};

static void test_a_version_that_works_stays() {
    FakeTrial trial;
    TEST_ASSERT_TRUE(passes(trial));
    TEST_ASSERT_EQUAL_INT(0, trial.waits);
}

static void test_a_version_that_cannot_read_the_flash_goes() {
    FakeTrial trial;
    trial.flashReadable = false;
    TEST_ASSERT_FALSE(passes(trial));
}

static void test_a_short_outage_does_not_fail_the_trial() {
    FakeTrial trial;
    trial.serverFailures = 2;
    TEST_ASSERT_TRUE(passes(trial));
    TEST_ASSERT_EQUAL_INT(2, trial.waits);
}

static void test_a_version_that_cannot_reach_the_server_goes() {
    FakeTrial trial;
    trial.serverFailures = 3;
    TEST_ASSERT_FALSE(passes(trial));
    TEST_ASSERT_EQUAL_INT(2, trial.waits);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_it_looks_once_a_night_at_3);
    RUN_TEST(test_a_frame_without_power_at_3_looks_later);
    RUN_TEST(test_it_wakes_for_3);
    RUN_TEST(test_it_wakes_for_3_on_the_nights_the_clocks_change);
    RUN_TEST(test_without_the_time_nothing_is_due);
    RUN_TEST(test_a_published_version_is_read);
    RUN_TEST(test_anything_else_is_refused);
    RUN_TEST(test_the_record_survives);
    RUN_TEST(test_a_damaged_record_starts_afresh);
    RUN_TEST(test_another_version_is_installed);
    RUN_TEST(test_the_running_version_is_not_installed_again);
    RUN_TEST(test_without_an_answer_everything_stays);
    RUN_TEST(test_a_version_that_keeps_failing_is_tried_on_3_nights);
    RUN_TEST(test_another_version_gets_its_own_tries);
    RUN_TEST(test_a_failed_download_does_not_use_up_a_try);
    RUN_TEST(test_if_the_flash_takes_no_record_it_does_not_look);
    RUN_TEST(test_on_a_low_battery_nothing_is_installed_until_the_next_night);
    RUN_TEST(test_a_version_that_works_stays);
    RUN_TEST(test_a_version_that_cannot_read_the_flash_goes);
    RUN_TEST(test_a_short_outage_does_not_fail_the_trial);
    RUN_TEST(test_a_version_that_cannot_reach_the_server_goes);
    return UNITY_END();
}
