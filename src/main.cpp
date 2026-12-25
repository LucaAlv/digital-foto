#include <Arduino.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <qrcode.h>
#include <algorithm>
#include <cstdlib>
#include <sys/time.h>
#include <string>
#include <utility>
#include <vector>
#include "TFT_eSPI.h"
#include "battery.h"
#include "canvas.h"
#include "caption_strip.h"
#include "crop_format.h"
#include "hotspot.h"
#include "keys.h"
#include "network.h"
#include "power_source.h"
#include "settings.h"
#include "setup_mode.h"
#include "setup_session.h"
#include "stock.h"
#include "strip_font.h"
#include "update.h"
#include "wake_up.h"

EPaper epaper;

// Switches the panel on, once. Call it only when there is something to draw:
// begin() leaves the panel powered, and only update() powers it off again.
static void startPanel() {
    static bool started = false;
    if (started) return;
    epaper.begin();
    started = true;
}

// EPaper's sprite buffer, which has exactly the Crop's layout.
static std::uint8_t* frameBuffer() {
    auto* frame = static_cast<std::uint8_t*>(epaper.getPointer());
    if (!frame) Serial.println("No memory for the frame buffer; is PSRAM on?");
    return frame;
}

// Reads a ready-to-draw Crop from flash straight into the frame buffer.
static bool loadCrop(const char* cropPath, std::uint8_t* frame) {
    File file = LittleFS.open(cropPath, "r");
    if (!file || file.size() != crop_format::kBytes) {
        Serial.printf("No usable Crop at %s\n", cropPath);
        return false;
    }
    std::size_t got = file.read(frame, crop_format::kBytes);
    file.close();
    if (got != crop_format::kBytes) {
        // The buffer now holds part of this Crop and part of the last; don't show it.
        Serial.printf("Read only %u of %u bytes from %s\n", static_cast<unsigned>(got),
                      static_cast<unsigned>(crop_format::kBytes), cropPath);
        return false;
    }
    return true;
}

// Shows the frame buffer on the panel (about 35 s).
static void refreshPanel(const char* what) {
    startPanel();
    unsigned long start = millis();
    epaper.update();
    Serial.printf("Drew %s in %lu ms, starting %lu ms after waking\n", what, millis() - start,
                  start);
}

struct QrCode {
    std::vector<bool> modules;  // row by row, true for black
    int size = 0;               // 0 if there is none
};

static QrCode makeQrCode(const std::string& text) {
    static QrCode code;  // the library calls a plain function with the result
    code = {};
    esp_qrcode_config_t config{};
    config.display_func = [](esp_qrcode_handle_t qr) {
        code.size = esp_qrcode_get_size(qr);
        for (int y = 0; y < code.size; ++y) {
            for (int x = 0; x < code.size; ++x) {
                code.modules.push_back(esp_qrcode_get_module(qr, x, y));
            }
        }
    };
    config.max_qrcode_version = 4;
    config.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
    if (esp_qrcode_generate(&config, text.c_str()) != ESP_OK) {
        Serial.println("No QR code; the notice has only its text");
        code = {};
    }
    return code;
}

// Whether the server has told the time since the power came on. Deep sleep keeps
// this, and any reset clears it.
RTC_DATA_ATTR static bool clockTrue = false;

// Long enough to notice, for a press that redraws nothing.
constexpr std::uint32_t kShortestLedMs = 500;

class Board : public wake_up::Hardware {
public:
    Board(setup_mode::Record& setup, power_source::Record& power) : setup_(setup), power_(power) {}

    // What the check-ins since the last call learned about the Wi-Fi.
    setup_mode::WifiOutcome takeWifiOutcome() {
        return std::exchange(wifi_, setup_mode::WifiOutcome::NotTried);
    }

    std::int64_t now() override { return time(nullptr); }
    void setClock(std::int64_t utc, bool isTrue) override {
        const timeval clock{static_cast<time_t>(utc), 0};
        settimeofday(&clock, nullptr);
        clockTrue = isTrue;
    }
    bool isClockTrue() override { return clockTrue; }

    bool saveState(const std::vector<std::uint8_t>& bytes) override {
        return stock::saveState(bytes);
    }

