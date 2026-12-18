#pragma once
#include <cstdint>
#include <string>
#include "schedule.h"

namespace local_time {

// Whether this is a POSIX TZ string toLocal can work with. The C library takes
// anything else, such as "Europe/Berlin", for UTC without a word. Summer time
// needs its two dates, in the M form.
bool isUsable(const std::string& timezone);

// The first moment toLocal can't convert any more: 2100-01-01 in Unix seconds.
constexpr std::int64_t kEnd = 4102444800;

// The server's clock (Unix seconds, UTC) as the local seconds planWake works
// in. timezone is the POSIX TZ string the server sends, e.g.
// "CET-1CEST,M3.5.0,M10.5.0/3"; it becomes the process's time zone.
schedule::Seconds toLocal(std::int64_t utc, const std::string& timezone);

}  // namespace local_time
