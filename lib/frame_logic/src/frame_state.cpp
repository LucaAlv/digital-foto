#include "frame_state.h"
#include "saved_bytes.h"

namespace frame_state {

using canvas::Orientation;

namespace {
// Count these up when what save() writes changes.
constexpr std::uint32_t kStateVersion = 1;
constexpr std::uint32_t kPhotoInfoVersion = 1;
}  // namespace

std::vector<std::uint8_t> save(const State& state) {
    const std::vector<std::uint8_t> slideshow = state.slideshow.save();
    saved_bytes::Writer writer;
    writer.word(kStateVersion);
    writer.text(std::string(slideshow.begin(), slideshow.end()));
    writer.word(state.orientation == Orientation::Portrait ? 1 : 0);
    writer.word(state.onPanel ? 1 : 0);
    writer.word(state.onPanel.value_or(0));
    writer.number(state.lastCheck);
    writer.number(state.lastChange);
    writer.number(state.schedule.checkEveryOnMains);
    writer.number(state.schedule.checkEveryOnBattery);
    writer.number(state.schedule.changeEvery);
    writer.number(state.schedule.dayStart);
    writer.number(state.schedule.dayEnd);
    writer.text(state.timezone);
    return writer.finish();
}

std::optional<State> restore(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kStateVersion) return std::nullopt;
    const std::string slideshowBytes = reader->text();
    const auto slideshow = Slideshow::restore({slideshowBytes.begin(), slideshowBytes.end()});
    if (!slideshow) return std::nullopt;

    State state(/*seed=*/0);
    state.slideshow = *slideshow;
    state.orientation = reader->word() != 0 ? Orientation::Portrait : Orientation::Landscape;
    const bool drawn = reader->word() != 0;
    const PhotoId onPanel = reader->word();
    if (drawn) state.onPanel = onPanel;
    state.lastCheck = reader->number();
    state.lastChange = reader->number();
    state.schedule.checkEveryOnMains = reader->number();
    state.schedule.checkEveryOnBattery = reader->number();
    state.schedule.changeEvery = reader->number();
    state.schedule.dayStart = reader->number();
    state.schedule.dayEnd = reader->number();
    state.timezone = reader->text();
    if (!reader->readAll()) return std::nullopt;
    return state;
}

std::vector<std::uint8_t> save(const PhotoInfo& info) {
    saved_bytes::Writer writer;
    writer.word(kPhotoInfoVersion);
    writer.text(info.version);
    writer.text(info.from);
    writer.text(info.caption);
    return writer.finish();
}

std::optional<PhotoInfo> restorePhotoInfo(const std::vector<std::uint8_t>& saved) {
    auto reader = saved_bytes::Reader::open(saved);
    if (!reader || reader->word() != kPhotoInfoVersion) return std::nullopt;
    PhotoInfo info;
    info.version = reader->text();
    info.from = reader->text();
    info.caption = reader->text();
    if (!reader->readAll()) return std::nullopt;
    return info;
}

}  // namespace frame_state
