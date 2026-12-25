#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "button_press.h"
#include "power_source.h"
#include "schedule.h"
#include "setup_form.h"
#include "setup_mode.h"
#include "wake_up.h"

// Everything from waking up to going back to sleep. Normally that is one pass of
// wake_up::run(). In Setup Mode the Frame stays awake: between its passes it
// serves the hotspot, the form and the keys.
//
// The hotspot is off whenever the Frame talks to the server, as both together
// need too much memory. So in Setup Mode a check only tries to join the old
// Wi-Fi, and updates wait.
//
// It also finds out before every pass whether the Frame runs on battery. That
// needs the hotspot off as well, and takes seconds, so a press is answered first.
namespace setup_session {

// What a pass of wake_up::run() gave.
struct Pass {
    std::int64_t seconds;  // until the next one
    setup_mode::WifiOutcome wifi;
    schedule::Seconds checkEvery;
    std::int64_t triedAt;  // when it began to join, if it tried
};

// What became of details that joined a network.
enum class Proof { Saved, NoServer, NotSaved };

// What run() needs from the board.
class Hardware {
public:
    virtual ~Hardware() = default;

    virtual std::int64_t secondsNow() = 0;  // the clock in Unix seconds
    virtual setup_mode::Random random() = 0;
    // Must be called at least every few minutes, or the Frame restarts.
    virtual void feedWatchdog() = 0;
    virtual void say(const std::string& what) = 0;  // on Serial
    virtual bool saveRecord(const std::vector<std::uint8_t>& bytes) = 0;
    virtual bool savePowerRecord(const std::vector<std::uint8_t>& bytes) = 0;

    // Takes about 3 s, with the Wi-Fi and the hotspot off.
    virtual power_source::Reading readBattery() = 0;

    // May restart the Frame into a new version.
    virtual void updateIfDue(const wake_up::Wake& wake) = 0;
    virtual std::int64_t secondsUntilUpdate() = 0;  // at least 1

    // Calls wake_up::run(). If that drew something, also setup_mode::onDrawn() and
    // power_source::onDrawn().
    virtual Pass runPass(const wake_up::Wake& wake) = 0;

    // False if it didn't start.
    virtual bool startHotspot(const std::string& password) = 0;
    virtual void stopHotspot() = 0;
    virtual bool phoneConnected() = 0;  // to the hotspot

    // The passes are over for now: from here on new presses count, and the form
    // lists the networks in reach at this moment.
    virtual void startServing() = 0;
    // Returns after a few milliseconds.
    virtual std::optional<button_press::Pressed> pollKey() = 0;

    // The details a visitor sent, once.
    virtual std::optional<setup_mode::Details> takeSubmitted() = 0;
    // Joins that network beside the hotspot, and stays in it if it can.
    virtual setup_mode::TryResult tryWifi(const setup_mode::Details& details) = 0;
    // Checks in over the network just joined, and saves its details only if the
    // server answers. Leaves the network.
    virtual Proof proveAndSave(const setup_mode::Details& details) = 0;
    // What the form says from now on.
    virtual void setStatus(const setup_form::Status& status) = 0;
};

// Returns how many seconds to sleep, at least 1. crashed: the Frame restarted
// because of a crash. It then makes only one pass and sleeps before it opens the
// hotspot or draws a notice again, as one of these may have crashed it.
std::int64_t run(const wake_up::Wake& wake, bool crashed, setup_mode::Record& record,
                 power_source::Record& power, Hardware& hardware);

}  // namespace setup_session
