#include <Arduino.h>
#include <LittleFS.h>
#include <string>
#include "TFT_eSPI.h"
#include "canvas.h"
#include "caption_strip.h"
#include "crop_format.h"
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
    Serial.printf("Drew %s in %lu ms\n", cropPath, millis() - start);
    return true;
}

// Hardware check for drawing (todo 11): the sample Crops in data/sample, made
// by tools/sample_crops, first in landscape, then in portrait.
void setup() {
    Serial.begin(115200);
    delay(2000);

    if (!LittleFS.begin()) {
        Serial.println("LittleFS did not mount; run `PLATFORMIO_UPLOAD_FLAGS=\"--no-stub\" pio run -t uploadfs` first");
        return;
    }

    showPhoto("/sample/landscape.bin", canvas::Orientation::Landscape,
              caption_strip::text(bitmap_font::kStripFont, "Oma Grete",
                                  "Grüße aus München – „Äpfel“ für 3,50 €"), "");
    delay(20000);
    showPhoto("/sample/portrait.bin", canvas::Orientation::Portrait,
              caption_strip::text(bitmap_font::kStripFont, "Luca", "Weihnachten zu Hause"), "WLAN weg");
}

void loop() {
    delay(1000);
}
