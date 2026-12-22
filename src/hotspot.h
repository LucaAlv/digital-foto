#pragma once
#include <optional>
#include <string>
#include "setup_form.h"
#include "setup_mode.h"

// Setup Mode's hotspot with its web page. Every address leads to the page, so
// phones open it by themselves after joining. It runs in a task of its own and
// goes on answering while the panel redraws.
//
// Not WiFiManager, whose page stands still during a redraw and which keeps the
// details in the Wi-Fi driver's own storage; and not Espressif's provisioning,
// which needs an app on the phone.
namespace hotspot {

// Looks for networks first, which takes a few seconds. False if it didn't start.
bool start(const std::string& password);
// Leaves the station as it is.
void stop();

bool phoneConnected();
// Lists the networks in reach at this moment, unless that would disturb a phone.
void refreshNetworks();

// The details a visitor sent, once. Until setStatus() the page then says that
// they are being tried, and drops others.
std::optional<setup_mode::Details> takeSubmitted();
// Also works while the hotspot is off.
void setStatus(const setup_form::Status& status);

}  // namespace hotspot
