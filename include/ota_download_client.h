#pragma once

#include <stdint.h>
#ifdef ARDUINO
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_task_wdt.h>
#endif

// Boot OTA runs on loopTask. A single blocking GET (including GitHub's redirect)
// can outlast its 30s watchdog. Leave only that call unwatched, not the body or flash.
class OtaDownloadClient : public WiFiClientSecure {
    static constexpr uint32_t TIMEOUT_MS = 60000;
    uint32_t started = 0;
    uint32_t connectedAt = 0;
    bool fetching = false;

    // Allow a minute per response, but not a fresh two minutes on every redirect.
    // These are poll deadlines: an in-flight DNS lookup, connect or TLS handshake
    // must return under its own timeout before we can check again.
    bool expired() const {
        const uint32_t now = millis();
        return now - connectedAt >= TIMEOUT_MS || now - started >= 2 * TIMEOUT_MS;
    }

public:
    int getFirmware(HTTPClient& http) {
        http.setTimeout(TIMEOUT_MS);
        setHandshakeTimeout(TIMEOUT_MS / 1000);  // seconds
        // Zero is neither an HTTP status nor a retryable negative transport error.
        // Never start streaming if we couldn't restore the watchdog.
        if (esp_task_wdt_delete(nullptr) != ESP_OK) return 0;
        started = connectedAt = millis();
        fetching = true;
        const int code = http.GET();
        fetching = false;
        if (esp_task_wdt_add(nullptr) != ESP_OK) return 0;
        // A truncated blank line can look like the end of otherwise valid headers.
        return expired() ? HTTPC_ERROR_READ_TIMEOUT : code;
    }

    using WiFiClientSecure::connect;
    int connect(const char* host, uint16_t port, int32_t timeout) override {
        if (!fetching || expired()) return 0;
        const int result = WiFiClientSecure::connect(host, port, timeout);
        connectedAt = millis();
        return result;
    }

    int available() override {
        // Arduino-ESP32 3.3.8 polls here between lines AND in each secure read
        // inside Stream::readStringUntil(). Its idle timeout restarts on every byte.
        if (fetching && expired()) {
            fetching = false;
            setTimeout(0);  // release an in-progress Stream::timedRead() too
            stop();
            return 0;
        }
        return WiFiClientSecure::available();
    }
};
