#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Firmware updates over Wi-Fi: when to look for one, whether to install it, and
// whether a new version may stay.
namespace firmware_update {

// The version the server wants the Frame to run.
struct Published {
    std::string version;  // SHA-256 of the build, in hex
    std::uint32_t size = 0;
};

// Nothing if this JSON text isn't one.
std::optional<Published> parse(const std::string& json);

// What the Frame remembers about updates. Kept apart from its state, so that
// the state's format doesn't change because of it.
struct Record {
    std::int64_t lastLook = 0;  // Unix seconds
    std::string tried;          // the version installed last
    std::uint32_t tries = 0;    // how often; it is the running one if it stayed
};

std::vector<std::uint8_t> save(const Record& record);
// A new Record if the bytes are damaged or from another version.
Record restore(const std::vector<std::uint8_t>& saved);

// The Frame looks once after every 3:00 at night, local time. That hour exists
// on the days the clocks change, too.
bool isDue(std::int64_t now, const Record& record, const std::string& timezone);
// At least 1; 1 if it is due now.
std::int64_t secondsUntilDue(std::int64_t now, const Record& record, const std::string& timezone);

// A version that failed its trial this often isn't installed again. More than
// once, as the Wi-Fi or the server may have been to blame.
constexpr std::uint32_t kMostTries = 3;

// What look() needs from the board.
class Hardware {
public:
    virtual ~Hardware() = default;
    virtual std::int64_t now() = 0;
    virtual std::string runningVersion() = 0;
    virtual bool saveRecord(const std::vector<std::uint8_t>& bytes) = 0;
    // Installing takes minutes of Wi-Fi, which a low battery may not last.
    virtual bool isBatteryLow() = 0;
    // Connects and asks the server. Nothing without a good reply.
    virtual std::optional<Published> published() = 0;
    // Downloads and checks it, and makes it the one to start next. False if the
    // running version stays.
    virtual bool install(const Published& firmware) = 0;
    virtual void disconnect() = 0;
};

// Looks for an update and installs it, unless the battery is low. True if the Frame must restart now, into
// the new version. Call it when isDue().
bool look(Record& record, Hardware& hardware);

// What a new version has to show before it may stay.
class Trial {
public:
    virtual ~Trial() = default;
    // Whether it can use what the old version left in flash.
    virtual bool canReadFlash() = 0;
    // Whether it can check in, and ask for the next update.
    virtual bool canReachServer() = 0;
    virtual void waitBeforeRetry() = 0;
};

// False if the Frame must go back to the old version.
bool passes(Trial& trial);

}  // namespace firmware_update
