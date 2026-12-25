#pragma once
#include "power_source.h"

// The battery's voltage, on the EE04's own divider.
namespace battery {

// At rest, with a hotspot on, and at rest again: about 3 s. Setup Mode's hotspot
// must be off. Leaves the Wi-Fi off, too. The thresholds in
// power_source are measured with exactly this load, so change neither alone.
power_source::Reading read();

}  // namespace battery
