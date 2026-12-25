#include <unity.h>
#include <cstdint>
#include <string>
#include <vector>
#include "bitmap_font.h"
#include "setup_mode.h"
#include "strip_font.h"

using setup_mode::Details;
using setup_mode::Entry;
using setup_mode::Record;

void setUp() {}
void tearDown() {}

// --- What is kept in flash ---

void test_the_record_survives_in_flash() {
    Record record;
    record.wifiLostSince = 1797591600;
    record.active = true;
    record.entry = Entry::WifiLost;
    record.activeSince = 1797595200;
    record.password = "abcdefgh23";
    record.noticeOnPanel = true;
    record.noticeIsOld = true;
    record.crashes = 1;
    record.lastFailedJoin = 1797595100;

    const Record restored = setup_mode::restore(setup_mode::save(record));

    TEST_ASSERT_TRUE(restored.wifiLostSince == 1797591600);
    TEST_ASSERT_TRUE(restored.active);
    TEST_ASSERT_TRUE(restored.entry == Entry::WifiLost);
    TEST_ASSERT_TRUE(restored.activeSince == 1797595200);
    TEST_ASSERT_EQUAL_STRING("abcdefgh23", restored.password.c_str());
    TEST_ASSERT_TRUE(restored.noticeOnPanel);
    TEST_ASSERT_TRUE(restored.noticeIsOld);
    TEST_ASSERT_EQUAL_UINT32(1, restored.crashes);
    TEST_ASSERT_TRUE(restored.lastFailedJoin == 1797595100);
}

void test_a_damaged_or_missing_record_gives_a_fresh_one() {
    Record record;
    record.active = true;
    record.password = "abcdefgh23";
    auto bytes = setup_mode::save(record);
    bytes[5] ^= 1;

    TEST_ASSERT_FALSE(setup_mode::restore(bytes).active);
    TEST_ASSERT_EQUAL_STRING("", setup_mode::restore(bytes).password.c_str());
    TEST_ASSERT_FALSE(setup_mode::restore({}).active);
}

void test_the_wifi_details_survive_in_flash() {
    const auto restored =
        setup_mode::restoreDetails(setup_mode::saveDetails({"Fritz!Box Wölfe", "geheim & lang"}));

    TEST_ASSERT_TRUE(restored.has_value());
    TEST_ASSERT_EQUAL_STRING("Fritz!Box Wölfe", restored->name.c_str());
    TEST_ASSERT_EQUAL_STRING("geheim & lang", restored->password.c_str());
}

void test_the_details_of_an_open_network_have_an_empty_password() {
    const auto restored = setup_mode::restoreDetails(setup_mode::saveDetails({"Gast", ""}));

    TEST_ASSERT_TRUE(restored.has_value());
    TEST_ASSERT_EQUAL_STRING("Gast", restored->name.c_str());
    TEST_ASSERT_EQUAL_STRING("", restored->password.c_str());
}

void test_damaged_or_missing_details_give_nothing() {
    auto bytes = setup_mode::saveDetails({"Gast", "geheim123"});
    bytes[bytes.size() / 2] ^= 1;

    TEST_ASSERT_FALSE(setup_mode::restoreDetails(bytes).has_value());
    TEST_ASSERT_FALSE(setup_mode::restoreDetails({}).has_value());
}

// --- When it starts by itself ---

constexpr std::int64_t kMinute = 60;
constexpr std::int64_t kHour = 3600;
constexpr std::int64_t kMorning = 1797573600;  // 18 December 2026, 07:00 in Germany
constexpr setup_mode::Random kRandom{0x12345678, 0x9ABCDEF0, 0x0F1E2D3C};
constexpr setup_mode::Random kOtherRandom{0x87654321, 0x0FEDCBA9, 0xC3D2E1F0};
constexpr auto kMains = schedule::Power::Mains;

using setup_mode::Change;
using setup_mode::WifiOutcome;

// A wake-up that tried to join the Wi-Fi, or didn't, as after a key press.
static Change wake(Record& record, std::int64_t now, WifiOutcome wifi,
                   std::int64_t checkEvery = 15 * kMinute,
                   schedule::Power power = kMains) {
    setup_mode::noteWifi(record, now, wifi, checkEvery);
    return setup_mode::afterWake(record, now, power, wifi, kRandom);
}

