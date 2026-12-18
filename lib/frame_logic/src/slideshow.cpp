#include "slideshow.h"

#include <algorithm>
#include "saved_bytes.h"

namespace {
bool contains(const std::vector<PhotoId>& photos, PhotoId photo) {
    return std::find(photos.begin(), photos.end(), photo) != photos.end();
}

void erase(std::vector<PhotoId>& photos, PhotoId photo) {
    photos.erase(std::remove(photos.begin(), photos.end(), photo), photos.end());
}

// Spreads the bits all over the word (MurmurHash3's last step). Different
// numbers stay different.
std::uint32_t mixed(std::uint32_t bits) {
    bits = (bits ^ bits >> 16) * 0x85EBCA6B;
    bits = (bits ^ bits >> 13) * 0xC2B2AE35;
    return bits ^ bits >> 16;
}

// An odd step, so the seeds repeat only after 2^32 rounds.
std::uint32_t nextSeed(std::uint32_t seed) { return seed + 0x9E3779B9; }

// Count this up when what save() writes changes.
constexpr std::uint32_t kSaveVersion = 1;
}  // namespace

Slideshow::Slideshow(std::uint32_t seed) : roundSeed_(seed) {}

// Drops Photos from the Back history, and repeats that then follow each other,
// or Back would redraw the Photo on screen. current_ stays at the current Photo
// if it was kept. If it was dropped, current_ becomes one past the kept Photo
// before it, so Back lands there.
template <typename Keep>
void Slideshow::filterBackHistory(Keep keep) {
    std::vector<PhotoId> kept;
    std::optional<std::size_t> newCurrent;
    for (std::size_t i = 0; i < backHistory_.size(); ++i) {
        const bool keepThis = keep(backHistory_[i]);
        const bool repeat = keepThis && !kept.empty() && kept.back() == backHistory_[i];
        if (i == current_) newCurrent = repeat ? kept.size() - 1 : kept.size();
        if (keepThis && !repeat) kept.push_back(backHistory_[i]);
    }
    current_ = newCurrent.value_or(kept.size());
    backHistory_ = kept;
}

void Slideshow::sync(const std::vector<PhotoId>& photos) {
    for (auto* list : {&newPhotoQueue_, &shownThisRound_}) {
        list->erase(std::remove_if(list->begin(), list->end(),
                                   [&](PhotoId photo) { return !contains(photos, photo); }),
                    list->end());
    }
    if (synced_) {
        for (PhotoId photo : photos) {
            if (!contains(photos_, photo)) newPhotoQueue_.push_back(photo);
        }
    }
    filterBackHistory([&](PhotoId shown) { return contains(photos, shown); });

    photos_ = photos;
    synced_ = true;
}

bool Slideshow::hasNewPhoto(const std::vector<PhotoId>& stocked) const {
    return std::any_of(newPhotoQueue_.begin(), newPhotoQueue_.end(),
                       [&](PhotoId queued) { return contains(stocked, queued); });
}

// Every Photo, in the order of the round with this seed. The order depends only
// on the seed and the ids, so the Frame can download Photos before their turn,
// and added or deleted Photos don't shuffle the others again.
std::vector<PhotoId> Slideshow::shuffled(std::uint32_t seed) const {
    const auto rank = [&](PhotoId photo) { return mixed(photo ^ mixed(seed)); };
    std::vector<PhotoId> photos = photos_;
    std::sort(photos.begin(), photos.end(),
              [&](PhotoId a, PhotoId b) { return rank(a) < rank(b); });
    return photos;
}

// The Photos not shown yet this round, the next one first.
std::vector<PhotoId> Slideshow::restOfRound() const {
    std::vector<PhotoId> photos;
    for (PhotoId photo : shuffled(roundSeed_)) {
        if (!contains(shownThisRound_, photo)) photos.push_back(photo);
    }
    return photos;
}

