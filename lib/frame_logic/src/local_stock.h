#pragma once
#include <cstddef>
#include <string>
#include <vector>
#include "slideshow.h"

// Decides which Photos the Frame keeps in flash, so that the Slideshow, Next
// and Back work without internet.
namespace local_stock {

// Both Crops of 30 Photos take 11.5 MB of the 12.4 MB LittleFS partition.
constexpr std::size_t kCapacity = 30;

// A Photo sent again keeps its id but may have other Crops; version tells.
struct Photo {
    PhotoId id = 0;
    std::string version;
};

struct Plan {
    // Most important first. One that is in stock already has new Crops on the
    // server: keep the old ones until the new ones are complete, then swap.
    std::vector<PhotoId> download;
    // Those deleted on the server first, then the least important first. Remove
    // the latter only one by one, as each download needs the room: if the
    // connection drops, the stock is still as full as it can be.
    std::vector<PhotoId> remove;
};

// existing: every Photo on the server, oldest first. stocked: those in flash
// now, each with the version the server listed before its download. needed: what the buttons can reach, most important first (the Photo on
// screen, the Back history, the New Photo Queue). The stock holds the needed
// Photos, then the newest ones.
Plan plan(const std::vector<Photo>& existing, const std::vector<Photo>& stocked,
          const std::vector<PhotoId>& needed, std::size_t capacity = kCapacity);

}  // namespace local_stock