// Checks at this interval without Wi-Fi. Returns when Setup Mode started, or 0.
static std::int64_t startsAt(Record& record, std::int64_t from, std::int64_t until,
                             std::int64_t checkEvery) {
    for (std::int64_t now = from; now <= until; now += checkEvery) {
        if (wake(record, now, WifiOutcome::NotJoined, checkEvery) == Change::Started) return now;
    }
    return 0;
}

void test_after_an_hour_without_wifi_it_starts_by_itself() {
    Record record;
    TEST_ASSERT_TRUE(wake(record, kMorning, WifiOutcome::NotJoined) == Change::None);
    TEST_ASSERT_TRUE(wake(record, kMorning + 59 * kMinute, WifiOutcome::NotJoined) == Change::None);
    TEST_ASSERT_FALSE(record.active);

    TEST_ASSERT_TRUE(wake(record, kMorning + 60 * kMinute, WifiOutcome::NotJoined) ==
                     Change::Started);

    TEST_ASSERT_TRUE(record.active);
    TEST_ASSERT_TRUE(record.entry == Entry::WifiLost);
    TEST_ASSERT_TRUE(record.activeSince == kMorning + 60 * kMinute);
}

void test_wifi_that_works_in_between_starts_the_hour_again() {
    Record record;
    wake(record, kMorning, WifiOutcome::NotJoined);
    wake(record, kMorning + 45 * kMinute, WifiOutcome::Joined);

    TEST_ASSERT_TRUE(startsAt(record, kMorning + 60 * kMinute, kMorning + 5 * kHour,
                              15 * kMinute) == kMorning + 2 * kHour);
}

void test_a_wake_up_that_did_not_try_to_join_changes_nothing() {
    Record record;
    wake(record, kMorning, WifiOutcome::NotJoined);
    wake(record, kMorning + 30 * kMinute, WifiOutcome::NotTried);
    TEST_ASSERT_TRUE(wake(record, kMorning + 60 * kMinute, WifiOutcome::NotTried) == Change::None);
    TEST_ASSERT_TRUE(wake(record, kMorning + 61 * kMinute, WifiOutcome::NotJoined) ==
                     Change::Started);
}

// The Frame doesn't look at night, and many routers switch their Wi-Fi off then.
void test_a_night_without_checks_starts_the_hour_again() {
    for (const std::int64_t checkEvery : {15 * kMinute, 240 * kMinute}) {
        Record record;
        wake(record, kMorning - 9 * kHour - 10 * kMinute, WifiOutcome::NotJoined, checkEvery);

        TEST_ASSERT_TRUE(wake(record, kMorning, WifiOutcome::NotJoined, checkEvery) ==
                         Change::None);
    }
    Record record;
    wake(record, kMorning - 9 * kHour - 10 * kMinute, WifiOutcome::NotJoined);
    TEST_ASSERT_TRUE(startsAt(record, kMorning, kMorning + 5 * kHour, 15 * kMinute) ==
                     kMorning + kHour);
}

void test_a_key_pressed_at_night_does_not_start_it() {
    Record record;
    wake(record, kMorning - 9 * kHour - 10 * kMinute, WifiOutcome::NotJoined);

    TEST_ASSERT_TRUE(wake(record, kMorning - 5 * kHour, WifiOutcome::NotTried) == Change::None);
}

void test_it_starts_at_any_check_interval() {
    Record often, hourly, seldom, rarely;
    const std::int64_t end = kMorning + 15 * kHour;
    TEST_ASSERT_TRUE(startsAt(often, kMorning, end, 5 * kMinute) == kMorning + kHour);
    TEST_ASSERT_TRUE(startsAt(hourly, kMorning, end, 60 * kMinute) == kMorning + kHour);
    TEST_ASSERT_TRUE(startsAt(seldom, kMorning, end, 90 * kMinute) == kMorning + 90 * kMinute);
    TEST_ASSERT_TRUE(startsAt(rarely, kMorning, end, 240 * kMinute) == kMorning + 4 * kHour);
}

