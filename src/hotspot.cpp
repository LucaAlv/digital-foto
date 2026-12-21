#include "hotspot.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace hotspot {

using setup_form::Status;

namespace {
constexpr const char* kPageAddress = "http://192.168.4.1/";
constexpr int kMostFormBytes = 1024;
constexpr std::uint32_t kStackBytes = 10 * 1024;
// The core's web server waits up to 10 s for each piece it sends to a phone that
// is gone. A task deleted meanwhile leaves lwIP a pointer to its stack.
constexpr std::uint32_t kStopMs = 30 * 1000;

// Shared with the task, which holds the mutex only while it copies.
std::mutex mutex;
setup_form::NetworkList list;
Status status;
std::optional<setup_mode::Details> submitted;
bool trying = false;

// Only the task uses these while it runs.
std::unique_ptr<WebServer> server;
std::unique_ptr<DNSServer> dns;

TaskHandle_t task = nullptr;
std::atomic<bool> stopping{false};
std::atomic<bool> running{false};

void send(int code, const setup_form::NetworkList& networks, const Status& what) {
    server->sendHeader("Cache-Control", "no-store");
    server->send(code, "text/html; charset=utf-8", setup_form::page(networks, what).c_str());
}

void sendPage() {
    setup_form::NetworkList networks;
    Status what;
    {
        const std::lock_guard<std::mutex> lock(mutex);
        networks = list;
        what = status;
    }
    send(200, networks, what);
}

void takeForm() {
    if (server->clientContentLength() > kMostFormBytes) {
        send(413, {}, {});
        return;
    }
    const auto field = [](const char* name) { return std::string(server->arg(name).c_str()); };
    const setup_form::Fields fields{field("list"), field("network"), field("other"),
                                    field("password")};
    {
        const std::lock_guard<std::mutex> lock(mutex);
        // A second tap on the button gets the same page as the first.
        if (!submitted && !trying) {
            setup_form::Submission sent = setup_form::read(list, fields);
            submitted = std::move(sent.details);
            if (sent.status) status = std::move(*sent.status);
        }
    }
    sendPage();
}

// Phones ask for some address of their maker to see whether there is internet,
// and open what they are sent to.
void sendToPage() {
    server->sendHeader("Location", kPageAddress);
    server->sendHeader("Cache-Control", "no-store");
    server->send(302, "text/plain", "");
}

void serve(void*) {
    server->on("/", HTTP_GET, sendPage);
    server->on("/", HTTP_POST, takeForm);
    server->onNotFound(sendToPage);
    server->begin();
    dns->start(53, "*", WiFi.softAPIP());
    while (!stopping) {
        server->handleClient();
        vTaskDelay(pdMS_TO_TICKS(2));  // the core's idle task needs its turn
    }
    dns->stop();
    server->stop();
    running = false;
    vTaskDelete(nullptr);
}

void scan() {
    const int count = WiFi.scanNetworks();
    if (count < 0) {
        Serial.println("Could not look for networks");
        return;
    }
    std::vector<setup_form::Scanned> found;
    for (int i = 0; i < count; ++i) {
        found.push_back({WiFi.SSID(i).c_str(), WiFi.encryptionType(i) == WIFI_AUTH_OPEN,
                         static_cast<int>(WiFi.RSSI(i))});
    }
    WiFi.scanDelete();
    const std::lock_guard<std::mutex> lock(mutex);
    list.networks = setup_form::networks(std::move(found));
    // A page from before a restart must not pass for one with this list.
    if (list.version == 0) list.version = esp_random();
    ++list.version;
}
}  // namespace

bool start(const std::string& password) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    // A station that keeps looking for its network moves the hotspot's channel.
    WiFi.setAutoReconnect(false);
    scan();
    if (!WiFi.softAP(setup_mode::kHotspotName, password.c_str(), /*channel=*/1,
                     /*ssid_hidden=*/0, /*max_connection=*/4, /*ftm_responder=*/false,
                     WIFI_AUTH_WPA2_PSK)) {
        Serial.println("The hotspot did not start");
        stop();
        return false;
    }
    server = std::make_unique<WebServer>(80);
    dns = std::make_unique<DNSServer>();
    stopping = false;
    running = true;
    // Core 0, as setup() and its long redraws run on core 1.
    if (xTaskCreatePinnedToCore(serve, "hotspot", kStackBytes, nullptr, /*priority=*/1, &task,
                                /*core=*/0) != pdPASS) {
        Serial.println("The hotspot's page did not start");
        running = false;
        task = nullptr;
        stop();
        return false;
    }
    Serial.printf("The hotspot %s is on, password %s\n", setup_mode::kHotspotName,
                  password.c_str());
    return true;
}

void stop() {
    if (task) {
        stopping = true;
        const std::uint32_t since = millis();
        while (running && millis() - since < kStopMs) delay(5);
        if (running) {
            Serial.println("The hotspot's page hangs; ending it");
            vTaskDelete(task);
            running = false;
        }
        task = nullptr;
    }
    server.reset();
    dns.reset();
    {
        const std::lock_guard<std::mutex> lock(mutex);
        submitted.reset();
    }
    WiFi.softAPdisconnect(/*wifioff=*/true);
    WiFi.setAutoReconnect(true);
    Serial.println("The hotspot is off");
}

bool phoneConnected() { return task && WiFi.softAPgetStationNum() > 0; }

void refreshNetworks() {
    if (task && !phoneConnected()) scan();
}

std::optional<setup_mode::Details> takeSubmitted() {
    const std::lock_guard<std::mutex> lock(mutex);
    if (submitted) trying = true;
    return std::exchange(submitted, std::nullopt);
}

void setStatus(const setup_form::Status& what) {
    const std::lock_guard<std::mutex> lock(mutex);
    status = what;
    trying = false;
}

}  // namespace hotspot
