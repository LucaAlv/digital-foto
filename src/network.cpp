#include "network.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <atomic>
#include <utility>
#include "crop_format.h"
#include "settings.h"

// The root certificates that come with the core.
extern const std::uint8_t kRootCertsStart[] asm("_binary_x509_crt_bundle_start");
extern const std::uint8_t kRootCertsEnd[] asm("_binary_x509_crt_bundle_end");

namespace network {

using setup_mode::TryResult;
using setup_mode::WifiOutcome;
using wake_up::Download;

namespace {
constexpr std::uint32_t kWifiMs = 15 * 1000;
constexpr std::uint32_t kConnectMs = 10 * 1000;
constexpr std::uint32_t kHandshakeSeconds = 15;  // the core's default is 120
constexpr std::uint16_t kAnswerMs = 10 * 1000;
constexpr std::uint32_t kCheckInMs = 2 * 60 * 1000;  // with its downloads
constexpr std::uint32_t kFirmwareMs = 5 * 60 * 1000;

std::optional<settings::Settings> current;
std::uint32_t startedAt = 0;
std::uint32_t allowedMs = 0;
WifiOutcome wifiOutcome = WifiOutcome::NotTried;
// One connection for all requests; HTTPClient keeps it open between them.
NetworkClient plain;
NetworkClientSecure encrypted;
HTTPClient http;

bool timeIsUp() { return millis() - startedAt >= allowedMs; }

// Hands the body to a function, piece by piece. Stops the transfer if that
// returns false or the time is up. HTTPClient also calls write(), with no bytes,
// while the connection stalls, so this can't hang. That needs an answer that
// says how long it is, as the Worker's do.
class Body : public Stream {
public:
    explicit Body(Take take) : take_(take) {}

    std::size_t write(const std::uint8_t* bytes, std::size_t count) override {
        if (timeIsUp() || !take_(bytes, count)) setWriteError();
        return count;
    }
    std::size_t write(std::uint8_t byte) override { return write(&byte, 1); }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }

private:
    Take take_;
};

bool isHotspotOn() { return (WiFi.getMode() & WIFI_MODE_AP) != 0; }

// Whether still connected from the last request. The status alone can be out of
// date just after disconnect() switched the Wi-Fi off.
bool isJoined() {
    return (WiFi.getMode() & WIFI_MODE_STA) != 0 && WiFi.status() == WL_CONNECTED;
}

// Why the Wi-Fi last turned the Frame away. Written by the Wi-Fi's own task.
std::atomic<std::uint8_t> firstReason{0};  // the first that says something
std::atomic<bool> turnedAway{false};

void onTurnedAway(WiFiEvent_t, WiFiEventInfo_t info) {
    const std::uint8_t reason = info.wifi_sta_disconnected.reason;
    if (reason == WIFI_REASON_ASSOC_LEAVE) return;  // the Frame left by itself
    Serial.printf("The Wi-Fi turned the Frame away: %u\n", reason);
    if (firstReason == 0 && setup_mode::tryResultFor(reason) != TryResult::Failed) {
        firstReason = reason;
    }
    turnedAway = true;
}

bool join(const std::string& name, const std::string& password) {
    static const auto listener =
        WiFi.onEvent(onTurnedAway, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    (void)listener;
    firstReason = 0;
    WiFi.persistent(false);  // the settings stay where they are
    WiFi.mode(isHotspotOn() ? WIFI_AP_STA : WIFI_STA);
    turnedAway = false;
    WiFi.begin(name.c_str(), password.c_str());
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - startedAt >= kWifiMs) return false;
        delay(50);
        // Beside the hotspot the core doesn't try again by itself.
        if (turnedAway.exchange(false) && !WiFi.getAutoReconnect()) {
            delay(500);
            if (!WiFi.STA.connected()) WiFi.reconnect();
        }
    }
    return true;
}

bool connectWifi() {
    if (isJoined()) return true;
    return join(current->wifiName, current->wifiPassword);
}

void startRequest(const std::string& path) {
    const bool isEncrypted = current->server.rfind("https://", 0) == 0;
    // A closed connection forgets the certificates, and every later one would
    // fail. connected() comes first, as it is what notices that the server closed it.
    if (isEncrypted && !encrypted.connected()) {
        encrypted.setCACertBundle(kRootCertsStart, kRootCertsEnd - kRootCertsStart);
    }
    http.begin(isEncrypted ? encrypted : plain, (current->server + path).c_str());
    http.addHeader("Authorization", ("Bearer " + current->frameKey).c_str());
}

void prepareRequests() {
    encrypted.setHandshakeTimeout(kHandshakeSeconds);
    http.setConnectTimeout(kConnectMs);
    http.setTimeout(kAnswerMs);
}

// Everything until disconnect() has to fit in this time.
bool connect(std::uint32_t ms) {
    startedAt = millis();
    allowedMs = ms;
    wifiOutcome = WifiOutcome::NotTried;
    current = settings::load();
    if (!current) {
        Serial.println("No settings; run `python3 tools/flash_settings.py`. Staying offline");
        return false;
    }
    const bool joined = connectWifi();
    wifiOutcome = joined ? WifiOutcome::Joined : WifiOutcome::NotJoined;
    if (!joined) {
        Serial.println("No Wi-Fi");
        return false;
    }
    prepareRequests();
    return true;
}

