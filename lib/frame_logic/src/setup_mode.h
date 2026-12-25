#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "schedule.h"
#include "wake_up.h"

// Setup Mode: when it starts and ends, what it shows, and what the Frame keeps
// about it. In Setup Mode the Frame opens its own hotspot, where a visitor
// enters new Wi-Fi details.
namespace setup_mode {

// How a session of Setup Mode started.
enum class Entry { Hold, WifiLost };

// What the Frame remembers about Setup Mode. Kept apart from its state, so that
// the state's format doesn't change because of it. Times are in Unix seconds.
struct Record {
    std::int64_t wifiLostSince = 0;  // 0 while the Wi-Fi works
    std::int64_t lastFailedJoin = 0;
    bool active = false;
    Entry entry = Entry::Hold;
    std::int64_t activeSince = 0;  // the start, or the last form somebody sent
    std::string password;          // the hotspot's, the same until the session ends
    bool noticeOnPanel = false;
    bool noticeIsOld = false;  // the one on the panel is from an earlier session
    std::uint32_t crashes = 0;  // in this session
};

std::vector<std::uint8_t> save(const Record& record);
// A new Record if the bytes are damaged or from another version.
Record restore(const std::vector<std::uint8_t>& saved);

// What a wake-up learned about the Wi-Fi. Joined means that the network let the
// Frame in, whether or not the server then answered.
enum class WifiOutcome { NotTried, Joined, NotJoined };

enum class Change { None, Started, Ended };

// Random bits for the hotspot's password.
using Random = std::array<std::uint32_t, 3>;

// 10 characters without look-alikes such as 0 and o.
std::string makePassword(const Random& random);

// Keeps track of how long the Wi-Fi has been gone. checkEvery: the interval
// between two checks. A longer gap, such as the night, starts the count again,
// so only time in which the Frame kept trying counts.
void noteWifi(Record& record, std::int64_t now, WifiOutcome wifi, schedule::Seconds checkEvery);

// Call it after every wake-up, after noteWifi(). Starts a session on mains when
// the Wi-Fi has been gone for an hour, and ends one if the old Wi-Fi is back or
// the power is gone (a WifiLost session) or its time is up (a Hold session).
Change afterWake(Record& record, std::int64_t now, schedule::Power power, WifiOutcome wifi,
                 const Random& random);
// The Frame runs on battery, so the router probably has no power either. Without
// Wi-Fi, that time doesn't count, and a WifiLost session ends. afterWake() calls
// this itself.
Change onBattery(Record& record);
// Somebody held the Orientation button: starts a session or ends it.
Change onHold(Record& record, std::int64_t now, const Random& random);
// A visitor sent the form.
void onSubmitted(Record& record, std::int64_t now);
// The Frame has saved Wi-Fi details that work.
Change onNewWifiJoined(Record& record);
// The Frame restarted after a crash. The second crash in a session ends it.
Change onCrash(Record& record, std::int64_t now);

// At least 1. Nothing if the session has no time limit.
std::optional<std::int64_t> secondsUntilEnd(const Record& record, std::int64_t now);

// Whether the panel must be redrawn because its notice is missing, wrong or out
// of date. byPerson: a hold or the form just caused that, so somebody is waiting.
wake_up::NoticeRedraw noticeRedraw(const Record& record, bool byPerson);
// The panel was redrawn, with the notice exactly if a session is active.
void onDrawn(Record& record);

// The notice in the Caption Strip.
std::string noticeText(Entry entry);

// The hotspot's name.
inline constexpr const char* kHotspotName = "Bilderrahmen";
// The text under the QR code, for phones that join by hand.
std::vector<std::string> loginLines(const std::string& password);
// What the QR code says, so that scanning it joins this network.
std::string qrText(const std::string& name, const std::string& password);

enum class TryResult { Joined, WrongPassword, NotFound, Failed };
// Why a join failed, from the reason the Wi-Fi driver gives (wifi_err_reason_t).
TryResult tryResultFor(std::uint8_t reason);

// What the Frame needs to join a Wi-Fi network. Saved in one piece, so that a
// power cut never leaves one network's name with another's password.
struct Details {
    std::string name;
    std::string password;  // empty for an open network
};

std::vector<std::uint8_t> saveDetails(const Details& details);
// Nothing if the bytes are damaged.
std::optional<Details> restoreDetails(const std::vector<std::uint8_t>& saved);

}  // namespace setup_mode
