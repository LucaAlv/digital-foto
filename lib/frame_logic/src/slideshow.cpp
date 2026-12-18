#include "slideshow.h"

#include <algorithm>

namespace {
bool contains(const std::vector<PhotoId>& photos, PhotoId photo) {
    return std::find(photos.begin(), photos.end(), photo) != photos.end();
}
}

// xorshift32 must never hold 0, or it would return 0 forever.
Slideshow::Slideshow(std::uint32_t seed) : randomState_(seed != 0 ? seed : 1) {}

void Slideshow::sync(const std::vector<PhotoId>& photos) {
    newPhotoQueue_.erase(
        std::remove_if(newPhotoQueue_.begin(), newPhotoQueue_.end(),
                       [&](PhotoId queued) { return !contains(photos, queued); }),
        newPhotoQueue_.end());
    if (synced_) {
        for (PhotoId photo : photos) {
            if (!contains(photos_, photo)) newPhotoQueue_.push_back(photo);
        }
    }
    // Drop deleted Photos from the Back history. current_ becomes the number of
    // kept entries before it: the current Photo's new index if it was kept, or
    // one past the Photo before it if it was deleted, so Back lands there.
    std::vector<PhotoId> keptHistory;
    std::size_t keptBeforeCurrent = 0;
    for (std::size_t i = 0; i < backHistory_.size(); ++i) {
        if (!contains(photos, backHistory_[i])) continue;
        if (i < current_) ++keptBeforeCurrent;
        keptHistory.push_back(backHistory_[i]);
    }
    backHistory_ = keptHistory;
    current_ = keptBeforeCurrent;

    photos_ = photos;
    synced_ = true;
}

bool Slideshow::hasNewPhoto() const { return !newPhotoQueue_.empty(); }

std::optional<PhotoId> Slideshow::next() {
    if (hasNewPhoto()) {
        PhotoId photo = newPhotoQueue_.front();
        newPhotoQueue_.erase(newPhotoQueue_.begin());
        return show(photo);
    }
    if (current_ + 1 < backHistory_.size()) return backHistory_[++current_];
    if (photos_.empty()) return std::nullopt;

    std::vector<PhotoId> notYetShown;
    for (PhotoId photo : photos_) {
        if (!contains(shownThisRound_, photo)) notYetShown.push_back(photo);
    }
    if (notYetShown.empty()) {
        shownThisRound_.clear();
        notYetShown = photos_;
    }
    return show(notYetShown[random(static_cast<std::uint32_t>(notYetShown.size()))]);
}

std::optional<PhotoId> Slideshow::back() {
    if (current_ == 0) return std::nullopt;
    return backHistory_[--current_];
}

PhotoId Slideshow::show(PhotoId photo) {
    shownThisRound_.push_back(photo);
    backHistory_.push_back(photo);
    if (backHistory_.size() > kBackHistoryLength) backHistory_.erase(backHistory_.begin());
    current_ = backHistory_.size() - 1;
    return photo;
}

// A number in [0, below), from xorshift32: tiny state, same on every platform.
std::uint32_t Slideshow::random(std::uint32_t below) {
    randomState_ ^= randomState_ << 13;
    randomState_ ^= randomState_ >> 17;
    randomState_ ^= randomState_ << 5;
    return randomState_ % below;
}
