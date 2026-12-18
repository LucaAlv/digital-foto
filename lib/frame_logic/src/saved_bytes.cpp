#include "saved_bytes.h"

namespace saved_bytes {

namespace {
constexpr std::size_t kWordBytes = 4;

std::uint32_t crc32(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t crc = 0xFFFFFFFF;
    for (std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320 : 0);
    }
    return ~crc;
}

std::uint32_t wordAt(const std::uint8_t* bytes) {
    std::uint32_t word = 0;
    for (int i = 0; i < 4; ++i) word |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    return word;
}
}  // namespace

void Writer::word(std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes_.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void Writer::number(std::int64_t value) {
    const auto bits = static_cast<std::uint64_t>(value);
    word(static_cast<std::uint32_t>(bits));
    word(static_cast<std::uint32_t>(bits >> 32));
}

void Writer::text(const std::string& value) {
    word(static_cast<std::uint32_t>(value.size()));
    bytes_.insert(bytes_.end(), value.begin(), value.end());
}

void Writer::list(const std::vector<std::uint32_t>& values) {
    word(static_cast<std::uint32_t>(values.size()));
    for (std::uint32_t value : values) word(value);
}

std::vector<std::uint8_t> Writer::finish() {
    word(crc32(bytes_));
    return std::move(bytes_);
}

std::optional<Reader> Reader::open(std::vector<std::uint8_t> saved) {
    if (saved.size() < kWordBytes) return std::nullopt;
    const std::uint32_t crc = wordAt(saved.data() + saved.size() - kWordBytes);
    saved.resize(saved.size() - kWordBytes);
    if (crc32(saved) != crc) return std::nullopt;
    return Reader(std::move(saved));
}

bool Reader::has(std::size_t count) {
    if (count > bytes_.size() - next_) ok_ = false;
    return ok_;
}

std::uint32_t Reader::word() {
    if (!has(kWordBytes)) return 0;
    const std::uint32_t value = wordAt(bytes_.data() + next_);
    next_ += kWordBytes;
    return value;
}

std::int64_t Reader::number() {
    const std::uint64_t low = word();
    const std::uint64_t high = word();
    return static_cast<std::int64_t>(high << 32 | low);
}

std::string Reader::text() {
    const std::uint32_t length = word();
    if (!has(length)) return "";
    const auto start = bytes_.begin() + next_;
    next_ += length;
    return std::string(start, start + length);
}

std::vector<std::uint32_t> Reader::list() {
    const std::uint32_t length = word();
    if (length > (bytes_.size() - next_) / kWordBytes) ok_ = false;
    std::vector<std::uint32_t> values;
    if (!ok_) return values;
    values.reserve(length);
    for (std::uint32_t i = 0; i < length; ++i) values.push_back(word());
    return values;
}

}  // namespace saved_bytes
