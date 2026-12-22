#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "setup_mode.h"

// The German web page of Setup Mode, where a visitor enters new Wi-Fi details,
// and what the Frame makes of the form they send.
namespace setup_form {

struct Network {
    std::string name;
    bool open = false;  // needs no password
};

struct Scanned {
    std::string name;
    bool open;
    int signal;  // in dBm, so larger is stronger
};

// The networks to choose from, the strongest first. Hidden ones are left out.
std::vector<Network> networks(std::vector<Scanned> scan);

// The networks as the page lists them. The version changes with every scan, as
// the form sends back only a position in the list: a name needn't be UTF-8, and
// a browser would change it.
struct NetworkList {
    std::uint32_t version = 0;
    std::vector<Network> networks;
};

// The form as the browser sends it.
struct Fields {
    std::string list;     // the version of the list
    std::string network;  // the position in it, or "other"
    std::string other;    // the typed name
    std::string password;
};

// The network the visitor wants: empty if they named none, and nothing if they
// chose from a list that has changed since.
std::optional<std::string> chosenName(const NetworkList& list, const Fields& fields);

// The German error, or nothing if these can be the details of a network.
std::optional<std::string> validate(const std::string& name, const std::string& password);

// What the page says above the form.
struct Status {
    enum class Kind {
        None,
        Invalid,  // error says why
        Trying,
        WrongPassword,
        NotFound,
        Failed,
        NoServer,  // the Wi-Fi works, but the server doesn't answer
        NotSaved,
    };
    Kind kind = Kind::None;
    std::string name;  // the network it is about
    std::string error;
};

// What becomes of a form: details to try, and the new status for the visitor. No
// status if the form chose from an older list: the last one then stays.
struct Submission {
    std::optional<setup_mode::Details> details;
    std::optional<Status> status;
};
Submission read(const NetworkList& list, const Fields& fields);

// The text as it may stand in HTML, also inside a quoted attribute.
std::string escapeHtml(const std::string& text);

// The whole page: it needs no script and nothing from elsewhere, as the phone
// has no internet on the hotspot. Never contains a password.
std::string page(const NetworkList& list, const Status& status);

}  // namespace setup_form
