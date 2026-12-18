#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Turns values into bytes to keep in flash, and back. Damaged or cut bytes are
// noticed. Numbers are little-endian; a CRC-32 of everything comes last.
namespace saved_bytes {

class Writer {
public:
    void word(std::uint32_t value);
    void number(std::int64_t value);
    void text(const std::string& value);
    void list(const std::vector<std::uint32_t>& values);

    // The bytes to keep. Call it once, after the last value.
    std::vector<std::uint8_t> finish();

private:
    std::vector<std::uint8_t> bytes_;
};

// Reads the values in the order they were written.
class Reader {
public:
    // Nothing if the bytes are damaged.
    static std::optional<Reader> open(std::vector<std::uint8_t> saved);

    // Past the end these return 0 or nothing, and readAll() stays false.
    std::uint32_t word();
    std::int64_t number();
    std::string text();
    std::vector<std::uint32_t> list();

    // Whether the values read so far are exactly what was written.
    bool readAll() const { return ok_ && next_ == bytes_.size(); }

private:
    explicit Reader(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    bool has(std::size_t count);

    std::vector<std::uint8_t> bytes_;
    std::size_t next_ = 0;
    bool ok_ = true;
};

}  // namespace saved_bytes
