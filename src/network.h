#pragma once
#include <FS.h>
#include <functional>
#include <optional>
#include <string>
#include "canvas.h"
#include "check_in.h"
#include "firmware_update.h"
#include "wake_up.h"

// Wi-Fi and the server (docs/api.md). From checkIn() to disconnect() it takes
// about 2 minutes at most; downloads that don't fit in end as Stopped.
namespace network {

// Connects and checks in. Nothing without a good reply. firmware: the running
// version.
std::optional<check_in::Reply> checkIn(std::optional<PhotoId> showing, const std::string& firmware);

// Writes one Crop into the file. Done only if it is exactly one Crop long.
wake_up::Download fetchCrop(PhotoId photo, canvas::Orientation orientation, File& file);

// Connects and asks which firmware the Frame should run. From here to the end of
// fetchFirmware() it takes about 5 minutes at most.
std::optional<firmware_update::Published> publishedFirmware();

// Takes the next piece of the body. False stops the transfer.
using Take = std::function<bool(const std::uint8_t*, std::size_t)>;

// Hands over that firmware piece by piece. True if all of it arrived.
bool fetchFirmware(const std::string& version, const Take& take);

void disconnect();

}  // namespace network
