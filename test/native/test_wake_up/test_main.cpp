#include <unity.h>
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "wake_up.h"

using button_press::Button;
using button_press::Press;
using canvas::Orientation;
using wake_up::Download;
using wake_up::NoticeRedraw;
using wake_up::Wake;

void setUp() {}
void tearDown() {}

constexpr std::int64_t kMinute = 60;
constexpr std::int64_t kHour = 3600;
constexpr std::int64_t kNoon = 1797591600;  // 18 December 2026, 12:00 in Germany

static const Wake kTimer{};
static const Wake kPowerOn{/*powerOn=*/true, std::nullopt};
static Wake pressed(Button button, Press press = Press::Short) {
    return Wake{false, wake_up::KeyPress{button, press}};
}

static Wake noticed(NoticeRedraw redraw, Wake wake = {}) {
    wake.redrawNotice = redraw;
    return wake;
}

static Wake onBattery(Wake wake = {}) {
    wake.power = schedule::Power::Battery;
    return wake;
}

static Wake onLowBattery(Wake wake = {}) {
    wake.batteryLow = true;
    return onBattery(wake);
}

static Wake withIcon(Wake wake) {
    wake.redrawIcon = true;
    return wake;
}

struct PowerCut {};

// A Frame, its flash and the server. Each wake-up starts from what is in flash.
class FakeFrame : public wake_up::Hardware {
public:
    // The world
    std::int64_t time = kNoon;
    bool serverUp = true;
    std::vector<check_in::Photo> serverPhotos;
    schedule::Values serverSchedule;
    std::vector<PhotoId> brokenOnServer;       // answers 404 for these
    std::vector<PhotoId> undrawable;
    std::optional<std::size_t> downloadsLeft;  // the connection drops after these
    bool powerCutInDownload = false;
    bool powerCutInRedraw = false;

    // The Frame
    std::int64_t clock = 0;
    bool clockTrue = false;
    std::vector<std::uint8_t> flashState;
    std::map<PhotoId, std::string> stock;
    std::optional<PhotoId> panel;

    // What happened on the last wake-up, in order
    std::vector<std::string> log;
    std::optional<PhotoId> reportedShowing;
    std::optional<schedule::Power> reportedPower;

    // Wakes the Frame, lets it sleep as long as it wants, and returns how long.
    std::int64_t wake(const Wake& wake) {
        const std::int64_t sleep = wakeOnly(wake);
        pass(sleep);
        return sleep;
    }

    std::int64_t wakeOnly(const Wake& wake) {
        log.clear();
        connected_ = false;
        frame_state::State state = saved();
        const std::int64_t sleep = wake_up::run(wake, state, *this);
        TEST_ASSERT_TRUE(sleep >= 1);
        // What isn't in flash by now is lost.
        TEST_ASSERT_TRUE(frame_state::save(state) == frame_state::save(saved()));
        return sleep;
    }

    void pass(std::int64_t seconds) {
        time += seconds;
        clock += seconds;
    }

    void losePower(std::int64_t seconds) {
        time += seconds;
        clock = 0;
        clockTrue = false;
    }

    frame_state::State saved() const {
        auto state = frame_state::restore(flashState);
        return state ? *state : frame_state::State(/*seed=*/1);
    }

    void send(PhotoId id, const std::string& version = "first") {
        serverPhotos.push_back({id, "Luca", "", version});
    }

    void sendUpTo(PhotoId last) {
        for (PhotoId id = 1; id <= last; ++id) send(id);
    }

    void deleteOnServer(PhotoId id) {
        serverPhotos.erase(std::find_if(serverPhotos.begin(), serverPhotos.end(),
                                        [&](const check_in::Photo& photo) { return photo.id == id; }));
    }

    bool did(const std::string& event) const {
        return std::find(log.begin(), log.end(), event) != log.end();
    }

    int draws() const {
        return static_cast<int>(std::count_if(log.begin(), log.end(), [](const std::string& event) {
            return event.rfind("draw ", 0) == 0;
        }));
    }

    // wake_up::Hardware
    std::int64_t now() override { return clock; }
    void setClock(std::int64_t utc, bool isTrue) override {
        clock = utc;
        clockTrue = isTrue;
    }
    bool isClockTrue() override { return clockTrue; }

    bool saveState(const std::vector<std::uint8_t>& bytes) override {
        TEST_ASSERT_TRUE_MESSAGE(bytes != flashState, "saved although nothing changed");
        flashState = bytes;
        return true;
    }

    bool draw(const button_action::Drawing& drawing) override {
        TEST_ASSERT_FALSE_MESSAGE(connected_, "drew with the Wi-Fi on");
        log.push_back("draw " + std::to_string(drawing.photo));
        if (!stock.count(drawing.photo) || isIn(undrawable, drawing.photo)) return false;
        if (powerCutInRedraw) {
            panel.reset();  // half of each picture
            throw PowerCut{};
        }
        pass(35);
        panel = drawing.photo;
        panelOrientation = drawing.orientation;
        return true;
    }
    bool drawBlank(Orientation orientation) override {
        TEST_ASSERT_FALSE_MESSAGE(connected_, "drew with the Wi-Fi on");
        log.push_back("blank");
        pass(35);
        panelOrientation = orientation;
        return true;
    }
    void pressDone() override { log.push_back("press done"); }

    std::vector<local_stock::Photo> stocked() override {
        std::vector<local_stock::Photo> photos;
        for (const auto& [id, version] : stock) photos.push_back({id, version});
        return photos;
    }
    void tidyStock() override {
        log.push_back("tidy");
        part_.reset();
    }
    void removeFromStock(PhotoId photo) override {
        log.push_back("remove " + std::to_string(photo));
        stock.erase(photo);
    }

