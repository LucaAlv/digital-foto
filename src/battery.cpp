#include "battery.h"

#include <Arduino.h>
#include <WiFi.h>

namespace battery {

namespace {
// Written out: BAT_VOLT_PIN of the board's variant is GPIO10, the panel's DC pin.
constexpr int kVoltagePin = 1;
constexpr int kDividerPin = 6;  // high connects the battery to it; draws 0.2 mA
constexpr std::uint32_t kDividerSettlesMs = 10;

constexpr int kSamples = 8;
constexpr int kReadingsPerSample = 64;
// The noise on mains lasts longer than 40 ms, so samples close together would all
// be off in the same direction.
constexpr std::uint32_t kApartMs = 100;
constexpr std::uint32_t kLoadSettlesMs = 500;
constexpr std::uint32_t kRestSettlesMs = 300;

int sample() {
    std::uint32_t mv = 0;
    for (int i = 0; i < kReadingsPerSample; ++i) mv += analogReadMilliVolts(kVoltagePin);
    return static_cast<int>(mv * 2 / kReadingsPerSample);  // the divider halves it
}

void take(std::vector<int>& samples) {
    for (int i = 0; i < kSamples; ++i) {
        if (i > 0) delay(kApartMs);
        samples.push_back(sample());
    }
}

// Nobody is meant to join it, so it is hidden and its password isn't kept. Straight
// into WIFI_AP: softAP() right after WiFi.mode(WIFI_STA) crashes.
bool startLoad() {
    char password[17];
    snprintf(password, sizeof password, "%08lx%08lx", static_cast<unsigned long>(esp_random()),
             static_cast<unsigned long>(esp_random()));
    WiFi.persistent(false);
    WiFi.mode(WIFI_AP);
    return WiFi.softAP("Bilderrahmen-Akku", password, /*channel=*/1, /*ssid_hidden=*/1,
                       /*max_connection=*/4, /*ftm_responder=*/false, WIFI_AUTH_WPA2_PSK);
}

void switchOff() {
    WiFi.softAPdisconnect(/*wifioff=*/true);
    WiFi.mode(WIFI_OFF);
}
}  // namespace

power_source::Reading read() {
    power_source::Reading reading;
    // Setup Mode's hotspot leaves the station on, which would be a load of its own.
    if (WiFi.getMode() != WIFI_OFF) {
        switchOff();
        delay(kRestSettlesMs);
    }
    pinMode(kDividerPin, OUTPUT);
    digitalWrite(kDividerPin, HIGH);
    delay(kDividerSettlesMs);
    take(reading.rest);
    if (startLoad()) {
        delay(kLoadSettlesMs);
        take(reading.loaded);
    }
    switchOff();
    delay(kRestSettlesMs);
    // The voltage still rises after a redraw. A second look at rest cancels that out.
    take(reading.rest);
    digitalWrite(kDividerPin, LOW);
    Serial.printf("The battery: %.0f mV, %.1f less with the hotspot on, spread %d\n",
                  reading.restMv(), reading.loaded.empty() ? 0.0 : reading.dropMv(),
                  reading.spreadMv());
    return reading;
}

}  // namespace battery
