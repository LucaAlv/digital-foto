#include "stock.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <cstdlib>
#include "crop_format.h"

namespace stock {

using canvas::Orientation;

namespace {
const std::string kPhotos = "/photos";
constexpr const char* kState = "/state";
constexpr const char* kUpdate = "/update";
constexpr const char* kSetup = "/setup";
constexpr const char* kPower = "/power";

std::string folder(PhotoId photo) { return kPhotos + "/" + std::to_string(photo); }
std::string partFolder(PhotoId photo) { return folder(photo) + ".part"; }
std::string oldFolder(PhotoId photo) { return folder(photo) + ".old"; }

std::string cropIn(const std::string& folder, Orientation orientation) {
    return folder + (orientation == Orientation::Landscape ? "/landscape.bin" : "/portrait.bin");
}

std::vector<std::uint8_t> readFile(const std::string& path) {
    std::vector<std::uint8_t> bytes;
    if (!LittleFS.exists(path.c_str())) return bytes;
    File file = LittleFS.open(path.c_str(), "r");
    if (!file || file.isDirectory()) return bytes;
    bytes.resize(file.size());
    bytes.resize(file.read(bytes.data(), bytes.size()));
    return bytes;
}

bool writeFile(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    File file = LittleFS.open(path.c_str(), "w");
    if (!file) return false;
    const std::size_t written = file.write(bytes.data(), bytes.size());
    file.close();
    // What was still buffered is written on closing, so look at the file.
    return written == bytes.size() && readFile(path) == bytes;
}

// Renaming replaces the old file in one step, so a power cut leaves either the
// old one or the new one.
bool replaceFile(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    const std::string newPath = path + ".new";
    if (writeFile(newPath, bytes) && LittleFS.rename(newPath.c_str(), path.c_str())) return true;
    Serial.printf("Could not save %s\n", path.c_str());
    return false;
}

bool isWholeCrop(const std::string& path) {
    if (!LittleFS.exists(path.c_str())) return false;
    File file = LittleFS.open(path.c_str(), "r");
    return file && !file.isDirectory() && file.size() == crop_format::kBytes;
}

// The info in this folder. Nothing if the Photo in it isn't complete.
std::optional<frame_state::PhotoInfo> completePhoto(const std::string& folder) {
    if (!isWholeCrop(cropIn(folder, Orientation::Landscape)) ||
        !isWholeCrop(cropIn(folder, Orientation::Portrait))) {
        return std::nullopt;
    }
    return frame_state::restorePhotoInfo(readFile(folder + "/info"));
}

std::vector<std::string> namesIn(const std::string& path) {
    std::vector<std::string> names;
    if (!LittleFS.exists(path.c_str())) return names;
    File folder = LittleFS.open(path.c_str(), "r");
    if (!folder || !folder.isDirectory()) return names;
    while (File file = folder.openNextFile()) names.push_back(file.name());
    return names;
}

// A folder with everything in it, or a single file.
void removeAll(const std::string& path) {
    if (!LittleFS.exists(path.c_str())) return;
    for (const std::string& name : namesIn(path)) removeAll(path + "/" + name);
    if (!LittleFS.rmdir(path.c_str()) && !LittleFS.remove(path.c_str())) {
        Serial.printf("Could not delete %s\n", path.c_str());
    }
}

// The complete Photo in /photos/<name>.
std::optional<local_stock::Photo> stockedAs(const std::string& name) {
    const auto id = static_cast<PhotoId>(std::strtoul(name.c_str(), nullptr, 10));
    if (std::to_string(id) != name) return std::nullopt;  // "12.part"
    const auto info = completePhoto(folder(id));
    if (!info) return std::nullopt;
    return local_stock::Photo{id, info->version};
}

// If the power went between the two renames in add(), the Photo is in neither
// place, and tidy() would delete both versions.
void finishAdding() {
    for (const std::string& name : namesIn(kPhotos)) {
        const auto id = static_cast<PhotoId>(std::strtoul(name.c_str(), nullptr, 10));
        if (oldFolder(id) != kPhotos + "/" + name) continue;
        if (LittleFS.exists(folder(id).c_str()) || !completePhoto(partFolder(id))) continue;
        LittleFS.rename(partFolder(id).c_str(), folder(id).c_str());
    }
}
}  // namespace

bool mount(bool mayFormat) {
    if (!LittleFS.begin(/*formatOnFail=*/mayFormat)) return false;
    finishAdding();
    return true;
}

std::optional<frame_state::State> loadState() { return frame_state::restore(readFile(kState)); }

bool saveState(const std::vector<std::uint8_t>& bytes) { return replaceFile(kState, bytes); }
bool hasState() { return LittleFS.exists(kState); }

firmware_update::Record loadUpdateRecord() { return firmware_update::restore(readFile(kUpdate)); }
bool saveUpdateRecord(const std::vector<std::uint8_t>& bytes) { return replaceFile(kUpdate, bytes); }

setup_mode::Record loadSetupRecord() { return setup_mode::restore(readFile(kSetup)); }
bool saveSetupRecord(const std::vector<std::uint8_t>& bytes) { return replaceFile(kSetup, bytes); }

power_source::Record loadPowerRecord() { return power_source::restore(readFile(kPower)); }
bool savePowerRecord(const std::vector<std::uint8_t>& bytes) { return replaceFile(kPower, bytes); }

std::vector<local_stock::Photo> list() {
    std::vector<local_stock::Photo> photos;
    for (const std::string& name : namesIn(kPhotos)) {
        if (const auto photo = stockedAs(name)) photos.push_back(*photo);
    }
    return photos;
}

std::optional<frame_state::PhotoInfo> info(PhotoId photo) {
    return frame_state::restorePhotoInfo(readFile(folder(photo) + "/info"));
}

std::string cropPath(PhotoId photo, Orientation orientation) {
    return cropIn(folder(photo), orientation);
}

void tidy() {
    // 30 Photos leave no room for anything else, such as the sample Photos that
    // earlier firmware needed.
    for (const std::string& name : namesIn("/")) {
        const std::string path = "/" + name;
        if (path == kPhotos || path == kState || path == kUpdate || path == kSetup ||
            path == kPower) {
            continue;
        }
        Serial.printf("Deleting %s\n", path.c_str());
        removeAll(path);
    }
    LittleFS.mkdir(kPhotos.c_str());
    for (const std::string& name : namesIn(kPhotos)) {
        if (stockedAs(name)) continue;
        Serial.printf("Deleting the incomplete %s\n", name.c_str());
        removeAll(kPhotos + "/" + name);
    }
}

// The rename comes first: a half-deleted folder then doesn't look like a Photo.
void remove(PhotoId photo) {
    LittleFS.rename(folder(photo).c_str(), oldFolder(photo).c_str());
    removeAll(oldFolder(photo));
}

bool startPart(PhotoId photo) {
    removeAll(partFolder(photo));
    return LittleFS.mkdir(partFolder(photo).c_str());
}

File openPartCrop(PhotoId photo, Orientation orientation) {
    return LittleFS.open(cropIn(partFolder(photo), orientation).c_str(), "w");
}

bool finishPart(PhotoId photo, const frame_state::PhotoInfo& info) {
    return writeFile(partFolder(photo) + "/info", frame_state::save(info)) &&
           completePhoto(partFolder(photo)).has_value();
}

void dropPart(PhotoId photo) { removeAll(partFolder(photo)); }

bool add(PhotoId photo) {
    if (LittleFS.exists(folder(photo).c_str()) &&
        !LittleFS.rename(folder(photo).c_str(), oldFolder(photo).c_str())) {
        return false;
    }
    if (!LittleFS.rename(partFolder(photo).c_str(), folder(photo).c_str())) return false;
    removeAll(oldFolder(photo));
    return true;
}

}  // namespace stock
