#include "network.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include "crop_format.h"
#include "settings.h"

// The root certificates that come with the core.
extern const std::uint8_t kRootCertsStart[] asm("_binary_x509_crt_bundle_start");
extern const std::uint8_t kRootCertsEnd[] asm("_binary_x509_crt_bundle_end");

namespace network {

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

bool connectWifi() {
    // Still connected from the last request. The status alone can be out of date
    // just after disconnect().
    if (WiFi.getMode() == WIFI_STA && WiFi.status() == WL_CONNECTED) return true;
    WiFi.persistent(false);  // the settings stay where flash_settings.py put them
    WiFi.mode(WIFI_STA);
    WiFi.begin(current->wifiName.c_str(), current->wifiPassword.c_str());
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - startedAt >= kWifiMs) return false;
        delay(50);
    }
    return true;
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

// Everything until disconnect() has to fit in this time.
bool connect(std::uint32_t ms) {
    startedAt = millis();
    allowedMs = ms;
    current = settings::load();
    if (!current) {
        Serial.println("No settings; run `python3 tools/flash_settings.py`. Staying offline");
        return false;
    }
    if (!connectWifi()) {
        Serial.println("No Wi-Fi");
        return false;
    }
    encrypted.setHandshakeTimeout(kHandshakeSeconds);
    http.setConnectTimeout(kConnectMs);
    http.setTimeout(kAnswerMs);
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
}  // namespace

std::optional<check_in::Reply> checkIn(std::optional<PhotoId> showing, const std::string& firmware) {
    if (!connect(kCheckInMs)) return std::nullopt;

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
    WiFi.disconnect(/*wifioff=*/true);
    WiFi.mode(WIFI_OFF);
}

}  // namespace network
