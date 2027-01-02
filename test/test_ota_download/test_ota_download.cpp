// Boot OTA GET with a fake Arduino clock, secure socket and loopTask watchdog.
#include <unity.h>
#include <stdint.h>

static uint32_t now;
static bool watched, failAdd;
static uint32_t millis() { return now; }
constexpr int ESP_OK = 0;
constexpr int HTTPC_ERROR_READ_TIMEOUT = -11;

static int esp_task_wdt_delete(void*) {
    if (!watched) return -1;
    watched = false;
    return ESP_OK;
}
static int esp_task_wdt_add(void*) {
    if (watched || failAdd) return -1;
    watched = true;
    return ESP_OK;
}

struct WiFiClientSecure {
    bool stopped = false;
    int bytesReady = 1;
    uint32_t handshakeSeconds = 0, timeout = 0;
    virtual int connect(const char*, uint16_t, int32_t) { return 1; }
    virtual int available() { return stopped ? 0 : bytesReady; }
    void stop() { stopped = true; }
    void setTimeout(uint32_t ms) { timeout = ms; }
    void setHandshakeTimeout(uint32_t seconds) { handshakeSeconds = seconds; }
};

struct HTTPClient {
    WiFiClientSecure& socket;
    int code;
    void (*headers)(WiFiClientSecure&) = nullptr;
    bool called = false, watchedDuringGet = false;

    void setTimeout(uint16_t ms) { socket.setTimeout(ms); }
    int GET() {
        called = true;
        watchedDuringGet = watched;
        if (headers) headers(socket);
        return code;
    }
};

#include "ota_download_client.h"

void setUp() {
    now = UINT32_MAX - 1000;  // exercise millis() rollover inside GET
    watched = true;
    failAdd = false;
}
void tearDown() {}

void test_slow_redirect_and_resume_then_long_body() {
    OtaDownloadClient client;
    HTTPClient http{client, 206, [](WiFiClientSecure& socket) {
        for (int i = 0; i < 2; ++i) {
            TEST_ASSERT_TRUE(socket.connect("server", 443, 5000));
            now += 45000;
            TEST_ASSERT_EQUAL(1, socket.available());
        }
    }};
    TEST_ASSERT_EQUAL(206, client.getFirmware(http));
    TEST_ASSERT_FALSE(http.watchedDuringGet);
    TEST_ASSERT_TRUE(watched);
    TEST_ASSERT_EQUAL(60, client.handshakeSeconds);
    TEST_ASSERT_EQUAL(60000, client.timeout);
    now += 200000;
    TEST_ASSERT_EQUAL(1, client.available());
}

void test_silent_server_is_cut_off_at_header_deadline() {
    OtaDownloadClient client;
    HTTPClient http{client, -5, [](WiFiClientSecure& socket) {
        socket.bytesReady = 0;
        now += 59999;
        TEST_ASSERT_EQUAL(0, socket.available());
        TEST_ASSERT_FALSE(socket.stopped);
        ++now;
        TEST_ASSERT_EQUAL(0, socket.available());
        TEST_ASSERT_TRUE(socket.stopped);
    }};
    TEST_ASSERT_EQUAL(HTTPC_ERROR_READ_TIMEOUT, client.getFirmware(http));
    TEST_ASSERT_TRUE(watched);
}

void test_drip_feed_cannot_keep_partial_header_alive() {
    OtaDownloadClient client;
    HTTPClient http{client, 200, [](WiFiClientSecure& socket) {
        for (int i = 0; i < 59; ++i) {
            now += 1000;
            TEST_ASSERT_EQUAL(1, socket.available());
        }
        now += 1000;
        TEST_ASSERT_EQUAL(0, socket.available());
        TEST_ASSERT_TRUE(socket.stopped);
        TEST_ASSERT_EQUAL(0, socket.timeout);
        TEST_ASSERT_FALSE(socket.connect("redirect", 443, 5000));
    }};
    TEST_ASSERT_EQUAL(HTTPC_ERROR_READ_TIMEOUT, client.getFirmware(http));
    TEST_ASSERT_TRUE(watched);
}

void test_redirects_share_overall_deadline() {
    OtaDownloadClient client;
    HTTPClient http{client, 200, [](WiFiClientSecure& socket) {
        for (int i = 0; i < 3; ++i) {
            TEST_ASSERT_TRUE(socket.connect("server", 443, 5000));
            now += 40000;
        }
        TEST_ASSERT_EQUAL(0, socket.available());
    }};
    TEST_ASSERT_EQUAL(HTTPC_ERROR_READ_TIMEOUT, client.getFirmware(http));
    TEST_ASSERT_TRUE(watched);
}

void test_transport_failure_restores_watchdog() {
    OtaDownloadClient client;
    HTTPClient http{client, -1};
    TEST_ASSERT_EQUAL(-1, client.getFirmware(http));
    TEST_ASSERT_FALSE(http.watchedDuringGet);
    TEST_ASSERT_TRUE(watched);
}

void test_watchdog_errors_abort_before_streaming() {
    OtaDownloadClient client;
    HTTPClient http{client, 200};
    watched = false;
    TEST_ASSERT_EQUAL(0, client.getFirmware(http));
    TEST_ASSERT_FALSE(http.called);
    watched = true;
    failAdd = true;
    TEST_ASSERT_EQUAL(0, client.getFirmware(http));
    TEST_ASSERT_TRUE(http.called);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_slow_redirect_and_resume_then_long_body);
    RUN_TEST(test_silent_server_is_cut_off_at_header_deadline);
    RUN_TEST(test_drip_feed_cannot_keep_partial_header_alive);
    RUN_TEST(test_redirects_share_overall_deadline);
    RUN_TEST(test_transport_failure_restores_watchdog);
    RUN_TEST(test_watchdog_errors_abort_before_streaming);
    return UNITY_END();
}
