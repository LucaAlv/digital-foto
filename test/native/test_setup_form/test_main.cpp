#include <unity.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#include "setup_form.h"

using setup_form::Fields;
using setup_form::Network;
using setup_form::NetworkList;
using setup_form::Status;

void setUp() {}
void tearDown() {}

// --- The networks to choose from ---

void test_the_strongest_networks_come_first_each_once_and_without_hidden_ones() {
    const auto networks = setup_form::networks({{"Weit weg", false, -80},
                                                {"", false, -20},
                                                {"Zuhause", false, -70},
                                                {"Gast", true, -50},
                                                {"Zuhause", false, -40}});

    TEST_ASSERT_EQUAL_UINT32(3, networks.size());
    TEST_ASSERT_EQUAL_STRING("Zuhause", networks[0].name.c_str());
    TEST_ASSERT_FALSE(networks[0].open);
    TEST_ASSERT_EQUAL_STRING("Gast", networks[1].name.c_str());
    TEST_ASSERT_TRUE(networks[1].open);
    TEST_ASSERT_EQUAL_STRING("Weit weg", networks[2].name.c_str());
}

void test_at_most_15_networks_are_listed() {
    std::vector<setup_form::Scanned> scan;
    for (int i = 0; i < 40; ++i) scan.push_back({"Netz " + std::to_string(i), false, -90 + i});

    const auto networks = setup_form::networks(scan);

    TEST_ASSERT_EQUAL_UINT32(15, networks.size());
    TEST_ASSERT_EQUAL_STRING("Netz 39", networks[0].name.c_str());
}

// --- Which one the visitor chose ---

static const std::string kNotUtf8 = "Caf\xE9";
static const NetworkList kList{7, {{"Zuhause", false}, {kNotUtf8, false}, {"Gast", true}}};

static Fields fields(const std::string& network, const std::string& other = "",
                     const std::string& password = "", const std::string& list = "7") {
    return {list, network, other, password};
}

static void assertChosen(const std::string& expected, const Fields& sent) {
    const auto name = setup_form::chosenName(kList, sent);
    TEST_ASSERT_TRUE(name.has_value());
    TEST_ASSERT_TRUE(*name == expected);
}

void test_a_chosen_network_comes_back_byte_for_byte() {
    assertChosen("Zuhause", fields("0"));
    assertChosen(kNotUtf8, fields("1"));
}

void test_the_other_name_counts_only_if_chosen_or_if_nothing_is() {
    assertChosen("Versteckt", fields("other", "Versteckt"));
    assertChosen("Versteckt", fields("", "Versteckt"));
    assertChosen("Zuhause", fields("0", "Versteckt"));
    assertChosen("", fields("", ""));
}

void test_a_choice_from_an_older_list_gives_nothing() {
    TEST_ASSERT_FALSE(setup_form::chosenName(kList, fields("0", "", "", "6")).has_value());
    TEST_ASSERT_FALSE(setup_form::chosenName(kList, fields("0", "", "", "")).has_value());
    // A typed name doesn't depend on the list.
    TEST_ASSERT_TRUE(setup_form::chosenName(kList, fields("other", "X", "", "6")).has_value());
}

void test_a_choice_that_is_not_in_the_list_gives_nothing() {
    for (const char* network : {"3", "-1", "0x1", "1 ", "99999999999999999999", "Zuhause"}) {
        TEST_ASSERT_FALSE(setup_form::chosenName(kList, fields(network)).has_value());
    }
}

// --- What a network name and a password may be ---

static void assertError(const char* expected, const std::string& name,
                        const std::string& password) {
    const auto error = setup_form::validate(name, password);
    TEST_ASSERT_TRUE_MESSAGE(error.has_value(), expected);
    TEST_ASSERT_EQUAL_STRING(expected, error->c_str());
}

void test_names_and_passwords_the_wifi_cannot_have_are_refused() {
    constexpr const char* kLength = "Das Passwort muss 8 bis 63 Zeichen lang sein.";
    assertError("Bitte wähl ein WLAN oder trag seinen Namen ein.", "", "geheim123");
    assertError("Der Name ist zu lang.", std::string(33, 'a'), "geheim123");
    assertError(kLength, "Zuhause", "1234567");
    assertError(kLength, "Zuhause", std::string(64, 'g'));
    assertError(kLength, "Zuhause", std::string(65, 'a'));
    assertError("Das Passwort darf keine Umlaute oder ß enthalten.", "Zuhause", "geheimnisträger");
}

