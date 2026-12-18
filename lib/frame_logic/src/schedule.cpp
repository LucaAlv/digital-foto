#include "schedule.h"

namespace schedule {

namespace {
constexpr Seconds kDay = 24 * 3600;

Seconds timeOfDay(Seconds t) { return t % kDay; }
Seconds midnightOf(Seconds t) { return t - timeOfDay(t); }

bool isNight(Seconds t, const Values& values) {
    return timeOfDay(t) < values.dayStart || timeOfDay(t) >= values.dayEnd;
}

// The first moment of the day that comes after the night t is in.
Seconds morningAfter(Seconds t, const Values& values) {
    Seconds morning = midnightOf(t) + values.dayStart;
    return morning > t ? morning : morning + kDay;
}
}  // namespace

WakePlan planWake(Seconds now, Power power, const Values& values,
                  Seconds lastCheck, Seconds lastChange) {
    WakePlan plan;
    if (isNight(now, values)) {
        plan.wakeAt = morningAfter(now, values);
        return plan;
    }
    const bool onMains = power == Power::Mains;
    const Seconds checkEvery = onMains ? values.checkEveryOnMains : values.checkEveryOnBattery;
    plan.check = now >= lastCheck + checkEvery;
    const bool slideshowRuns = onMains && values.changeEvery > 0;
    plan.changeSlideshow = slideshowRuns && now >= lastChange + values.changeEvery;
    plan.mayRedraw = true;

    // Count from now for whatever this wake-up does.
    const Seconds nextCheck = (plan.check ? now : lastCheck) + checkEvery;
    plan.wakeAt = nextCheck;
    if (slideshowRuns) {
        const Seconds nextChange = (plan.changeSlideshow ? now : lastChange) + values.changeEvery;
        if (nextChange < plan.wakeAt) plan.wakeAt = nextChange;
    }
    if (isNight(plan.wakeAt, values)) plan.wakeAt = morningAfter(plan.wakeAt, values);
    return plan;
}

}  // namespace schedule
