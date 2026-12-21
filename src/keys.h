#pragma once
#include <cstdint>
#include <optional>
#include "button_press.h"

// The EE04's three keys and its LED, and waking from deep sleep on a key.
namespace keys {

// Sets up the keys and the LED. Returns the button that woke the Frame, or
// nothing if something else did (power-on, reset, the timer).
std::optional<button_press::Button> begin();

// Waits until the press is known: a short press or a hold.
button_press::Press waitForPress(button_press::Button button);

void setLed(bool on);

// For a Frame that stays awake. A key that is down when the watch starts doesn't
// count until it is pressed again. pollPress() lights the LED while a key is
// down; after a hold it goes out at once, and after a short press it stays on
// until the press has been carried out.
void startWatch();
std::optional<button_press::Pressed> pollPress();

// Deep sleep until a key is pressed, for this many seconds at most. Does not
// return; the Frame starts again in setup(). Waits first until the keys are
// released. With a jammed key it wakes every minute.
[[noreturn]] void sleepUntilPressed(std::int64_t seconds);

}  // namespace keys
