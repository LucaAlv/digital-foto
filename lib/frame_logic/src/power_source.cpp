#include "power_source.h"
#include <algorithm>
#include <numeric>
#include "saved_bytes.h"

namespace power_source {

using schedule::Power;

namespace {
// Count this up when what save() writes changes.
constexpr std::uint32_t kRecordVersion = 1;

// Measured (SPECS.md): the drop is at most 3 mV on mains and at least 10 mV on
// battery. The gap in between keeps the judgement from flipping back and forth.
constexpr double kMainsMv = 4.0;
constexpr double kBatteryMv = 8.5;
// Without a battery the samples jump by 880 mV and more, with one by at most 42.
constexpr int kNoBatterySpreadMv = 200;
#ifdef TEST_BATTERY_LOW  // for testing on the board (SPECS.md)
constexpr double kLowMv = 5000;
#else
constexpr double kLowMv = 3550;  // at rest; about a fifth is left
#endif

enum class Verdict { Mains, Battery, Unclear };

Verdict verdictOn(const Reading& reading) {
    if (reading.spreadMv() > kNoBatterySpreadMv) return Verdict::Mains;
    if (reading.loaded.empty()) return Verdict::Unclear;
    const double drop = reading.dropMv();
    return drop <= kMainsMv ? Verdict::Mains : drop >= kBatteryMv ? Verdict::Battery : Verdict::Unclear;
}

double average(const std::vector<int>& samples) {
    return std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
}
}  // namespace

double Reading::restMv() const { return average(rest); }
double Reading::dropMv() const { return average(rest) - average(loaded); }
int Reading::spreadMv() const {
    std::vector<int> all = rest;
    all.insert(all.end(), loaded.begin(), loaded.end());
    const auto [lowest, highest] = std::minmax_element(all.begin(), all.end());
    return *highest - *lowest;
}

std::vector<std::uint8_t> save(const Record& record) {
    saved_bytes::Writer writer;
    writer.word(kRecordVersion);
    writer.word(record.power == Power::Battery);
    writer.word(record.low);
    writer.word(record.iconOnPanel);
    writer.word(record.iconGivenUp);
    return writer.finish();
}

Record restore(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kRecordVersion) return {};
    Record record;
    record.power = reader->word() != 0 ? Power::Battery : Power::Mains;
    record.low = reader->word() != 0;
    record.iconOnPanel = reader->word() != 0;
    record.iconGivenUp = reader->word() != 0;
    return reader->readAll() ? record : Record{};
}

void judge(Record& record, const std::function<Reading()>& read) {
    Reading reading = read();
    Verdict verdict = verdictOn(reading);
    if (verdict == Verdict::Battery && record.power == Power::Mains) {
        reading = read();
        verdict = verdictOn(reading);
    }
    if (verdict == Verdict::Battery) record.power = Power::Battery;
    if (verdict == Verdict::Mains) {
        record.power = Power::Mains;
        record.low = false;
        record.iconGivenUp = false;
    }
    if (record.power == Power::Battery && reading.restMv() <= kLowMv) record.low = true;
}

void onColdStart(Record& record) {
    record.power = Power::Mains;
    record.low = false;
    record.iconGivenUp = false;
}

void onCrash(Record& record) {
    if (record.low) record.iconGivenUp = true;
}

bool needsIconRedraw(const Record& record) {
    return record.iconOnPanel != record.low && !record.iconGivenUp;
}

void onDrawn(Record& record) { record.iconOnPanel = record.low; }

}  // namespace power_source
