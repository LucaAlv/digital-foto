#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

// Tells a short press from a hold, for the key that woke the Frame.
namespace button_press {

enum class Button { Back, Next, Orientation };
enum class Press { Short, Hold };

// A 5 s hold, less the time from the key going down until the clock starts: the
// boot before that can't be timed.
constexpr std::uint32_t kHoldMs = 4500;
// A key must read released this long to count as released; contacts bounce.
constexpr std::uint32_t kReleasedMs = 30;

class Detector {
public:
    // The button counts as pressed at pressedAtMs even if it is already released:
    // a quick tap is over before the Frame has finished waking.
    Detector(Button button, std::uint32_t pressedAtMs);

    // Feed it the key's level until it returns the press. Only Orientation has
    // a hold action, so the other buttons are a short press at once. A hold is
    // reported while the key is still down.
    std::optional<Press> update(std::uint32_t nowMs, bool down);

private:
    Button button_;
    std::uint32_t pressedAt_;
    std::optional<std::uint32_t> releasedAt_;  // while the key reads released
};

// Longer than anyone holds a key: one not released for this long is jammed.
constexpr std::uint32_t kJammedMs = 30000;

// Waits before deep sleep until the keys are released, as a key that is down
// would wake the Frame again at once. Keys are given as a bit mask.
class ReleaseWait {
public:
    // Keys already known to be jammed are not waited for again, so a jammed key
    // doesn't keep the Frame awake at every wake-up.
    ReleaseWait(std::uint32_t nowMs, std::uint64_t knownJammed);

    // Feed it the keys that are down until it returns the jammed ones, normally
    // none.
    std::optional<std::uint64_t> update(std::uint32_t nowMs, std::uint64_t keysDown);

private:
    static constexpr std::size_t kKeyCount = 64;  // the bits of the mask

    std::uint64_t knownJammed_;
    std::uint64_t keysDownBefore_ = 0;
    // Per key. Before the wait starts, every key counts as just released.
    std::array<std::uint32_t, kKeyCount> upSince_;  // while the key reads up
    std::array<std::uint32_t, kKeyCount> lastReleasedAt_;
};

}  // namespace button_press
