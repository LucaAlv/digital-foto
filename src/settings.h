#pragma once
#include <optional>
#include <string>

// What is different for each Frame. tools/flash_settings.py writes it to the
// NVS partition; it is never part of the firmware.
namespace settings {

struct Settings {
    std::string wifiName;
    std::string wifiPassword;
    std::string server;  // "https://name.example", or "http://..." for wrangler dev
    std::string frameKey;
};

// Nothing if they were never flashed.
std::optional<Settings> load();

}  // namespace settings
