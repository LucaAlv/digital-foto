#include <unity.h>
#include <string>
#include "check_in.h"

void setUp() {}
void tearDown() {}

// The example from docs/api.md, with a second Photo.
static const std::string kReply = R"({
  "photos": [
    { "id": 12, "from": "Luca", "caption": "Weihnachten für Oma", "version": "0b6e" },
    { "id": 15, "from": "Anna", "caption": "", "version": "" }
  ],
  "schedule": {
    "mains": { "checkEveryMinutes": 15, "slideshowEveryMinutes": 180 },
    "battery": { "checkEveryMinutes": 120, "slideshowEveryMinutes": 0 },
    "quietHours": { "from": "21:30", "to": "06:45" },
    "timezone": "CET-1CEST,M3.5.0,M10.5.0/3"
  },
  "time": 1797500000
})";

void test_the_frame_reports_its_power_source_its_photo_and_its_firmware() {
    TEST_ASSERT_EQUAL_STRING(
        R"({"power":"battery","showing":12,"firmware":"0b6e"})",
        check_in::request(schedule::Power::Battery, PhotoId{12}, "0b6e").c_str());
    TEST_ASSERT_EQUAL_STRING(
        R"({"power":"mains","showing":12,"firmware":"0b6e"})",
        check_in::request(schedule::Power::Mains, PhotoId{12}, "0b6e").c_str());
}

void test_without_a_photo_on_the_panel_it_reports_none() {
    TEST_ASSERT_EQUAL_STRING(
        R"({"power":"battery","showing":null,"firmware":"0b6e"})",
        check_in::request(schedule::Power::Battery, std::nullopt, "0b6e").c_str());
}

void test_a_reply_lists_every_photo_with_its_name_and_caption() {
    auto reply = check_in::parse(kReply);

    TEST_ASSERT_TRUE(reply.has_value());
    TEST_ASSERT_EQUAL(2, reply->photos.size());
    TEST_ASSERT_EQUAL_UINT32(12, reply->photos[0].id);
    TEST_ASSERT_EQUAL_STRING("Luca", reply->photos[0].from.c_str());
    TEST_ASSERT_EQUAL_STRING("Weihnachten für Oma", reply->photos[0].caption.c_str());
    TEST_ASSERT_EQUAL_UINT32(15, reply->photos[1].id);
    TEST_ASSERT_EQUAL_STRING("", reply->photos[1].caption.c_str());
    TEST_ASSERT_EQUAL_STRING("0b6e", reply->photos[0].version.c_str());
    TEST_ASSERT_EQUAL_STRING("", reply->photos[1].version.c_str());
}

void test_a_reply_carries_the_schedule_and_the_time() {
    auto reply = check_in::parse(kReply);

    TEST_ASSERT_TRUE(reply.has_value());
    TEST_ASSERT_EQUAL_INT64(900, reply->schedule.checkEveryOnMains);
    TEST_ASSERT_EQUAL_INT64(7200, reply->schedule.checkEveryOnBattery);
    TEST_ASSERT_EQUAL_INT64(10800, reply->schedule.changeEvery);
    TEST_ASSERT_EQUAL_INT64(24300, reply->schedule.dayStart);  // 06:45
    TEST_ASSERT_EQUAL_INT64(77400, reply->schedule.dayEnd);    // 21:30
    TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", reply->timezone.c_str());
    TEST_ASSERT_EQUAL_INT64(1797500000, reply->time);
}

// The reply with one piece of its text swapped for another.
static std::string replyWith(const std::string& piece, const std::string& instead) {
    std::string json = kReply;
    const auto at = json.find(piece);
    TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, piece.c_str());
    return json.replace(at, piece.size(), instead);
}

static void assertRefused(const std::string& piece, const std::string& instead) {
    TEST_ASSERT_FALSE_MESSAGE(check_in::parse(replyWith(piece, instead)).has_value(),
                              instead.empty() ? piece.c_str() : instead.c_str());
}

void test_an_empty_photo_list_is_a_valid_reply() {
    const auto start = kReply.find('['), end = kReply.find(']');
    auto reply = check_in::parse(std::string(kReply).replace(start, end - start + 1, "[]"));

    TEST_ASSERT_TRUE(reply.has_value());
    TEST_ASSERT_EQUAL(0, reply->photos.size());
}

void test_a_reply_cut_off_anywhere_is_refused() {
    for (std::size_t length = 0; length < kReply.size(); ++length) {
        TEST_ASSERT_FALSE(check_in::parse(kReply.substr(0, length)).has_value());
    }
}

