#include <unity.h>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "setup_session.h"

using button_press::Button;
using button_press::Press;
using button_press::Pressed;
using setup_form::Status;
using setup_mode::Details;
using setup_mode::Entry;
using setup_mode::Record;
using setup_mode::TryResult;
using setup_mode::WifiOutcome;
using setup_session::Proof;
using wake_up::NoticeRedraw;
using wake_up::Wake;

void setUp() {}
void tearDown() {}

constexpr std::int64_t kMinute = 60;
constexpr std::int64_t kHour = 3600;
constexpr std::int64_t kNoon = 1797591600;

static const Pressed kHold{Button::Orientation, Press::Hold};
static const Details kNewWifi{"Neues WLAN", "geheim123"};

// The battery at this voltage, and how far the hotspot pulls it down.
static power_source::Reading reading(int restMv, int dropMv) {
    return {{restMv, restMv}, {restMv - dropMv}};
}
static const power_source::Reading kMains = reading(4129, -1);

// The board, a visitor and the Wi-Fi. Time passes while keys are polled.
class FakeFrame : public setup_session::Hardware {
public:
    explicit FakeFrame(Record& record) : record(record), flash(setup_mode::save(record)) {}

    Record& record;
    std::vector<std::uint8_t> flash;
    std::int64_t time = kNoon;

    // What happens, by the time it happens
    std::map<std::int64_t, Pressed> keys;
    std::map<std::int64_t, Details> forms;
    // The Wi-Fi, as each pass finds it; NotTried after the last
    std::vector<WifiOutcome> wifi;
    std::vector<int> redrawSeconds;  // how long each pass draws after its join
    std::int64_t passSeconds = 15 * kMinute;
    bool day = true;
    TryResult joins = TryResult::Joined;
    Proof proof = Proof::Saved;
    bool hotspotWorks = true;
    std::int64_t updateIn = 10 * kHour;
    std::int64_t powerGoneAt = std::numeric_limits<std::int64_t>::max();
    power_source::Reading battery = reading(4000, 12);  // while the power is gone
    std::vector<power_source::Reading> nextReadings;     // before those that fit
    std::int64_t phoneLeavesAt = 0;
    bool pressesDraw = false;

    power_source::Record power;
    std::vector<std::uint8_t> powerFlash = power_source::save({});

    // What the Frame did
    std::vector<std::string> log;
    std::vector<Wake> passes;
    std::vector<std::int64_t> hotspotTries;
    std::vector<std::string> passwords;
    std::vector<Status> statuses;
    std::vector<std::int64_t> readings;  // when it read the battery
    std::vector<std::int64_t> redraws;
    std::vector<Wake> updates;
    std::vector<Wake> judged;  // what each pass knew after its awaited redraw
    bool hotspotUp = false;

    std::int64_t run(const Wake& wake = {}, bool crashed = false) {
        const std::int64_t seconds =
            setup_session::run(wake, crashed, record, power, *this);
        TEST_ASSERT_FALSE_MESSAGE(hotspotUp, "sleeps with the hotspot on");
        TEST_ASSERT_TRUE_MESSAGE(flash == setup_mode::save(record), "the record isn't saved");
        TEST_ASSERT_TRUE_MESSAGE(powerFlash == power_source::save(power),
                                 "the power record isn't saved");
        TEST_ASSERT_TRUE(seconds >= 1);
        return seconds;
    }

    int count(const std::string& event) const {
        return static_cast<int>(std::count(log.begin(), log.end(), event));
    }