    std::optional<check_in::Reply> checkIn(schedule::Power power,
                                           std::optional<PhotoId> showing) override {
        log.push_back("check in");
        connected_ = true;
        pass(5);
        if (!serverUp) return std::nullopt;
        reportedShowing = showing;
        reportedPower = power;
        check_in::Reply reply;
        reply.photos = serverPhotos;
        reply.schedule = serverSchedule;
        reply.timezone = "CET-1CEST,M3.5.0,M10.5.0/3";
        reply.time = time;
        return reply;
    }
    Download download(const check_in::Photo& photo) override {
        TEST_ASSERT_TRUE(connected_);
        TEST_ASSERT_FALSE_MESSAGE(part_.has_value(), "no room for a second download");
        log.push_back("download " + std::to_string(photo.id));
        if (powerCutInDownload) throw PowerCut{};
        if (downloadsLeft && *downloadsLeft == 0) return Download::Stopped;
        if (isIn(brokenOnServer, photo.id)) return Download::Skipped;
        if (downloadsLeft) --*downloadsLeft;
        pass(2);
        part_ = photo;
        return Download::Done;
    }
    bool addToStock(PhotoId photo) override {
        TEST_ASSERT_TRUE(part_ && part_->id == photo);
        stock[photo] = part_->version;
        part_.reset();
        TEST_ASSERT_TRUE_MESSAGE(stock.size() <= 30, "more than 30 Photos in stock");
        return true;
    }
    void disconnect() override { connected_ = false; }

    Orientation panelOrientation = Orientation::Landscape;

private:
    static bool isIn(const std::vector<PhotoId>& photos, PhotoId photo) {
        return std::find(photos.begin(), photos.end(), photo) != photos.end();
    }

    bool connected_ = false;
    std::optional<check_in::Photo> part_;
};

static std::vector<PhotoId> stockedIds(const FakeFrame& frame) {
    std::vector<PhotoId> ids;
    for (const auto& photo : frame.stock) ids.push_back(photo.first);
    return ids;
}

// --- When it checks in, and the clock ---

void test_it_checks_in_every_15_minutes_by_day() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    TEST_ASSERT_TRUE(frame.did("check in"));

    for (int i = 0; i < 8; ++i) {
        const std::int64_t before = frame.time;
        frame.wake(kTimer);
        TEST_ASSERT_TRUE(frame.did("check in"));
        TEST_ASSERT_INT_WITHIN(60, 15 * kMinute, frame.time - before);
    }
}

void test_it_sleeps_through_the_night_and_checks_in_the_morning() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.time = kNoon + 9 * kHour + 50 * kMinute;  // 21:50
    frame.wake(kPowerOn);
    TEST_ASSERT_INT64_WITHIN(1, kNoon + 19 * kHour, frame.time);  // 07:00

    frame.wake(kTimer);

    TEST_ASSERT_TRUE(frame.did("check in"));
}

void test_it_wakes_at_7_after_the_night_the_clocks_change() {
    FakeFrame spring;
    spring.sendUpTo(3);
    spring.time = 1806180600;  // 27 March 2027, 21:50 in Germany
    spring.wake(kPowerOn);
    TEST_ASSERT_INT64_WITHIN(1, 1806210000, spring.time);  // 28 March, 07:00

    FakeFrame autumn;
    autumn.sendUpTo(3);
    autumn.time = 1824925800;  // 30 October 2027, 21:50
    autumn.wake(kPowerOn);
    TEST_ASSERT_INT64_WITHIN(1, 1824962400, autumn.time);  // 31 October, 07:00
}

void test_a_button_wake_checks_in_only_when_due_and_after_the_redraw() {
    FakeFrame frame;
    frame.sendUpTo(5);
    const std::int64_t sleep = frame.wakeOnly(kPowerOn);
    frame.pass(5 * kMinute);

    frame.wakeOnly(pressed(Button::Next));
    TEST_ASSERT_FALSE(frame.did("check in"));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    frame.pass(sleep);

    frame.wakeOnly(pressed(Button::Next));
    TEST_ASSERT_EQUAL_STRING("draw ", frame.log[0].substr(0, 5).c_str());
    TEST_ASSERT_EQUAL_STRING("press done", frame.log[1].c_str());
    TEST_ASSERT_TRUE(frame.did("check in"));
}

void test_a_check_that_comes_due_during_a_redraw_follows_at_once() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.serverSchedule.changeEvery = 14 * kMinute;  // from the end of the first redraw
    frame.wake(kPowerOn);
    const std::int64_t lastCheck = frame.saved().lastCheck;

    frame.wake(kTimer);
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_FALSE(frame.did("check in"));
    frame.wake(kTimer);

    TEST_ASSERT_TRUE(frame.did("check in"));
    TEST_ASSERT_INT_WITHIN(kMinute, 15 * kMinute, frame.saved().lastCheck - lastCheck);
}

void test_a_button_at_night_redraws_but_does_not_check_in() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(14 * kHour);

    frame.wakeOnly(pressed(Button::Next));

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_FALSE(frame.did("check in"));
}

void test_a_wake_up_for_a_jammed_key_does_nothing_when_nothing_is_due() {
    FakeFrame frame;
    frame.sendUpTo(5);
    const std::int64_t sleep = frame.wakeOnly(kPowerOn);
    frame.pass(kMinute);

    const std::int64_t rest = frame.wakeOnly(kTimer);

    TEST_ASSERT_TRUE(frame.log.empty());
    TEST_ASSERT_TRUE(rest == sleep - kMinute);
}

void test_an_unreachable_server_is_tried_again_one_interval_later() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wake(kPowerOn);
    frame.serverUp = false;

    for (int i = 0; i < 3; ++i) {
        const std::int64_t before = frame.time;
        frame.wake(kTimer);
        TEST_ASSERT_TRUE(frame.did("check in"));
        TEST_ASSERT_INT_WITHIN(60, 15 * kMinute, frame.time - before);
    }
}

void test_the_schedule_comes_from_the_server() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.serverSchedule.checkEveryOnMains = kHour;

    const std::int64_t before = frame.time;
    frame.wake(kPowerOn);

    TEST_ASSERT_INT_WITHIN(60, kHour, frame.time - before);
}