void test_a_reply_with_anything_after_it_is_refused() {
    for (const char* extra : {"{", "}", "garbage", "\n<html>", "{\"photos\": []}"}) {
        TEST_ASSERT_FALSE_MESSAGE(check_in::parse(kReply + extra).has_value(), extra);
    }
    TEST_ASSERT_FALSE(check_in::parse(kReply + std::string(1, '\0')).has_value());
    TEST_ASSERT_TRUE(check_in::parse(kReply + " \r\n\t").has_value());
}

void test_a_reply_without_a_photo_list_is_refused() {
    assertRefused("\"photos\"", "\"pictures\"");
    TEST_ASSERT_FALSE(check_in::parse("{}").has_value());
    TEST_ASSERT_FALSE(check_in::parse("<html>Login</html>").has_value());
}

void test_a_reply_with_an_unusable_photo_is_refused() {
    assertRefused("\"id\": 12", "\"id\": 0");
    assertRefused("\"id\": 12", "\"id\": -1");
    assertRefused("\"id\": 12", "\"id\": 4294967296");
    assertRefused("\"id\": 12", "\"id\": \"12\"");
    assertRefused("\"from\": \"Luca\",", "");
    assertRefused("\"caption\": \"\"", "\"caption\": null");
    assertRefused(", \"version\": \"0b6e\"", "");
}

void test_a_reply_with_photos_out_of_order_is_refused() {
    assertRefused("\"id\": 12", "\"id\": 15");
    assertRefused("\"id\": 12", "\"id\": 16");
}

void test_a_reply_with_an_unusable_schedule_is_refused() {
    assertRefused("\"checkEveryMinutes\": 15", "\"checkEveryMinutes\": 0");
    assertRefused("\"checkEveryMinutes\": 120", "\"checkEveryMinutes\": -5");
    assertRefused("\"slideshowEveryMinutes\": 180", "\"slideshowEveryMinutes\": -1");
    assertRefused("\"slideshowEveryMinutes\": 180", "\"slideshowEveryMinutes\": null");
    assertRefused("21:30", "24:00");
    assertRefused("21:30", "21:60");
    assertRefused("21:30", "9:30");
    assertRefused("21:30", "21:30h");
    assertRefused("\"21:30\"", "2130");
    // The Schedule only knows a night that spans midnight.
    assertRefused("21:30", "03:00");
    assertRefused("CET-1CEST,M3.5.0,M10.5.0/3", "");
    assertRefused("CET-1CEST,M3.5.0,M10.5.0/3", "Europe/Berlin");
}

void test_a_reply_without_the_time_is_refused() {
    assertRefused("1797500000", "0");
    assertRefused("1797500000", "\"now\"");
    assertRefused("1797500000", "1797500000000");  // milliseconds
    assertRefused("1797500000", "4102444800");     // 2100, where toLocal's leap years end
}

void test_a_paused_slideshow_is_a_valid_schedule() {
    auto reply = check_in::parse(
        replyWith("\"slideshowEveryMinutes\": 180", "\"slideshowEveryMinutes\": 0"));

    TEST_ASSERT_TRUE(reply.has_value());
    TEST_ASSERT_EQUAL_INT64(0, reply->schedule.changeEvery);
}

void test_quiet_hours_from_midnight_make_a_day_that_ends_at_midnight() {
    auto reply = check_in::parse(replyWith("21:30", "00:00"));

    TEST_ASSERT_TRUE(reply.has_value());
    TEST_ASSERT_EQUAL_INT64(86400, reply->schedule.dayEnd);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_frame_reports_its_power_source_its_photo_and_its_firmware);
    RUN_TEST(test_without_a_photo_on_the_panel_it_reports_none);
    RUN_TEST(test_a_reply_lists_every_photo_with_its_name_and_caption);
    RUN_TEST(test_a_reply_carries_the_schedule_and_the_time);
    RUN_TEST(test_an_empty_photo_list_is_a_valid_reply);
    RUN_TEST(test_a_reply_cut_off_anywhere_is_refused);
    RUN_TEST(test_a_reply_with_anything_after_it_is_refused);
    RUN_TEST(test_a_reply_without_a_photo_list_is_refused);
    RUN_TEST(test_a_reply_with_an_unusable_photo_is_refused);
    RUN_TEST(test_a_reply_with_photos_out_of_order_is_refused);
    RUN_TEST(test_a_reply_with_an_unusable_schedule_is_refused);
    RUN_TEST(test_a_reply_without_the_time_is_refused);
    RUN_TEST(test_a_paused_slideshow_is_a_valid_schedule);
    RUN_TEST(test_quiet_hours_from_midnight_make_a_day_that_ends_at_midnight);
    return UNITY_END();
}
