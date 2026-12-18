#include <unity.h>
#include <string>
#include <vector>
#include "local_stock.h"

using Photos = std::vector<PhotoId>;

void setUp() {}
void tearDown() {}

static std::string listed(const Photos& photos) {
    std::string text;
    for (PhotoId photo : photos) text += std::to_string(photo) + " ";
    return text;
}

static void assertPhotos(const Photos& expected, const Photos& actual) {
    TEST_ASSERT_EQUAL_STRING(listed(expected).c_str(), listed(actual).c_str());
}

void test_an_empty_stock_downloads_the_newest_photos() {
    auto plan = local_stock::plan({1, 2, 3, 4, 5}, {}, {}, 3);

    assertPhotos({5, 4, 3}, plan.download);
    assertPhotos({}, plan.remove);
}

void test_photos_already_in_stock_are_not_downloaded_again() {
    auto plan = local_stock::plan({1, 2, 3}, {1, 3}, {}, 3);

    assertPhotos({2}, plan.download);
    assertPhotos({}, plan.remove);
}

void test_a_full_stock_swaps_the_oldest_photo_for_a_new_one() {
    auto plan = local_stock::plan({1, 2, 3, 4}, {1, 2, 3}, {}, 3);

    assertPhotos({4}, plan.download);
    assertPhotos({1}, plan.remove);
}

void test_deleted_photos_are_removed_first_even_if_there_is_room() {
    auto plan = local_stock::plan({1, 2, 4, 5, 6}, {1, 2, 3, 4}, {}, 3);

    assertPhotos({6, 5}, plan.download);
    assertPhotos({3, 1, 2}, plan.remove);
    assertPhotos({3}, local_stock::plan({1, 2}, {1, 2, 3}, {}, 3).remove);
}

void test_photos_the_buttons_can_reach_come_before_the_newest() {
    auto plan = local_stock::plan({1, 2, 3, 4, 5}, {2, 4, 5}, {2, 1}, 3);

    assertPhotos({1}, plan.download);
    assertPhotos({4}, plan.remove);
}

void test_needed_photos_that_were_deleted_are_not_kept() {
    auto plan = local_stock::plan({1, 3}, {2}, {2}, 3);

    assertPhotos({3, 1}, plan.download);
    assertPhotos({2}, plan.remove);
}

void test_more_needed_photos_than_fit_keep_the_most_important() {
    auto plan = local_stock::plan({1, 2, 3, 4, 5}, {}, {2, 1, 2, 4}, 2);

    assertPhotos({2, 1}, plan.download);
}

void test_no_photos_on_the_server_empties_the_stock() {
    auto plan = local_stock::plan({}, {1, 2}, {1}, 3);

    assertPhotos({}, plan.download);
    assertPhotos({1, 2}, plan.remove);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_an_empty_stock_downloads_the_newest_photos);
    RUN_TEST(test_photos_already_in_stock_are_not_downloaded_again);
    RUN_TEST(test_a_full_stock_swaps_the_oldest_photo_for_a_new_one);
    RUN_TEST(test_deleted_photos_are_removed_first_even_if_there_is_room);
    RUN_TEST(test_photos_the_buttons_can_reach_come_before_the_newest);
    RUN_TEST(test_needed_photos_that_were_deleted_are_not_kept);
    RUN_TEST(test_more_needed_photos_than_fit_keep_the_most_important);
    RUN_TEST(test_no_photos_on_the_server_empties_the_stock);
    return UNITY_END();
}