void test_after_a_power_loss_it_checks_in_at_once_and_corrects_the_clock() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.losePower(2 * kHour);

    frame.wakeOnly(kPowerOn);

    TEST_ASSERT_TRUE(frame.did("check in"));
    TEST_ASSERT_TRUE(frame.clockTrue);
    TEST_ASSERT_TRUE(frame.clock == frame.time);
}

// The router starts slower than the Frame, and the clock stands at 21:45.
void test_with_an_estimated_clock_it_keeps_checking_in_through_the_night() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.time = kNoon + 9 * kHour + 40 * kMinute;
    frame.wakeOnly(kPowerOn);
    frame.losePower(8 * kHour);
    frame.serverUp = false;

    frame.wake(kPowerOn);
    TEST_ASSERT_TRUE(frame.did("check in"));
    TEST_ASSERT_FALSE(frame.clockTrue);
    for (int i = 0; i < 6; ++i) {
        const std::int64_t before = frame.time;
        frame.wake(kTimer);
        TEST_ASSERT_TRUE(frame.did("check in"));
        TEST_ASSERT_INT_WITHIN(60, 15 * kMinute, frame.time - before);
    }

    frame.serverUp = true;
    frame.wakeOnly(kTimer);
    TEST_ASSERT_TRUE(frame.clockTrue);
    TEST_ASSERT_TRUE(frame.clock == frame.time);
}

void test_a_restart_after_a_crash_sleeps_before_the_next_attempt() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.powerCutInDownload = true;
    try {
        frame.wakeOnly(kPowerOn);
        TEST_FAIL_MESSAGE("should have crashed");
    } catch (const PowerCut&) {
    }
    frame.clockTrue = false;  // a reset forgets it, but the clock runs on

    const std::int64_t sleep = frame.wakeOnly(kTimer);

    TEST_ASSERT_FALSE(frame.did("check in"));
    TEST_ASSERT_INT_WITHIN(60, 15 * kMinute, sleep);
}

void test_a_last_change_in_the_future_is_corrected() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    auto state = frame.saved();
    state.lastChange = frame.time + 1000 * kHour;
    frame.flashState = frame_state::save(state);
    frame.losePower(0);

    frame.wakeOnly(kPowerOn);

    TEST_ASSERT_TRUE(frame.saved().lastChange <= frame.time);
    TEST_ASSERT_TRUE(frame.clock == frame.time);
}

// --- The Local Stock ---

void test_new_photos_land_in_stock() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    TEST_ASSERT_TRUE((stockedIds(frame) == std::vector<PhotoId>{1, 2, 3}));
    frame.send(4);

    frame.wake(kTimer);

    TEST_ASSERT_TRUE((stockedIds(frame) == std::vector<PhotoId>{1, 2, 3, 4}));
    TEST_ASSERT_TRUE(frame.did("download 4"));
    TEST_ASSERT_FALSE(frame.did("download 1"));
}

void test_at_most_30_photos_are_kept_and_the_stock_moves_along() {
    FakeFrame frame;
    frame.sendUpTo(60);
    std::vector<PhotoId> seen;
    frame.serverSchedule.changeEvery = 15 * kMinute;

    for (int i = 0; i < 200 && seen.size() < 60; ++i) {
        frame.wake(i == 0 ? kPowerOn : kTimer);
        TEST_ASSERT_TRUE(frame.stock.size() <= 30);
        const PhotoId shown = *frame.panel;
        if (std::find(seen.begin(), seen.end(), shown) == seen.end()) seen.push_back(shown);
    }

    TEST_ASSERT_EQUAL_UINT32(30, frame.stock.size());
    TEST_ASSERT_EQUAL_UINT32(60, seen.size());
}

void test_photos_deleted_on_the_server_leave_the_stock() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wake(kPowerOn);
    const PhotoId deleted = *frame.panel == 3 ? 4 : 3;
    frame.deleteOnServer(deleted);

    frame.wake(kTimer);

    TEST_ASSERT_EQUAL_UINT32(4, frame.stock.size());
    TEST_ASSERT_FALSE(frame.stock.count(deleted));
}

void test_a_photo_sent_again_is_downloaded_again() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.serverPhotos[1].version = "second";

    frame.wake(kTimer);

    TEST_ASSERT_EQUAL_STRING("second", frame.stock[2].c_str());
    TEST_ASSERT_FALSE(frame.did("remove 2"));
}

void test_a_failed_download_keeps_the_old_photo() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.serverPhotos[1].version = "second";
    frame.brokenOnServer = {2};

    frame.wake(kTimer);

    TEST_ASSERT_EQUAL_STRING("first", frame.stock[2].c_str());
}

void test_nothing_is_removed_for_a_download_that_fails() {
    FakeFrame frame;
    frame.sendUpTo(30);
    frame.wake(kPowerOn);
    TEST_ASSERT_EQUAL_UINT32(30, frame.stock.size());
    frame.send(31);
    frame.downloadsLeft = 0;

    frame.wake(kTimer);

    TEST_ASSERT_EQUAL_UINT32(30, frame.stock.size());
}

void test_photos_the_server_cannot_deliver_are_skipped() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.brokenOnServer = {1, 3, 5};

    frame.wake(kPowerOn);

    TEST_ASSERT_TRUE((stockedIds(frame) == std::vector<PhotoId>{2, 4}));
}

void test_a_photo_the_server_never_delivers_does_not_stop_the_others() {
    FakeFrame frame;
    frame.sendUpTo(60);
    frame.brokenOnServer = {7};
    frame.serverSchedule.changeEvery = 15 * kMinute;
    frame.wake(kPowerOn);
    for (int i = 0; i < 200; ++i) frame.wake(kTimer);  // the first rounds

    std::vector<PhotoId> seen;
    for (int i = 0; i < 200; ++i) {
        frame.wake(kTimer);
        if (std::find(seen.begin(), seen.end(), *frame.panel) == seen.end()) {
            seen.push_back(*frame.panel);
        }
    }

    TEST_ASSERT_EQUAL_UINT32(59, seen.size());
}

