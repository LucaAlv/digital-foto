#include "settings.h"

#include <Arduino.h>
#include <Preferences.h>
#include <vector>

namespace settings {

namespace {
constexpr const char* kNamespace = "frame";
constexpr const char* kWifi = "wifi";  // both details in one blob
}  // namespace

std::optional<Settings> load() {
    Preferences nvs;
    if (!nvs.begin(kNamespace, /*readOnly=*/true)) return std::nullopt;
    const auto read = [&](const char* name) -> std::string {
        return nvs.isKey(name) ? nvs.getString(name).c_str() : "";
    };
    Settings settings{read("wifi_name"), read("wifi_password"), read("server"), read("frame_key")};
    if (nvs.isKey(kWifi)) {
        std::vector<std::uint8_t> bytes(nvs.getBytesLength(kWifi));
        nvs.getBytes(kWifi, bytes.data(), bytes.size());
        if (const auto details = setup_mode::restoreDetails(bytes)) {
            settings.wifiName = details->name;
            settings.wifiPassword = details->password;
        }
    }
    if (settings.wifiName.empty() || settings.server.empty() || settings.frameKey.empty()) {
        return std::nullopt;
    }
    return settings;
}

bool saveWifi(const setup_mode::Details& details) {
    Preferences nvs;
    if (!nvs.begin(kNamespace, /*readOnly=*/false)) return false;
    const auto bytes = setup_mode::saveDetails(details);
    return nvs.putBytes(kWifi, bytes.data(), bytes.size()) == bytes.size();
}

}  // namespace settings
