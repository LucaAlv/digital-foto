#include "check_in.h"
#include <ArduinoJson.h>
#include "local_time.h"

namespace check_in {

namespace {
// Hands the text to ArduinoJson, which stops reading right after the object's
// last brace and would ignore anything that follows.
class TextReader {
public:
    explicit TextReader(const std::string& text) : text_(text) {}

    int read() { return next_ < text_.size() ? static_cast<unsigned char>(text_[next_++]) : -1; }

    std::size_t readBytes(char* buffer, std::size_t length) {
        const std::size_t count = text_.copy(buffer, length, next_);
        next_ += count;
        return count;
    }

    bool onlySpaceLeft() const { return text_.find_first_not_of(" \t\r\n", next_) == std::string::npos; }

private:
    const std::string& text_;
    std::size_t next_ = 0;
};

// Each read* returns false if the value is missing or makes no sense.

bool readText(JsonVariantConst value, std::string& text) {
    if (!value.is<const char*>()) return false;
    text = value.as<std::string>();
    return true;
}

bool readMinutes(JsonVariantConst value, std::int32_t atLeast, schedule::Seconds& seconds) {
    if (!value.is<std::int32_t>() || value.as<std::int32_t>() < atLeast) return false;
    seconds = schedule::Seconds(value.as<std::int32_t>()) * 60;
    return true;
}

// "22:00" as seconds after midnight.
bool readTimeOfDay(JsonVariantConst value, schedule::Seconds& seconds) {
    std::string text;
    if (!readText(value, text) || text.size() != 5 || text[2] != ':') return false;
    for (int i : {0, 1, 3, 4}) {
        if (text[i] < '0' || text[i] > '9') return false;
    }
    const int hours = (text[0] - '0') * 10 + (text[1] - '0');
    const int minutes = (text[3] - '0') * 10 + (text[4] - '0');
    if (hours > 23 || minutes > 59) return false;
    seconds = hours * 3600 + minutes * 60;
    return true;
}

bool readPhotos(JsonVariantConst value, std::vector<Photo>& photos) {
    if (!value.is<JsonArrayConst>()) return false;
    PhotoId newest = 0;
    for (JsonVariantConst entry : value.as<JsonArrayConst>()) {
        Photo photo;
        if (!entry["id"].is<PhotoId>()) return false;
        photo.id = entry["id"].as<PhotoId>();
        if (photo.id <= newest) return false;
        newest = photo.id;
        if (!readText(entry["from"], photo.from)) return false;
        if (!readText(entry["caption"], photo.caption)) return false;
        if (!readText(entry["version"], photo.version)) return false;
        photos.push_back(photo);
    }
    return true;
}

bool readSchedule(JsonVariantConst value, schedule::Values& values) {
    JsonVariantConst mains = value["mains"];
    JsonVariantConst quietHours = value["quietHours"];
    if (!readMinutes(mains["checkEveryMinutes"], 1, values.checkEveryOnMains) ||
        !readMinutes(value["battery"]["checkEveryMinutes"], 1, values.checkEveryOnBattery) ||
        !readMinutes(mains["slideshowEveryMinutes"], 0, values.changeEvery) ||
        !readTimeOfDay(quietHours["to"], values.dayStart) ||
        !readTimeOfDay(quietHours["from"], values.dayEnd)) {
        return false;
    }
    if (values.dayEnd == 0) values.dayEnd = 24 * 3600;  // the day lasts until midnight
    return values.dayStart < values.dayEnd;  // planWake needs a night that doesn't start after midnight
}
}  // namespace

std::string request(schedule::Power power, std::optional<PhotoId> showing,
                    const std::string& firmware) {
    return std::string("{\"power\":\"") +
           (power == schedule::Power::Mains ? "mains" : "battery") +
           "\",\"showing\":" + (showing ? std::to_string(*showing) : "null") +
           ",\"firmware\":\"" + firmware + "\"}";
}

std::optional<Reply> parse(const std::string& json) {
    JsonDocument doc;
    TextReader reader(json);
    if (deserializeJson(doc, reader) || !reader.onlySpaceLeft()) return std::nullopt;

    Reply reply;
    if (!readPhotos(doc["photos"], reply.photos)) return std::nullopt;
    if (!readSchedule(doc["schedule"], reply.schedule)) return std::nullopt;
    if (!readText(doc["schedule"]["timezone"], reply.timezone) ||
        !local_time::isUsable(reply.timezone)) {
        return std::nullopt;
    }
    if (!doc["time"].is<std::int64_t>()) return std::nullopt;
    reply.time = doc["time"].as<std::int64_t>();
    if (reply.time <= 0 || reply.time >= local_time::kEnd) return std::nullopt;
    return reply;
}

}  // namespace check_in
