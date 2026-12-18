#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "canvas.h"
#include "schedule.h"
#include "slideshow.h"

// What the Frame keeps in flash, so that it survives sleep and power loss.
namespace frame_state {

struct State {
    explicit State(std::uint32_t seed) : slideshow(seed) {}

    Slideshow slideshow;
    canvas::Orientation orientation = canvas::Orientation::Landscape;
    // The Photo the panel really shows, even if it was deleted since. Nothing
    // if none was ever drawn, or if the last redraw was cut short.
    std::optional<PhotoId> onPanel;
    // The last attempt to check in, and when the picture last changed, in Unix
    // seconds.
    std::int64_t lastCheck = 0;
    std::int64_t lastChange = 0;
    // As the server last sent them.
    schedule::Values schedule;
    std::string timezone = "CET-1CEST,M3.5.0,M10.5.0/3";
};

std::vector<std::uint8_t> save(const State& state);

// Nothing if the bytes are damaged or from another version.
std::optional<State> restore(const std::vector<std::uint8_t>& saved);

// What the Frame keeps about a stocked Photo, next to its Crops.
struct PhotoInfo {
    std::string version;  // as the server listed it before the download
    std::string from;
    std::string caption;
};

std::vector<std::uint8_t> save(const PhotoInfo& info);
std::optional<PhotoInfo> restorePhotoInfo(const std::vector<std::uint8_t>& saved);

}  // namespace frame_state