    // setup_session::Hardware
    std::int64_t secondsNow() override { return time; }
    setup_mode::Random random() override { return {++random_, 2, 3}; }
    void feedWatchdog() override { fedAt_ = time; }
    void say(const std::string&) override {}
    bool saveRecord(const std::vector<std::uint8_t>& bytes) override {
        TEST_ASSERT_TRUE_MESSAGE(bytes != flash, "saved although nothing changed");
        log.push_back("save");
        flash = bytes;
        return true;
    }
    bool savePowerRecord(const std::vector<std::uint8_t>& bytes) override {
        TEST_ASSERT_TRUE_MESSAGE(bytes != powerFlash, "saved although nothing changed");
        powerFlash = bytes;
        return true;
    }
    power_source::Reading readBattery() override {
        TEST_ASSERT_FALSE_MESSAGE(hotspotUp, "the hotspot spoils the reading");
        checkWatchdog();
        readings.push_back(time);
        time += 3;
        if (!nextReadings.empty()) {
            const auto next = nextReadings.front();
            nextReadings.erase(nextReadings.begin());
            return next;
        }
        return time >= powerGoneAt ? battery : kMains;
    }
    void updateIfDue(const Wake& wake) override {
        updates.push_back(wake);
        TEST_ASSERT_FALSE_MESSAGE(record.active, "looked for an update in Setup Mode");
        TEST_ASSERT_FALSE_MESSAGE(hotspotUp, "https beside the hotspot");
        log.push_back("update");
    }
    std::int64_t secondsUntilUpdate() override {
        return std::max<std::int64_t>(kNoon + updateIn - time, 1);
    }
    setup_session::Pass runPass(const Wake& wake) override {
        TEST_ASSERT_TRUE_MESSAGE(record.active || !hotspotUp, "https beside the hotspot");
        checkWatchdog();
        if (setup_mode::noticeRedraw(record, true) != NoticeRedraw::None) {
            TEST_ASSERT_TRUE_MESSAGE(flash == setup_mode::save(record),
                                     "a power cut now would lose the change of the notice");
        }
        log.push_back("pass");
        passes.push_back(wake);
        const std::size_t redrawsBefore = redraws.size();
        if (wake.redrawNotice == NoticeRedraw::Now || (wake.press && pressesDraw)) redraw();
        Wake now = wake;
        if (now.judgePower) now.judgePower(now);
        judged.push_back(now);
        const bool wanted = now.redrawNotice != NoticeRedraw::None || now.redrawIcon;
        if (redraws.size() == redrawsBefore && wanted && day) redraw();
        const std::size_t pass = passes.size() - 1;
        const std::int64_t triedAt = time;
        if (pass < redrawSeconds.size()) time += redrawSeconds[pass];
        return {passSeconds, pass < wifi.size() ? wifi[pass] : WifiOutcome::NotTried,
                15 * kMinute, triedAt};
    }
    bool startHotspot(const std::string& password) override {
        TEST_ASSERT_FALSE(hotspotUp);
        hotspotTries.push_back(time);
        log.push_back("hotspot on");
        passwords.push_back(password);
        hotspotUp = hotspotWorks;
        return hotspotWorks;
    }
    void stopHotspot() override {
        log.push_back("hotspot off");
        hotspotUp = false;
    }
    bool phoneConnected() override { return hotspotUp && time < phoneLeavesAt; }
    void startServing() override { log.push_back("serve"); }
    std::optional<Pressed> pollKey() override {
        ++time;
        checkWatchdog();
        const auto next = keys.begin();
        if (next == keys.end() || next->first > time) return std::nullopt;
        const Pressed pressed = next->second;
        keys.erase(next);
        return pressed;
    }
    std::optional<Details> takeSubmitted() override {
        const auto next = forms.begin();
        if (!hotspotUp || next == forms.end() || next->first > time) return std::nullopt;
        const Details details = next->second;
        forms.erase(next);
        return details;
    }
    TryResult tryWifi(const Details& details) override {
        TEST_ASSERT_TRUE_MESSAGE(hotspotUp, "the hotspot must stay while trying");
        log.push_back("try " + details.name);
        time += 15;
        return joins;
    }
    Proof proveAndSave(const Details& details) override {
        TEST_ASSERT_FALSE_MESSAGE(hotspotUp, "https beside the hotspot");
        log.push_back("prove " + details.name);
        time += 5;
        return proof;
    }
    void setStatus(const Status& status) override { statuses.push_back(status); }

private:
    void redraw() {
        TEST_ASSERT_TRUE_MESSAGE(powerFlash == power_source::save(power),
                                 "a power cut now would lose the change of the icon");
        redraws.push_back(time);
        time += 35;
        setup_mode::onDrawn(record);
        power_source::onDrawn(power);
    }

    void checkWatchdog() const {
        TEST_ASSERT_TRUE_MESSAGE(time - fedAt_ < 2 * kMinute, "the watchdog would have barked");
    }

    std::uint32_t random_ = 0;
    std::int64_t fedAt_ = kNoon;
};

static Record held() {
    Record record;
    setup_mode::onHold(record, kNoon, {9, 9, 9});
    setup_mode::onDrawn(record);
    return record;
}

static Record lost() {
    Record record;
    setup_mode::noteWifi(record, kNoon - kHour, WifiOutcome::NotJoined, 15 * kMinute);
    record.lastFailedJoin = kNoon;
    setup_mode::afterWake(record, kNoon, schedule::Power::Mains, WifiOutcome::NotJoined, {9, 9, 9});
    setup_mode::onDrawn(record);
    TEST_ASSERT_TRUE(record.active);
    return record;
}

static Wake woken(const Pressed& pressed) {
    Wake wake;
    wake.press = wake_up::KeyPress{pressed.button, pressed.press};
    return wake;
}

static bool isPlain(const Wake& wake) { return !wake.powerOn && !wake.press && !wake.checkNow; }

// --- Outside Setup Mode ---

void test_an_ordinary_wake_up_is_one_pass_and_sleep() {
    Record record;
    FakeFrame frame(record);
    Wake wake;
    wake.powerOn = true;

    TEST_ASSERT_TRUE(frame.run(wake) == 15 * kMinute);

    TEST_ASSERT_TRUE((frame.log == std::vector<std::string>{"update", "pass"}));
    TEST_ASSERT_TRUE(frame.passes[0].powerOn);
    TEST_ASSERT_TRUE(frame.passes[0].redrawNotice == NoticeRedraw::None);
}

void test_it_wakes_in_time_for_the_nightly_update() {
    Record record;
    FakeFrame frame(record);
    frame.updateIn = 5 * kMinute;

    const std::int64_t sleep = frame.run();

    TEST_ASSERT_TRUE(frame.time + sleep == kNoon + 5 * kMinute);
}

