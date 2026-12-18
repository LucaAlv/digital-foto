#include <unity.h>
#include <cstdint>
#include <string>
#include <vector>
#include "saved_bytes.h"

using saved_bytes::Reader;
using saved_bytes::Writer;

void setUp() {}
void tearDown() {}

static std::vector<std::uint8_t> oneOfEach() {
    Writer writer;
    writer.word(4000000000u);
    writer.number(-5000000000);
    writer.text("Weihnachten, schön");
    writer.text("");
    writer.list({7, 8, 9});
    return writer.finish();
}

void test_every_kind_of_value_survives() {
    auto reader = Reader::open(oneOfEach());

    TEST_ASSERT_TRUE(reader.has_value());
    TEST_ASSERT_EQUAL_UINT32(4000000000u, reader->word());
    TEST_ASSERT_TRUE(reader->number() == -5000000000);
    TEST_ASSERT_EQUAL_STRING("Weihnachten, schön", reader->text().c_str());
    TEST_ASSERT_EQUAL_STRING("", reader->text().c_str());
    TEST_ASSERT_TRUE((reader->list() == std::vector<std::uint32_t>{7, 8, 9}));
    TEST_ASSERT_TRUE(reader->readAll());
}

void test_damaged_bytes_are_refused() {
    const auto saved = oneOfEach();

    for (std::size_t length = 0; length < saved.size(); ++length) {
        auto cut = std::vector<std::uint8_t>(saved.begin(), saved.begin() + length);
        TEST_ASSERT_FALSE(Reader::open(cut).has_value());
    }
    for (std::size_t i = 0; i < saved.size(); ++i) {
        auto flipped = saved;
        flipped[i] ^= 0x01;
        TEST_ASSERT_FALSE(Reader::open(flipped).has_value());
    }
}

// The bytes are whole, but hold less than the reader asks for.
void test_a_text_longer_than_what_is_left_is_refused() {
    Writer writer;
    writer.word(1000);  // read as a text's length
    writer.word(0);
    auto reader = Reader::open(writer.finish());
    TEST_ASSERT_TRUE(reader.has_value());

    TEST_ASSERT_EQUAL_STRING("", reader->text().c_str());
    TEST_ASSERT_FALSE(reader->readAll());
}

void test_a_list_longer_than_what_is_left_is_refused() {
    Writer writer;
    writer.word(0x40000001);  // its size in bytes doesn't fit 32 bits
    writer.word(0);
    auto reader = Reader::open(writer.finish());
    TEST_ASSERT_TRUE(reader.has_value());

    TEST_ASSERT_TRUE(reader->list().empty());
    TEST_ASSERT_FALSE(reader->readAll());
}

void test_reading_too_much_or_too_little_is_noticed() {
    Writer writer;
    writer.word(1);
    writer.word(2);
    auto reader = Reader::open(writer.finish());
    TEST_ASSERT_TRUE(reader.has_value());

    reader->word();
    TEST_ASSERT_FALSE(reader->readAll());
    reader->word();
    TEST_ASSERT_TRUE(reader->readAll());
    reader->number();
    TEST_ASSERT_FALSE(reader->readAll());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_kind_of_value_survives);
    RUN_TEST(test_damaged_bytes_are_refused);
    RUN_TEST(test_a_text_longer_than_what_is_left_is_refused);
    RUN_TEST(test_a_list_longer_than_what_is_left_is_refused);
    RUN_TEST(test_reading_too_much_or_too_little_is_noticed);
    return UNITY_END();
}