// The body of the answer. Nothing if it broke off.
std::optional<std::string> receiveText() {
    std::string text;
    Body body([&](const std::uint8_t* bytes, std::size_t count) {
        text.append(reinterpret_cast<const char*>(bytes), count);
        return true;
    });
    const int received = http.writeToStream(&body);
    http.end();
    return received >= 0 ? std::optional(text) : std::nullopt;
}

std::optional<check_in::Reply> requestCheckIn(std::optional<PhotoId> showing,
                                              const std::string& firmware) {
    startRequest("/api/frame/check-in");
    http.addHeader("Content-Type", "application/json");
    // Todo 14 tells mains from battery.
    const std::string request = "{\"power\":\"mains\",\"showing\":" +
                                (showing ? std::to_string(*showing) : "null") +
                                ",\"firmware\":\"" + firmware + "\"}";
    const int status = http.POST(String(request.c_str()));
    if (status != HTTP_CODE_OK) {
        Serial.printf("The check-in failed: %d\n", status);
        return std::nullopt;
    }
    const auto json = receiveText();
    const auto reply = json ? check_in::parse(*json) : std::nullopt;
    if (!reply) {
        Serial.println("The check-in's reply is unusable");
        return std::nullopt;
    }
    Serial.printf("Checked in after %lu ms; the server has %u Photos\n", millis() - startedAt,
                  static_cast<unsigned>(reply->photos.size()));
    return reply;
}
}  // namespace

std::optional<check_in::Reply> checkIn(std::optional<PhotoId> showing, const std::string& firmware) {
    if (!connect(kCheckInMs)) return std::nullopt;
    return requestCheckIn(showing, firmware);
}

Download fetchCrop(PhotoId photo, canvas::Orientation orientation, File& file) {
    if (timeIsUp()) {
        Serial.println("No time left for more downloads");
        return Download::Stopped;
    }
    const bool landscape = orientation == canvas::Orientation::Landscape;
    startRequest("/api/frame/photos/" + std::to_string(photo) +
                 (landscape ? "/landscape" : "/portrait"));
    const int status = http.GET();
    if (status != HTTP_CODE_OK) {
        Serial.printf("No Crop of Photo %u: %d\n", static_cast<unsigned>(photo), status);
        // Below 0 there was no answer. After one, start afresh: its text may
        // still be on the way.
        http.end();
        plain.stop();
        encrypted.stop();
        return status < 0 ? Download::Stopped : Download::Skipped;
    }
    std::size_t got = 0;
    bool written = true;
    Body body([&](const std::uint8_t* bytes, std::size_t count) {
        got += count;
        if (got > crop_format::kBytes) return false;
        written = file.write(bytes, count) == count;
        return written;
    });
    const int received = http.writeToStream(&body);
    http.end();
    if (received >= 0 && got == crop_format::kBytes) return Download::Done;
    Serial.printf("Got %u bytes of a Crop of Photo %u%s\n", static_cast<unsigned>(got),
                  static_cast<unsigned>(photo), written ? "" : "; the flash took no more");
    // A whole answer of another length is this Photo's fault, not the connection's.
    const bool wrongLength = received >= 0 || got > crop_format::kBytes;
    return wrongLength ? Download::Skipped : Download::Stopped;
}

std::optional<firmware_update::Published> publishedFirmware() {
    if (!connect(kFirmwareMs)) return std::nullopt;
    startRequest("/api/frame/firmware");
    const int status = http.GET();
    if (status != HTTP_CODE_OK) {
        Serial.printf("No firmware to compare with: %d\n", status);  // 404: none published yet
        return std::nullopt;
    }
    const auto json = receiveText();
    const auto published = json ? firmware_update::parse(*json) : std::nullopt;
    if (!published) Serial.println("The answer about the firmware is unusable");
    return published;
}

bool fetchFirmware(const std::string& version, const Take& take) {
    startRequest("/api/frame/firmware/" + version);
    const int status = http.GET();
    if (status != HTTP_CODE_OK) {
        Serial.printf("No firmware: %d\n", status);
        return false;
    }
    Body body(take);
    const int received = http.writeToStream(&body);
    http.end();
    return received >= 0;
}

void disconnect() {
    if (WiFi.getMode() == WIFI_OFF) return;  // there were no settings
    http.end();
    plain.stop();
    encrypted.stop();
    if (isHotspotOn()) {
        // Waits for the end of the connection: isJoined() would still see it.
        WiFi.disconnect(/*wifioff=*/false, /*eraseap=*/true, /*timeoutLength=*/1000);
        return;
    }
    WiFi.disconnect(/*wifioff=*/true);
    WiFi.mode(WIFI_OFF);
}

WifiOutcome takeWifiOutcome() { return std::exchange(wifiOutcome, WifiOutcome::NotTried); }

void joinOnly() { connect(kCheckInMs); }

TryResult tryWifi(const setup_mode::Details& details) {
    startedAt = millis();
    disconnect();  // from whatever it may still be connected to
    if (join(details.name, details.password)) return TryResult::Joined;
    const TryResult result = setup_mode::tryResultFor(firstReason);
    disconnect();
    return result;
}

bool checkInOver(const setup_mode::Details& details, std::optional<PhotoId> showing,
                 const std::string& firmware) {
    startedAt = millis();
    allowedMs = kCheckInMs;
    current = settings::load();
    if (!current) return false;
    if (!isJoined() || details.name != WiFi.SSID().c_str()) {
        Serial.println("The new Wi-Fi is gone again");
        return false;
    }
    prepareRequests();
    return requestCheckIn(showing, firmware).has_value();
}

}  // namespace network