void test_downloading_ends_when_the_connection_or_the_time_does() {
    FakeFrame frame;
    frame.sendUpTo(10);
    frame.downloadsLeft = 2;

    frame.wake(kPowerOn);
    TEST_ASSERT_EQUAL_UINT32(2, frame.stock.size());
    TEST_ASSERT_EQUAL_INT(3, std::count_if(frame.log.begin(), frame.log.end(), [](const std::string& event) {
        return event.rfind("download ", 0) == 0;
    }));

    frame.downloadsLeft.reset();
    frame.wake(kTimer);
    TEST_ASSERT_EQUAL_UINT32(10, frame.stock.size());
}

void test_every_check_tidies_the_stock_before_downloading() {
    FakeFrame frame;
    frame.sendUpTo(2);

    frame.wake(kPowerOn);

    TEST_ASSERT_EQUAL_STRING("tidy", frame.log[0].c_str());
    TEST_ASSERT_EQUAL_STRING("check in", frame.log[1].c_str());
}

void test_losing_power_during_a_download_loses_nothing() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const PhotoId deleted = *frame.panel;  // no longer on the panel after Next
    frame.pass(kHour);
    frame.deleteOnServer(deleted);
    frame.send(6);
    frame.powerCutInDownload = true;

    try {
        frame.wakeOnly(pressed(Button::Next));
        TEST_FAIL_MESSAGE("should have lost power");
    } catch (const PowerCut&) {
    }

    const auto state = frame.saved();
    TEST_ASSERT_TRUE(state.onPanel == frame.panel);
    TEST_ASSERT_TRUE(state.slideshow.current() == frame.panel);
    TEST_ASSERT_FALSE(state.slideshow.has(deleted));
    TEST_ASSERT_TRUE(state.slideshow.has(6));
    TEST_ASSERT_TRUE(state.lastCheck == frame.time);
}

// --- What it draws by itself ---

void test_the_first_photo_is_drawn_even_at_night() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.time = kNoon + 11 * kHour;  // 23:00

    frame.wakeOnly(kPowerOn);

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
}

void test_a_later_power_on_redraws_only_if_something_is_due() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.losePower(kHour);

    frame.wakeOnly(kPowerOn);

    TEST_ASSERT_EQUAL_INT(0, frame.draws());
}

// Wakes the Frame, and the power goes while the panel redraws.
static void cutRedraw(FakeFrame& frame, const Wake& wake) {
    frame.powerCutInRedraw = true;
    try {
        frame.wakeOnly(wake);
        TEST_FAIL_MESSAGE("should have lost power");
    } catch (const PowerCut&) {
    }
    frame.powerCutInRedraw = false;
}

void test_a_redraw_cut_short_is_finished_when_the_power_is_back_even_at_night() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const auto first = frame.panel;
    frame.wakeOnly(pressed(Button::Next));
    frame.pass(11 * kHour);  // 23:00
    cutRedraw(frame, pressed(Button::Back));
    frame.serverUp = false;
    frame.losePower(kMinute);

    frame.wakeOnly(kPowerOn);

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panel == first);
}

// Or a redraw that makes the Frame crash would start over and over.
void test_after_a_crash_in_a_redraw_it_sleeps_before_it_tries_again() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(kMinute);
    cutRedraw(frame, pressed(Button::Next));
    frame.losePower(0);

    const std::int64_t sleep = frame.wake(kTimer);
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
    TEST_ASSERT_INT_WITHIN(kMinute, 15 * kMinute, sleep);

    frame.wakeOnly(kTimer);
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
}

void test_if_a_redraw_cut_short_cannot_be_finished_another_photo_is_drawn() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    cutRedraw(frame, pressed(Button::Next));
    frame.undrawable.push_back(*frame.saved().slideshow.current());
    frame.losePower(kMinute);

    frame.wakeOnly(kPowerOn);

    TEST_ASSERT_TRUE(frame.panel.has_value());
    TEST_ASSERT_TRUE(frame.saved().onPanel == frame.panel);
}

void test_the_slideshow_changes_when_due() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(kHour);
    frame.wakeOnly(kTimer);
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
    const auto before = frame.panel;
    frame.pass(2 * kHour);

    frame.wakeOnly(kTimer);

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_FALSE(frame.panel == before);
}

void test_a_button_press_puts_the_next_change_off() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(2 * kHour + 50 * kMinute);
    frame.wakeOnly(pressed(Button::Next));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    frame.pass(kHour);

    frame.wakeOnly(kTimer);

    TEST_ASSERT_EQUAL_INT(0, frame.draws());
}

void test_turning_the_photo_does_not_put_the_next_change_off() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(2 * kHour + 50 * kMinute);
    frame.wakeOnly(pressed(Button::Orientation));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panelOrientation == Orientation::Portrait);
    frame.pass(kHour);

    frame.wakeOnly(kTimer);

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panelOrientation == Orientation::Portrait);
}

void test_new_photos_appear_one_per_check() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.send(4);
    frame.send(5);

    frame.wake(kTimer);
    TEST_ASSERT_TRUE(frame.did("draw 4"));
    frame.wake(kTimer);
    TEST_ASSERT_TRUE(frame.did("draw 5"));
    frame.wake(kTimer);
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
}

void test_a_new_photo_found_after_a_button_press_waits_for_the_next_timer_wake() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.send(4);

    frame.wake(pressed(Button::Next));
    TEST_ASSERT_TRUE(frame.did("download 4"));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_FALSE(frame.did("draw 4"));

    frame.wake(kTimer);
    TEST_ASSERT_TRUE(frame.did("draw 4"));
}