std::optional<PhotoId> Slideshow::next(const std::vector<PhotoId>& stocked) {
    for (PhotoId queued : newPhotoQueue_) {
        if (!contains(stocked, queued)) continue;
        erase(newPhotoQueue_, queued);
        return show(queued);
    }
    for (std::size_t i = current_ + 1; i < backHistory_.size(); ++i) {
        if (!contains(stocked, backHistory_[i])) continue;
        current_ = i;
        return backHistory_[i];
    }

    // Not the Photo on screen: redrawing it would look like nothing happened.
    const std::optional<PhotoId> onScreen = current();
    const auto firstToShow = [&](const std::vector<PhotoId>& photos) {
        const auto found = std::find_if(photos.begin(), photos.end(), [&](PhotoId photo) {
            return photo != onScreen && contains(stocked, photo);
        });
        return found != photos.end() ? std::optional<PhotoId>(*found) : std::nullopt;
    };
    const std::vector<PhotoId> rest = restOfRound();
    if (const auto photo = firstToShow(rest)) return show(*photo);
    if (rest.empty()) {
        if (const auto photo = firstToShow(shuffled(nextSeed(roundSeed_)))) {
            roundSeed_ = nextSeed(roundSeed_);
            shownThisRound_.clear();
            return show(*photo);
        }
    }
    // The rest of the round is missing from the stock. The repeat still counts
    // as shown, so the missing Photos come first once they are in stock.
    if (const auto photo = firstToShow(shownThisRound_)) return show(*photo);
    if (onScreen && contains(stocked, *onScreen)) return show(*onScreen);  // it is the only one
    return std::nullopt;
}

std::vector<PhotoId> Slideshow::needed() const {
    std::vector<PhotoId> needed;
    const auto add = [&](PhotoId photo) {
        if (!contains(needed, photo)) needed.push_back(photo);
    };
    if (const auto onScreen = current()) add(*onScreen);
    std::for_each(backHistory_.rbegin(), backHistory_.rend(), add);
    for (PhotoId photo : newPhotoQueue_) add(photo);
    for (PhotoId photo : restOfRound()) add(photo);
    for (PhotoId photo : shuffled(nextSeed(roundSeed_))) add(photo);
    return needed;
}

void Slideshow::skipThisRound(PhotoId photo) {
    if (!contains(shownThisRound_, photo)) shownThisRound_.push_back(photo);
}

bool Slideshow::has(PhotoId photo) const { return contains(photos_, photo); }

std::optional<PhotoId> Slideshow::back() {
    if (current_ == 0) return std::nullopt;
    return backHistory_[--current_];
}

PhotoId Slideshow::show(PhotoId photo) {
    erase(shownThisRound_, photo);
    shownThisRound_.push_back(photo);
    if (backHistory_.empty() || backHistory_.back() != photo) backHistory_.push_back(photo);
    if (backHistory_.size() > kBackHistoryLength) backHistory_.erase(backHistory_.begin());
    current_ = backHistory_.size() - 1;
    return photo;
}

std::optional<PhotoId> Slideshow::current() const {
    if (current_ >= backHistory_.size()) return std::nullopt;
    return backHistory_[current_];
}

void Slideshow::couldNotDraw(const Slideshow& before) {
    const std::optional<PhotoId> undrawable = current();
    backHistory_ = before.backHistory_;
    current_ = before.current_;
    // The same Photo in the other Orientation: it is still on screen.
    if (undrawable == current()) return;
    filterBackHistory([&](PhotoId shown) { return shown != undrawable; });
}

std::vector<std::uint8_t> Slideshow::save() const {
    saved_bytes::Writer writer;
    writer.word(kSaveVersion);
    writer.word(roundSeed_);
    writer.word(synced_ ? 1 : 0);
    writer.word(static_cast<std::uint32_t>(current_));
    writer.list(photos_);
    writer.list(newPhotoQueue_);
    writer.list(shownThisRound_);
    writer.list(backHistory_);
    return writer.finish();
}

std::optional<Slideshow> Slideshow::restore(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kSaveVersion) return std::nullopt;
    Slideshow slideshow(reader->word());
    slideshow.synced_ = reader->word() != 0;
    slideshow.current_ = reader->word();
    slideshow.photos_ = reader->list();
    slideshow.newPhotoQueue_ = reader->list();
    slideshow.shownThisRound_ = reader->list();
    slideshow.backHistory_ = reader->list();
    // current_ may be one past the end: the newest shown Photo was deleted.
    if (!reader->readAll() || slideshow.current_ > slideshow.backHistory_.size()) {
        return std::nullopt;
    }
    return slideshow;
}