// --- Starting ---

void test_a_hold_shows_the_notice_at_once_and_then_opens_the_hotspot() {
    Record record;
    FakeFrame frame(record);

    frame.run(woken(kHold));

    TEST_ASSERT_EQUAL_STRING("save", frame.log[0].c_str());
    TEST_ASSERT_EQUAL_STRING("pass", frame.log[1].c_str());
    TEST_ASSERT_TRUE(frame.passes[0].redrawNotice == NoticeRedraw::Now);
    TEST_ASSERT_TRUE(frame.passes[0].press.has_value());
    TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));
    TEST_ASSERT_EQUAL_UINT32(10, frame.passwords[0].size());
}

// The Slideshow's redraw after the first failed check must not make the check an
// hour later come too early.
void test_a_redraw_after_the_first_failed_check_does_not_put_the_start_off() {
    Record record;
    FakeFrame frame(record);
    frame.wifi = {WifiOutcome::NotJoined, WifiOutcome::NotJoined};
    frame.redrawSeconds = {35};
    frame.run();
    TEST_ASSERT_FALSE(record.active);

    frame.time = kNoon + kHour;
    frame.keys = {{kNoon + kHour + 5 * kMinute, kHold}};
    frame.run();

    TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));
}

void test_after_an_hour_without_wifi_the_notice_comes_at_once_and_then_the_hotspot() {
    Record record;
    setup_mode::noteWifi(record, kNoon - kHour, WifiOutcome::NotJoined, 15 * kMinute);
    record.lastFailedJoin = kNoon - 15 * kMinute;
    FakeFrame frame(record);
    frame.wifi = {WifiOutcome::NotJoined};
    frame.keys = {{kNoon + 5 * kMinute, kHold}};
    Wake wake;
    wake.powerOn = true;

    frame.run(wake);

    TEST_ASSERT_TRUE(isPlain(frame.passes[1]));
    TEST_ASSERT_TRUE(frame.passes[1].redrawNotice == NoticeRedraw::Soon);
    TEST_ASSERT_TRUE(frame.hotspotTries[0] < kNoon + 2 * kMinute);
}

void test_the_hotspot_keeps_its_password_after_a_restart() {
    Record record = held();
    const std::string password = record.password;
    FakeFrame frame(record);
    frame.keys = {{kNoon + kMinute, kHold}};

    frame.run();

    TEST_ASSERT_EQUAL_STRING(password.c_str(), frame.passwords[0].c_str());
}

// --- While it runs ---

void test_the_slideshow_and_the_keys_go_on() {
    Record record = held();
    FakeFrame frame(record);
    frame.keys = {{kNoon + kMinute, {Button::Next, Press::Short}},
                  {kNoon + 2 * kMinute, {Button::Orientation, Press::Short}},
                  {kNoon + 20 * kMinute, kHold}};
    Wake wake;
    wake.powerOn = true;

    frame.run(wake);

    // The wake-up, two keys, the check after 15 minutes, and the end.
    TEST_ASSERT_EQUAL_UINT32(5, frame.passes.size());
    TEST_ASSERT_TRUE(frame.passes[1].press->button == Button::Next);
    TEST_ASSERT_TRUE(frame.passes[2].press->button == Button::Orientation);
    TEST_ASSERT_TRUE(isPlain(frame.passes[3]));
    TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));  // it stays on during the passes
}

void test_an_update_waits_until_setup_mode_ends() {
    Record record = held();
    FakeFrame frame(record);
    frame.updateIn = 0;  // due the whole time

    const std::int64_t sleep = frame.run();

    TEST_ASSERT_TRUE(frame.passes.size() < 6);  // not one pass every second
    TEST_ASSERT_EQUAL_INT(1, frame.count("update"));  // after its time ran out
    TEST_ASSERT_TRUE(sleep == 1);
}

void test_an_update_that_is_due_does_not_keep_waking_a_session_without_a_time_limit() {
    Record record = lost();
    FakeFrame frame(record);
    frame.updateIn = 0;
    frame.keys = {{kNoon + 20 * kMinute, kHold}};

    frame.run();

    TEST_ASSERT_TRUE(frame.passes.size() < 6);  // not one pass every second
}

// It looks for networks again, and a key held during the redraw doesn't count.
void test_after_every_pass_it_starts_serving_afresh() {
    Record record = held();
    FakeFrame frame(record);
    frame.keys = {{kNoon + kMinute, {Button::Next, Press::Short}}, {kNoon + 2 * kMinute, kHold}};

    frame.run();

    TEST_ASSERT_EQUAL_INT(2, frame.count("serve"));
}

void test_a_hotspot_that_does_not_start_is_tried_again_every_minute() {
    Record record = held();
    FakeFrame frame(record);
    frame.hotspotWorks = false;
    frame.keys = {{kNoon + 70, {Button::Next, Press::Short}}, {kNoon + 150, kHold}};

    frame.run();

    TEST_ASSERT_EQUAL_UINT32(3, frame.hotspotTries.size());
    TEST_ASSERT_TRUE(frame.hotspotTries[1] - frame.hotspotTries[0] == 60);
    TEST_ASSERT_TRUE(frame.hotspotTries[2] - frame.hotspotTries[1] == 60);
}

