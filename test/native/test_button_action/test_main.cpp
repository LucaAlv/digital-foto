#include <unity.h>
#include "button_action.h"

using button_action::apply;
using button_press::Button;
using button_press::Press;
using canvas::Orientation;

void setUp() {}
void tearDown() {}

static const std::vector<PhotoId> kStocked = {10, 20};

static void assertDraws(PhotoId photo, Orientation orientation,
                        std::optional<button_action::Drawing> drawing) {
    TEST_ASSERT_TRUE(drawing.has_value());
    TEST_ASSERT_EQUAL_UINT32(photo, drawing->photo);
    TEST_ASSERT_TRUE(drawing->orientation == orientation);
}

// Has shown Photo 10, and Photo 20 is waiting in the New Photo Queue.
static Slideshow showing10With20Waiting() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10});
    slideshow.next(kStocked);
    slideshow.sync({10, 20});
    return slideshow;
}

void test_next_draws_the_next_photo_in_the_current_orientation() {
    Slideshow slideshow = showing10With20Waiting();
    Orientation orientation = Orientation::Portrait;

    assertDraws(20, Orientation::Portrait,
                apply(Button::Next, Press::Short, slideshow, orientation, kStocked));
}

void test_back_draws_the_photo_shown_before() {
    Slideshow slideshow = showing10With20Waiting();
    Orientation orientation = Orientation::Landscape;
    apply(Button::Next, Press::Short, slideshow, orientation, kStocked);

    assertDraws(10, Orientation::Landscape,
                apply(Button::Back, Press::Short, slideshow, orientation, kStocked));
}

void test_back_at_the_oldest_photo_draws_nothing() {
    Slideshow slideshow = showing10With20Waiting();
    Orientation orientation = Orientation::Landscape;

    TEST_ASSERT_FALSE(apply(Button::Back, Press::Short, slideshow, orientation, kStocked).has_value());
}

void test_orientation_draws_the_same_photo_turned_and_remembers_it() {
    Slideshow slideshow = showing10With20Waiting();
    Orientation orientation = Orientation::Landscape;

    assertDraws(10, Orientation::Portrait,
                apply(Button::Orientation, Press::Short, slideshow, orientation, kStocked));
    TEST_ASSERT_TRUE(orientation == Orientation::Portrait);

    assertDraws(10, Orientation::Landscape,
                apply(Button::Orientation, Press::Short, slideshow, orientation, kStocked));
    TEST_ASSERT_TRUE(orientation == Orientation::Landscape);
}

void test_orientation_draws_the_next_photo_if_the_one_on_screen_was_deleted() {
    Slideshow slideshow = showing10With20Waiting();
    slideshow.sync({20});
    Orientation orientation = Orientation::Landscape;

    assertDraws(20, Orientation::Portrait,
                apply(Button::Orientation, Press::Short, slideshow, orientation, kStocked));
}

void test_holding_orientation_does_not_turn_the_photo() {
    Slideshow slideshow = showing10With20Waiting();
    Orientation orientation = Orientation::Landscape;

    TEST_ASSERT_FALSE(
        apply(Button::Orientation, Press::Hold, slideshow, orientation, kStocked).has_value());
    TEST_ASSERT_TRUE(orientation == Orientation::Landscape);
}

void test_without_photos_nothing_is_drawn_but_the_orientation_is_remembered() {
    Slideshow slideshow(/*seed=*/1);
    Orientation orientation = Orientation::Landscape;

    TEST_ASSERT_FALSE(apply(Button::Next, Press::Short, slideshow, orientation, kStocked).has_value());
    TEST_ASSERT_FALSE(
        apply(Button::Orientation, Press::Short, slideshow, orientation, kStocked).has_value());
    TEST_ASSERT_TRUE(orientation == Orientation::Portrait);
}

void test_next_draws_nothing_if_the_stock_is_empty() {
    Slideshow slideshow = showing10With20Waiting();
    Orientation orientation = Orientation::Landscape;

    TEST_ASSERT_FALSE(apply(Button::Next, Press::Short, slideshow, orientation, {}).has_value());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_next_draws_the_next_photo_in_the_current_orientation);
    RUN_TEST(test_back_draws_the_photo_shown_before);
    RUN_TEST(test_back_at_the_oldest_photo_draws_nothing);
    RUN_TEST(test_orientation_draws_the_same_photo_turned_and_remembers_it);
    RUN_TEST(test_orientation_draws_the_next_photo_if_the_one_on_screen_was_deleted);
    RUN_TEST(test_holding_orientation_does_not_turn_the_photo);
    RUN_TEST(test_without_photos_nothing_is_drawn_but_the_orientation_is_remembered);
    RUN_TEST(test_next_draws_nothing_if_the_stock_is_empty);
    return UNITY_END();
}
