#include "setup_form.h"
#include <algorithm>

namespace setup_form {

namespace {
constexpr std::size_t kMostNetworks = 15;
constexpr const char* kOther = "other";

const Network* find(const std::vector<Network>& networks, const std::string& name) {
    const auto found = std::find_if(networks.begin(), networks.end(),
                                    [&](const Network& network) { return network.name == name; });
    return found == networks.end() ? nullptr : &*found;
}

// The Upload Page's colours and shapes (backend/public/css/page.css).
constexpr const char* kHead = R"(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Bilderrahmen: WLAN einrichten</title>
<style>
:root {
  --paper: #eef0f2; --card: #fff; --ink: #1d2125; --muted: #5b636b;
  --line: #d9dde2; --edge: #828b94; --accent: #c62828; --problem: #b3261e;
  color-scheme: light; accent-color: var(--accent); caret-color: var(--accent);
  -webkit-text-size-adjust: 100%;
}
* { box-sizing: border-box; }
body {
  margin: 0; background: var(--paper); color: var(--ink);
  font: 18px/1.45 system-ui, -apple-system, "Segoe UI", sans-serif;
  -webkit-tap-highlight-color: transparent;
}
main { max-width: 34rem; margin: 0 auto; padding: 24px 20px 40px; }
h1 { margin: 0 0 20px; font-size: 1.6rem; line-height: 1.2; letter-spacing: -0.01em; text-wrap: balance; }
.status {
  margin: 0 0 24px; padding: 14px 16px; border: 1.5px solid var(--edge); border-radius: 14px;
  background: var(--card); overflow-wrap: anywhere;
}
.problem { border-color: var(--problem); background: #fdf0ef; color: #8c1d18; font-weight: 600; }
fieldset { min-width: 0; margin: 0 0 28px; padding: 0; border: 0; }
legend, .field { padding: 0; font-weight: 600; }
.list { margin: 8px 0 10px; border: 1px solid var(--line); border-radius: 14px; background: var(--card); overflow: hidden; }
.row { display: flex; flex-wrap: wrap; align-items: center; gap: 2px 12px; min-height: 52px; padding: 11px 16px; cursor: pointer; }
.row + .row, .none + .row { border-top: 1px solid var(--line); }
.row:has(input:checked) { background: #f1f4f7; }
.row span { flex: 1; min-width: 0; overflow-wrap: anywhere; }
.row small { display: block; color: var(--muted); font-size: 16px; }
.none { margin: 0; padding: 14px 16px; }
.hint { margin: 0; color: var(--muted); font-size: 16px; }
input[type=radio] { flex: none; width: 24px; height: 24px; margin: 0; }
input[type=text] {
  display: block; width: 100%; min-height: 50px; padding: 11px 14px; font: inherit; color: inherit;
  border: 1.5px solid var(--edge); border-radius: 10px; background: var(--card);
}
.row input[type=text] { margin: 8px 0 5px; }
.field input { margin-top: 8px; font-weight: 400; }
button {
  width: 100%; min-height: 54px; margin-top: 24px; padding: 0 22px; border: 0; border-radius: 999px;
  background: var(--accent); color: #fff; font: inherit; font-weight: 600; cursor: pointer; touch-action: manipulation;
}
button:active { background: #a31f1f; }
input:focus-visible, button:focus-visible { outline: 3px solid var(--ink); outline-offset: 2px; }
.list :focus-visible { outline-offset: 1px; }
</style>
</head>
<body>
<main>
<h1>Bilderrahmen: WLAN einrichten</h1>
)";

// For every text field: a phone must not change what the visitor types.
constexpr const char* kAsTyped =
    R"( autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false")";

std::string radio(const std::string& value, bool checked) {
    return "<input type=\"radio\" name=\"network\" value=\"" + value + "\"" +
           (checked ? " checked" : "") + ">";
}

std::string statusText(const Status& status) {
    const std::string name = "„" + escapeHtml(status.name) + "“";
    switch (status.kind) {
        case Status::Kind::None:
            return "";
        case Status::Kind::Invalid:
            return escapeHtml(status.error);
        case Status::Kind::Trying:
            return "Der Rahmen probiert jetzt " + name +
                   ". Das dauert bis zu einer Minute. Dein Handy verliert dabei die Verbindung "
                   "zum Rahmen, das ist normal. Klappt es, flackert der Rahmen und der rote "
                   "Hinweis verschwindet: fertig. Ist der Hinweis nach zwei Minuten noch da, "
                   "verbinde dich wieder mit „" + setup_mode::kHotspotName +
                   "“. Diese Seite sagt dir dann, was nicht geklappt hat.";
        case Status::Kind::WrongPassword:
            return "Das Passwort für " + name + " hat nicht gepasst. Prüf es und versuch es nochmal.";
        case Status::Kind::NotFound:
            return name + " wurde nicht gefunden. Ist der Router an und in der Nähe?";
        case Status::Kind::Failed:
            return "Die Verbindung mit " + name + " hat nicht geklappt. Versuch es nochmal.";
        case Status::Kind::NoServer:
            return "Mit " + name +
                   " verbunden, aber der Bilder-Server antwortet nicht. Die alten WLAN-Daten "
                   "bleiben. Versuch es später nochmal oder ruf Luca an.";
        case Status::Kind::NotSaved:
            return "Die neuen WLAN-Daten konnten nicht gespeichert werden. Versuch es nochmal.";
    }
    return "";
}
}  // namespace

std::vector<Network> networks(std::vector<Scanned> scan) {
    std::stable_sort(scan.begin(), scan.end(),
                     [](const Scanned& a, const Scanned& b) { return a.signal > b.signal; });
    std::vector<Network> networks;
    for (const Scanned& scanned : scan) {
        if (networks.size() == kMostNetworks) break;
        if (scanned.name.empty() || find(networks, scanned.name)) continue;
        networks.push_back({scanned.name, scanned.open});
    }
    return networks;
}

std::optional<std::string> chosenName(const NetworkList& list, const Fields& fields) {
    if (fields.network.empty() || fields.network == kOther) return fields.other;
    if (fields.list != std::to_string(list.version)) return std::nullopt;
    for (std::size_t i = 0; i < list.networks.size(); ++i) {
        if (fields.network == std::to_string(i)) return list.networks[i].name;
    }
    return std::nullopt;
}

std::optional<std::string> validate(const std::string& name, const std::string& password) {
    if (name.empty()) return "Bitte wähl ein WLAN oder trag seinen Namen ein.";
    if (name.size() > 32) return "Der Name ist zu lang.";
    const bool isAscii = std::all_of(password.begin(), password.end(),
                                     [](char c) { return c >= ' ' && c <= '~'; });
    if (!isAscii) return "Das Passwort darf keine Umlaute oder ß enthalten.";
    const bool isKey = password.size() == 64 && password.find_first_not_of("0123456789abcdefABCDEF") ==
                                                    std::string::npos;
    const bool fits = password.empty() || (password.size() >= 8 && password.size() <= 63) || isKey;
    if (!fits) return "Das Passwort muss 8 bis 63 Zeichen lang sein.";
    return std::nullopt;
}

Submission read(const NetworkList& list, const Fields& fields) {
    const auto name = chosenName(list, fields);
    if (!name) return {};
    const Network* listed = find(list.networks, *name);
    const setup_mode::Details details{*name, listed && listed->open ? "" : fields.password};
    if (const auto error = validate(details.name, details.password)) {
        return {std::nullopt, Status{Status::Kind::Invalid, *name, *error}};
    }
    return {details, Status{Status::Kind::Trying, *name, ""}};
}

std::string escapeHtml(const std::string& text) {
    std::string escaped;
    for (const char c : text) {
        switch (c) {
            case '&': escaped += "&amp;"; break;
            case '<': escaped += "&lt;"; break;
            case '>': escaped += "&gt;"; break;
            case '"': escaped += "&quot;"; break;
            case '\'': escaped += "&#39;"; break;
            default: escaped += c;
        }
    }
    return escaped;
}

std::string page(const NetworkList& list, const Status& status) {
    // Only a form that is sent back for a mistake keeps what the visitor chose.
    const std::string kept = status.kind == Status::Kind::Invalid ? status.name : "";
    const bool typed = !kept.empty() && !find(list.networks, kept);

    std::string html = kHead;
    if (status.kind != Status::Kind::None) {
        const bool trying = status.kind == Status::Kind::Trying;
        html += std::string("<p class=\"") + (trying ? "status" : "status problem") +
                "\" role=\"status\">" + statusText(status) + "</p>\n";
    }
    html += "<form method=\"post\" action=\"/\">\n<input type=\"hidden\" name=\"list\" value=\"" +
            std::to_string(list.version) +
            "\">\n<fieldset>\n<legend>Welches WLAN?</legend>\n<div class=\"list\">\n";
    if (list.networks.empty()) {
        html += "<p class=\"none\">Keine WLANs gefunden. Trag den Namen unten ein.</p>\n";
    }
    for (std::size_t i = 0; i < list.networks.size(); ++i) {
        const Network& network = list.networks[i];
        html += "<label class=\"row\">" +
                radio(std::to_string(i), !kept.empty() && network.name == kept) + "<span>" +
                escapeHtml(network.name) + (network.open ? "<small>(ohne Passwort)</small>" : "") +
                "</span></label>\n";
    }
    html += "<label class=\"row\">" + radio(kOther, typed) +
            "<span id=\"other\">Anderes WLAN:</span><input type=\"text\" name=\"other\" "
            "aria-labelledby=\"other\"" + kAsTyped +
            (typed ? " value=\"" + escapeHtml(kept) + "\"" : "") + "></label>\n</div>\n" +
            "<p class=\"hint\">Dein WLAN fehlt? Trag es unten ein. Der Rahmen kann nur "
            "2,4-GHz-WLAN.</p>\n</fieldset>\n"
            "<label class=\"field\">WLAN-Passwort (steht oft auf dem Router)"
            "<input type=\"text\" name=\"password\"" + kAsTyped + " enterkeyhint=\"go\"></label>\n" +
            "<button>Verbinden</button>\n</form>\n</main>\n</body>\n</html>\n";
    return html;
}

}  // namespace setup_form