// --- Ending ---

void test_a_hold_stops_the_hotspot_first_and_removes_the_notice_at_once() {
    Record record = held();
    FakeFrame frame(record);
    frame.day = false;
    frame.keys = {{kNoon + kMinute, kHold}};

    frame.run();

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
    TEST_ASSERT_TRUE(frame.passes.back().redrawNotice == NoticeRedraw::Now);
    TEST_ASSERT_TRUE(isPlain(frame.passes.back()));
    // A restart into an update would lose the removal.
    TEST_ASSERT_EQUAL_INT(0, frame.count("update"));
}

void test_the_old_wifi_coming_back_removes_the_notice_by_day() {
    Record record = lost();
    FakeFrame frame(record);
    frame.wifi = {WifiOutcome::NotJoined, WifiOutcome::Joined};

    frame.run();

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
    TEST_ASSERT_EQUAL_UINT32(3, frame.passes.size());
    TEST_ASSERT_TRUE(frame.passes[2].redrawNotice == NoticeRedraw::WhenAllowed);
}

// In Setup Mode the Frame only joins it. After a power cut the server also has to
// tell the time before the notice goes, or that could be in the middle of the night.
void test_the_old_wifi_coming_back_is_used_for_a_check_in_at_once() {
    Record record = lost();
    FakeFrame frame(record);
    frame.wifi = {WifiOutcome::Joined};

    frame.run();

    TEST_ASSERT_EQUAL_UINT32(2, frame.passes.size());
    TEST_ASSERT_TRUE(frame.passes[1].checkNow);
}

void test_at_night_it_sleeps_and_removes_the_notice_later() {
    Record record = lost();
    FakeFrame frame(record);
    frame.day = false;
    frame.wifi = {WifiOutcome::Joined};
    frame.run();
    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_TRUE(record.noticeOnPanel);

    FakeFrame morning(record);
    morning.run();

    TEST_ASSERT_EQUAL_UINT32(1, morning.passes.size());
    TEST_ASSERT_TRUE(morning.passes[0].redrawNotice == NoticeRedraw::WhenAllowed);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
}

// Somebody waited for the notice, but nobody waits for its removal.
void test_a_session_whose_time_is_up_at_night_keeps_its_notice_until_the_morning() {
    Record record;
    FakeFrame frame(record);
    frame.day = false;

    frame.run(woken(kHold));

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_TRUE(frame.passes.back().redrawNotice == NoticeRedraw::WhenAllowed);
    TEST_ASSERT_TRUE(record.noticeOnPanel);
}

void test_a_session_opened_by_a_hold_ends_when_its_time_is_up() {
    Record record = held();
    FakeFrame frame(record);
    frame.passSeconds = 4 * kHour;

    frame.run();

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
    TEST_ASSERT_INT64_WITHIN(2 * kMinute, kNoon + 30 * kMinute, frame.time);
}

// --- The visitor's form ---

void test_details_that_work_are_saved_and_checked_in_with() {
    Record record = lost();
    FakeFrame frame(record);
    frame.forms = {{kNoon + kMinute, kNewWifi}};
    frame.day = false;

    frame.run();

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_TRUE(record.wifiLostSince == 0);
    const auto tried = std::find(frame.log.begin(), frame.log.end(), "try Neues WLAN");
    TEST_ASSERT_TRUE(frame.log.end() - tried >= 3);
    TEST_ASSERT_EQUAL_STRING("hotspot off", tried[1].c_str());
    TEST_ASSERT_EQUAL_STRING("prove Neues WLAN", tried[2].c_str());
    TEST_ASSERT_TRUE(frame.passes.back().checkNow);
    TEST_ASSERT_TRUE(frame.passes.back().redrawNotice == NoticeRedraw::Now);
    TEST_ASSERT_EQUAL_INT(0, frame.count("update"));
}

void test_a_failed_join_says_why_and_the_hotspot_stays() {
    for (const auto& [result, kind] :
         {std::pair{TryResult::WrongPassword, Status::Kind::WrongPassword},
          std::pair{TryResult::NotFound, Status::Kind::NotFound},
          std::pair{TryResult::Failed, Status::Kind::Failed}}) {
        Record record = lost();
        FakeFrame frame(record);
        frame.joins = result;
        frame.forms = {{kNoon + kMinute, kNewWifi}};
        frame.keys = {{kNoon + 5 * kMinute, kHold}};

        frame.run();

        TEST_ASSERT_EQUAL_INT(0, frame.count("prove Neues WLAN"));
        TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));
        TEST_ASSERT_TRUE(frame.statuses[0].kind == kind);
        TEST_ASSERT_EQUAL_STRING("Neues WLAN", frame.statuses[0].name.c_str());
    }
}

