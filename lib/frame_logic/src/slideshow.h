#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using PhotoId = std::uint32_t;

// Decides which Photo the Frame shows next: the oldest New Photo if any are
// waiting, otherwise the next Photo of a shuffled Slideshow. It knows every
// Photo there is, but shows only those in the Local Stock.
class Slideshow {
public:
    // How many shown Photos Back remembers, the current one included.
    static constexpr std::size_t kBackHistoryLength = 20;

    explicit Slideshow(std::uint32_t seed);

    // The Photos that currently exist, oldest first.
    void sync(const std::vector<PhotoId>& photos);

    // Whether a New Photo that is in stock is waiting in the New Photo Queue.
    bool hasNewPhoto(const std::vector<PhotoId>& stocked) const;

    // The oldest New Photo if any are waiting, otherwise the next Slideshow
    // Photo, out of those in stock. If the Photos not shown yet this round are
    // all missing from the stock, the one shown longest ago repeats. Nothing if
    // the stock is empty.
    std::optional<PhotoId> next(const std::vector<PhotoId>& stocked);

    // Every Photo, the one most worth having in stock first: the one on screen,
    // the Back history, the New Photo Queue, then those the next calls of next()
    // will show. So the Frame can have them in stock before their turn.
    std::vector<PhotoId> needed() const;

    // Call this for a Photo that can't be had at the moment: it counts as shown
    // this round, or the round would never end. The next round tries it again.
    void skipThisRound(PhotoId photo);

    // Whether this Photo exists, as of the last sync.
    bool has(PhotoId photo) const;

    // The Photo shown before the current one. Nothing at the oldest end of
    // the Back history, so the Frame can skip the redraw.
    std::optional<PhotoId> back();

    // The Photo on screen, or the one in its place in the Back history if it
    // was deleted. Nothing if there is none.
    std::optional<PhotoId> current() const;

    // Call this if the Photo from next() or back() could not be drawn, with the
    // Slideshow as it was before: the Photo on screen is the current one again.
    // The undrawable Photo leaves the Back history and is not retried at once,
    // or Next and Back would be stuck at it.
    void couldNotDraw(const Slideshow& before);

    // The whole state as bytes, to keep across deep sleep.
    std::vector<std::uint8_t> save() const;

    // The Slideshow that was saved. Nothing if the bytes are damaged.
    static std::optional<Slideshow> restore(const std::vector<std::uint8_t>& saved);

private:
    std::vector<PhotoId> shuffled(std::uint32_t seed) const;
    std::vector<PhotoId> restOfRound() const;
    PhotoId show(PhotoId photo);
    template <typename Keep>
    void filterBackHistory(Keep keep);

    std::uint32_t roundSeed_;  // decides the order of this round
    bool synced_ = false;
    std::vector<PhotoId> photos_;
    std::vector<PhotoId> newPhotoQueue_;
    std::vector<PhotoId> shownThisRound_;  // the one shown longest ago first
    std::vector<PhotoId> backHistory_;  // oldest first
    std::size_t current_ = 0;           // index into backHistory_
};