void test_offline_the_slideshow_and_stocked_new_photos_go_on() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.send(4);
    frame.send(5);
    frame.wake(kTimer);
    frame.serverUp = false;

    frame.wake(kTimer);
    TEST_ASSERT_TRUE(frame.did("draw 5"));
    frame.pass(3 * kHour);
    frame.wakeOnly(kTimer);
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    frame.wakeOnly(pressed(Button::Back));
    TEST_ASSERT_TRUE(frame.did("draw 5"));
}

void test_a_deleted_photo_on_the_panel_is_replaced_by_day() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    const PhotoId deleted = *frame.panel;
    frame.deleteOnServer(deleted);

    frame.wake(kTimer);

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(*frame.panel != deleted);
    TEST_ASSERT_TRUE(frame.reportedShowing == std::optional<PhotoId>(deleted));
}

void test_a_deletion_found_after_a_button_press_is_replaced_at_once() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    const PhotoId turned = *frame.panel;
    frame.deleteOnServer(turned);

    frame.wake(pressed(Button::Orientation));

    TEST_ASSERT_EQUAL_INT(2, frame.draws());
    TEST_ASSERT_TRUE(*frame.panel != turned);
}

// Only after a power loss does the Frame check in at night.
void test_a_photo_deleted_at_night_is_replaced_in_the_morning() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    const PhotoId deleted = *frame.panel;
    frame.deleteOnServer(deleted);
    frame.losePower(11 * kHour);

    frame.wake(kPowerOn);
    TEST_ASSERT_TRUE(frame.did("check in"));
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
    TEST_ASSERT_FALSE(frame.stock.count(deleted));

    frame.wake(kTimer);
    TEST_ASSERT_TRUE(frame.reportedShowing == std::optional<PhotoId>(deleted));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(*frame.panel != deleted);
}

void test_with_every_photo_deleted_the_picture_stays() {
    FakeFrame frame;
    frame.sendUpTo(2);
    frame.wake(kPowerOn);
    const auto panel = frame.panel;
    frame.serverPhotos.clear();

    for (int i = 0; i < 3; ++i) {
        frame.wake(kTimer);
        TEST_ASSERT_EQUAL_INT(0, frame.draws());
        TEST_ASSERT_TRUE(frame.reportedShowing == panel);
    }
    TEST_ASSERT_EQUAL_UINT32(0, frame.stock.size());
}

void test_a_failed_draw_after_a_sync_does_not_bring_deleted_photos_back() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wake(kPowerOn);
    const PhotoId deleted = *frame.panel;
    frame.deleteOnServer(deleted);
    frame.undrawable = {1, 2, 3, 4, 5};

    frame.wakeOnly(kTimer);

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_FALSE(frame.saved().slideshow.has(deleted));
    TEST_ASSERT_TRUE(frame.saved().onPanel == std::optional<PhotoId>(deleted));
    TEST_ASSERT_FALSE(frame.saved().slideshow.current().has_value());
}

void test_a_press_that_cannot_be_drawn_changes_nothing() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const auto panel = frame.panel;
    frame.undrawable = {1, 2, 3, 4, 5};
    frame.pass(kMinute);

    frame.wakeOnly(pressed(Button::Orientation));

    TEST_ASSERT_TRUE(frame.did("press done"));
    TEST_ASSERT_TRUE(frame.saved().orientation == Orientation::Landscape);
    TEST_ASSERT_TRUE(frame.saved().onPanel == panel);
}

void test_orientation_back_history_and_slideshow_survive_a_power_loss() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const PhotoId first = *frame.panel;
    frame.wakeOnly(pressed(Button::Next));
    frame.wakeOnly(pressed(Button::Orientation));
    frame.serverUp = false;
    frame.losePower(kHour);
    frame.wakeOnly(kPowerOn);
    TEST_ASSERT_EQUAL_INT(0, frame.draws());

    frame.wakeOnly(pressed(Button::Back));

    TEST_ASSERT_TRUE(frame.panel == std::optional<PhotoId>(first));
    TEST_ASSERT_TRUE(frame.panelOrientation == Orientation::Portrait);
}

void test_a_wake_up_between_checks_leaves_a_waiting_new_photo_alone() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(kPowerOn);
    frame.send(4);
    frame.send(5);
    frame.wakeOnly(kTimer);
    TEST_ASSERT_TRUE(frame.did("draw 4"));
    frame.pass(kMinute);

    frame.wakeOnly(kTimer);

    TEST_ASSERT_EQUAL_INT(0, frame.draws());
}

void test_after_a_power_loss_without_a_server_the_slideshow_goes_on_by_day() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wake(kPowerOn);
    frame.serverUp = false;
    frame.losePower(kHour);

    frame.wake(kPowerOn);
    int draws = frame.draws();
    for (int i = 0; i < 13; ++i) {
        frame.wake(kTimer);
        draws += frame.draws();
    }

    TEST_ASSERT_EQUAL_INT(1, draws);
}

// --- The notice in the Caption Strip ---

void test_a_notice_somebody_waits_for_is_drawn_even_at_night_and_changes_nothing_else() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const auto panel = frame.panel;
    const auto before = frame.saved();
    frame.pass(14 * kHour);

    frame.wakeOnly(noticed(NoticeRedraw::Now));

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panel == panel);
    const auto after = frame.saved();
    TEST_ASSERT_TRUE(after.onPanel == panel);
    TEST_ASSERT_TRUE(after.lastChange == before.lastChange);
    TEST_ASSERT_TRUE(after.slideshow.save() == before.slideshow.save());
}

// The downloads can take minutes, and the form promises the change within two.
void test_a_notice_somebody_waits_for_comes_before_the_check() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(kMinute);
    Wake wake = noticed(NoticeRedraw::Now);
    wake.checkNow = true;

    frame.wakeOnly(wake);

    const auto at = [&](const std::string& start) {
        return std::find_if(frame.log.begin(), frame.log.end(), [&](const std::string& entry) {
            return entry.rfind(start, 0) == 0;
        });
    };
    TEST_ASSERT_TRUE(at("check in") != frame.log.end());
    TEST_ASSERT_TRUE(at("draw") < at("check in"));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
}

