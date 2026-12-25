#pragma once
#include <FS.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "canvas.h"
#include "firmware_update.h"
#include "frame_state.h"
#include "local_stock.h"
#include "power_source.h"
#include "setup_mode.h"

// The flash: the Local Stock in /photos, the Frame's state in /state, and what it
// remembers about firmware updates in /update, about Setup Mode in /setup and about
// its battery in /power.
// A Photo is the folder /photos/<id> with both Crops and its info. Any other
// folder there is left over from something that was interrupted.
namespace stock {

// False if the flash is blank or unreadable, unless it may be formatted and that
// works. Also finishes an add() that a power cut interrupted.
bool mount(bool mayFormat);

std::optional<frame_state::State> loadState();
bool saveState(const std::vector<std::uint8_t>& bytes);
bool hasState();  // also if it can't be read

firmware_update::Record loadUpdateRecord();
bool saveUpdateRecord(const std::vector<std::uint8_t>& bytes);

setup_mode::Record loadSetupRecord();
bool saveSetupRecord(const std::vector<std::uint8_t>& bytes);

power_source::Record loadPowerRecord();
bool savePowerRecord(const std::vector<std::uint8_t>& bytes);

// The complete Photos.
std::vector<local_stock::Photo> list();
std::optional<frame_state::PhotoInfo> info(PhotoId photo);
std::string cropPath(PhotoId photo, canvas::Orientation orientation);

// Deletes everything in flash that is neither of those nor a complete Photo.
void tidy();
void remove(PhotoId photo);

// A download goes into a folder of its own. finishPart() tells whether it is
// complete, and add() then moves it into the stock, in place of an older one.
bool startPart(PhotoId photo);
File openPartCrop(PhotoId photo, canvas::Orientation orientation);
bool finishPart(PhotoId photo, const frame_state::PhotoInfo& info);
void dropPart(PhotoId photo);
bool add(PhotoId photo);

}  // namespace stock
