#include "keys.h"

#include <Arduino.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <algorithm>

namespace keys {

using button_press::Button;

namespace {
struct Key {
    Button button;
    gpio_num_t pin;
};

// KEY1, KEY2 and KEY3 on the EE04; each connects its pin to ground.
constexpr Key kKeys[] = {
    {Button::Back, GPIO_NUM_2},
    {Button::Next, GPIO_NUM_3},
    {Button::Orientation, GPIO_NUM_5},
};

constexpr std::int64_t kJammedRetrySeconds = 60;

// The keys found jammed before the last deep sleep, as a pin mask.
RTC_DATA_ATTR std::uint64_t jammedKeys = 0;

bool isDown(gpio_num_t pin) { return digitalRead(pin) == LOW; }

std::uint64_t keysDown() {
    std::uint64_t down = 0;
    for (const Key& key : kKeys) {
        if (isDown(key.pin)) down |= 1ULL << key.pin;
    }
    return down;
}

button_press::PressWatch watch;

// Returns the jammed keys, normally none.
std::uint64_t waitForRelease() {
    button_press::ReleaseWait wait(millis(), jammedKeys);
    while (true) {
        if (auto jammed = wait.update(millis(), keysDown())) return *jammed;
        delay(5);
    }
}
}  // namespace

std::optional<Button> begin() {
    pinMode(LED_BUILTIN, OUTPUT);
    setLed(false);
    for (const Key& key : kKeys) {
        rtc_gpio_deinit(key.pin);  // deep sleep left the pin with the RTC
        pinMode(key.pin, INPUT_PULLUP);
    }
    delay(1);  // let the pull-ups settle

    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return std::nullopt;
    const std::uint64_t wokeBy = esp_sleep_get_ext1_wakeup_status();
    for (const Key& key : kKeys) {
        if (wokeBy & (1ULL << key.pin)) return key.button;
    }
    return std::nullopt;
}

button_press::Press waitForPress(Button button) {
    gpio_num_t pin = GPIO_NUM_NC;
    for (const Key& key : kKeys) {
        if (key.button == button) pin = key.pin;
    }
    // The key woke the Frame, so it went down before millis() started at 0.
    button_press::Detector detector(button, 0);
    while (true) {
        if (auto press = detector.update(millis(), isDown(pin))) return *press;
        delay(5);
    }
}

// The XIAO's LED is on when its pin is low.
void setLed(bool on) { digitalWrite(LED_BUILTIN, on ? LOW : HIGH); }

void startWatch() { watch = button_press::PressWatch(); }

std::optional<button_press::Pressed> pollPress() {
    std::uint32_t down = 0;
    for (const Key& key : kKeys) {
        if (isDown(key.pin)) down |= button_press::maskOf(key.button);
    }
    const auto pressed = watch.update(millis(), down);
    setLed(watch.pressing() || (pressed && pressed->press == button_press::Press::Short));
    delay(5);
    return pressed;
}

void sleepUntilPressed(std::int64_t seconds) {
    // A key that is down would wake the Frame again at once. Leave a jammed key
    // out, and wake by the timer to see whether it has come free.
    jammedKeys = waitForRelease();
    std::uint64_t wakeKeys = 0;
    for (const Key& key : kKeys) {
        if (jammedKeys & (1ULL << key.pin)) continue;
        wakeKeys |= 1ULL << key.pin;
        rtc_gpio_pullup_en(key.pin);
        rtc_gpio_pulldown_dis(key.pin);
    }
    // The pull-ups work in deep sleep only while this domain has power.
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    if (wakeKeys != 0) esp_sleep_enable_ext1_wakeup_io(wakeKeys, ESP_EXT1_WAKEUP_ANY_LOW);
    if (jammedKeys != 0) seconds = std::min(seconds, kJammedRetrySeconds);
    esp_sleep_enable_timer_wakeup(static_cast<std::uint64_t>(seconds) * 1000 * 1000);
    setLed(false);
    Serial.flush();
    esp_deep_sleep_start();
}

}  // namespace keys