void test_on_battery_it_never_starts_by_itself() {
    Record record;
    for (std::int64_t now = kMorning; now < kMorning + 12 * kHour; now += 2 * kHour) {
        TEST_ASSERT_TRUE(wake(record, now, WifiOutcome::NotJoined, 2 * kHour,
                              schedule::Power::Battery) == Change::None);
    }
}

// --- How it ends ---

static Record lostWifiSession(std::int64_t startedAt) {
    Record record;
    wake(record, startedAt - kHour, WifiOutcome::NotJoined);
    wake(record, startedAt, WifiOutcome::NotJoined);
    TEST_ASSERT_TRUE(record.active);
    return record;
}

static Record holdSession(std::int64_t startedAt) {
    Record record;
    TEST_ASSERT_TRUE(setup_mode::onHold(record, startedAt, kRandom) == Change::Started);
    return record;
}

void test_a_hold_starts_it_and_another_hold_ends_it() {
    Record record;

    TEST_ASSERT_TRUE(setup_mode::onHold(record, kMorning, kRandom) == Change::Started);
    TEST_ASSERT_TRUE(record.active);
    TEST_ASSERT_TRUE(record.entry == Entry::Hold);

    TEST_ASSERT_TRUE(setup_mode::onHold(record, kMorning + kMinute, kRandom) == Change::Ended);
    TEST_ASSERT_FALSE(record.active);
}

void test_the_old_wifi_coming_back_ends_only_a_session_that_started_by_itself() {
    Record lost = lostWifiSession(kMorning);
    TEST_ASSERT_TRUE(wake(lost, kMorning + 5 * kMinute, WifiOutcome::Joined) == Change::Ended);
    TEST_ASSERT_FALSE(lost.active);

    Record held = holdSession(kMorning);
    TEST_ASSERT_TRUE(wake(held, kMorning + 5 * kMinute, WifiOutcome::Joined) == Change::None);
    TEST_ASSERT_TRUE(held.active);
}

void test_a_session_that_started_by_itself_goes_on_until_the_wifi_is_back() {
    Record record = lostWifiSession(kMorning);
    for (int i = 1; i < 200; ++i) {
        const std::int64_t now = kMorning + i * 15 * kMinute;
        TEST_ASSERT_TRUE(wake(record, now, WifiOutcome::NotJoined) == Change::None);
    }
    TEST_ASSERT_TRUE(record.active);
}

void test_a_session_opened_by_a_hold_ends_after_half_an_hour() {
    Record record = holdSession(kMorning);
    TEST_ASSERT_TRUE(wake(record, kMorning + 30 * kMinute - 1, WifiOutcome::NotTried) ==
                     Change::None);
    TEST_ASSERT_TRUE(wake(record, kMorning + 30 * kMinute, WifiOutcome::NotTried) ==
                     Change::Ended);
    TEST_ASSERT_FALSE(record.active);
}

// Without power the clock stands still, and no server tells the time in Setup Mode.
void test_after_a_power_cut_a_session_opened_by_a_hold_lasts_half_an_hour_at_most() {
    Record record = holdSession(kMorning);
    const std::int64_t estimated = kMorning - 8 * kHour;
    TEST_ASSERT_TRUE(wake(record, estimated, WifiOutcome::NotTried) == Change::None);

    TEST_ASSERT_TRUE(wake(record, estimated + 30 * kMinute, WifiOutcome::NotTried) ==
                     Change::Ended);
}

void test_a_sent_form_gives_the_visitor_another_half_hour() {
    Record record = holdSession(kMorning);
    setup_mode::onSubmitted(record, kMorning + 20 * kMinute);

    TEST_ASSERT_TRUE(wake(record, kMorning + 50 * kMinute - 1, WifiOutcome::NotTried) ==
                     Change::None);
    TEST_ASSERT_TRUE(wake(record, kMorning + 50 * kMinute, WifiOutcome::NotTried) ==
                     Change::Ended);
}

