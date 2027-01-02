#pragma once
#include <stdint.h>

// The wake request and the press delivered to LVGL are consumed separately.
enum class TouchWake { None, Press, WakeOnly };

class TouchLatch {
public:
    bool dark = false;
    uint32_t last_touch_time = 0;   // also stamped by screenWake() for a new track

    void sample(bool down, int32_t x, int32_t y, uint32_t now) {
        if (!down) {
            // The GT911 can give an empty read between points. Require three
            // misses (~30 ms) to end a wake-only contact, or a drag can turn
            // into a fresh press as soon as the screen lights up. Leave the
            // release timing of ordinary taps alone.
            if (contact == TouchWake::WakeOnly && ++misses < 3) return;
            contact = TouchWake::None;
            return;
        }

        last_touch_time = now;   // a long drag is not idle
        misses = 0;
        if (contact == TouchWake::None) {
            // Decide on the leading edge, before either task can consume it.
            contact = dark ? TouchWake::WakeOnly : TouchWake::Press;
            if (wake != TouchWake::WakeOnly) wake = contact;
        }
        if (contact == TouchWake::WakeOnly) return;
        px = x;
        py = y;
        pending = true;
    }

    TouchWake takeWake() {
        // A second press can act immediately, even before the wake fade
        // gets going. The current contact stays suppressed until release.
        if (wake == TouchWake::WakeOnly) dark = false;
        const TouchWake result = wake;
        wake = TouchWake::None;
        return result;
    }

    // A whole tap between polls still reports one press, then a release.
    bool read(int32_t& x, int32_t& y) {
        if (!pending && contact != TouchWake::Press) return false;
        x = px;
        y = py;
        pending = false;
        return true;
    }

private:
    int32_t px = 0, py = 0;
    bool pending = false;
    uint8_t misses = 0;
    TouchWake contact = TouchWake::None;
    TouchWake wake = TouchWake::None;
};