void test_details_that_lead_nowhere_bring_the_same_hotspot_back() {
    for (const auto& [proof, kind] : {std::pair{Proof::NoServer, Status::Kind::NoServer},
                                      std::pair{Proof::NotSaved, Status::Kind::NotSaved}}) {
        Record record = lost();
        FakeFrame frame(record);
        frame.proof = proof;
        frame.forms = {{kNoon + kMinute, kNewWifi}};
        frame.keys = {{kNoon + 5 * kMinute, kHold}};

        frame.run();

        TEST_ASSERT_EQUAL_UINT32(2, frame.passwords.size());
        TEST_ASSERT_EQUAL_STRING(frame.passwords[0].c_str(), frame.passwords[1].c_str());
        TEST_ASSERT_TRUE(frame.hotspotTries[1] < kNoon + 2 * kMinute);
        TEST_ASSERT_TRUE(frame.statuses[0].kind == kind);
        TEST_ASSERT_EQUAL_STRING("Neues WLAN", frame.statuses[0].name.c_str());
        for (const Wake& pass : frame.passes) TEST_ASSERT_FALSE(pass.checkNow);
    }
}

void test_a_form_gives_a_session_opened_by_a_hold_more_time() {
    Record record = held();
    FakeFrame frame(record);
    frame.joins = TryResult::WrongPassword;
    frame.passSeconds = 4 * kHour;
    frame.forms = {{kNoon + 20 * kMinute, kNewWifi}};

    frame.run();

    TEST_ASSERT_INT64_WITHIN(2 * kMinute, kNoon + 50 * kMinute, frame.time);
}

void test_the_end_of_a_session_clears_what_the_form_said() {
    Record record = held();
    FakeFrame frame(record);
    frame.joins = TryResult::WrongPassword;
    frame.forms = {{kNoon + kMinute, kNewWifi}};

    frame.run();

    TEST_ASSERT_TRUE(frame.statuses.back().kind == Status::Kind::None);
}

// --- After a crash ---

void test_after_a_crash_it_sleeps_before_it_opens_the_hotspot_again() {
    Record record = held();
    FakeFrame frame(record);
    frame.updateIn = 0;

    const std::int64_t sleep = frame.run({}, /*crashed=*/true);

    TEST_ASSERT_TRUE((frame.log == std::vector<std::string>{"save", "pass"}));
    TEST_ASSERT_TRUE(record.active);
    TEST_ASSERT_TRUE(sleep == 15 * kMinute);
}

// The redraw may have caused the crash.
void test_after_a_crash_the_notice_waits_for_the_next_wake_up() {
    Record record = held();
    record.crashes = 1;
    FakeFrame frame(record);

    frame.run({}, /*crashed=*/true);
    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_TRUE(frame.passes[0].redrawNotice == NoticeRedraw::None);

    frame.run();
    TEST_ASSERT_TRUE(frame.passes[1].redrawNotice == NoticeRedraw::WhenAllowed);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
}

// The page has told the visitor that the Frame tries them, and that the notice
// disappears if they work.
void test_a_form_sent_during_the_last_redraw_is_still_tried() {
    Record record = held();
    FakeFrame frame(record);
    frame.time = kNoon + 30 * kMinute - 20;
    frame.wifi = {};
    frame.redrawSeconds = {0, 35};  // the second pass, for the key
    frame.keys = {{frame.time + 10, {Button::Next, Press::Short}}};
    frame.forms = {{frame.time + 20, kNewWifi}};

    frame.run();

    TEST_ASSERT_EQUAL_INT(1, frame.count("try Neues WLAN"));
    TEST_ASSERT_EQUAL_INT(1, frame.count("prove Neues WLAN"));
}

void test_a_form_is_not_tried_after_somebody_ended_setup_mode() {
    Record record = held();
    FakeFrame frame(record);
    frame.redrawSeconds = {0, 35};
    frame.keys = {{kNoon + 10, {Button::Next, Press::Short}}, {kNoon + 46, kHold}};
    frame.forms = {{kNoon + 20, kNewWifi}};

    frame.run();

    TEST_ASSERT_EQUAL_INT(0, frame.count("try Neues WLAN"));
    TEST_ASSERT_FALSE(record.active);
}

// --- On battery ---

static const Pressed kNext{Button::Next, Press::Short};

// What the Frame knew when it went to sleep on battery.
static void startOnBattery(FakeFrame& frame, bool low = false) {
    frame.power.power = schedule::Power::Battery;
    frame.power.low = low;
    frame.powerFlash = power_source::save(frame.power);
    frame.powerGoneAt = 0;
    if (low) frame.battery = reading(3500, 12);
}

void test_the_battery_is_read_before_the_update_and_the_pass() {
    Record record;
    FakeFrame frame(record);
    frame.powerGoneAt = 0;
    frame.battery = reading(3500, 12);

    frame.run();

    TEST_ASSERT_EQUAL_UINT32(2, frame.readings.size());
    TEST_ASSERT_TRUE(frame.updates[0].batteryLow);
    TEST_ASSERT_TRUE(frame.passes[0].power == schedule::Power::Battery);
    TEST_ASSERT_TRUE(frame.passes[0].batteryLow);
    TEST_ASSERT_TRUE(frame.passes[0].redrawIcon);
}