    bool draw(const button_action::Drawing& drawing) override {
        const auto info = stock::info(drawing.photo);
        if (!info) {
            Serial.printf("Photo %u is not in stock\n", static_cast<unsigned>(drawing.photo));
            // Every Photo may have been deleted. The notice must still come and go.
            return (setup_.active || setup_.noticeOnPanel) && drawBlank(drawing.orientation);
        }
        const std::string path = stock::cropPath(drawing.photo, drawing.orientation);
        std::uint8_t* frame = frameBuffer();
        if (!frame || !loadCrop(path.c_str(), frame)) return false;
        show(frame, drawing.orientation,
             caption_strip::text(bitmap_font::kStripFont, info->from, info->caption),
             path.c_str());
        return true;
    }
    bool drawBlank(canvas::Orientation orientation) override {
        std::uint8_t* frame = frameBuffer();
        if (!frame) return false;
        canvas::Canvas canvas(frame, orientation);
        canvas.fillRect(0, 0, canvas.width(), canvas.height(), canvas::Colour::White);
        show(frame, orientation, "", "a blank picture");
        return true;
    }
    // The LED has been on since shortly after the key woke the Frame.
    void pressDone() override {
        while (millis() < kShortestLedMs) delay(5);
        keys::setLed(false);
    }

    std::vector<local_stock::Photo> stocked() override {
        const auto photos = stock::list();
        Serial.printf("%u Photos in stock\n", static_cast<unsigned>(photos.size()));
        return photos;
    }
    void tidyStock() override { stock::tidy(); }
    void removeFromStock(PhotoId photo) override { stock::remove(photo); }

    std::optional<check_in::Reply> checkIn(schedule::Power power,
                                           std::optional<PhotoId> showing) override {
        if (setup_.active) {
            joinInSetupMode();
            return std::nullopt;
        }
        auto reply = network::checkIn(power, showing, update::runningVersion());
        wifi_ = network::takeWifiOutcome();
        return reply;
    }
    wake_up::Download download(const check_in::Photo& photo) override {
        const wake_up::Download result = downloadPart(photo);
        if (result != wake_up::Download::Done) stock::dropPart(photo.id);
        return result;
    }
    bool addToStock(PhotoId photo) override { return stock::add(photo); }
    void disconnect() override { network::disconnect(); }

private:
    // The picture in the frame buffer with its Caption Strip, the battery icon if
    // the battery is low and, in Setup Mode, the notice and the QR code.
    void show(std::uint8_t* frame, canvas::Orientation orientation, const std::string& text,
              const char* what) {
        canvas::Canvas canvas(frame, orientation);
        caption_strip::draw(canvas, bitmap_font::kStripFont, text,
                            setup_.active ? setup_mode::noticeText(setup_.entry) : "",
                            power_.low);
        if (setup_.active) {
            if (qrPassword_ != setup_.password) {
                qrPassword_ = setup_.password;
                qr_ = makeQrCode(setup_mode::qrText(setup_mode::kHotspotName, qrPassword_));
            }
            caption_strip::drawQr(canvas, qr_.modules, qr_.size,
                                  setup_mode::loginLines(setup_.password));
        }
        refreshPanel(what);
        setup_mode::onDrawn(setup_);
        power_source::onDrawn(power_);
    }

    // Only looks whether the old Wi-Fi is back: there is no memory for https
    // beside the hotspot. Looking would throw a phone off the hotspot.
    void joinInSetupMode() {
        if (hotspot::phoneConnected()) {
            Serial.println("A phone is on the hotspot; not looking for the old Wi-Fi");
            return;
        }
        network::joinOnly();
        wifi_ = network::takeWifiOutcome();
    }

    static wake_up::Download downloadPart(const check_in::Photo& photo) {
        using wake_up::Download;
        if (!stock::startPart(photo.id)) return Download::Stopped;
        for (auto orientation : {canvas::Orientation::Landscape, canvas::Orientation::Portrait}) {
            File file = stock::openPartCrop(photo.id, orientation);
            if (!file) return Download::Stopped;
            const Download result = network::fetchCrop(photo.id, orientation, file);
            if (result != Download::Done) return result;
        }
        const bool complete =
            stock::finishPart(photo.id, {photo.version, photo.from, photo.caption});
        return complete ? Download::Done : Download::Stopped;
    }

    setup_mode::Record& setup_;
    power_source::Record& power_;
    setup_mode::WifiOutcome wifi_ = setup_mode::WifiOutcome::NotTried;
    std::string qrPassword_;  // the one in qr_
    QrCode qr_;
};