void test_everything_else_is_accepted() {
    TEST_ASSERT_FALSE(setup_form::validate("Zuhause", "12345678").has_value());
    TEST_ASSERT_FALSE(setup_form::validate("Zuhause", "a & b = c + d % e # f").has_value());
    TEST_ASSERT_FALSE(setup_form::validate("Zuhause", std::string(63, 'g')).has_value());
    TEST_ASSERT_FALSE(setup_form::validate("Zuhause", std::string(64, 'F')).has_value());
    TEST_ASSERT_FALSE(setup_form::validate("Gast", "").has_value());
    TEST_ASSERT_FALSE(setup_form::validate(std::string(32, 'a'), "").has_value());
}

// --- What becomes of a form that was sent ---

void test_a_good_form_gives_the_details_to_try() {
    const auto sent = setup_form::read(kList, fields("0", "", "geheim123"));

    TEST_ASSERT_TRUE(sent.details.has_value());
    TEST_ASSERT_EQUAL_STRING("Zuhause", sent.details->name.c_str());
    TEST_ASSERT_EQUAL_STRING("geheim123", sent.details->password.c_str());
    TEST_ASSERT_TRUE(sent.status->kind == Status::Kind::Trying);
    TEST_ASSERT_EQUAL_STRING("Zuhause", sent.status->name.c_str());
}

void test_a_password_for_an_open_network_is_ignored() {
    const auto sent = setup_form::read(kList, fields("2", "", "kurz"));

    TEST_ASSERT_TRUE(sent.details.has_value());
    TEST_ASSERT_EQUAL_STRING("", sent.details->password.c_str());
}

void test_a_bad_form_gives_the_error_and_the_name() {
    const auto sent = setup_form::read(kList, fields("other", "Versteckt", "kurz"));

    TEST_ASSERT_FALSE(sent.details.has_value());
    TEST_ASSERT_TRUE(sent.status->kind == Status::Kind::Invalid);
    TEST_ASSERT_EQUAL_STRING("Versteckt", sent.status->name.c_str());
    TEST_ASSERT_EQUAL_STRING("Das Passwort muss 8 bis 63 Zeichen lang sein.",
                             sent.status->error.c_str());
}

// The list also changes when the hotspot comes back after a try. The visitor may
// not have seen yet what became of it.
void test_a_form_with_an_older_list_leaves_the_status_as_it_is() {
    const auto sent = setup_form::read(kList, fields("0", "", "geheim123", "6"));

    TEST_ASSERT_FALSE(sent.details.has_value());
    TEST_ASSERT_FALSE(sent.status.has_value());
}

// --- The page ---

static bool has(const std::string& page, const std::string& text) {
    return page.find(text) != std::string::npos;
}

static int count(const std::string& page, const std::string& text) {
    int found = 0;
    for (auto at = page.find(text); at != std::string::npos; at = page.find(text, at + 1)) ++found;
    return found;
}

static Status about(Status::Kind kind, const std::string& name = "Zuhause",
                    const std::string& error = "") {
    return {kind, name, error};
}

static const std::vector<Status::Kind> kKindsWithAName = {
    Status::Kind::Invalid, Status::Kind::Trying,   Status::Kind::WrongPassword,
    Status::Kind::NotFound, Status::Kind::Failed, Status::Kind::NoServer,
    Status::Kind::NotSaved};

void test_the_page_is_german_utf8_and_made_for_phones() {
    const std::string page = setup_form::page(kList, {});

    TEST_ASSERT_EQUAL_UINT32(0, page.find("<!DOCTYPE html>"));
    TEST_ASSERT_TRUE(has(page, "<html lang=\"de\">"));
    TEST_ASSERT_TRUE(has(page, "<meta charset=\"utf-8\">"));
    TEST_ASSERT_TRUE(has(page, "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"));
    TEST_ASSERT_TRUE(has(page, "Bilderrahmen: WLAN einrichten"));
    TEST_ASSERT_TRUE(has(page, "Welches WLAN?"));
    TEST_ASSERT_TRUE(has(page, "WLAN-Passwort (steht oft auf dem Router)"));
    TEST_ASSERT_TRUE(has(page, ">Verbinden</button>"));
}

void test_the_page_needs_nothing_from_elsewhere() {
    const std::string page = setup_form::page(kList, {});
    for (const char* foreign : {"<script", "src=", "<link", "@import", "url(", "http"}) {
        TEST_ASSERT_FALSE_MESSAGE(has(page, foreign), foreign);
    }
}

void test_the_page_goes_from_the_heading_to_the_button() {
    const std::string page = setup_form::page(kList, about(Status::Kind::Failed));
    std::size_t last = 0;
    for (const char* part : {"</h1>", "hat nicht geklappt", "<fieldset", "Zuhause</",
                             "Anderes WLAN:", "2,4-GHz-WLAN", "</fieldset>", "WLAN-Passwort",
                             "Verbinden</button>"}) {
        const std::size_t at = page.find(part, last);
        TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, part);
        last = at;
    }
}

