#include "setup_mode.h"
#include <algorithm>
#include "saved_bytes.h"

namespace setup_mode {

namespace {
// Count these up when what save() or saveDetails() writes changes.
constexpr std::uint32_t kRecordVersion = 1;
constexpr std::uint32_t kDetailsVersion = 1;

#ifdef TEST_SETUP_AFTER_S  // for testing on the board (SPECS.md)
constexpr std::int64_t kLostSeconds = TEST_SETUP_AFTER_S;
#else
constexpr std::int64_t kLostSeconds = 3600;
#endif
constexpr std::int64_t kHoldSessionSeconds = 30 * 60;
// How much later than planned a check may come and still follow the last one.
constexpr std::int64_t kLateSeconds = 10 * 60;
constexpr std::uint32_t kMostCrashes = 1;

Change start(Record& record, std::int64_t now, Entry entry, const Random& random) {
    record.active = true;
    record.entry = entry;
    record.activeSince = now;
    record.password = makePassword(random);
    record.noticeIsOld = record.noticeOnPanel;
    record.crashes = 0;
    return Change::Started;
}

Change end(Record& record) {
    record.active = false;
    record.password.clear();
    record.crashes = 0;
    return Change::Ended;
}

// It then doesn't start again by itself until the Wi-Fi was gone for another hour.
Change endForAnHour(Record& record, std::int64_t now) {
    if (record.wifiLostSince != 0) record.wifiLostSince = now;
    return end(record);
}
}  // namespace

std::vector<std::uint8_t> save(const Record& record) {
    saved_bytes::Writer writer;
    writer.word(kRecordVersion);
    writer.number(record.wifiLostSince);
    writer.number(record.lastFailedJoin);
    writer.word(record.active);
    writer.word(record.entry == Entry::WifiLost);
    writer.number(record.activeSince);
    writer.text(record.password);
    writer.word(record.noticeOnPanel);
    writer.word(record.noticeIsOld);
    writer.word(record.crashes);
    return writer.finish();
}

Record restore(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kRecordVersion) return {};
    Record record;
    record.wifiLostSince = reader->number();
    record.lastFailedJoin = reader->number();
    record.active = reader->word() != 0;
    record.entry = reader->word() != 0 ? Entry::WifiLost : Entry::Hold;
    record.activeSince = reader->number();
    record.password = reader->text();
    record.noticeOnPanel = reader->word() != 0;
    record.noticeIsOld = reader->word() != 0;
    record.crashes = reader->word();
    return reader->readAll() ? record : Record{};
}

std::string makePassword(const Random& random) {
    static const std::string kAlphabet = "abcdefghijkmnpqrstuvwxyz23456789";  // 32: 5 bits each
    std::string password;
    for (int i = 0; i < 10; ++i) {
        password += kAlphabet[(random[i % 3] >> (5 * (i / 3))) % kAlphabet.size()];
    }
    return password;
}

void noteWifi(Record& record, std::int64_t now, WifiOutcome wifi, schedule::Seconds checkEvery) {
    if (wifi == WifiOutcome::Joined) record.wifiLostSince = 0;
    if (wifi != WifiOutcome::NotJoined) return;
    const std::int64_t longestGap = std::max<std::int64_t>(3600, checkEvery) + kLateSeconds;
    if (record.wifiLostSince == 0 || now - record.lastFailedJoin > longestGap) {
        record.wifiLostSince = now;
    }
    record.lastFailedJoin = now;
}

Change afterWake(Record& record, std::int64_t now, schedule::Power power, WifiOutcome wifi,
                 const Random& random) {
    if (power == schedule::Power::Battery) {
        const Change change = onBattery(record);
        if (change != Change::None) return change;
    }
    if (!record.active) {
        // Only a join that just failed proves that the Wi-Fi is still gone. A key
        // pressed at night doesn't.
        const bool lost = wifi == WifiOutcome::NotJoined && power == schedule::Power::Mains &&
                          now - record.wifiLostSince >= kLostSeconds;
        return lost ? start(record, now, Entry::WifiLost, random) : Change::None;
    }
    // After a power cut the estimated clock can be hours behind.
    record.activeSince = std::min(record.activeSince, now);
    const bool over = record.entry == Entry::WifiLost
                          ? wifi == WifiOutcome::Joined
                          : now - record.activeSince >= kHoldSessionSeconds;
    return over ? end(record) : Change::None;
}

Change onBattery(Record& record) {
    record.wifiLostSince = 0;
    return record.active && record.entry == Entry::WifiLost ? end(record) : Change::None;
}

Change onHold(Record& record, std::int64_t now, const Random& random) {
    return record.active ? endForAnHour(record, now) : start(record, now, Entry::Hold, random);
}

void onSubmitted(Record& record, std::int64_t now) { record.activeSince = now; }

Change onNewWifiJoined(Record& record) {
    record.wifiLostSince = 0;
    return end(record);
}

Change onCrash(Record& record, std::int64_t now) {
    if (!record.active || ++record.crashes <= kMostCrashes) return Change::None;
    return endForAnHour(record, now);
}

std::optional<std::int64_t> secondsUntilEnd(const Record& record, std::int64_t now) {
    if (!record.active || record.entry == Entry::WifiLost) return std::nullopt;
    // After a power cut the estimated clock can be behind activeSince.
    return std::clamp<std::int64_t>(record.activeSince + kHoldSessionSeconds - now, 1,
                                    kHoldSessionSeconds);
}

wake_up::NoticeRedraw noticeRedraw(const Record& record, bool byPerson) {
    using wake_up::NoticeRedraw;
    const bool right = record.active == record.noticeOnPanel && !(record.active && record.noticeIsOld);
    if (right) return NoticeRedraw::None;
    if (byPerson) return NoticeRedraw::Now;
    // Until the notice is there, nobody can see the hotspot's password.
    return record.active ? NoticeRedraw::Soon : NoticeRedraw::WhenAllowed;
}

void onDrawn(Record& record) {
    record.noticeOnPanel = record.active;
    record.noticeIsOld = false;
}

std::string noticeText(Entry entry) {
    return entry == Entry::WifiLost ? "WLAN weg – Luca anrufen" : "WLAN einrichten";
}

std::vector<std::string> loginLines(const std::string& password) {
    return {std::string("WLAN ") + kHotspotName, "Passwort:", password, "192.168.4.1"};
}

std::string qrText(const std::string& name, const std::string& password) {
    const auto escaped = [](const std::string& text) {
        std::string result;
        for (const char c : text) {
            if (std::string("\\;,:\"").find(c) != std::string::npos) result += '\\';
            result += c;
        }
        return result;
    };
    return "WIFI:T:WPA;S:" + escaped(name) + ";P:" + escaped(password) + ";;";
}

TryResult tryResultFor(std::uint8_t reason) {
    switch (reason) {
        case 15:   // WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT
        case 202:  // WIFI_REASON_AUTH_FAIL
        case 204:  // WIFI_REASON_HANDSHAKE_TIMEOUT
            return TryResult::WrongPassword;
        case 201:  // WIFI_REASON_NO_AP_FOUND
            return TryResult::NotFound;
        default:
            return TryResult::Failed;
    }
}

std::vector<std::uint8_t> saveDetails(const Details& details) {
    saved_bytes::Writer writer;
    writer.word(kDetailsVersion);
    writer.text(details.name);
    writer.text(details.password);
    return writer.finish();
}

std::optional<Details> restoreDetails(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kDetailsVersion) return std::nullopt;
    Details details;
    details.name = reader->text();
    details.password = reader->text();
    return reader->readAll() ? std::optional(details) : std::nullopt;
}

}  // namespace setup_mode
