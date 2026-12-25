#pragma once
#include <cstdint>
#include <functional>
#include <vector>
#include "schedule.h"

// Mains or battery, and whether the battery is low. The voltage pin only sees the
// battery, never the USB power. But switching the hotspot on pulls the voltage
// down only when the battery has to supply it (measured values in SPECS.md).
namespace power_source {

// One look at the battery, in mV: several samples at rest and with the hotspot on.
struct Reading {
    std::vector<int> rest;
    std::vector<int> loaded;  // empty if the hotspot didn't start

    double restMv() const;
    double dropMv() const;  // how far the hotspot pulled the voltage down
    int spreadMv() const;   // between the highest and the lowest sample
};

// What the Frame remembers. Kept apart from its state, so that the state's format
// doesn't change because of it.
struct Record {
    schedule::Power power = schedule::Power::Mains;
    bool low = false;  // only on battery
    bool iconOnPanel = false;
    bool iconGivenUp = false;  // the Frame crashed on this low battery
};

std::vector<std::uint8_t> save(const Record& record);
// A new Record if the bytes are damaged or from another version.
Record restore(const std::vector<std::uint8_t>& saved);

// Judges by one reading, and takes another before it goes from mains to battery.
// A reading that is unclear leaves the last judgement as it is. The battery stays
// low until the mains are back, so one that recovers a little changes nothing.
void judge(Record& record, const std::function<Reading()>& read);

// The power came back or somebody pressed reset. The battery may be another one.
void onColdStart(Record& record);
// The Frame restarted after a crash. On a low battery the redraw may have been too
// much, so the icon isn't tried again.
void onCrash(Record& record);

// Whether the panel must be redrawn because the battery icon is missing or stale.
bool needsIconRedraw(const Record& record);
// The panel was redrawn, with the icon exactly if the battery is low.
void onDrawn(Record& record);

}  // namespace power_source
