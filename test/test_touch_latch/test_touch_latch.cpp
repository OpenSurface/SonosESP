// Host tests of the sampler / UI hand-off (pio test -e native).
#include <unity.h>
#include "touch_latch.h"

void setUp(void) {}
void tearDown(void) {}

static void test_short_lit_tap_between_polls() {
    TouchLatch t;
    int32_t x, y;
    t.sample(true, 21, 42, 10);
    t.sample(false, 0, 0, 20);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::Press);
    TEST_ASSERT_TRUE(t.read(x, y));
    TEST_ASSERT_EQUAL_INT(21, x);
    TEST_ASSERT_EQUAL_INT(42, y);
    TEST_ASSERT_FALSE(t.read(x, y));
}

static void test_short_dark_tap_stays_consumed_even_if_a_track_wakes_first() {
    TouchLatch t;
    int32_t x, y;
    t.dark = true;
    t.sample(true, 25, 65, 10);
    for (int i = 20; i <= 60; i += 10) t.sample(false, 0, 0, i);
    t.dark = false;
    TEST_ASSERT_FALSE(t.read(x, y));   // LVGL can poll before main takes the wake
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::WakeOnly);
    TEST_ASSERT_FALSE(t.read(x, y));
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::None);
}

static void test_wake_drag_with_read_gaps_then_immediate_second_tap() {
    TouchLatch t;
    int32_t x, y;
    t.dark = true;
    t.sample(true, 10, 20, 0);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::WakeOnly);
    // Hold well past night grace, moving and missing up to two reports.
    for (int i = 10; i <= 3000; i += 10) {
        t.sample(i % 30 == 0, i / 10, 20, i);
        TEST_ASSERT_FALSE(t.read(x, y));
        TEST_ASSERT_TRUE(t.takeWake() == TouchWake::None);
    }
    for (int i = 3010; i <= 3030; i += 10) t.sample(false, 0, 0, i);
    t.sample(true, 15, 25, 3040);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::Press);
    TEST_ASSERT_TRUE(t.read(x, y));
    TEST_ASSERT_EQUAL_INT(15, x);
    t.sample(false, 0, 0, 3050);
    TEST_ASSERT_FALSE(t.read(x, y));
}

static void test_second_tap_before_first_lit_frame() {
    TouchLatch t;
    int32_t x, y;
    t.dark = true;
    t.sample(true, 10, 20, 0);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::WakeOnly);
    for (int i = 10; i <= 30; i += 10) t.sample(false, 0, 0, i);
    t.sample(true, 70, 80, 40);
    t.sample(false, 0, 0, 50);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::Press);
    TEST_ASSERT_TRUE(t.read(x, y));
    TEST_ASSERT_EQUAL_INT(70, x);
    TEST_ASSERT_FALSE(t.read(x, y));
}

static void test_long_drag_keeps_auto_dim_fresh_without_repeated_wakes() {
    TouchLatch t;
    int32_t x, y;
    t.sample(true, 0, 20, 0);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::Press);
    for (int i = 10; i <= 16000; i += 10) t.sample(true, i / 100, 20, i);
    TEST_ASSERT_TRUE(t.takeWake() == TouchWake::None);
    TEST_ASSERT_TRUE(t.read(x, y));
    TEST_ASSERT_EQUAL_INT(160, x);
    t.sample(false, 0, 0, 16010);
    TEST_ASSERT_EQUAL_UINT32(16000, t.last_touch_time);
    TEST_ASSERT_FALSE(t.read(x, y));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_short_lit_tap_between_polls);
    RUN_TEST(test_short_dark_tap_stays_consumed_even_if_a_track_wakes_first);
    RUN_TEST(test_wake_drag_with_read_gaps_then_immediate_second_tap);
    RUN_TEST(test_second_tap_before_first_lit_frame);
    RUN_TEST(test_long_drag_keeps_auto_dim_fresh_without_repeated_wakes);
    return UNITY_END();
}