void test_a_notice_nobody_waits_for_is_drawn_by_day_only() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(14 * kHour);
    frame.wakeOnly(noticed(NoticeRedraw::Soon));
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
    frame.wake(noticed(NoticeRedraw::WhenAllowed));
    TEST_ASSERT_EQUAL_INT(0, frame.draws());

    // 07:00. The Slideshow is due then too, and its new Photo brings the notice.
    frame.wakeOnly(noticed(NoticeRedraw::WhenAllowed));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());

    const auto panel = frame.panel;
    frame.pass(kMinute);
    frame.wakeOnly(noticed(NoticeRedraw::WhenAllowed));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panel == panel);
}

// Unplugged at 21:15 and plugged in the next morning where it knows no Wi-Fi. It
// thinks that it is night, but nobody can use the hotspot without the notice.
void test_with_an_estimated_clock_a_notice_does_not_wait_for_the_morning() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.time = kNoon + 9 * kHour + 15 * kMinute;
    frame.wakeOnly(kPowerOn);
    const auto panel = frame.panel;
    frame.losePower(13 * kHour);
    frame.serverUp = false;
    for (int i = 0; i < 4; ++i) frame.wake(i == 0 ? kPowerOn : kTimer);
    TEST_ASSERT_FALSE(frame.clockTrue);

    frame.wakeOnly(noticed(NoticeRedraw::WhenAllowed));  // removing it can wait
    TEST_ASSERT_EQUAL_INT(0, frame.draws());

    frame.wakeOnly(noticed(NoticeRedraw::Soon));

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panel == panel);
}

void test_a_power_cut_at_night_draws_no_notice_once_the_server_told_the_time() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.time = kNoon + 9 * kHour + 15 * kMinute;
    frame.wakeOnly(kPowerOn);
    frame.losePower(4 * kHour);

    frame.wakeOnly(noticed(NoticeRedraw::Soon, kPowerOn));

    TEST_ASSERT_TRUE(frame.clockTrue);
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
}

void test_a_redraw_for_another_reason_already_brings_the_notice() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(kMinute);
    frame.wakeOnly(noticed(NoticeRedraw::Now, pressed(Button::Next)));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());

    frame.pass(3 * kHour + kMinute);
    frame.wakeOnly(noticed(NoticeRedraw::Now));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
}

void test_the_hold_that_starts_setup_mode_brings_its_notice() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const auto panel = frame.panel;
    frame.pass(kMinute);

    frame.wakeOnly(noticed(NoticeRedraw::Now, pressed(Button::Orientation, Press::Hold)));

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panel == panel);
    TEST_ASSERT_TRUE(frame.did("press done"));
}

void test_a_notice_on_an_empty_panel_gets_a_blank_picture() {
    FakeFrame frame;
    frame.wakeOnly(kPowerOn);
    const auto before = frame.saved();
    frame.pass(kMinute);

    frame.wakeOnly(kTimer);
    TEST_ASSERT_FALSE(frame.did("blank"));
    frame.wakeOnly(noticed(NoticeRedraw::WhenAllowed));
    TEST_ASSERT_TRUE(frame.did("blank"));
    frame.pass(11 * kHour);
    frame.wakeOnly(noticed(NoticeRedraw::WhenAllowed));
    TEST_ASSERT_FALSE(frame.did("blank"));
    frame.wakeOnly(noticed(NoticeRedraw::Now));
    TEST_ASSERT_TRUE(frame.did("blank"));

    TEST_ASSERT_FALSE(frame.saved().onPanel.has_value());
    TEST_ASSERT_TRUE(frame.saved().lastChange == before.lastChange);
}

void test_a_notice_that_cannot_be_drawn_changes_nothing() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    const auto before = frame.flashState;
    frame.undrawable = {1, 2, 3, 4, 5};
    frame.pass(kMinute);

    frame.wakeOnly(noticed(NoticeRedraw::Now));

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.flashState == before);
}

// --- Checking in at once ---

void test_after_new_wifi_details_it_checks_in_at_once() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wakeOnly(kPowerOn);
    frame.pass(2 * kMinute);
    frame.wakeOnly(kTimer);
    TEST_ASSERT_FALSE(frame.did("check in"));

    Wake wake;
    wake.checkNow = true;
    frame.wakeOnly(wake);
    TEST_ASSERT_TRUE(frame.did("check in"));

    frame.pass(11 * kHour);  // at night, too
    frame.wakeOnly(wake);
    TEST_ASSERT_TRUE(frame.did("check in"));
}

// --- On battery ---

void test_on_battery_it_checks_every_2_hours_and_the_slideshow_is_paused() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wake(onBattery(kPowerOn));
    const auto panel = frame.panel;

    for (int i = 0; i < 3; ++i) {  // until 20:00
        const std::int64_t before = frame.time;
        frame.wake(onBattery());
        TEST_ASSERT_TRUE(frame.did("check in"));
        TEST_ASSERT_TRUE(frame.reportedPower == schedule::Power::Battery);
        TEST_ASSERT_EQUAL_INT(0, frame.draws());
        TEST_ASSERT_INT_WITHIN(60, 2 * kHour, frame.time - before);
    }
    TEST_ASSERT_TRUE(frame.panel == panel);
}

void test_on_mains_it_says_so() {
    FakeFrame frame;
    frame.wake(kPowerOn);
    TEST_ASSERT_TRUE(frame.reportedPower == schedule::Power::Mains);
}

void test_on_battery_a_new_photo_still_appears() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(onBattery(kPowerOn));
    frame.send(4);

    frame.wake(onBattery());

    TEST_ASSERT_TRUE(frame.panel == PhotoId{4});
}