void test_it_tells_how_long_a_session_opened_by_a_hold_still_lasts() {
    Record record = holdSession(kMorning);
    TEST_ASSERT_TRUE(setup_mode::secondsUntilEnd(record, kMorning) == 30 * kMinute);
    TEST_ASSERT_TRUE(setup_mode::secondsUntilEnd(record, kMorning + 29 * kMinute) == kMinute);
    TEST_ASSERT_TRUE(setup_mode::secondsUntilEnd(record, kMorning + 5 * kHour) == 1);

    // After a power cut the estimated clock can be behind.
    TEST_ASSERT_TRUE(setup_mode::secondsUntilEnd(record, kMorning - 2 * kHour) == 30 * kMinute);

    TEST_ASSERT_FALSE(
        setup_mode::secondsUntilEnd(lostWifiSession(kMorning), kMorning).has_value());
}

void test_after_a_hold_ends_it_the_wifi_must_be_gone_for_another_hour() {
    Record record = lostWifiSession(kMorning);
    const std::int64_t ended = kMorning + 7 * kMinute;
    TEST_ASSERT_TRUE(setup_mode::onHold(record, ended, kRandom) == Change::Ended);

    TEST_ASSERT_TRUE(wake(record, ended + 1, WifiOutcome::NotJoined) == Change::None);
    TEST_ASSERT_TRUE(wake(record, ended + 59 * kMinute, WifiOutcome::NotJoined) == Change::None);
    TEST_ASSERT_TRUE(wake(record, ended + 60 * kMinute, WifiOutcome::NotJoined) ==
                     Change::Started);
}

// A visitor tries for longer than an hour, and then gives up.
void test_an_hour_without_wifi_does_not_take_over_a_session_opened_by_a_hold() {
    Record record = holdSession(kMorning);
    for (int i = 0; i <= 8; ++i) {
        const std::int64_t now = kMorning + i * 15 * kMinute;
        setup_mode::onSubmitted(record, now);
        TEST_ASSERT_TRUE(wake(record, now, WifiOutcome::NotJoined) == Change::None);
        TEST_ASSERT_TRUE(record.entry == Entry::Hold);
    }
    const std::int64_t ended = kMorning + 2 * kHour + kMinute;
    TEST_ASSERT_TRUE(setup_mode::onHold(record, ended, kRandom) == Change::Ended);
    TEST_ASSERT_TRUE(wake(record, ended + 1, WifiOutcome::NotJoined) == Change::None);
}

void test_new_wifi_details_that_work_end_it_and_the_lost_hour() {
    for (Record record : {lostWifiSession(kMorning), holdSession(kMorning)}) {
        TEST_ASSERT_TRUE(setup_mode::onNewWifiJoined(record) == Change::Ended);

        TEST_ASSERT_FALSE(record.active);
        TEST_ASSERT_TRUE(record.wifiLostSince == 0);
    }
}

void test_it_survives_one_crash_but_not_two() {
    Record record = lostWifiSession(kMorning);
    TEST_ASSERT_TRUE(setup_mode::onCrash(record, kMorning + kMinute) == Change::None);
    TEST_ASSERT_TRUE(record.active);

    TEST_ASSERT_TRUE(setup_mode::onCrash(record, kMorning + 20 * kMinute) == Change::Ended);

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_TRUE(wake(record, kMorning + 21 * kMinute, WifiOutcome::NotJoined) ==
                     Change::None);
}

void test_a_new_session_may_crash_once_again() {
    Record record = holdSession(kMorning);
    setup_mode::onCrash(record, kMorning + kMinute);
    setup_mode::onHold(record, kMorning + 2 * kMinute, kRandom);
    setup_mode::onHold(record, kMorning + 3 * kMinute, kRandom);

    TEST_ASSERT_TRUE(setup_mode::onCrash(record, kMorning + 4 * kMinute) == Change::None);
}

void test_a_crash_outside_setup_mode_does_not_count() {
    Record record;
    TEST_ASSERT_TRUE(setup_mode::onCrash(record, kMorning) == Change::None);
    setup_mode::onHold(record, kMorning, kRandom);
    TEST_ASSERT_TRUE(setup_mode::onCrash(record, kMorning + kMinute) == Change::None);
}

// --- The hotspot's password ---

void test_the_password_is_10_characters_that_are_easy_to_tell_apart() {
    const std::string password = setup_mode::makePassword(kRandom);

    TEST_ASSERT_EQUAL_UINT32(10, password.size());
    TEST_ASSERT_TRUE(password.find_first_not_of("abcdefghijkmnpqrstuvwxyz23456789") ==
                     std::string::npos);
}

