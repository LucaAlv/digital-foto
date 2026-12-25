#include "firmware_update.h"
#include <ArduinoJson.h>
#undef word  // on the board this brings in Arduino's macro, which would rename Writer::word
#include <algorithm>
#include "local_time.h"
#include "saved_bytes.h"

namespace firmware_update {

namespace {
// Count this up when what save() writes changes.
constexpr std::uint32_t kRecordVersion = 1;

constexpr std::int64_t kDay = 24 * 3600;
constexpr std::int64_t kLookAt = 3 * 3600;  // after midnight

constexpr int kServerAttempts = 3;

bool isVersion(const std::string& text) {
    return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// The last 3:00 up to this moment, both in local time.
std::int64_t lastLookTime(std::int64_t local) {
    const std::int64_t today = local - local % kDay + kLookAt;
    return today <= local ? today : today - kDay;
}
}  // namespace

std::optional<Published> parse(const std::string& json) {
    JsonDocument doc;
    if (deserializeJson(doc, json)) return std::nullopt;
    if (!doc["version"].is<const char*>() || !doc["size"].is<std::uint32_t>()) return std::nullopt;
    const Published published{doc["version"].as<std::string>(), doc["size"].as<std::uint32_t>()};
    if (!isVersion(published.version) || published.size == 0) return std::nullopt;
    return published;
}

std::vector<std::uint8_t> save(const Record& record) {
    saved_bytes::Writer writer;
    writer.word(kRecordVersion);
    writer.number(record.lastLook);
    writer.text(record.tried);
    writer.word(record.tries);
    return writer.finish();
}

Record restore(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kRecordVersion) return {};
    Record record;
    record.lastLook = reader->number();
    record.tried = reader->text();
    record.tries = reader->word();
    return reader->readAll() ? record : Record{};
}

bool isDue(std::int64_t now, const Record& record, const std::string& timezone) {
    return local_time::toLocal(record.lastLook, timezone) <
           lastLookTime(local_time::toLocal(now, timezone));
}

std::int64_t secondsUntilDue(std::int64_t now, const Record& record, const std::string& timezone) {
    if (isDue(now, record, timezone)) return 1;
    const std::int64_t next = lastLookTime(local_time::toLocal(now, timezone)) + kDay;
    const auto secondsLeft = [&](std::int64_t utc) { return next - local_time::toLocal(utc, timezone); };
    // If the clocks change on the way, this is an hour off at first.
    std::int64_t seconds = secondsLeft(now);
    seconds += secondsLeft(now + seconds);
    return std::max<std::int64_t>(seconds, 1);
}

bool look(Record& record, Hardware& hardware) {
    // Counts even if it fails or crashes, so that it isn't repeated at once.
    record.lastLook = hardware.now();
    if (!hardware.saveRecord(save(record))) return false;
    if (hardware.isBatteryLow()) return false;

    const auto published = hardware.published();
    const bool wanted = published && published->version != hardware.runningVersion() &&
                        !(published->version == record.tried && record.tries >= kMostTries);
    const bool installed = wanted && hardware.install(*published);
    hardware.disconnect();
    if (!installed) return false;

    if (record.tried != published->version) record.tries = 0;
    record.tried = published->version;
    ++record.tries;
    hardware.saveRecord(save(record));
    return true;
}

bool passes(Trial& trial) {
    if (!trial.canReadFlash()) return false;
    for (int attempt = 1; !trial.canReachServer(); ++attempt) {
        if (attempt == kServerAttempts) return false;
        trial.waitBeforeRetry();
    }
    return true;
}

}  // namespace firmware_update
