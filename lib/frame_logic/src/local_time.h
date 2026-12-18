#pragma once
#include <cstdint>
#include <string>
#include "schedule.h"

namespace local_time {

// The server's clock (Unix seconds, UTC) as the local seconds planWake works
// in. timezone is the POSIX TZ string the server sends, e.g.
// "CET-1CEST,M3.5.0,M10.5.0/3"; it becomes the process's time zone.
schedule::Seconds toLocal(std::int64_t utc, const std::string& timezone);

}  // namespace local_time
