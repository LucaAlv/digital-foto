#include "local_time.h"
#include <cstdlib>
#include <ctime>

namespace local_time {

schedule::Seconds toLocal(std::int64_t utc, const std::string& timezone) {
    setenv("TZ", timezone.c_str(), 1);
    tzset();
    const std::time_t clock = static_cast<std::time_t>(utc);
    std::tm local{};
    localtime_r(&clock, &local);
    // Days since 1970; every fourth year is a leap year until 2100.
    const schedule::Seconds days =
        (local.tm_year - 70) * 365 + (local.tm_year - 69) / 4 + local.tm_yday;
    return days * 86400 + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

}  // namespace local_time
