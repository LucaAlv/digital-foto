#pragma once
#include <FS.h>
#include <functional>
#include <optional>
#include <string>
#include "canvas.h"
#include "check_in.h"
#include "firmware_update.h"
#include "setup_mode.h"
#include "wake_up.h"

// Wi-Fi and the server (docs/api.md). From checkIn() to disconnect() it takes
// about 2 minutes at most; downloads that don't fit in end as Stopped.
namespace network {

// Connects and checks in, saying what check_in::request() says. Nothing without a
// good reply.
std::optional<check_in::Reply> checkIn(schedule::Power power, std::optional<PhotoId> showing,
                                       const std::string& firmware);

// Writes one Crop into the file. Done only if it is exactly one Crop long.
wake_up::Download fetchCrop(PhotoId photo, canvas::Orientation orientation, File& file);

// Connects and asks which firmware the Frame should run. From here to the end of
// fetchFirmware() it takes about 5 minutes at most.
std::optional<firmware_update::Published> publishedFirmware();

// Takes the next piece of the body. False stops the transfer.
using Take = std::function<bool(const std::uint8_t*, std::size_t)>;

// Hands over that firmware piece by piece. True if all of it arrived.
bool fetchFirmware(const std::string& version, const Take& take);

// Leaves the Wi-Fi, and switches it off unless the hotspot is on.
void disconnect();

// Whether the last connection got into the Wi-Fi, whatever the server then said.
// Forgets it, so that it counts once.
setup_mode::WifiOutcome takeWifiOutcome();

// For Setup Mode, beside the hotspot. Until disconnect(), like above.
// Only joins the stored network, to see whether it is back.
void joinOnly();
// Joins this network, for 15 s at most, and stays in it if that worked.
setup_mode::TryResult tryWifi(const setup_mode::Details& details);
// Checks in over the network tryWifi() joined, with the hotspot off by now. Never
// goes back to the stored network, which would prove nothing. True if the server
// gave a good reply.
bool checkInOver(const setup_mode::Details& details, schedule::Power power,
                 std::optional<PhotoId> showing, const std::string& firmware);

}  // namespace network