void test_every_network_is_a_choice_inside_its_label() {
    const std::string page = setup_form::page(kList, {});

    TEST_ASSERT_EQUAL_INT(4, count(page, "type=\"radio\""));  // and "Anderes WLAN"
    std::size_t at = 0;
    while ((at = page.find("type=\"radio\"", at + 1)) != std::string::npos) {
        TEST_ASSERT_TRUE(page.rfind("<label", at) > page.rfind("</label>", at) ||
                         page.rfind("</label>", at) == std::string::npos);
    }
    TEST_ASSERT_TRUE(has(page, "name=\"network\" value=\"0\""));
    TEST_ASSERT_TRUE(has(page, "name=\"network\" value=\"2\""));
    TEST_ASSERT_TRUE(has(page, "name=\"network\" value=\"other\""));
    TEST_ASSERT_TRUE(has(page, "name=\"list\" value=\"7\""));
    TEST_ASSERT_FALSE(has(page, " checked"));
}

// The names hotspot.cpp reads. A password under another name would arrive empty
// and look like an open network.
void test_the_form_sends_what_the_frame_reads() {
    const std::string page = setup_form::page(kList, {});
    TEST_ASSERT_TRUE(has(page, "<form method=\"post\" action=\"/\">"));
    TEST_ASSERT_TRUE(has(page, "type=\"text\" name=\"other\""));
    TEST_ASSERT_TRUE(has(page, "type=\"text\" name=\"password\""));
}

void test_only_open_networks_say_that_they_need_no_password() {
    const std::string page = setup_form::page(kList, {});
    TEST_ASSERT_EQUAL_INT(1, count(page, "(ohne Passwort)"));
    TEST_ASSERT_TRUE(page.find("(ohne Passwort)") > page.find("Gast"));
}

void test_an_empty_list_says_what_to_do() {
    constexpr const char* kNone = "Keine WLANs gefunden. Trag den Namen unten ein.";
    constexpr const char* kHint =
        "Dein WLAN fehlt? Trag es unten ein. Der Rahmen kann nur 2,4-GHz-WLAN.";

    TEST_ASSERT_TRUE(has(setup_form::page({}, {}), kNone));
    TEST_ASSERT_TRUE(has(setup_form::page({}, {}), kHint));
    TEST_ASSERT_FALSE(has(setup_form::page(kList, {}), kNone));
    TEST_ASSERT_TRUE(has(setup_form::page(kList, {}), kHint));
}

void test_phones_leave_what_is_typed_alone() {
    const std::string page = setup_form::page(kList, {});
    TEST_ASSERT_EQUAL_INT(2, count(page, "type=\"text\""));
    TEST_ASSERT_EQUAL_INT(
        2, count(page, "autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\""));
}

void test_every_status_has_its_own_text() {
    const auto page = [](Status::Kind kind) { return setup_form::page(kList, about(kind)); };

    TEST_ASSERT_TRUE(has(page(Status::Kind::Trying),
        "Der Rahmen probiert jetzt „Zuhause“. Das dauert bis zu einer Minute. Dein Handy verliert "
        "dabei die Verbindung zum Rahmen, das ist normal. Klappt es, flackert der Rahmen und der "
        "rote Hinweis verschwindet: fertig. Ist der Hinweis nach zwei Minuten noch da, verbinde "
        "dich wieder mit „Bilderrahmen“. Diese Seite sagt dir dann, was nicht geklappt hat."));
    TEST_ASSERT_TRUE(has(page(Status::Kind::WrongPassword),
        "Das Passwort für „Zuhause“ hat nicht gepasst. Prüf es und versuch es nochmal."));
    TEST_ASSERT_TRUE(has(page(Status::Kind::NotFound),
        "„Zuhause“ wurde nicht gefunden. Ist der Router an und in der Nähe?"));
    TEST_ASSERT_TRUE(has(page(Status::Kind::Failed),
        "Die Verbindung mit „Zuhause“ hat nicht geklappt. Versuch es nochmal."));
    TEST_ASSERT_TRUE(has(page(Status::Kind::NoServer),
        "Mit „Zuhause“ verbunden, aber der Bilder-Server antwortet nicht. Die alten WLAN-Daten "
        "bleiben. Versuch es später nochmal oder ruf Luca an."));
    TEST_ASSERT_TRUE(has(page(Status::Kind::NotSaved),
        "Die neuen WLAN-Daten konnten nicht gespeichert werden. Versuch es nochmal."));
    TEST_ASSERT_TRUE(has(setup_form::page(kList, about(Status::Kind::Invalid, "X", "Zu lang.")),
        "Zu lang."));
}

