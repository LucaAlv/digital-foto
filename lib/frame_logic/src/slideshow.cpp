#include "slideshow.h"

#include <algorithm>

namespace {
bool contains(const std::vector<PhotoId>& photos, PhotoId photo) {
    return std::find(photos.begin(), photos.end(), photo) != photos.end();
}

// The saved state is a row of little-endian 32-bit words: this version, the
// single values, each list with its length first, and a CRC-32 of all that.
// Count the version up when the layout changes.
constexpr std::uint32_t kSaveVersion = 1;
constexpr std::size_t kWordBytes = 4;

std::uint32_t crc32(const std::uint8_t* bytes, std::size_t count) {
    std::uint32_t crc = 0xFFFFFFFF;
    for (std::size_t i = 0; i < count; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320 : 0);
    }
    return ~crc;
}

void putWord(std::vector<std::uint8_t>& bytes, std::uint32_t word) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>(word >> shift));
    }
}

void putList(std::vector<std::uint8_t>& bytes, const std::vector<PhotoId>& photos) {
    putWord(bytes, static_cast<std::uint32_t>(photos.size()));
    for (PhotoId photo : photos) putWord(bytes, photo);
}

std::uint32_t wordAt(const std::uint8_t* bytes) {
    std::uint32_t word = 0;
    for (int i = 0; i < 4; ++i) word |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    return word;
}

// Reads words one after the other; ok turns false on reading past the end.
struct Reader {
    const std::uint8_t* bytes;
    std::size_t wordsLeft;
    bool ok = true;

    std::uint32_t word() {
        if (wordsLeft == 0) {
            ok = false;
            return 0;
        }
        std::uint32_t value = wordAt(bytes);
        bytes += kWordBytes;
        --wordsLeft;
        return value;
    }

    std::vector<PhotoId> list() {
        std::vector<PhotoId> photos;
        std::uint32_t length = word();
        if (length > wordsLeft) {
            ok = false;
            return photos;
        }
        photos.reserve(length);
        for (std::uint32_t i = 0; i < length; ++i) photos.push_back(word());
        return photos;
    }
};
}

// xorshift32 must never hold 0, or it would return 0 forever.
Slideshow::Slideshow(std::uint32_t seed) : randomState_(seed != 0 ? seed : 1) {}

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
    newPhotoQueue_.erase(
        std::remove_if(newPhotoQueue_.begin(), newPhotoQueue_.end(),
                       [&](PhotoId queued) { return !contains(photos, queued); }),
        newPhotoQueue_.end());
    if (synced_) {
        for (PhotoId photo : photos) {
            if (!contains(photos_, photo)) newPhotoQueue_.push_back(photo);
        }
    }
    filterBackHistory([&](PhotoId shown) { return contains(photos, shown); });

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

    // Not the Photo on screen: redrawing it would look like nothing happened.
    const std::optional<PhotoId> onScreen = current();
    std::vector<PhotoId> candidates;
    for (PhotoId photo : photos_) {
        if (photo != onScreen && !contains(shownThisRound_, photo)) candidates.push_back(photo);
    }
    if (candidates.empty()) {
        shownThisRound_.clear();
        for (PhotoId photo : photos_) {
            if (photo != onScreen) candidates.push_back(photo);
        }
    }
    if (candidates.empty()) candidates = photos_;  // it is the only Photo
    return show(candidates[random(static_cast<std::uint32_t>(candidates.size()))]);
}

std::optional<PhotoId> Slideshow::back() {
    if (current_ == 0) return std::nullopt;
    return backHistory_[--current_];
}

PhotoId Slideshow::show(PhotoId photo) {
    shownThisRound_.push_back(photo);
    if (backHistory_.empty() || backHistory_.back() != photo) backHistory_.push_back(photo);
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
    std::vector<std::uint8_t> bytes;
    putWord(bytes, kSaveVersion);
    putWord(bytes, randomState_);
    putWord(bytes, synced_ ? 1 : 0);
    putWord(bytes, static_cast<std::uint32_t>(current_));
    putList(bytes, photos_);
    putList(bytes, newPhotoQueue_);
    putList(bytes, shownThisRound_);
    putList(bytes, backHistory_);
    putWord(bytes, crc32(bytes.data(), bytes.size()));
    return bytes;
}

std::optional<Slideshow> Slideshow::restore(const std::vector<std::uint8_t>& saved) {
    if (saved.size() < kWordBytes || saved.size() % kWordBytes != 0) return std::nullopt;
    const std::size_t contentBytes = saved.size() - kWordBytes;
    if (crc32(saved.data(), contentBytes) != wordAt(saved.data() + contentBytes)) {
        return std::nullopt;
    }

    Reader reader{saved.data(), contentBytes / kWordBytes};
    if (reader.word() != kSaveVersion) return std::nullopt;
    Slideshow slideshow(reader.word());
    slideshow.synced_ = reader.word() != 0;
    slideshow.current_ = reader.word();
    slideshow.photos_ = reader.list();
    slideshow.newPhotoQueue_ = reader.list();
    slideshow.shownThisRound_ = reader.list();
    slideshow.backHistory_ = reader.list();
    // current_ may be one past the end: the newest shown Photo was deleted.
    if (!reader.ok || slideshow.current_ > slideshow.backHistory_.size()) return std::nullopt;
    return slideshow;
}
