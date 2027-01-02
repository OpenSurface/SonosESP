#include <unity.h>
#include "boot_ota.h"

using namespace boot_ota;

void setUp() {}
void tearDown() {}

struct FakePrefs {
    bool pending = true;
    bool fail_write = false;
    bool fail_readback = false;
    int writes = 0;

    bool getBool(const char*, bool fallback) const {
        return writes && fail_readback ? fallback : pending;
    }
    size_t putBool(const char*, bool value) {
        ++writes;
        if (fail_write) return 0;
        pending = value;
        return 1;
    }
};

void test_low_dma_leaves_no_request_for_recovery_boot() {
    FakePrefs prefs;
    TEST_ASSERT_TRUE(consumePending(prefs) == Request::Consumed);
    TEST_ASSERT_FALSE(enoughDma(OTA_TARGET_FREE_DMA - 1));
    TEST_ASSERT_TRUE(consumePending(prefs) == Request::None);
    TEST_ASSERT_EQUAL_INT(1, prefs.writes);
    TEST_ASSERT_TRUE(enoughDma(OTA_TARGET_FREE_DMA));
}

void test_failed_clear_never_authorizes_an_install() {
    FakePrefs prefs;
    prefs.fail_write = true;
    TEST_ASSERT_TRUE(consumePending(prefs) == Request::ClearFailed);
    TEST_ASSERT_TRUE(consumePending(prefs) == Request::ClearFailed);
}

void test_unreadable_clear_is_not_confirmation() {
    FakePrefs prefs;
    prefs.fail_readback = true;
    TEST_ASSERT_TRUE(consumePending(prefs) == Request::ClearFailed);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_low_dma_leaves_no_request_for_recovery_boot);
    RUN_TEST(test_failed_clear_never_authorizes_an_install);
    RUN_TEST(test_unreadable_clear_is_not_confirmation);
    return UNITY_END();
}