// A restart after a crash doesn't count as a power-on: the Frame then sleeps
// before it tries again what may have crashed it.
static bool isPowerOn() {
    const esp_reset_reason_t reason = esp_reset_reason();
    return reason == ESP_RST_POWERON || reason == ESP_RST_EXT || reason == ESP_RST_USB;
}

// Whether something else than power, a key, an update or the timer started the
// Frame.
static bool isCrash() {
    const esp_reset_reason_t reason = esp_reset_reason();
    return !isPowerOn() && reason != ESP_RST_SW && reason != ESP_RST_DEEPSLEEP;
}

// Without its flash the Frame can do nothing but try again later.
constexpr std::int64_t kRetryFlashSeconds = 15 * 60;

// TLS needs more than the default 8 KB.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

// A wake-up takes a few minutes at most. One that hangs ends in a restart, which
// also sends a new version on trial back. Each call starts the time afresh.
constexpr std::uint64_t kLongestWakeUs = 10ULL * 60 * 1000 * 1000;

static void startWatchdog() {
    static esp_timer_handle_t timer = nullptr;
    if (!timer) {
        esp_timer_create_args_t args{};
        args.callback = [](void*) { abort(); };
        args.name = "watchdog";
        ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    }
    esp_timer_stop(timer);  // an error if it isn't running, which is fine
    ESP_ERROR_CHECK(esp_timer_start_once(timer, kLongestWakeUs));
}

// For testing updates by hand (SPECS.md): how a new version fails its trial.
static void failTrialIfAsked() {
#if defined(TEST_TRIAL_CRASH)
    abort();
#elif defined(TEST_TRIAL_HANG)
    while (true) delay(1000);
#endif
}

// Keeps a new version that works, or restarts into the old one.
static void endTrial(bool mounted) {
    Serial.println("This firmware is new and on trial");
    failTrialIfAsked();
    const auto state = mounted ? stock::loadState() : std::nullopt;
    // For the trial's check-in only. The session judges again and keeps the result.
    power_source::Record power;
    if (mounted) power = stock::loadPowerRecord();
    if (isPowerOn()) power_source::onColdStart(power);
    power_source::judge(power, battery::read);
    if (update::passesTrial(mounted, power.power, state ? state->onPanel : std::nullopt)) {
        Serial.println("It stays");
        update::keep();
    } else {
        Serial.println("It failed; going back to the old one");
        Serial.flush();
        update::goBack();
    }
}

// Does not return if it installed an update. A button press comes first, and the
// update then gets a wake-up of its own.
static void updateIfDue(const wake_up::Wake& wake, firmware_update::Record& record,
                        const std::string& timezone) {
    if (wake.press) return;
    bool due = firmware_update::isDue(time(nullptr), record, timezone);
#ifdef TEST_LOOK_ON_RESET
    due = due || wake.powerOn;
#endif
    if (!due) return;
    Serial.println("Looking for new firmware");
    if (!update::look(record, wake.batteryLow)) return;
    Serial.println("Restarting into it");
    Serial.flush();
    esp_restart();
}

// The answer to a form must reach the phone before the hotspot changes its
// channel, which throws the phone off.
constexpr std::uint32_t kAnswerFormMs = 1500;

// The board as setup_session needs it.
class Awake : public setup_session::Hardware {
public:
    Awake(frame_state::State& state, firmware_update::Record& update, setup_mode::Record& setup,
          power_source::Record& power)
        : state_(state), update_(update), power_(power), board_(setup, power) {}

    std::int64_t secondsNow() override { return time(nullptr); }
    setup_mode::Random random() override { return {esp_random(), esp_random(), esp_random()}; }
    void feedWatchdog() override { startWatchdog(); }
    void say(const std::string& what) override { Serial.println(what.c_str()); }
    bool saveRecord(const std::vector<std::uint8_t>& bytes) override {
        return stock::saveSetupRecord(bytes);
    }
    bool savePowerRecord(const std::vector<std::uint8_t>& bytes) override {
        return stock::savePowerRecord(bytes);
    }
    power_source::Reading readBattery() override { return battery::read(); }

    void updateIfDue(const wake_up::Wake& wake) override {
        ::updateIfDue(wake, update_, state_.timezone);
    }
    std::int64_t secondsUntilUpdate() override {
        return firmware_update::secondsUntilDue(time(nullptr), update_, state_.timezone);
    }

