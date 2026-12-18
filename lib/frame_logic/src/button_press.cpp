#include "button_press.h"

namespace button_press {

Detector::Detector(Button button, std::uint32_t pressedAtMs)
    : button_(button), pressedAt_(pressedAtMs) {}

// Times are compared by subtracting, which stays right when the clock wraps.
std::optional<Press> Detector::update(std::uint32_t nowMs, bool down) {
    if (button_ != Button::Orientation) return Press::Short;
    if (down) {
        releasedAt_.reset();
        if (nowMs - pressedAt_ >= kHoldMs) return Press::Hold;
        return std::nullopt;
    }
    if (!releasedAt_) releasedAt_ = nowMs;
    if (nowMs - *releasedAt_ >= kReleasedMs) return Press::Short;
    return std::nullopt;
}

ReleaseWait::ReleaseWait(std::uint32_t nowMs, std::uint64_t knownJammed)
    : startedAt_(nowMs), knownJammed_(knownJammed) {}

std::optional<std::uint64_t> ReleaseWait::update(std::uint32_t nowMs, std::uint64_t keysDown) {
    if ((keysDown & ~knownJammed_) != 0) {
        releasedAt_.reset();
        if (nowMs - startedAt_ >= kJammedMs) return keysDown;
        return std::nullopt;
    }
    if (!releasedAt_) releasedAt_ = nowMs;
    if (nowMs - *releasedAt_ >= kReleasedMs) return keysDown;
    return std::nullopt;
}

}  // namespace button_press
