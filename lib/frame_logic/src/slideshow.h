#pragma once
#include <cstdint>
#include <optional>
#include <vector>

using PhotoId = std::uint32_t;

// Decides which Photo the Frame shows next: the oldest New Photo if any are
// waiting, otherwise the next Photo of a shuffled Slideshow.
class Slideshow {
public:
    explicit Slideshow(std::uint32_t seed);

    // The Photos that currently exist, oldest first.
    void sync(const std::vector<PhotoId>& photos);

    // Whether a New Photo is waiting in the New Photo Queue.
    bool hasNewPhoto() const;

    // The oldest New Photo if any are waiting, otherwise the next Slideshow
    // Photo. Nothing if there are no Photos at all.
    std::optional<PhotoId> next();

private:
    std::uint32_t random(std::uint32_t below);

    std::uint32_t randomState_;
    bool synced_ = false;
    std::vector<PhotoId> photos_;
    std::vector<PhotoId> newPhotoQueue_;
    std::vector<PhotoId> shownThisRound_;
};
