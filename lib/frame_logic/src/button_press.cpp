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
    : knownJammed_(knownJammed) {
    upSince_.fill(nowMs);
    lastReleasedAt_.fill(nowMs);
}

std::optional<std::uint64_t> ReleaseWait::update(std::uint32_t nowMs, std::uint64_t keysDown) {
    std::uint64_t notReleased = 0;
    std::uint64_t jammed = knownJammed_;
    for (std::size_t key = 0; key < kKeyCount; ++key) {
        const std::uint64_t bit = 1ULL << key;
        const bool down = (keysDown & bit) != 0;
        if (!down && (keysDownBefore_ & bit) != 0) upSince_[key] = nowMs;
        if (!down && nowMs - upSince_[key] >= kReleasedMs) {
            lastReleasedAt_[key] = nowMs;
            continue;
        }
        notReleased |= bit;
        if (nowMs - lastReleasedAt_[key] >= kJammedMs) jammed |= bit;
    }
    keysDownBefore_ = keysDown;
    if ((notReleased & ~jammed) != 0) return std::nullopt;
    return notReleased;
}

}  // namespace button_press