void test_on_mains_every_wake_up_reads_once_and_says_mains() {
    Record record;
    FakeFrame frame(record);

    frame.run();

    TEST_ASSERT_EQUAL_UINT32(1, frame.readings.size());
    TEST_ASSERT_TRUE(frame.passes[0].power == schedule::Power::Mains);
    TEST_ASSERT_FALSE(frame.passes[0].batteryLow);
    TEST_ASSERT_FALSE(frame.passes[0].redrawIcon);
}

void test_one_odd_reading_changes_nothing() {
    Record record;
    FakeFrame frame(record);
    frame.nextReadings = {reading(3500, 12), kMains};

    frame.run();

    TEST_ASSERT_TRUE(frame.passes[0].power == schedule::Power::Mains);
    TEST_ASSERT_FALSE(frame.passes[0].batteryLow);
}

void test_back_on_mains_the_next_wake_up_knows_it() {
    Record record;
    FakeFrame frame(record);
    startOnBattery(frame);
    frame.run();
    TEST_ASSERT_TRUE(frame.passes[0].power == schedule::Power::Battery);

    frame.powerGoneAt = std::numeric_limits<std::int64_t>::max();
    frame.run();

    TEST_ASSERT_TRUE(frame.passes[1].power == schedule::Power::Mains);
}

void test_a_press_is_answered_before_the_battery_is_read() {
    Record record;
    FakeFrame frame(record);
    frame.powerGoneAt = 0;
    frame.pressesDraw = true;

    frame.run(woken(kNext));

    TEST_ASSERT_TRUE(frame.redraws[0] == kNoon);
    TEST_ASSERT_TRUE(frame.readings[0] >= kNoon + 35);
    TEST_ASSERT_TRUE(frame.judged[0].power == schedule::Power::Battery);
}

// If the press redrew the picture, it comes with the next redraw, at the latest at the
// next wake-up by day.
void test_an_icon_found_missing_after_a_press_is_asked_for_again() {
    Record record;
    FakeFrame frame(record);
    frame.powerGoneAt = 0;
    frame.battery = reading(3500, 12);
    frame.pressesDraw = true;

    frame.run(woken(kNext));

    TEST_ASSERT_TRUE(frame.judged[0].redrawIcon);
    TEST_ASSERT_TRUE(frame.judged[0].batteryLow);
}

void test_a_hold_brings_its_notice_before_the_battery_is_read() {
    Record record;
    FakeFrame frame(record);

    frame.run(woken(kHold));

    TEST_ASSERT_TRUE(frame.redraws[0] == kNoon);
    TEST_ASSERT_TRUE(frame.readings[0] >= kNoon + 35);
}

void test_a_cold_start_forgets_the_old_battery() {
    Record record;
    FakeFrame frame(record);
    startOnBattery(frame, /*low=*/true);
    frame.battery = reading(4100, 12);
    Wake wake;
    wake.powerOn = true;

    frame.run(wake);

    TEST_ASSERT_TRUE(frame.passes[0].power == schedule::Power::Battery);
    TEST_ASSERT_FALSE(frame.passes[0].batteryLow);
}

void test_the_icon_needs_one_redraw_to_come_and_one_to_go() {
    Record record;
    FakeFrame frame(record);
    startOnBattery(frame, /*low=*/true);
    for (int i = 0; i < 3; ++i) frame.run();
    TEST_ASSERT_EQUAL_UINT32(1, frame.redraws.size());

    frame.powerGoneAt = std::numeric_limits<std::int64_t>::max();
    for (int i = 0; i < 3; ++i) frame.run();
    TEST_ASSERT_EQUAL_UINT32(2, frame.redraws.size());
}

// The reading or the redraw may have caused the crash.
void test_after_a_crash_on_a_low_battery_it_reads_nothing_and_gives_the_icon_up() {
    Record record;
    FakeFrame frame(record);
    startOnBattery(frame, /*low=*/true);

    frame.run({}, /*crashed=*/true);

    TEST_ASSERT_EQUAL_UINT32(0, frame.readings.size());
    TEST_ASSERT_TRUE(frame.passes[0].power == schedule::Power::Battery);
    TEST_ASSERT_TRUE(frame.passes[0].batteryLow);
    TEST_ASSERT_FALSE(frame.passes[0].redrawIcon);

    for (int i = 0; i < 3; ++i) frame.run();
    TEST_ASSERT_EQUAL_UINT32(3, frame.readings.size());
    TEST_ASSERT_EQUAL_UINT32(0, frame.redraws.size());
}

// The crash may have come from the redraw that removes the icon, too.
void test_after_a_crash_on_mains_the_icon_goes_at_the_next_wake_up() {
    Record record;
    FakeFrame frame(record);
    frame.power.iconOnPanel = true;
    frame.powerFlash = power_source::save(frame.power);

    frame.run({}, /*crashed=*/true);
    TEST_ASSERT_FALSE(frame.passes[0].redrawIcon);
    frame.run();
    TEST_ASSERT_TRUE(frame.passes[1].redrawIcon);
}