// A power cut that takes the router with it, and an estimated clock after a crash.
void test_with_an_estimated_clock_on_battery_it_tries_every_2_hours_also_at_night() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.time = kNoon + 9 * kHour;
    frame.wakeOnly(kPowerOn);
    frame.losePower(kMinute);
    frame.serverUp = false;
    frame.wake(onBattery(kPowerOn));

    for (int i = 0; i < 4; ++i) {
        const std::int64_t before = frame.time;
        frame.wake(onBattery());
        TEST_ASSERT_TRUE(frame.did("check in"));
        TEST_ASSERT_INT_WITHIN(60, 2 * kHour, frame.time - before);
    }
}

void test_back_on_mains_it_checks_in_at_the_next_wake_up() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wakeOnly(onBattery(kPowerOn));
    frame.pass(20 * kMinute);
    frame.wakeOnly(onBattery());
    TEST_ASSERT_FALSE(frame.did("check in"));

    frame.wakeOnly(kTimer);

    TEST_ASSERT_TRUE(frame.did("check in"));
}

// Finding out takes seconds, and a press must start its redraw at once.
void test_after_a_press_the_power_is_judged_between_the_redraw_and_the_check() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(3 * kHour);
    Wake wake = pressed(Button::Next);
    wake.judgePower = [&](Wake& now) {
        frame.log.push_back("judge");
        now.power = schedule::Power::Battery;
    };

    const std::int64_t sleep = frame.wakeOnly(wake);

    TEST_ASSERT_EQUAL_STRING("draw ", frame.log[0].substr(0, 5).c_str());
    TEST_ASSERT_EQUAL_STRING("press done", frame.log[1].c_str());
    TEST_ASSERT_EQUAL_STRING("judge", frame.log[2].c_str());
    TEST_ASSERT_TRUE(frame.did("check in"));
    TEST_ASSERT_TRUE(frame.reportedPower == schedule::Power::Battery);
    TEST_ASSERT_INT_WITHIN(60, 2 * kHour, sleep);
}

void test_a_notice_somebody_waits_for_comes_before_the_judgement_too() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(kPowerOn);
    frame.pass(kMinute);
    Wake wake = noticed(NoticeRedraw::Now);
    wake.judgePower = [&](Wake& now) {
        frame.log.push_back("judge");
        now.redrawNotice = NoticeRedraw::None;
    };

    frame.wakeOnly(wake);

    TEST_ASSERT_EQUAL_UINT32(2, frame.log.size());
    TEST_ASSERT_EQUAL_STRING("judge", frame.log[1].c_str());
}

void test_the_battery_icon_redraws_the_same_photo_by_day_only() {
    FakeFrame frame;
    frame.sendUpTo(5);
    frame.wakeOnly(onBattery(kPowerOn));
    const auto panel = frame.panel;
    const auto before = frame.saved();
    frame.pass(14 * kHour);
    frame.wakeOnly(withIcon(onLowBattery()));
    TEST_ASSERT_EQUAL_INT(0, frame.draws());

    frame.pass(5 * kHour);
    frame.wakeOnly(withIcon(onLowBattery()));

    TEST_ASSERT_EQUAL_INT(1, frame.draws());
    TEST_ASSERT_TRUE(frame.panel == panel);
    TEST_ASSERT_TRUE(frame.saved().lastChange == before.lastChange);
}

void test_a_redraw_for_another_reason_already_brings_the_icon() {
    FakeFrame frame;
    frame.sendUpTo(3);
    frame.wake(onBattery(kPowerOn));
    frame.send(4);
    frame.wakeOnly(withIcon(onLowBattery()));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());

    frame.pass(kMinute);
    frame.wakeOnly(noticed(NoticeRedraw::WhenAllowed, withIcon(onLowBattery())));
    TEST_ASSERT_EQUAL_INT(1, frame.draws());
}

void test_the_icon_never_causes_a_blank_picture() {
    FakeFrame frame;
    frame.wake(onBattery(kPowerOn));

    frame.wakeOnly(withIcon(onLowBattery()));

    TEST_ASSERT_FALSE(frame.did("blank"));
    TEST_ASSERT_EQUAL_INT(0, frame.draws());
}

// Nothing was cut short yet, so there is nothing to spare the battery from. If this
// redraw is too much, it isn't tried again.
void test_on_a_low_battery_the_first_photo_is_tried_once() {
    for (const bool isTooMuch : {false, true}) {
        FakeFrame frame;
        frame.wake(onLowBattery(kPowerOn));
        frame.sendUpTo(3);

        if (isTooMuch) {
            cutRedraw(frame, onLowBattery());
            frame.losePower(0);
        } else {
            frame.wake(onLowBattery());
            TEST_ASSERT_EQUAL_INT(1, frame.draws());
        }

        TEST_ASSERT_TRUE(frame.panel.has_value() == !isTooMuch);
        if (!isTooMuch) continue;
        for (int i = 0; i < 4; ++i) {
            frame.wake(onLowBattery());
            TEST_ASSERT_EQUAL_INT(0, frame.draws());
        }
    }
}

