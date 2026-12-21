#pragma once
#include <optional>
#include <string>
#include "setup_mode.h"

// What is different for each Frame. tools/flash_settings.py writes it to the
// NVS partition; it is never part of the firmware. Wi-Fi details that a visitor
// entered in Setup Mode lie next to the flashed ones and win over them. Flashing
// the settings again replaces the whole partition, and so removes them.
namespace settings {

struct Settings {
    std::string wifiName;
    std::string wifiPassword;
    std::string server;  // "https://name.example", or "http://..." for wrangler dev
    std::string frameKey;
};

// Nothing if they were never flashed.
std::optional<Settings> load();

// False if they couldn't be saved; the old ones then still count. They are
// written in one step, so a power cut leaves either the old or the new ones.
bool saveWifi(const setup_mode::Details& details);

}  // namespace settings