// 5 bits for each of the 10 characters: 20 from the first word, 15 from the others.
void test_each_character_has_random_bits_of_its_own() {
    const std::string password = setup_mode::makePassword({0, 0, 0});
    const int bits[] = {20, 15, 15};
    for (int word = 0; word < 3; ++word) {
        for (int bit = 0; bit < bits[word]; ++bit) {
            setup_mode::Random random{0, 0, 0};
            random[word] = 1u << bit;
            const std::string other = setup_mode::makePassword(random);
            int different = 0;
            for (std::size_t i = 0; i < password.size(); ++i) different += password[i] != other[i];
            TEST_ASSERT_EQUAL_INT(1, different);
        }
    }
}

void test_the_password_stays_the_same_until_the_session_ends() {
    Record record = lostWifiSession(kMorning);
    const std::string password = record.password;
    TEST_ASSERT_EQUAL_STRING(setup_mode::makePassword(kRandom).c_str(), password.c_str());

    setup_mode::afterWake(record, kMorning + 2 * kHour, kMains, WifiOutcome::NotJoined,
                          kOtherRandom);
    TEST_ASSERT_EQUAL_STRING(password.c_str(), record.password.c_str());

    setup_mode::onHold(record, kMorning + 3 * kHour, kOtherRandom);
    TEST_ASSERT_EQUAL_STRING("", record.password.c_str());
    setup_mode::onHold(record, kMorning + 4 * kHour, kOtherRandom);
    TEST_ASSERT_EQUAL_STRING(setup_mode::makePassword(kOtherRandom).c_str(),
                             record.password.c_str());
}

// --- The notice ---

using wake_up::NoticeRedraw;

static bool redraws(const Record& record, bool byPerson, NoticeRedraw expected) {
    return setup_mode::noticeRedraw(record, byPerson) == expected;
}

void test_the_notice_comes_at_once_after_a_hold_and_goes_at_once_after_another() {
    Record record = holdSession(kMorning);
    TEST_ASSERT_TRUE(redraws(record, /*byPerson=*/true, NoticeRedraw::Now));
    setup_mode::onDrawn(record);
    TEST_ASSERT_TRUE(redraws(record, true, NoticeRedraw::None));

    setup_mode::onHold(record, kMorning + kMinute, kRandom);
    TEST_ASSERT_TRUE(redraws(record, true, NoticeRedraw::Now));
    setup_mode::onDrawn(record);
    TEST_ASSERT_TRUE(redraws(record, true, NoticeRedraw::None));
}

void test_a_notice_nobody_waits_for_comes_sooner_than_it_goes() {
    Record record = lostWifiSession(kMorning);
    TEST_ASSERT_TRUE(redraws(record, /*byPerson=*/false, NoticeRedraw::Soon));
    setup_mode::onDrawn(record);
    TEST_ASSERT_TRUE(redraws(record, false, NoticeRedraw::None));

    wake(record, kMorning + 5 * kMinute, WifiOutcome::Joined);
    TEST_ASSERT_TRUE(redraws(record, false, NoticeRedraw::WhenAllowed));
}

// Its time ran out at night, so its notice still waits to be removed.
void test_a_new_session_replaces_the_notice_of_an_earlier_one() {
    Record record = holdSession(kMorning);
    setup_mode::onDrawn(record);
    wake(record, kMorning + 30 * kMinute, WifiOutcome::NotTried);
    setup_mode::onHold(record, kMorning + 40 * kMinute, kOtherRandom);

    TEST_ASSERT_TRUE(redraws(record, true, NoticeRedraw::Now));

    setup_mode::onHold(record, kMorning + 41 * kMinute, kOtherRandom);
    TEST_ASSERT_TRUE(redraws(record, true, NoticeRedraw::Now));
    setup_mode::onDrawn(record);
    TEST_ASSERT_TRUE(redraws(record, true, NoticeRedraw::None));
}

void test_the_notice_says_who_can_help_or_what_the_visitor_does() {
    TEST_ASSERT_EQUAL_STRING("WLAN weg – Luca anrufen",
                             setup_mode::noticeText(Entry::WifiLost).c_str());
    TEST_ASSERT_EQUAL_STRING("WLAN einrichten", setup_mode::noticeText(Entry::Hold).c_str());
}

