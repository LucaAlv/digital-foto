#include "settings.h"

#include <Arduino.h>
#include <Preferences.h>

namespace settings {

std::optional<Settings> load() {
    Preferences nvs;
    if (!nvs.begin("frame", /*readOnly=*/true)) return std::nullopt;
    const auto read = [&](const char* name) -> std::string {
        return nvs.isKey(name) ? nvs.getString(name).c_str() : "";
    };
    const Settings settings{read("wifi_name"), read("wifi_password"), read("server"),
                            read("frame_key")};
    if (settings.wifiName.empty() || settings.server.empty() || settings.frameKey.empty()) {
        return std::nullopt;
    }
    return settings;
}

}  // namespace settings