void test_an_invalid_form_keeps_the_name_but_never_the_password() {
    const auto typed = setup_form::read(kList, fields("other", "Mein \"Netz\"", "zu&kurz"));
    const std::string page = setup_form::page(kList, *typed.status);
    TEST_ASSERT_TRUE(has(page, "value=\"Mein &quot;Netz&quot;\""));
    TEST_ASSERT_TRUE(has(page, "value=\"other\" checked"));
    TEST_ASSERT_FALSE(has(page, "kurz"));

    const auto chosen = setup_form::read(kList, fields("0", "", "zu&kurz"));
    const std::string again = setup_form::page(kList, *chosen.status);
    TEST_ASSERT_TRUE(has(again, "value=\"0\" checked"));
    TEST_ASSERT_EQUAL_INT(1, count(again, " checked"));
}

// Anybody in reach can name a network like this.
void test_names_are_only_ever_shown_as_text() {
    for (const std::string& name : {std::string("<script>alert(1)</script>"),
                                    std::string("\"a&b'"), std::string("\"><b>")}) {
        const std::string listed = setup_form::page({1, {{name, false}}}, {});
        TEST_ASSERT_FALSE(has(listed, name));
        TEST_ASSERT_TRUE(has(listed, setup_form::escapeHtml(name)));
        for (const Status::Kind kind : kKindsWithAName) {
            TEST_ASSERT_FALSE(has(setup_form::page(kList, about(kind, name, "Fehler")), name));
        }
    }
}

void test_html_is_escaped() {
    TEST_ASSERT_EQUAL_STRING("&lt;b&gt;x&amp;&quot;&#39; ü",
                             setup_form::escapeHtml("<b>x&\"' ü").c_str());
}

// Not a check: writes the pages for looking at them in a browser, if asked to.
void test_dump_the_pages() {
    const char* folder = std::getenv("SETUP_DUMP_DIR");
    if (!folder) TEST_IGNORE_MESSAGE("SETUP_DUMP_DIR is not set");
    const NetworkList list{1, {{"FRITZ!Box 7590 WX", false},
                               {"Telefonica-Gast", true},
                               {"Magenta_WLAN_Dachgeschoss_Mül", false},
                               {"DonaudampfschifffahrtsgesellschW", false},
                               {"<b>x&\"", false}}};
    const auto write = [&](const std::string& name, const NetworkList& networks,
                           const Status& status) {
        std::ofstream(std::string(folder) + "/" + name + ".html")
            << setup_form::page(networks, status);
    };
    write("form", list, {});
    write("empty", {}, {});
    write("trying", list, about(Status::Kind::Trying, "FRITZ!Box 7590 WX"));
    write("wrong", list, about(Status::Kind::WrongPassword, "FRITZ!Box 7590 WX"));
    write("invalid", list,
          *setup_form::read(list, {"1", "other", "Oma \"Keller\"", "kurz"}).status);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_strongest_networks_come_first_each_once_and_without_hidden_ones);
    RUN_TEST(test_at_most_15_networks_are_listed);
    RUN_TEST(test_a_chosen_network_comes_back_byte_for_byte);
    RUN_TEST(test_the_other_name_counts_only_if_chosen_or_if_nothing_is);
    RUN_TEST(test_a_choice_from_an_older_list_gives_nothing);
    RUN_TEST(test_a_choice_that_is_not_in_the_list_gives_nothing);
    RUN_TEST(test_names_and_passwords_the_wifi_cannot_have_are_refused);
    RUN_TEST(test_everything_else_is_accepted);
    RUN_TEST(test_a_good_form_gives_the_details_to_try);
    RUN_TEST(test_a_password_for_an_open_network_is_ignored);
    RUN_TEST(test_a_bad_form_gives_the_error_and_the_name);
    RUN_TEST(test_a_form_with_an_older_list_leaves_the_status_as_it_is);
    RUN_TEST(test_the_page_is_german_utf8_and_made_for_phones);
    RUN_TEST(test_the_page_needs_nothing_from_elsewhere);
    RUN_TEST(test_the_page_goes_from_the_heading_to_the_button);
    RUN_TEST(test_every_network_is_a_choice_inside_its_label);
    RUN_TEST(test_the_form_sends_what_the_frame_reads);
    RUN_TEST(test_only_open_networks_say_that_they_need_no_password);
    RUN_TEST(test_an_empty_list_says_what_to_do);
    RUN_TEST(test_phones_leave_what_is_typed_alone);
    RUN_TEST(test_every_status_has_its_own_text);
    RUN_TEST(test_an_invalid_form_keeps_the_name_but_never_the_password);
    RUN_TEST(test_names_are_only_ever_shown_as_text);
    RUN_TEST(test_html_is_escaped);
    RUN_TEST(test_dump_the_pages);
    return UNITY_END();
}