// The redraw was too much for the battery. Trying it every 2 hours would empty it.
void test_on_a_low_battery_a_redraw_cut_short_waits_for_a_key_or_the_mains() {
    for (const Wake& finishes : {pressed(Button::Next), noticed(NoticeRedraw::Now), kTimer}) {
        FakeFrame frame;
        frame.sendUpTo(5);
        frame.wakeOnly(kPowerOn);
        cutRedraw(frame, onLowBattery(pressed(Button::Next)));
        frame.losePower(0);
        for (int i = 0; i < 4; ++i) {
            frame.wake(noticed(NoticeRedraw::WhenAllowed, withIcon(onLowBattery())));
            TEST_ASSERT_EQUAL_INT(0, frame.draws());
            TEST_ASSERT_FALSE(frame.did("blank"));
        }

        const bool isAwaited = finishes.press || finishes.redrawNotice == NoticeRedraw::Now;
        frame.wakeOnly(isAwaited ? onLowBattery(finishes) : finishes);

        TEST_ASSERT_EQUAL_INT(1, frame.draws());
        TEST_ASSERT_TRUE(frame.panel.has_value());
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_it_checks_in_every_15_minutes_by_day);
    RUN_TEST(test_it_sleeps_through_the_night_and_checks_in_the_morning);
    RUN_TEST(test_it_wakes_at_7_after_the_night_the_clocks_change);
    RUN_TEST(test_a_button_wake_checks_in_only_when_due_and_after_the_redraw);
    RUN_TEST(test_a_check_that_comes_due_during_a_redraw_follows_at_once);
    RUN_TEST(test_a_button_at_night_redraws_but_does_not_check_in);
    RUN_TEST(test_a_wake_up_for_a_jammed_key_does_nothing_when_nothing_is_due);
    RUN_TEST(test_an_unreachable_server_is_tried_again_one_interval_later);
    RUN_TEST(test_the_schedule_comes_from_the_server);
    RUN_TEST(test_after_a_power_loss_it_checks_in_at_once_and_corrects_the_clock);
    RUN_TEST(test_with_an_estimated_clock_it_keeps_checking_in_through_the_night);
    RUN_TEST(test_a_restart_after_a_crash_sleeps_before_the_next_attempt);
    RUN_TEST(test_a_last_change_in_the_future_is_corrected);
    RUN_TEST(test_new_photos_land_in_stock);
    RUN_TEST(test_at_most_30_photos_are_kept_and_the_stock_moves_along);
    RUN_TEST(test_photos_deleted_on_the_server_leave_the_stock);
    RUN_TEST(test_a_photo_sent_again_is_downloaded_again);
    RUN_TEST(test_a_failed_download_keeps_the_old_photo);
    RUN_TEST(test_nothing_is_removed_for_a_download_that_fails);
    RUN_TEST(test_photos_the_server_cannot_deliver_are_skipped);
    RUN_TEST(test_a_photo_the_server_never_delivers_does_not_stop_the_others);
    RUN_TEST(test_downloading_ends_when_the_connection_or_the_time_does);
    RUN_TEST(test_every_check_tidies_the_stock_before_downloading);
    RUN_TEST(test_losing_power_during_a_download_loses_nothing);
    RUN_TEST(test_the_first_photo_is_drawn_even_at_night);
    RUN_TEST(test_a_later_power_on_redraws_only_if_something_is_due);
    RUN_TEST(test_a_redraw_cut_short_is_finished_when_the_power_is_back_even_at_night);
    RUN_TEST(test_after_a_crash_in_a_redraw_it_sleeps_before_it_tries_again);
    RUN_TEST(test_if_a_redraw_cut_short_cannot_be_finished_another_photo_is_drawn);
    RUN_TEST(test_the_slideshow_changes_when_due);
    RUN_TEST(test_a_button_press_puts_the_next_change_off);
    RUN_TEST(test_turning_the_photo_does_not_put_the_next_change_off);
    RUN_TEST(test_new_photos_appear_one_per_check);
    RUN_TEST(test_a_new_photo_found_after_a_button_press_waits_for_the_next_timer_wake);
    RUN_TEST(test_offline_the_slideshow_and_stocked_new_photos_go_on);
    RUN_TEST(test_a_deleted_photo_on_the_panel_is_replaced_by_day);
    RUN_TEST(test_a_deletion_found_after_a_button_press_is_replaced_at_once);
    RUN_TEST(test_a_photo_deleted_at_night_is_replaced_in_the_morning);
    RUN_TEST(test_with_every_photo_deleted_the_picture_stays);
    RUN_TEST(test_a_failed_draw_after_a_sync_does_not_bring_deleted_photos_back);
    RUN_TEST(test_a_press_that_cannot_be_drawn_changes_nothing);
    RUN_TEST(test_orientation_back_history_and_slideshow_survive_a_power_loss);
    RUN_TEST(test_a_wake_up_between_checks_leaves_a_waiting_new_photo_alone);
    RUN_TEST(test_after_a_power_loss_without_a_server_the_slideshow_goes_on_by_day);
    RUN_TEST(test_a_notice_somebody_waits_for_is_drawn_even_at_night_and_changes_nothing_else);
    RUN_TEST(test_a_notice_somebody_waits_for_comes_before_the_check);
    RUN_TEST(test_a_notice_nobody_waits_for_is_drawn_by_day_only);
    RUN_TEST(test_with_an_estimated_clock_a_notice_does_not_wait_for_the_morning);
    RUN_TEST(test_a_power_cut_at_night_draws_no_notice_once_the_server_told_the_time);
    RUN_TEST(test_a_redraw_for_another_reason_already_brings_the_notice);
    RUN_TEST(test_the_hold_that_starts_setup_mode_brings_its_notice);
    RUN_TEST(test_a_notice_on_an_empty_panel_gets_a_blank_picture);
    RUN_TEST(test_a_notice_that_cannot_be_drawn_changes_nothing);
    RUN_TEST(test_after_new_wifi_details_it_checks_in_at_once);
    RUN_TEST(test_on_battery_it_checks_every_2_hours_and_the_slideshow_is_paused);
    RUN_TEST(test_on_mains_it_says_so);
    RUN_TEST(test_on_battery_a_new_photo_still_appears);
    RUN_TEST(test_with_an_estimated_clock_on_battery_it_tries_every_2_hours_also_at_night);
    RUN_TEST(test_back_on_mains_it_checks_in_at_the_next_wake_up);
    RUN_TEST(test_after_a_press_the_power_is_judged_between_the_redraw_and_the_check);
    RUN_TEST(test_a_notice_somebody_waits_for_comes_before_the_judgement_too);
    RUN_TEST(test_the_battery_icon_redraws_the_same_photo_by_day_only);
    RUN_TEST(test_a_redraw_for_another_reason_already_brings_the_icon);
    RUN_TEST(test_the_icon_never_causes_a_blank_picture);
    RUN_TEST(test_on_a_low_battery_the_first_photo_is_tried_once);
    RUN_TEST(test_on_a_low_battery_a_redraw_cut_short_waits_for_a_key_or_the_mains);
    return UNITY_END();
}
