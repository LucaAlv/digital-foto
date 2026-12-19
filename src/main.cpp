#include <Arduino.h>
#include <LittleFS.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <algorithm>
#include <cstdlib>
#include <sys/time.h>
#include <string>
#include <vector>
#include "TFT_eSPI.h"
#include "canvas.h"
#include "caption_strip.h"
#include "crop_format.h"
#include "keys.h"
#include "network.h"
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

// Draws a ready-to-draw Crop from flash with its Caption Strip, then refreshes
// the panel (about 35 s). EPaper's sprite buffer has exactly the Crop's layout,
// so the Crop is read straight into it.
static bool showPhoto(const char* cropPath, canvas::Orientation orientation,
                      const std::string& text, const std::string& notice) {
    auto* frame = static_cast<std::uint8_t*>(epaper.getPointer());
    if (!frame) {
        Serial.println("No memory for the frame buffer; is PSRAM on?");
        return false;
    }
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

    canvas::Canvas canvas(frame, orientation);
    caption_strip::draw(canvas, bitmap_font::kStripFont, text, notice);

    startPanel();
    unsigned long start = millis();
    epaper.update();
    Serial.printf("Drew %s in %lu ms, starting %lu ms after waking\n", cropPath,
                  millis() - start, start);
    return true;
}

// Whether the server has told the time since the power came on. Deep sleep keeps
// this, and any reset clears it.
RTC_DATA_ATTR static bool clockTrue = false;

// Long enough to notice, for a press that redraws nothing.
constexpr std::uint32_t kShortestLedMs = 500;

class Board : public wake_up::Hardware {
public:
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
            return false;
        }
        return showPhoto(stock::cropPath(drawing.photo, drawing.orientation).c_str(),
                         drawing.orientation,
                         caption_strip::text(bitmap_font::kStripFont, info->from, info->caption),
                         "");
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

    std::optional<check_in::Reply> checkIn(std::optional<PhotoId> showing) override {
        return network::checkIn(showing, update::runningVersion());
    }
    wake_up::Download download(const check_in::Photo& photo) override {
        const wake_up::Download result = downloadPart(photo);
        if (result != wake_up::Download::Done) stock::dropPart(photo.id);
        return result;
    }
    bool addToStock(PhotoId photo) override { return stock::add(photo); }
    void disconnect() override { network::disconnect(); }

private:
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
};

// A restart after a crash doesn't count as a power-on: the Frame then sleeps
// before it tries again what may have crashed it.
static bool isPowerOn() {
    const esp_reset_reason_t reason = esp_reset_reason();
    return reason == ESP_RST_POWERON || reason == ESP_RST_EXT || reason == ESP_RST_USB;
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
    if (update::passesTrial(mounted, state ? state->onPanel : std::nullopt)) {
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
    if (!update::look(record)) return;
    Serial.println("Restarting into it");
    Serial.flush();
    esp_restart();
}

// One wake-up, then sleep. The keys are not read during a redraw or a check-in,
// so presses then are ignored. The panel starts to flicker at once and the LED
// stays on until the redraw is done: that is the answer to a press, as the panel
// can't show an icon quickly.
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
        // Before everything else, so that a version that crashes later on can
        // still be replaced.
        auto record = stock::loadUpdateRecord();
        updateIfDue(wake, record, state->timezone);
        startWatchdog();

        Board board;
        sleepSeconds = wake_up::run(wake, *state, board);
        sleepSeconds = std::min(sleepSeconds, firmware_update::secondsUntilDue(
                                                  time(nullptr), record, state->timezone));
    } else {
        Serial.println("The flash can't be used");
    }
    Serial.printf("Sleeping for %lld s\n", static_cast<long long>(sleepSeconds));
    keys::sleepUntilPressed(sleepSeconds);
}

void loop() {}