    setup_session::Pass runPass(const wake_up::Wake& wake) override {
        const std::int64_t seconds = wake_up::run(wake, state_, board_);
        const setup_mode::WifiOutcome wifi = board_.takeWifiOutcome();
        Serial.printf("The Wi-Fi: %s\n", wifi == setup_mode::WifiOutcome::Joined      ? "joined"
                                         : wifi == setup_mode::WifiOutcome::NotJoined ? "not joined"
                                                                                      : "not tried");
        // wake_up sets lastCheck just before it joins.
        return {seconds, wifi, state_.schedule.checkEveryOnMains, state_.lastCheck};
    }

    bool startHotspot(const std::string& password) override { return hotspot::start(password); }
    void stopHotspot() override { hotspot::stop(); }
    bool phoneConnected() override { return hotspot::phoneConnected(); }
    void startServing() override {
        hotspot::refreshNetworks();
        keys::startWatch();
    }
    std::optional<button_press::Pressed> pollKey() override { return keys::pollPress(); }

    std::optional<setup_mode::Details> takeSubmitted() override {
        return hotspot::takeSubmitted();
    }
    setup_mode::TryResult tryWifi(const setup_mode::Details& details) override {
        Serial.printf("Trying the Wi-Fi \"%s\"\n", details.name.c_str());
        delay(kAnswerFormMs);
        const setup_mode::TryResult result = network::tryWifi(details);
        Serial.println(result == setup_mode::TryResult::Joined          ? "Joined it"
                       : result == setup_mode::TryResult::WrongPassword ? "Wrong password"
                       : result == setup_mode::TryResult::NotFound      ? "Not found"
                                                                        : "It failed");
        return result;
    }
    setup_session::Proof proveAndSave(const setup_mode::Details& details) override {
        Serial.printf("Checking in over it, with %u bytes of internal memory free\n",
                      static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
        const bool proven = network::checkInOver(details, power_.power, state_.onPanel,
                                                 update::runningVersion());
        network::disconnect();
        if (!proven) return setup_session::Proof::NoServer;
        const bool saved = settings::saveWifi(details);
        Serial.println(saved ? "Saved the new Wi-Fi details" : "Could not save the Wi-Fi details");
        return saved ? setup_session::Proof::Saved : setup_session::Proof::NotSaved;
    }
    void setStatus(const setup_form::Status& status) override { hotspot::setStatus(status); }

private:
    frame_state::State& state_;
    firmware_update::Record& update_;
    power_source::Record& power_;
    Board board_;
};

// One wake-up, then sleep; in Setup Mode the Frame stays awake. The keys are not
// read during a redraw or a check-in, so presses then are ignored. The panel
// starts to flicker at once and the LED stays on until the redraw is done: that is
// the answer to a press, as the panel can't show an icon quickly.
void setup() {
    startWatchdog();
    const auto button = keys::begin();
    keys::setLed(button.has_value());
    Serial.begin(115200);

    wake_up::Wake wake;
    if (button) {
        wake.press = wake_up::KeyPress{*button, keys::waitForPress(*button)};
    } else {
        wake.powerOn = isPowerOn();
    }
    Serial.printf("Woken by %s\n", button ? "a key" : wake.powerOn ? "power-on" : "the timer or a crash");
    Serial.printf("Reset reason: %d\n", static_cast<int>(esp_reset_reason()));

    std::int64_t sleepSeconds = kRetryFlashSeconds;
    // A new version that can't read the flash must not erase it.
    const bool onTrial = update::isOnTrial();
    bool mounted = stock::mount(/*mayFormat=*/!onTrial);
    if (onTrial) {
        endTrial(mounted);
        startWatchdog();
        if (!mounted) mounted = stock::mount(/*mayFormat=*/true);  // there was no old version
    }
    if (mounted) {
        auto state = stock::loadState();
        if (!state) {
            Serial.println("No saved state; starting afresh");
            state = frame_state::State(esp_random());
        }
        auto updateRecord = stock::loadUpdateRecord();
        auto setupRecord = stock::loadSetupRecord();
        auto powerRecord = stock::loadPowerRecord();
        // Outside Setup Mode an update comes before everything else but a look at the
        // battery, so that a version that crashes later on can still be replaced.
        Awake awake(*state, updateRecord, setupRecord, powerRecord);
        sleepSeconds = setup_session::run(wake, isCrash(), setupRecord, powerRecord, awake);
        network::disconnect();
    } else {
        Serial.println("The flash can't be used");
    }
    Serial.printf("Sleeping for %lld s\n", static_cast<long long>(sleepSeconds));
    keys::sleepUntilPressed(sleepSeconds);
}

void loop() {}
