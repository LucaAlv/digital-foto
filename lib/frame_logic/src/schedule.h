#pragma once
#include <cstdint>

// Decides, at each wake-up, what the Frame does now and when it wakes next.
namespace schedule {

// Local time (UTC plus the time zone offset) in seconds since the epoch.
using Seconds = std::int64_t;

enum class Power { Mains, Battery };

// The schedule values the server sends with every check.
struct Values {
    Seconds checkEveryOnMains = 15 * 60;
    Seconds checkEveryOnBattery = 2 * 3600;
    Seconds changeEvery = 3 * 3600;  // on mains; 0 pauses it. Always paused on battery
    Seconds dayStart = 7 * 3600;     // seconds after local midnight
    Seconds dayEnd = 22 * 3600;      // night from here until dayStart
};

struct WakePlan {
    bool check = false;            // check in with the server for New Photos
    bool changeSlideshow = false;  // show the next Photo
    bool mayRedraw = false;        // a New Photo may be drawn automatically
    Seconds wakeAt = 0;            // when to wake from deep sleep next
};

// lastCheck is when the Frame last checked in. lastChange is when it last drew
// a different Photo, by the Schedule or by a button press. wakeAt assumes that
// whatever the plan says to do now is done now.
WakePlan planWake(Seconds now, Power power, const Values& values,
                  Seconds lastCheck, Seconds lastChange);

}  // namespace schedule
