#include "update.h"

#include <Arduino.h>
#include <Update.h>
#include <esp_app_desc.h>
#include <esp_ota_ops.h>
#include <ctime>
#include "network.h"
#include "stock.h"

// Tells the Arduino core not to approve a new version before setup() even runs.
// Without extern "C" it would not replace the core's own, and nothing would say so.
extern "C" bool verifyRollbackLater() { return true; }

namespace update {

namespace {
constexpr std::uint32_t kRetryMs = 60 * 1000;

class BoardTrial : public firmware_update::Trial {
public:
    BoardTrial(bool mounted, schedule::Power power, std::optional<PhotoId> showing)
        : mounted_(mounted), power_(power), showing_(showing) {}

    bool canReadFlash() override {
        return mounted_ && (!stock::hasState() || stock::loadState().has_value());
    }
    bool canReachServer() override {
        const bool reached = network::checkIn(power_, showing_, runningVersion()).has_value() &&
                             network::publishedFirmware().has_value();
        network::disconnect();
        return reached;
    }
    void waitBeforeRetry() override { delay(kRetryMs); }

private:
    bool mounted_;
    schedule::Power power_;
    std::optional<PhotoId> showing_;
};

class BoardHardware : public firmware_update::Hardware {
public:
    explicit BoardHardware(bool batteryLow) : batteryLow_(batteryLow) {}

    std::int64_t now() override { return time(nullptr); }
    std::string runningVersion() override { return update::runningVersion(); }
    bool saveRecord(const std::vector<std::uint8_t>& bytes) override {
        return stock::saveUpdateRecord(bytes);
    }
    bool isBatteryLow() override {
        if (batteryLow_) Serial.println("The battery is low; not tonight");
        return batteryLow_;
    }
    std::optional<firmware_update::Published> published() override {
        return network::publishedFirmware();
    }
    // end() checks the whole image and only then makes it the one to start, so
    // until that moment a power cut changes nothing.
    bool install(const firmware_update::Published& firmware) override {
        Serial.printf("Installing %s\n", firmware.version.c_str());
        if (!Update.begin(firmware.size)) return failed();
        const bool arrived = network::fetchFirmware(
            firmware.version, [](const std::uint8_t* bytes, std::size_t count) {
                return Update.write(const_cast<std::uint8_t*>(bytes), count) == count;
            });
        if (!arrived || !Update.end()) return failed();
        return true;
    }
    void disconnect() override { network::disconnect(); }

private:
    static bool failed() {
        Serial.printf("Not installed: %s\n", Update.errorString());
        Update.abort();
        return false;
    }

    bool batteryLow_;
};
}  // namespace

std::string runningVersion() {
    std::string hex;
    for (const std::uint8_t byte : esp_app_get_description()->app_elf_sha256) {
        char digits[3];
        snprintf(digits, sizeof digits, "%02x", byte);
        hex += digits;
    }
    return hex;
}

bool isOnTrial() {
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

bool passesTrial(bool mounted, schedule::Power power, std::optional<PhotoId> showing) {
    BoardTrial trial(mounted, power, showing);
    return firmware_update::passes(trial);
}

void keep() { esp_ota_mark_app_valid_cancel_rollback(); }
void goBack() { esp_ota_mark_app_invalid_rollback_and_reboot(); }

bool look(firmware_update::Record& record, bool batteryLow) {
    BoardHardware hardware(batteryLow);
    return firmware_update::look(record, hardware);
}

}  // namespace update
