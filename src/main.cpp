#include <Arduino.h>
#include "TFT_eSPI.h"

EPaper epaper;

void setup() {
    Serial.begin(115200);
    delay(2000);

    Serial.println("Initializing ePaper...");
    epaper.begin();

    Serial.println("Drawing test pattern...");
    epaper.fillScreen(TFT_WHITE);
    epaper.setTextColor(TFT_BLACK, TFT_WHITE);
    epaper.setTextSize(4);
    epaper.drawString("Hello, ePaper!", 20, 20);

    const uint16_t colors[] = {
        TFT_BLACK, TFT_WHITE, TFT_RED,
        TFT_YELLOW, TFT_BLUE, TFT_GREEN
    };

    int w = (epaper.width() - 40) / 3;
    int h = (epaper.height() - 100) / 2;

    for (int i = 0; i < 6; ++i) {
        int x = 20 + (i % 3) * w;
        int y = 80 + (i / 3) * h;

        epaper.fillRect(x, y, w - 4, h - 4, colors[i]);
        epaper.drawRect(x, y, w - 4, h - 4, TFT_BLACK);
    }

    Serial.println("Refreshing display; please wait...");
    epaper.update();
    Serial.println("Refresh returned.");
}

void loop() {
    delay(1000);
}