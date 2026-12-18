#include <unity.h>
#include "crop_format.h"

void setUp() {}
void tearDown() {}

void test_a_crop_is_192000_bytes() {
    TEST_ASSERT_EQUAL_UINT32(192000, crop_format::kBytes);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_crop_is_192000_bytes);
    return UNITY_END();
}
