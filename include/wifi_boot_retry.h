#pragma once
/**
 * One-shot policy for the saved-network boot join.
 *
 * The event callback only changes an atomic state. setup() consumes a pending
 * retry after its existing 500 ms delay and checks WiFi.status() before calling
 * esp_wifi_connect(). No Arduino types here, so native tests exercise the same
 * transitions as the firmware.
 */
#include <atomic>
#include <stdint.h>

namespace wifi_boot_retry {

class Policy {
public:
    // Arm only for the initial saved-network begin(). A rejected begin or no
    // credentials leaves the policy done.
    void start(bool saved) { state_.store(saved ? WAITING : DONE); }

    void rejectBegin() { finish(); }
    void connected() { finish(); }
    void stopped() { finish(); }

    // Only an initial ASSOC_LEAVE can arm the retry. Any other disconnect
    // cancels it, even if setup() has not consumed the pending retry yet.
    void disconnected(bool assoc_leave) {
        if (!assoc_leave) {
            finish();
            return;
        }
        uint8_t expected = WAITING;
        state_.compare_exchange_strong(expected, RETRY_PENDING);
    }

    // Consume even when the radio is no longer disconnected: a racing
    // association must not cause a second attempt later.
    bool takeRetry(bool still_disconnected) {
        uint8_t expected = RETRY_PENDING;
        if (!state_.compare_exchange_strong(expected, DONE)) return false;
        return still_disconnected;
    }

    // End the boot window; the callback remains registered but becomes inert.
    void finish() { state_.store(DONE); }

private:
    enum State : uint8_t { DONE = 0, WAITING = 1, RETRY_PENDING = 2 };
    std::atomic<uint8_t> state_{DONE};
};

}  // namespace wifi_boot_retry
