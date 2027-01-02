#include <unity.h>
#include "wifi_boot_retry.h"

using wifi_boot_retry::Policy;

// The firmware boundary maps WIFI_REASON_ASSOC_LEAVE to true.
void setUp(void) {}
void tearDown(void) {}

void test_no_credentials_do_not_arm(void) {
    Policy policy;
    policy.start(false);
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_rejected_begin_does_not_arm(void) {
    Policy policy;
    policy.start(true);
    policy.rejectBegin();
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_first_other_error_does_not_arm(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(false);
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_association_cancels_pending_retry(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(true);
    policy.connected();
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_first_association_then_leave_is_ignored(void) {
    Policy policy;
    policy.start(true);
    policy.connected();
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_stop_cancels_pending_retry(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(true);
    policy.stopped();
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_different_disconnect_cancels_pending_retry(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(true);
    policy.disconnected(false);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_repeated_events_make_only_one_retry(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(true);
    policy.disconnected(true);
    TEST_ASSERT_TRUE(policy.takeRetry(true));
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_second_reason_8_after_consumption_does_not_retry(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(true);
    TEST_ASSERT_TRUE(policy.takeRetry(true));
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_non_disconnected_state_consumes_retry(void) {
    Policy policy;
    policy.start(true);
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(false));
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

void test_late_event_after_boot_is_ignored(void) {
    Policy policy;
    policy.start(true);
    policy.finish();
    policy.disconnected(true);
    TEST_ASSERT_FALSE(policy.takeRetry(true));

    policy.start(true);
    policy.disconnected(true);
    policy.finish();
    TEST_ASSERT_FALSE(policy.takeRetry(true));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_no_credentials_do_not_arm);
    RUN_TEST(test_rejected_begin_does_not_arm);
    RUN_TEST(test_first_other_error_does_not_arm);
    RUN_TEST(test_association_cancels_pending_retry);
    RUN_TEST(test_first_association_then_leave_is_ignored);
    RUN_TEST(test_stop_cancels_pending_retry);
    RUN_TEST(test_different_disconnect_cancels_pending_retry);
    RUN_TEST(test_repeated_events_make_only_one_retry);
    RUN_TEST(test_second_reason_8_after_consumption_does_not_retry);
    RUN_TEST(test_non_disconnected_state_consumes_retry);
    RUN_TEST(test_late_event_after_boot_is_ignored);
    return UNITY_END();
}
