#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using PhotoId = std::uint32_t;

// Decides which Photo the Frame shows next: the oldest New Photo if any are
// waiting, otherwise the next Photo of a shuffled Slideshow.
class Slideshow {
public:
    // How many shown Photos Back remembers, the current one included.
    static constexpr std::size_t kBackHistoryLength = 20;

    explicit Slideshow(std::uint32_t seed);

    // The Photos that currently exist, oldest first.
    void sync(const std::vector<PhotoId>& photos);

    // Whether a New Photo is waiting in the New Photo Queue.
    bool hasNewPhoto() const;

    // The oldest New Photo if any are waiting, otherwise the next Slideshow
    // Photo. Nothing if there are no Photos at all.
    std::optional<PhotoId> next();

    // The Photo shown before the current one. Nothing at the oldest end of
    // the Back history, so the Frame can skip the redraw.
    std::optional<PhotoId> back();

private:
    std::uint32_t random(std::uint32_t below);
    PhotoId show(PhotoId photo);

    std::uint32_t randomState_;
    bool synced_ = false;
    std::vector<PhotoId> photos_;
    std::vector<PhotoId> newPhotoQueue_;
    std::vector<PhotoId> shownThisRound_;
    std::vector<PhotoId> backHistory_;  // oldest first
    std::size_t current_ = 0;           // index into backHistory_
};
