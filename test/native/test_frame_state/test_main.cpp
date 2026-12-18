#include <unity.h>
#include <cstdint>
#include <vector>
#include "frame_state.h"
#include "local_time.h"
#include "saved_bytes.h"

using canvas::Orientation;
using frame_state::PhotoInfo;
using frame_state::State;

void setUp() {}
void tearDown() {}

static const std::vector<PhotoId> kStocked = {10, 20, 30};

// Nothing in here has its default value.
static State usedState() {
    State state(/*seed=*/7);
    state.slideshow.sync({10, 20});
    state.slideshow.next(kStocked);
    state.slideshow.next(kStocked);
    state.slideshow.sync({10, 20, 30});
    state.orientation = Orientation::Portrait;
    state.onPanel = 20;
    state.lastCheck = 1797500000;
    state.lastChange = 4102444799;
    state.schedule.checkEveryOnMains = 1;
    state.schedule.checkEveryOnBattery = 2;
    state.schedule.changeEvery = 3;
    state.schedule.dayStart = 4;
    state.schedule.dayEnd = 5;
    state.timezone = "EET-2EEST,M3.5.0/3,M10.5.0/4";
    return state;
}

void test_the_whole_state_survives() {
    State original = usedState();

    auto restored = frame_state::restore(frame_state::save(original));

    TEST_ASSERT_TRUE(restored.has_value());
    TEST_ASSERT_TRUE(restored->orientation == Orientation::Portrait);
    TEST_ASSERT_TRUE(restored->onPanel == std::optional<PhotoId>(20));
    TEST_ASSERT_TRUE(restored->lastCheck == 1797500000);
    TEST_ASSERT_TRUE(restored->lastChange == 4102444799);
    TEST_ASSERT_TRUE(restored->schedule.checkEveryOnMains == 1);
    TEST_ASSERT_TRUE(restored->schedule.checkEveryOnBattery == 2);
    TEST_ASSERT_TRUE(restored->schedule.changeEvery == 3);
    TEST_ASSERT_TRUE(restored->schedule.dayStart == 4);
    TEST_ASSERT_TRUE(restored->schedule.dayEnd == 5);
    TEST_ASSERT_EQUAL_STRING("EET-2EEST,M3.5.0/3,M10.5.0/4", restored->timezone.c_str());
    TEST_ASSERT_TRUE(restored->slideshow.current() == original.slideshow.current());
    TEST_ASSERT_EQUAL_UINT32(30, *restored->slideshow.next(kStocked));
    restored->slideshow.back();
    TEST_ASSERT_TRUE(restored->slideshow.back() == original.slideshow.back());
}

void test_the_state_of_a_new_frame_survives() {
    auto restored = frame_state::restore(frame_state::save(State(/*seed=*/1)));

    TEST_ASSERT_TRUE(restored.has_value());
    TEST_ASSERT_FALSE(restored->onPanel.has_value());
    TEST_ASSERT_TRUE(restored->orientation == Orientation::Landscape);
    TEST_ASSERT_TRUE(local_time::isUsable(restored->timezone));
}

static void assertDamageIsNoticed(const std::vector<std::uint8_t>& saved,
                                  bool (*isRestored)(const std::vector<std::uint8_t>&)) {
    TEST_ASSERT_TRUE(isRestored(saved));
    for (std::size_t length = 0; length < saved.size(); ++length) {
        TEST_ASSERT_FALSE(isRestored({saved.begin(), saved.begin() + length}));
    }
    for (std::size_t i = 0; i < saved.size(); ++i) {
        auto flipped = saved;
        flipped[i] ^= 0x01;
        TEST_ASSERT_FALSE(isRestored(flipped));
    }
}

static bool isStateRestored(const std::vector<std::uint8_t>& saved) {
    return frame_state::restore(saved).has_value();
}

static bool isPhotoInfoRestored(const std::vector<std::uint8_t>& saved) {
    return frame_state::restorePhotoInfo(saved).has_value();
}

void test_a_damaged_state_is_refused() {
    assertDamageIsNoticed(frame_state::save(usedState()), isStateRestored);
}

// Whole bytes from a firmware that writes something else.
void test_bytes_of_another_version_are_refused() {
    saved_bytes::Writer writer;
    writer.word(999);
    const auto other = writer.finish();

    TEST_ASSERT_FALSE(isStateRestored(other));
    TEST_ASSERT_FALSE(isPhotoInfoRestored(other));
}

void test_what_is_known_about_a_stocked_photo_survives() {
    const auto restored = frame_state::restorePhotoInfo(
        frame_state::save(PhotoInfo{"0b6e", "Jörg", "Weihnachten zu Hause"}));

    TEST_ASSERT_TRUE(restored.has_value());
    TEST_ASSERT_EQUAL_STRING("0b6e", restored->version.c_str());
    TEST_ASSERT_EQUAL_STRING("Jörg", restored->from.c_str());
    TEST_ASSERT_EQUAL_STRING("Weihnachten zu Hause", restored->caption.c_str());
}

void test_damaged_photo_info_is_refused() {
    assertDamageIsNoticed(frame_state::save(PhotoInfo{"0b6e", "Luca", ""}), isPhotoInfoRestored);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_whole_state_survives);
    RUN_TEST(test_the_state_of_a_new_frame_survives);
    RUN_TEST(test_a_damaged_state_is_refused);
    RUN_TEST(test_bytes_of_another_version_are_refused);
    RUN_TEST(test_what_is_known_about_a_stocked_photo_survives);
    RUN_TEST(test_damaged_photo_info_is_refused);
    return UNITY_END();
}
