#include <Arduino.h>
#include <LittleFS.h>
#include <esp_random.h>
#include <algorithm>
#include <string>
#include <vector>
#include "TFT_eSPI.h"
#include "button_action.h"
#include "canvas.h"
#include "caption_strip.h"
#include "crop_format.h"
#include "keys.h"
#include "slideshow.h"
#include "strip_font.h"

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

// Kept across deep sleep, but not across a power cut or reset (todo 13).
constexpr std::size_t kSavedSlideshowBytes = 6 * 1024;  // of the 8 KB RTC memory
RTC_DATA_ATTR static std::uint8_t savedSlideshow[kSavedSlideshowBytes];
RTC_DATA_ATTR static std::size_t savedSlideshowLength = 0;
RTC_DATA_ATTR static canvas::Orientation orientation = canvas::Orientation::Landscape;

static void saveSlideshow(const Slideshow& slideshow) {
    const std::vector<std::uint8_t> bytes = slideshow.save();
    if (bytes.size() > kSavedSlideshowBytes) {
        Serial.printf("The Slideshow's state is too big to keep: %u bytes\n",
                      static_cast<unsigned>(bytes.size()));
        savedSlideshowLength = 0;
        return;
    }
    std::copy(bytes.begin(), bytes.end(), savedSlideshow);
    savedSlideshowLength = bytes.size();
}

// Stands in for the Local Stock until todo 13: the sample Photos in
// data/sample, made by tools/sample_crops.
static const std::vector<PhotoId> kSamplePhotos = {1, 2, 3, 4};

static Slideshow loadSlideshow() {
    if (savedSlideshowLength > 0 && savedSlideshowLength <= kSavedSlideshowBytes) {
        auto restored = Slideshow::restore(
            std::vector<std::uint8_t>(savedSlideshow, savedSlideshow + savedSlideshowLength));
        if (restored) return *restored;
        Serial.println("The saved Slideshow is damaged; starting afresh");
    }
    Slideshow fresh(esp_random());
    fresh.sync(kSamplePhotos);
    return fresh;
}

static bool draw(const button_action::Drawing& drawing) {
    const bool landscape = drawing.orientation == canvas::Orientation::Landscape;
    const std::string id = std::to_string(drawing.photo);
    const std::string path =
        "/sample/" + id + (landscape ? "/landscape.bin" : "/portrait.bin");
    return showPhoto(path.c_str(), drawing.orientation,
                     caption_strip::text(bitmap_font::kStripFont, "Luca", "Foto " + id), "");
}

// Long enough to notice, for a press that redraws nothing.
constexpr std::uint32_t kShortestLedMs = 500;

// One wake-up: carry out the press, redraw if the picture changes, sleep. The
// keys are not read during a redraw, so presses then are ignored. The panel
// starts to flicker at once and the LED stays on until the redraw is done:
// that is the answer to a press, as the panel can't show an icon quickly.
void setup() {
    const auto button = keys::begin();
    keys::setLed(button.has_value());
    const std::uint32_t ledOnAt = millis();
    Serial.begin(115200);

    Slideshow slideshow = loadSlideshow();
    const Slideshow slideshowBefore = slideshow;
    const canvas::Orientation orientationBefore = orientation;
    std::optional<button_action::Drawing> drawing;
    // Power-on or reset, or drawing failed so far: nothing has been shown yet.
    const bool nothingShown = !slideshow.current();
    if (!button && !nothingShown) {
        // Nothing to do, so don't spend time on the flash.
    } else if (!LittleFS.begin()) {
        // Without Photos a press changes nothing, not even the state.
        Serial.println("LittleFS did not mount; run `PLATFORMIO_UPLOAD_FLAGS=\"--no-stub\" pio run -t uploadfs` first");
    } else if (button) {
        const auto press = keys::waitForPress(*button);
        drawing = button_action::apply(*button, press, slideshow, orientation);
    } else if (auto photo = slideshow.next()) {
        drawing = button_action::Drawing{*photo, orientation};
    }

    if (drawing && !draw(*drawing)) {
        // The panel still shows the old picture.
        slideshow.couldNotDraw(slideshowBefore);
        orientation = orientationBefore;
    }
    saveSlideshow(slideshow);

    while (button && millis() - ledOnAt < kShortestLedMs) delay(5);
    Serial.printf("Woken by %s; sleeping\n", button ? "a key" : "power-on, reset or the timer");
    keys::sleepUntilPressed();
}

void loop() {}
