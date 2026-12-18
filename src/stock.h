#pragma once
#include <FS.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "canvas.h"
#include "frame_state.h"
#include "local_stock.h"

// The flash: the Local Stock in /photos and the Frame's state in /state.
// A Photo is the folder /photos/<id> with both Crops and its info. Any other
// folder there is left over from something that was interrupted.
namespace stock {

// Formats the flash if it is blank or unreadable. False if that fails too. Also
// finishes an add() that a power cut interrupted.
bool mount();

std::optional<frame_state::State> loadState();
bool saveState(const std::vector<std::uint8_t>& bytes);

// The complete Photos.
std::vector<local_stock::Photo> list();
std::optional<frame_state::PhotoInfo> info(PhotoId photo);
std::string cropPath(PhotoId photo, canvas::Orientation orientation);

// Deletes everything in flash that is neither the state nor a complete Photo.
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
