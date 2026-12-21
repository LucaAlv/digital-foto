#include "button_press.h"
#include <algorithm>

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

std::optional<Pressed> PressWatch::update(std::uint32_t nowMs, std::uint32_t keysDown) {
    for (int i = 0; i < kKeyCount; ++i) {
        const auto button = static_cast<Button>(i);
        const bool down = (keysDown & maskOf(button)) != 0;
        if (const auto press = updateKey(keys_[i], button, nowMs, down)) {
            return Pressed{button, *press};
        }
    }
    return std::nullopt;
}

std::optional<Press> PressWatch::updateKey(Key& key, Button button, std::uint32_t nowMs,
                                           bool down) {
    if (down) {
        key.upSince.reset();
        if (key.stage == Stage::Ready) {
            key.stage = Stage::Down;
            key.downSince = nowMs;
        }
        if (key.stage != Stage::Down) return std::nullopt;
        if (button != Button::Orientation) {
            key.stage = Stage::WaitingForRelease;
            return Press::Short;
        }
        if (nowMs - key.downSince < kAwakeHoldMs) return std::nullopt;
        key.stage = Stage::WaitingForRelease;
        return Press::Hold;
    }
    if (!key.upSince) key.upSince = nowMs;
    if (nowMs - *key.upSince < kReleasedMs) return std::nullopt;
    const bool wasPressed = key.stage == Stage::Down;
    key.stage = Stage::Ready;
    return wasPressed ? std::optional(Press::Short) : std::nullopt;
}

bool PressWatch::pressing() const {
    return std::any_of(keys_.begin(), keys_.end(),
                       [](const Key& key) { return key.stage == Stage::Down; });
}

}  // namespace button_press
