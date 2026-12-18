#include <unity.h>
#include <algorithm>
#include <vector>
#include "slideshow.h"

void setUp() {}
void tearDown() {}

void test_an_empty_slideshow_has_nothing_to_show() {
    Slideshow slideshow(/*seed=*/1);
    TEST_ASSERT_FALSE(slideshow.next().has_value());
}

static std::vector<PhotoId> showNext(Slideshow& slideshow, int count) {
    std::vector<PhotoId> shown;
    for (int i = 0; i < count; ++i) {
        auto photo = slideshow.next();
        TEST_ASSERT_TRUE(photo.has_value());
        shown.push_back(*photo);
    }
    return shown;
}

static std::vector<PhotoId> sorted(std::vector<PhotoId> photos) {
    std::sort(photos.begin(), photos.end());
    return photos;
}

void test_the_slideshow_shows_every_photo_once_before_repeating() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});

    auto round = showNext(slideshow, 5);

    const std::vector<PhotoId> expected = {10, 20, 30, 40, 50};
    TEST_ASSERT_TRUE(sorted(round) == expected);
}

void test_after_a_full_round_a_new_round_shows_every_photo_again() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    showNext(slideshow, 5);

    auto secondRound = showNext(slideshow, 5);

    const std::vector<PhotoId> expected = {10, 20, 30, 40, 50};
    TEST_ASSERT_TRUE(sorted(secondRound) == expected);
}

void test_each_round_is_shuffled() {
    const std::vector<PhotoId> uploadOrder = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync(uploadOrder);

    auto firstRound = showNext(slideshow, 10);
    auto secondRound = showNext(slideshow, 10);

    TEST_ASSERT_FALSE(firstRound == uploadOrder);
    TEST_ASSERT_FALSE(secondRound == firstRound);
}

void test_syncing_the_same_photos_mid_round_does_not_repeat_any() {
    const std::vector<PhotoId> photos = {10, 20, 30, 40, 50};
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync(photos);
    auto shown = showNext(slideshow, 2);

    slideshow.sync(photos);
    auto rest = showNext(slideshow, 3);
    shown.insert(shown.end(), rest.begin(), rest.end());

    TEST_ASSERT_TRUE(sorted(shown) == photos);
}

void test_the_first_sync_brings_no_new_photos() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30});

    TEST_ASSERT_FALSE(slideshow.hasNewPhoto());
}

void test_a_photo_added_later_is_shown_next_as_a_new_photo() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    showNext(slideshow, 1);

    slideshow.sync({10, 20, 30, 40, 50, 60});

    TEST_ASSERT_TRUE(slideshow.hasNewPhoto());
    TEST_ASSERT_EQUAL_UINT32(60, *slideshow.next());
    TEST_ASSERT_FALSE(slideshow.hasNewPhoto());
}

void test_several_new_photos_are_shown_oldest_first_before_the_slideshow() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30});

    slideshow.sync({10, 20, 30, 40, 50});

    TEST_ASSERT_EQUAL_UINT32(40, *slideshow.next());
    TEST_ASSERT_EQUAL_UINT32(50, *slideshow.next());
    const std::vector<PhotoId> slideshowRound = showNext(slideshow, 3);
    const std::vector<PhotoId> oldPhotos = {10, 20, 30};
    TEST_ASSERT_TRUE(sorted(slideshowRound) == oldPhotos);
}

void test_a_shown_new_photo_is_not_repeated_in_the_same_round() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    auto shown = showNext(slideshow, 2);
    slideshow.sync({10, 20, 30, 40, 50, 60});

    auto rest = showNext(slideshow, 4);
    shown.insert(shown.end(), rest.begin(), rest.end());

    const std::vector<PhotoId> everyPhotoOnce = {10, 20, 30, 40, 50, 60};
    TEST_ASSERT_TRUE(sorted(shown) == everyPhotoOnce);
}

void test_a_deleted_photo_is_no_longer_shown_in_the_slideshow() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    showNext(slideshow, 2);

    slideshow.sync({10, 20, 40, 50});
    auto shown = showNext(slideshow, 12);

    TEST_ASSERT_FALSE(std::find(shown.begin(), shown.end(), 30) != shown.end());
}

void test_a_new_photo_deleted_before_it_was_shown_is_dropped_from_the_queue() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30});
    slideshow.sync({10, 20, 30, 40, 50});

    slideshow.sync({10, 20, 30, 50});

    TEST_ASSERT_EQUAL_UINT32(50, *slideshow.next());
    TEST_ASSERT_FALSE(slideshow.hasNewPhoto());
}

void test_deleting_every_photo_leaves_nothing_to_show() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30});
    slideshow.sync({10, 20, 30, 40});

    slideshow.sync({});

    TEST_ASSERT_FALSE(slideshow.hasNewPhoto());
    TEST_ASSERT_FALSE(slideshow.next().has_value());
}

