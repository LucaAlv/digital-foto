#pragma once
#include <cstddef>
#include <vector>
#include "slideshow.h"

// Decides which Photos the Frame keeps in flash, so that the Slideshow, Next
// and Back work without internet.
namespace local_stock {

// Both Crops of 30 Photos take 11.5 MB of the 12.4 MB LittleFS partition.
constexpr std::size_t kCapacity = 30;

struct Plan {
    std::vector<PhotoId> download;  // most important first
    // Those deleted on the server first, then the least important first. Remove
    // the latter only one by one, as each download needs the room: if the
    // connection drops, the stock is still as full as it can be.
    std::vector<PhotoId> remove;
};

// existing: every Photo on the server, oldest first. stocked: those in flash
// now. needed: what the buttons can reach, most important first (the Photo on
// screen, the Back history, the New Photo Queue). The stock holds the needed
// Photos, then the newest ones.
Plan plan(const std::vector<PhotoId>& existing, const std::vector<PhotoId>& stocked,
          const std::vector<PhotoId>& needed, std::size_t capacity = kCapacity);

}  // namespace local_stock
