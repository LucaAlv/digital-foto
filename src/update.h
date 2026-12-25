#pragma once
#include <optional>
#include <string>
#include "firmware_update.h"
#include "schedule.h"
#include "slideshow.h"

// Firmware updates on the board. A new version starts on trial: if it restarts
// for whatever reason before keep(), the bootloader starts the old one again.
namespace update {

// SHA-256 of the running build's firmware.elf, in hex.
std::string runningVersion();

bool isOnTrial();

// Whether the version on trial works. mounted: whether the flash could be.
// power and showing go into its check-in.
bool passesTrial(bool mounted, schedule::Power power, std::optional<PhotoId> showing);
void keep();
// Restarts into the old version. Returns only if there is none.
void goBack();

// Looks for an update and installs it, unless the battery is low. True if the Frame
// must restart now.
bool look(firmware_update::Record& record, bool batteryLow);

}  // namespace update
