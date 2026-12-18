#include <unity.h>
#include <string>
#include <vector>
#include "local_stock.h"

using Photos = std::vector<PhotoId>;
using Versions = std::vector<local_stock::Photo>;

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

// The plan when no Photo was ever sent again, so only the ids matter.
static local_stock::Plan planFor(const Photos& existing, const Photos& stocked,
                                 const Photos& needed, std::size_t capacity) {
    const auto firstVersions = [](const Photos& ids) {
        Versions photos;
        for (PhotoId id : ids) photos.push_back({id, "first"});
        return photos;
    };
    return local_stock::plan(firstVersions(existing), firstVersions(stocked), needed, capacity);
}

void test_an_empty_stock_downloads_the_newest_photos() {
    auto plan = planFor({1, 2, 3, 4, 5}, {}, {}, 3);

    assertPhotos({5, 4, 3}, plan.download);
    assertPhotos({}, plan.remove);
}

void test_photos_already_in_stock_are_not_downloaded_again() {
    auto plan = planFor({1, 2, 3}, {1, 3}, {}, 3);

    assertPhotos({2}, plan.download);
    assertPhotos({}, plan.remove);
}

void test_a_full_stock_swaps_the_oldest_photo_for_a_new_one() {
    auto plan = planFor({1, 2, 3, 4}, {1, 2, 3}, {}, 3);

    assertPhotos({4}, plan.download);
    assertPhotos({1}, plan.remove);
}

void test_deleted_photos_are_removed_first_even_if_there_is_room() {
    auto plan = planFor({1, 2, 4, 5, 6}, {1, 2, 3, 4}, {}, 3);

    assertPhotos({6, 5}, plan.download);
    assertPhotos({3, 1, 2}, plan.remove);
    assertPhotos({3}, planFor({1, 2}, {1, 2, 3}, {}, 3).remove);
}

void test_photos_the_buttons_can_reach_come_before_the_newest() {
    auto plan = planFor({1, 2, 3, 4, 5}, {2, 4, 5}, {2, 1}, 3);

    assertPhotos({1}, plan.download);
    assertPhotos({4}, plan.remove);
}

void test_needed_photos_that_were_deleted_are_not_kept() {
    auto plan = planFor({1, 3}, {2}, {2}, 3);

    assertPhotos({3, 1}, plan.download);
    assertPhotos({2}, plan.remove);
}

void test_more_needed_photos_than_fit_keep_the_most_important() {
    auto plan = planFor({1, 2, 3, 4, 5}, {}, {2, 1, 2, 4}, 2);

    assertPhotos({2, 1}, plan.download);
}

void test_no_photos_on_the_server_empties_the_stock() {
    auto plan = planFor({}, {1, 2}, {1}, 3);

    assertPhotos({}, plan.download);
    assertPhotos({1, 2}, plan.remove);
}

void test_a_photo_sent_again_with_other_crops_is_downloaded_again() {
    const Versions existing = {{1, "first"}, {2, "second"}, {3, "first"}};
    const Versions stocked = {{1, "first"}, {2, "first"}, {3, "first"}};

    auto plan = local_stock::plan(existing, stocked, {}, 3);

    // The new Crops take the place of the old ones, so there is nothing to remove.
    assertPhotos({2}, plan.download);
    assertPhotos({}, plan.remove);
}

void test_a_photo_sent_again_that_no_longer_fits_is_only_removed() {
    const Versions existing = {{1, "second"}, {2, "first"}};
    const Versions stocked = {{1, "first"}};

    auto plan = local_stock::plan(existing, stocked, {}, 1);

    assertPhotos({2}, plan.download);
    assertPhotos({1}, plan.remove);
}

void test_needed_photos_that_do_not_fit_are_removed_after_all_others() {
    // Room for 5 and 4 only. 3 isn't needed; of 1 and 2, 2 is needed least.
    auto plan = planFor({1, 2, 3, 4, 5}, {1, 2, 3}, {5, 4, 1, 2, 1}, 2);

    assertPhotos({5, 4}, plan.download);
    assertPhotos({3, 2, 1}, plan.remove);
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
    RUN_TEST(test_a_photo_sent_again_with_other_crops_is_downloaded_again);
    RUN_TEST(test_a_photo_sent_again_that_no_longer_fits_is_only_removed);
    RUN_TEST(test_needed_photos_that_do_not_fit_are_removed_after_all_others);
    return UNITY_END();
}