// --- A power cut that takes the router with it ---

void test_a_power_cut_with_the_router_does_not_start_setup_mode() {
    Record record;
    FakeFrame frame(record);
    frame.wifi = std::vector<WifiOutcome>(40, WifiOutcome::NotJoined);
    frame.run();
    frame.powerGoneAt = kNoon + 10 * kMinute;
    // Two failed checks before the cut and five hours of them on battery, then the
    // power is back, and the router needs longer to start than the Frame.
    for (int i = 1; i <= 20; ++i) {
        frame.time = kNoon + i * 15 * kMinute;
        frame.run();
    }
    frame.powerGoneAt = std::numeric_limits<std::int64_t>::max();
    for (int i = 21; i <= 24; ++i) {
        frame.time = kNoon + i * 15 * kMinute;
        frame.run();
        TEST_ASSERT_FALSE(record.active);
    }
    TEST_ASSERT_EQUAL_INT(0, frame.count("hotspot on"));

    // But a router that stays away for a full hour on mains does.
    frame.time = kNoon + 25 * 15 * kMinute;
    frame.keys = {{frame.time + 4 * kMinute, kHold}};
    frame.run();
    TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));
}

// The next pass is due in the morning.
void test_a_power_cut_in_the_evening_turns_the_hotspot_off_within_minutes() {
    Record record = lost();
    FakeFrame frame(record);
    frame.day = false;
    frame.passSeconds = 9 * kHour;
    frame.updateIn = 24 * kHour;
    frame.powerGoneAt = kNoon + kHour;

    const std::int64_t sleep = frame.run();

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_TRUE(frame.time < frame.powerGoneAt + 6 * kMinute);
    TEST_ASSERT_TRUE(sleep == 9 * kHour);
    TEST_ASSERT_EQUAL_UINT32(2, frame.passes.size());
    TEST_ASSERT_FALSE(frame.passes[1].checkNow);  // there is no router
    TEST_ASSERT_TRUE(record.noticeOnPanel);       // until the morning
}

void test_the_hotspot_comes_back_after_a_reading_on_mains() {
    Record record = lost();
    FakeFrame frame(record);
    frame.passSeconds = 9 * kHour;
    frame.keys = {{kNoon + 32 * kMinute, kHold}};

    frame.run();

    TEST_ASSERT_TRUE(frame.passwords.size() >= 6);
    for (std::size_t i = 1; i < frame.passwords.size(); ++i) {
        TEST_ASSERT_EQUAL_STRING(frame.passwords[0].c_str(), frame.passwords[i].c_str());
        TEST_ASSERT_TRUE(frame.hotspotTries[i] - frame.hotspotTries[i - 1] >= 5 * kMinute);
    }
}

void test_a_phone_on_the_hotspot_is_not_thrown_off_for_a_reading() {
    Record record = lost();
    FakeFrame frame(record);
    frame.passSeconds = 9 * kHour;
    frame.phoneLeavesAt = kNoon + 20 * kMinute;
    frame.powerGoneAt = kNoon + kMinute;

    frame.run();

    TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));
    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_INT64_WITHIN(kMinute, kNoon + 20 * kMinute, frame.time);
}

// The crash made it sleep in the middle of the session, so the key wakes it, and it
// finds out about the power only after the redraw.
void test_a_session_that_ends_after_a_press_was_answered_takes_its_notice_along() {
    Record record = lost();
    FakeFrame frame(record);
    frame.passSeconds = 2 * kHour;
    frame.pressesDraw = true;
    frame.run({}, /*crashed=*/true);
    frame.powerGoneAt = 0;

    frame.run(woken(kNext));

    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
    TEST_ASSERT_EQUAL_UINT32(2, frame.redraws.size());
    TEST_ASSERT_EQUAL_UINT32(2, frame.readings.size());  // from mains to battery, once
    TEST_ASSERT_FALSE(frame.passes.back().checkNow);     // there is no router
}

void test_a_session_opened_by_a_hold_goes_on_without_readings() {
    Record record = held();
    FakeFrame frame(record);
    frame.passSeconds = 9 * kHour;
    frame.powerGoneAt = kNoon + kMinute;

    frame.run();

    TEST_ASSERT_EQUAL_INT(1, frame.count("hotspot on"));
    TEST_ASSERT_INT64_WITHIN(2 * kMinute, kNoon + 30 * kMinute, frame.time);
    TEST_ASSERT_TRUE(frame.passes.back().power == schedule::Power::Battery);
}

void test_after_a_cut_the_notice_goes_and_the_icon_comes_in_one_redraw() {
    Record record = lost();
    FakeFrame frame(record);
    frame.passSeconds = 9 * kHour;
    frame.powerGoneAt = kNoon + kMinute;
    frame.battery = reading(3500, 12);

    frame.run();

    TEST_ASSERT_EQUAL_UINT32(1, frame.redraws.size());
    TEST_ASSERT_FALSE(record.noticeOnPanel);
    TEST_ASSERT_TRUE(frame.power.iconOnPanel);
}

