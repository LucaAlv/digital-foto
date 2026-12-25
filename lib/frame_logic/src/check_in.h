#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "schedule.h"
#include "slideshow.h"

// What the server answers to a check-in (docs/api.md).
namespace check_in {

struct Photo {
    PhotoId id = 0;
    std::string from;
    std::string caption;  // empty if there is none
    std::string version;  // another one whenever the Crops may have changed; may be empty
};

struct Reply {
    std::vector<Photo> photos;  // every Photo there is, oldest first
    schedule::Values schedule;
    std::string timezone;   // POSIX TZ string, for local_time::toLocal
    std::int64_t time = 0;  // the server's clock in Unix seconds
};

// What the Frame says when it checks in, as JSON text. showing: the Photo on the
// panel, if any. firmware: the running version.
std::string request(schedule::Power power, std::optional<PhotoId> showing,
                    const std::string& firmware);

// The reply in this JSON text. Nothing if any part of it is missing or makes no
// sense, or if anything follows it: a Photo missing from the list counts as
// deleted, so half a reply must not pass for a whole one. Treat that like being
// offline.
std::optional<Reply> parse(const std::string& json);

}  // namespace check_in
