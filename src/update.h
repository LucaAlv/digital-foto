#pragma once
#include <optional>
#include <string>
#include "firmware_update.h"
#include "slideshow.h"

// Firmware updates on the board. A new version starts on trial: if it restarts
// for whatever reason before keep(), the bootloader starts the old one again.
namespace update {

// SHA-256 of the running build's firmware.elf, in hex.
std::string runningVersion();

bool isOnTrial();

// Whether the version on trial works. mounted: whether the flash could be.
bool passesTrial(bool mounted, std::optional<PhotoId> showing);
void keep();
// Restarts into the old version. Returns only if there is none.
void goBack();

// Looks for an update and installs it. True if the Frame must restart now.
bool look(firmware_update::Record& record);

}  // namespace update