void test_back_has_nothing_to_show_before_a_second_photo_was_shown() {
    Slideshow slideshow(/*seed=*/1);
    TEST_ASSERT_FALSE(slideshow.back().has_value());

    slideshow.sync({10, 20, 30});
    showNext(slideshow, 1);

    TEST_ASSERT_FALSE(slideshow.back().has_value());
}

void test_back_steps_through_the_photos_actually_shown() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    auto shown = showNext(slideshow, 3);

    TEST_ASSERT_EQUAL_UINT32(shown[1], *slideshow.back());
    TEST_ASSERT_EQUAL_UINT32(shown[0], *slideshow.back());
    TEST_ASSERT_FALSE(slideshow.back().has_value());
}

void test_after_back_next_steps_forward_then_continues_the_slideshow() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    auto shown = showNext(slideshow, 3);
    slideshow.back();
    slideshow.back();

    TEST_ASSERT_EQUAL_UINT32(shown[1], *slideshow.next());
    TEST_ASSERT_EQUAL_UINT32(shown[2], *slideshow.next());
    PhotoId fresh = *slideshow.next();
    TEST_ASSERT_FALSE(std::find(shown.begin(), shown.end(), fresh) != shown.end());
}

void test_a_new_photo_wins_over_stepping_forward_after_back() {
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync({10, 20, 30, 40, 50});
    auto shown = showNext(slideshow, 3);
    slideshow.back();
    slideshow.back();
    slideshow.sync({10, 20, 30, 40, 50, 60});

    TEST_ASSERT_EQUAL_UINT32(60, *slideshow.next());
    TEST_ASSERT_EQUAL_UINT32(shown[2], *slideshow.back());
}

void test_back_remembers_the_last_20_photos() {
    std::vector<PhotoId> photos;
    for (PhotoId id = 1; id <= 30; ++id) photos.push_back(id);
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync(photos);
    auto shown = showNext(slideshow, 25);

    for (int step = 1; step <= 19; ++step) {
        TEST_ASSERT_EQUAL_UINT32(shown[24 - step], *slideshow.back());
    }
    TEST_ASSERT_FALSE(slideshow.back().has_value());
}

static std::vector<PhotoId> without(std::vector<PhotoId> photos, PhotoId deleted) {
    photos.erase(std::find(photos.begin(), photos.end(), deleted));
    return photos;
}

void test_back_skips_a_deleted_photo() {
    const std::vector<PhotoId> photos = {10, 20, 30, 40, 50};
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync(photos);
    auto shown = showNext(slideshow, 3);

    slideshow.sync(without(photos, shown[1]));

    TEST_ASSERT_EQUAL_UINT32(shown[0], *slideshow.back());
    TEST_ASSERT_FALSE(slideshow.back().has_value());
}

void test_back_from_a_deleted_current_photo_goes_to_the_one_before_it() {
    const std::vector<PhotoId> photos = {10, 20, 30, 40, 50};
    Slideshow slideshow(/*seed=*/1);
    slideshow.sync(photos);
    auto shown = showNext(slideshow, 3);

    slideshow.sync(without(photos, shown[2]));

    TEST_ASSERT_EQUAL_UINT32(shown[1], *slideshow.back());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_an_empty_slideshow_has_nothing_to_show);
    RUN_TEST(test_the_slideshow_shows_every_photo_once_before_repeating);
    RUN_TEST(test_after_a_full_round_a_new_round_shows_every_photo_again);
    RUN_TEST(test_each_round_is_shuffled);
    RUN_TEST(test_syncing_the_same_photos_mid_round_does_not_repeat_any);
    RUN_TEST(test_the_first_sync_brings_no_new_photos);
    RUN_TEST(test_a_photo_added_later_is_shown_next_as_a_new_photo);
    RUN_TEST(test_several_new_photos_are_shown_oldest_first_before_the_slideshow);
    RUN_TEST(test_a_shown_new_photo_is_not_repeated_in_the_same_round);
    RUN_TEST(test_a_deleted_photo_is_no_longer_shown_in_the_slideshow);
    RUN_TEST(test_a_new_photo_deleted_before_it_was_shown_is_dropped_from_the_queue);
    RUN_TEST(test_deleting_every_photo_leaves_nothing_to_show);
    RUN_TEST(test_back_has_nothing_to_show_before_a_second_photo_was_shown);
    RUN_TEST(test_back_steps_through_the_photos_actually_shown);
    RUN_TEST(test_after_back_next_steps_forward_then_continues_the_slideshow);
    RUN_TEST(test_a_new_photo_wins_over_stepping_forward_after_back);
    RUN_TEST(test_back_remembers_the_last_20_photos);
    RUN_TEST(test_back_skips_a_deleted_photo);
    RUN_TEST(test_back_from_a_deleted_current_photo_goes_to_the_one_before_it);
    return UNITY_END();
}