// The key can't wait for the next reading.
void test_a_key_pressed_right_after_a_cut_is_answered_at_once_and_the_notice_goes_later() {
    Record record = lost();
    FakeFrame frame(record);
    frame.passSeconds = 9 * kHour;
    frame.pressesDraw = true;
    frame.powerGoneAt = kNoon + 2 * kMinute;
    frame.keys = {{kNoon + 3 * kMinute, kNext}};

    frame.run();

    TEST_ASSERT_EQUAL_UINT32(2, frame.redraws.size());
    TEST_ASSERT_TRUE(frame.redraws[0] <= kNoon + 3 * kMinute + 5);
    TEST_ASSERT_TRUE(frame.redraws[1] < kNoon + 8 * kMinute);
    TEST_ASSERT_FALSE(record.active);
    TEST_ASSERT_FALSE(record.noticeOnPanel);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_an_ordinary_wake_up_is_one_pass_and_sleep);
    RUN_TEST(test_it_wakes_in_time_for_the_nightly_update);
    RUN_TEST(test_a_hold_shows_the_notice_at_once_and_then_opens_the_hotspot);
    RUN_TEST(test_a_redraw_after_the_first_failed_check_does_not_put_the_start_off);
    RUN_TEST(test_after_an_hour_without_wifi_the_notice_comes_at_once_and_then_the_hotspot);
    RUN_TEST(test_the_hotspot_keeps_its_password_after_a_restart);
    RUN_TEST(test_the_slideshow_and_the_keys_go_on);
    RUN_TEST(test_an_update_waits_until_setup_mode_ends);
    RUN_TEST(test_an_update_that_is_due_does_not_keep_waking_a_session_without_a_time_limit);
    RUN_TEST(test_after_every_pass_it_starts_serving_afresh);
    RUN_TEST(test_a_hotspot_that_does_not_start_is_tried_again_every_minute);
    RUN_TEST(test_a_hold_stops_the_hotspot_first_and_removes_the_notice_at_once);
    RUN_TEST(test_the_old_wifi_coming_back_removes_the_notice_by_day);
    RUN_TEST(test_the_old_wifi_coming_back_is_used_for_a_check_in_at_once);
    RUN_TEST(test_at_night_it_sleeps_and_removes_the_notice_later);
    RUN_TEST(test_a_session_whose_time_is_up_at_night_keeps_its_notice_until_the_morning);
    RUN_TEST(test_a_session_opened_by_a_hold_ends_when_its_time_is_up);
    RUN_TEST(test_details_that_work_are_saved_and_checked_in_with);
    RUN_TEST(test_a_failed_join_says_why_and_the_hotspot_stays);
    RUN_TEST(test_details_that_lead_nowhere_bring_the_same_hotspot_back);
    RUN_TEST(test_a_form_gives_a_session_opened_by_a_hold_more_time);
    RUN_TEST(test_the_end_of_a_session_clears_what_the_form_said);
    RUN_TEST(test_after_a_crash_it_sleeps_before_it_opens_the_hotspot_again);
    RUN_TEST(test_after_a_crash_the_notice_waits_for_the_next_wake_up);
    RUN_TEST(test_a_form_sent_during_the_last_redraw_is_still_tried);
    RUN_TEST(test_a_form_is_not_tried_after_somebody_ended_setup_mode);
    RUN_TEST(test_the_battery_is_read_before_the_update_and_the_pass);
    RUN_TEST(test_on_mains_every_wake_up_reads_once_and_says_mains);
    RUN_TEST(test_one_odd_reading_changes_nothing);
    RUN_TEST(test_back_on_mains_the_next_wake_up_knows_it);
    RUN_TEST(test_a_press_is_answered_before_the_battery_is_read);
    RUN_TEST(test_an_icon_found_missing_after_a_press_is_asked_for_again);
    RUN_TEST(test_a_hold_brings_its_notice_before_the_battery_is_read);
    RUN_TEST(test_a_cold_start_forgets_the_old_battery);
    RUN_TEST(test_the_icon_needs_one_redraw_to_come_and_one_to_go);
    RUN_TEST(test_after_a_crash_on_a_low_battery_it_reads_nothing_and_gives_the_icon_up);
    RUN_TEST(test_after_a_crash_on_mains_the_icon_goes_at_the_next_wake_up);
    RUN_TEST(test_a_power_cut_with_the_router_does_not_start_setup_mode);
    RUN_TEST(test_a_power_cut_in_the_evening_turns_the_hotspot_off_within_minutes);
    RUN_TEST(test_the_hotspot_comes_back_after_a_reading_on_mains);
    RUN_TEST(test_a_phone_on_the_hotspot_is_not_thrown_off_for_a_reading);
    RUN_TEST(test_a_session_that_ends_after_a_press_was_answered_takes_its_notice_along);
    RUN_TEST(test_a_session_opened_by_a_hold_goes_on_without_readings);
    RUN_TEST(test_after_a_cut_the_notice_goes_and_the_icon_comes_in_one_redraw);
    RUN_TEST(test_a_key_pressed_right_after_a_cut_is_answered_at_once_and_the_notice_goes_later);
    return UNITY_END();
}