void test_the_notices_fit_in_the_strip_in_portrait() {
    for (const Entry entry : {Entry::Hold, Entry::WifiLost}) {
        const std::string text = setup_mode::noticeText(entry);
        TEST_ASSERT_TRUE(bitmap_font::textWidth(bitmap_font::kStripFont, text) <= 448);
        TEST_ASSERT_EQUAL_STRING(text.c_str(),
                                 bitmap_font::drawable(bitmap_font::kStripFont, text).c_str());
    }
}

void test_the_lines_under_the_qr_code_let_a_phone_join_by_hand() {
    const auto lines = setup_mode::loginLines("abcdefgh23");

    TEST_ASSERT_EQUAL_UINT32(4, lines.size());
    TEST_ASSERT_EQUAL_STRING("WLAN Bilderrahmen", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Passwort:", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("abcdefgh23", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("192.168.4.1", lines[3].c_str());
}

void test_the_qr_code_joins_the_hotspot() {
    TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:Bilderrahmen;P:abcdefgh23;;",
                             setup_mode::qrText("Bilderrahmen", "abcdefgh23").c_str());
}

void test_the_qr_text_escapes_its_own_separators() {
    TEST_ASSERT_EQUAL_STRING(R"(WIFI:T:WPA;S:a\;b\:c;P:d\\e\"f\,g;;)",
                             setup_mode::qrText("a;b:c", R"(d\e"f,g)").c_str());
}

// --- Why a network didn't let the Frame in ---

void test_a_failed_join_is_told_apart_by_its_reason() {
    using setup_mode::TryResult;
    for (const int reason : {15, 202, 204}) {
        TEST_ASSERT_TRUE(setup_mode::tryResultFor(reason) == TryResult::WrongPassword);
    }
    TEST_ASSERT_TRUE(setup_mode::tryResultFor(201) == TryResult::NotFound);
    for (const int reason : {0, 2, 210, 211, 255}) {
        TEST_ASSERT_TRUE(setup_mode::tryResultFor(reason) == TryResult::Failed);
    }
}

// --- A power cut that takes the router with it ---

constexpr auto kBattery = schedule::Power::Battery;

void test_after_hours_on_battery_a_failed_join_on_mains_does_not_start_it() {
    Record record;
    std::int64_t now = kMorning;
    for (; now < kMorning + 8 * kHour; now += 2 * kHour) {
        wake(record, now, WifiOutcome::NotJoined, 15 * kMinute, kBattery);
    }

    TEST_ASSERT_TRUE(wake(record, now, WifiOutcome::NotJoined) == Change::None);  // the power is back

    TEST_ASSERT_TRUE(startsAt(record, now + 15 * kMinute, now + 5 * kHour, 15 * kMinute) ==
                     now + kHour);
}

void test_an_hour_half_over_before_the_power_cut_starts_afresh() {
    Record record;
    wake(record, kMorning, WifiOutcome::NotJoined);
    wake(record, kMorning + 30 * kMinute, WifiOutcome::NotJoined);
    wake(record, kMorning + 45 * kMinute, WifiOutcome::NotJoined, 15 * kMinute, kBattery);

    TEST_ASSERT_TRUE(startsAt(record, kMorning + 60 * kMinute, kMorning + 5 * kHour,
                              15 * kMinute) == kMorning + 2 * kHour);
}

void test_on_battery_only_a_session_that_started_by_itself_ends() {
    Record lost = lostWifiSession(kMorning);
    TEST_ASSERT_TRUE(setup_mode::onBattery(lost) == Change::Ended);
    TEST_ASSERT_FALSE(lost.active);
    TEST_ASSERT_TRUE(lost.wifiLostSince == 0);

    Record held = holdSession(kMorning);
    TEST_ASSERT_TRUE(setup_mode::onBattery(held) == Change::None);
    TEST_ASSERT_TRUE(held.active);
    TEST_ASSERT_TRUE(wake(held, kMorning + 29 * kMinute, WifiOutcome::NotJoined, 15 * kMinute,
                          kBattery) == Change::None);
    TEST_ASSERT_TRUE(wake(held, kMorning + 30 * kMinute, WifiOutcome::NotJoined, 15 * kMinute,
                          kBattery) == Change::Ended);
}

void test_a_wake_up_on_battery_ends_a_session_that_started_by_itself() {
    Record record = lostWifiSession(kMorning);
    TEST_ASSERT_TRUE(wake(record, kMorning + 15 * kMinute, WifiOutcome::NotTried, 15 * kMinute,
                          kBattery) == Change::Ended);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_record_survives_in_flash);
    RUN_TEST(test_a_damaged_or_missing_record_gives_a_fresh_one);
    RUN_TEST(test_the_wifi_details_survive_in_flash);
    RUN_TEST(test_the_details_of_an_open_network_have_an_empty_password);
    RUN_TEST(test_damaged_or_missing_details_give_nothing);
    RUN_TEST(test_after_an_hour_without_wifi_it_starts_by_itself);
    RUN_TEST(test_wifi_that_works_in_between_starts_the_hour_again);
    RUN_TEST(test_a_wake_up_that_did_not_try_to_join_changes_nothing);
    RUN_TEST(test_a_night_without_checks_starts_the_hour_again);
    RUN_TEST(test_a_key_pressed_at_night_does_not_start_it);
    RUN_TEST(test_it_starts_at_any_check_interval);
    RUN_TEST(test_on_battery_it_never_starts_by_itself);
    RUN_TEST(test_a_hold_starts_it_and_another_hold_ends_it);
    RUN_TEST(test_the_old_wifi_coming_back_ends_only_a_session_that_started_by_itself);
    RUN_TEST(test_a_session_that_started_by_itself_goes_on_until_the_wifi_is_back);
    RUN_TEST(test_a_session_opened_by_a_hold_ends_after_half_an_hour);
    RUN_TEST(test_after_a_power_cut_a_session_opened_by_a_hold_lasts_half_an_hour_at_most);
    RUN_TEST(test_a_sent_form_gives_the_visitor_another_half_hour);
    RUN_TEST(test_it_tells_how_long_a_session_opened_by_a_hold_still_lasts);
    RUN_TEST(test_after_a_hold_ends_it_the_wifi_must_be_gone_for_another_hour);
    RUN_TEST(test_an_hour_without_wifi_does_not_take_over_a_session_opened_by_a_hold);
    RUN_TEST(test_new_wifi_details_that_work_end_it_and_the_lost_hour);
    RUN_TEST(test_it_survives_one_crash_but_not_two);
    RUN_TEST(test_a_new_session_may_crash_once_again);
    RUN_TEST(test_a_crash_outside_setup_mode_does_not_count);
    RUN_TEST(test_the_password_is_10_characters_that_are_easy_to_tell_apart);
    RUN_TEST(test_each_character_has_random_bits_of_its_own);
    RUN_TEST(test_the_password_stays_the_same_until_the_session_ends);
    RUN_TEST(test_the_notice_comes_at_once_after_a_hold_and_goes_at_once_after_another);
    RUN_TEST(test_a_notice_nobody_waits_for_comes_sooner_than_it_goes);
    RUN_TEST(test_a_new_session_replaces_the_notice_of_an_earlier_one);
    RUN_TEST(test_the_notice_says_who_can_help_or_what_the_visitor_does);
    RUN_TEST(test_the_notices_fit_in_the_strip_in_portrait);
    RUN_TEST(test_the_lines_under_the_qr_code_let_a_phone_join_by_hand);
    RUN_TEST(test_the_qr_code_joins_the_hotspot);
    RUN_TEST(test_the_qr_text_escapes_its_own_separators);
    RUN_TEST(test_a_failed_join_is_told_apart_by_its_reason);
    RUN_TEST(test_after_hours_on_battery_a_failed_join_on_mains_does_not_start_it);
    RUN_TEST(test_an_hour_half_over_before_the_power_cut_starts_afresh);
    RUN_TEST(test_on_battery_only_a_session_that_started_by_itself_ends);
    RUN_TEST(test_a_wake_up_on_battery_ends_a_session_that_started_by_itself);
    return UNITY_END();
}
