#pragma once
#include <FS.h>
#include <optional>
#include "canvas.h"
#include "check_in.h"
#include "wake_up.h"

// Wi-Fi and the server (docs/api.md). From checkIn() to disconnect() it takes
// about 2 minutes at most; downloads that don't fit in end as Stopped.
namespace network {

// Connects and checks in. Nothing without a good reply.
std::optional<check_in::Reply> checkIn(std::optional<PhotoId> showing);

// Writes one Crop into the file. Done only if it is exactly one Crop long.
wake_up::Download fetchCrop(PhotoId photo, canvas::Orientation orientation, File& file);

void disconnect();

}  // namespace network
