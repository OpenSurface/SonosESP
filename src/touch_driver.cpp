#include "touch_driver.h"
#include <Wire.h>
#include <TAMC_GT911.h>

// ============================================================================
// Why this driver samples on its own task
// ============================================================================
// touch_read() used to call ts.read() directly, so the panel was only sampled
// when LVGL got round to asking — and LVGL only asks from inside
// lv_timer_handler(), on mainAppTask, in the same loop that renders. A tap that
// began and ended between two of those calls was never seen at all.
//
// That is invisible while frames are quick and obvious when they are not, which
// is exactly the pattern reported: the Immersive theme (animated full-screen
// lyric stage over a saturated backdrop) needed repeated taps on its transport
// buttons, while the lighter themes were fine. Enlarging the buttons changed
// nothing, because the touch was being dropped rather than mis-aimed.
//
// So the panel is now polled by a small task on core 0, independent of whatever
// core 1 is drawing, and a press is LATCHED. If a whole tap happens between two
// LVGL polls, the next poll still reports one press, and the one after that
// reports the release — LVGL sees a complete click either way.
// ============================================================================

#define TOUCH_SAMPLE_MS     10      // panel poll interval
#define TOUCH_TASK_STACK    3072
#define TOUCH_TASK_PRIORITY 4       // above Sonos polling (3); sleeps between samples
#define TOUCH_TASK_CORE     0       // mainAppTask renders on core 1

// Wire's receive buffer has to hold the GT911's whole config block. TAMC_GT911's
// reset() reads it in one Wire.requestFrom() - 185 bytes, 0x8047-0x80FF - while
// Arduino's default buffer is 128, and requestFrom() hands the full length to
// i2cRead() without clamping it. So every boot, on both panels, wrote 57 bytes
// past the buffer into the heap. It went unnoticed until an unrelated change
// moved the allocations and it landed on the I2C bus mutex: a Load access fault
// at 0x29 in xTaskRemoveFromEventList, releasing that lock after the read.
// Must be set before Wire.begin(), which is what allocates the buffer.
#define TOUCH_WIRE_BUFFER   256
static_assert((GT911_CONFIG_SIZE) <= TOUCH_WIRE_BUFFER, "the GT911 config read must fit Wire's buffer");

#if SCREEN_SIZE != 7
// ============================================================================
// 4" GT911 — portrait sensor (480×800) mapped to landscape (800×480) via a
// manual 90° rotation that matches the ST7701 display rotation.
// ============================================================================
#define TOUCH_MAP_X1 480
#define TOUCH_MAP_X2 0
#define TOUCH_MAP_Y1 800
#define TOUCH_MAP_Y2 0

TAMC_GT911 ts = TAMC_GT911(TOUCH_GT911_SDA, TOUCH_GT911_SCL, TOUCH_GT911_INT, TOUCH_GT911_RST,
                           max(TOUCH_MAP_X1, TOUCH_MAP_X2),
                           max(TOUCH_MAP_Y1, TOUCH_MAP_Y2));

static void touch_begin_hw(void) {
    if (Wire.setBufferSize(TOUCH_WIRE_BUFFER) != TOUCH_WIRE_BUFFER) {
        Serial.println("[Touch] WARNING: could not enlarge the I2C buffer");
    }
    Wire.begin(TOUCH_GT911_SDA, TOUCH_GT911_SCL);
    ts.begin();
    ts.setRotation(ROTATION_NORMAL);  // Normal orientation - LVGL handles rotation
}

// Reads the panel once. Returns true and fills x/y (LVGL landscape coords) when
// a finger is down.
static bool touch_sample(int32_t* x, int32_t* y) {
    ts.read();
    // Match the 7" branch: isTouched is derived from touches, but check both so a
    // zero/garbage count can never reach points[0]. (The library loop itself is
    // bounds-clamped by scripts/patch_gt911_bounds.py.)
    if (!ts.isTouched || ts.touches <= 0) return false;

    // Touch sensor reports physical coordinates in portrait orientation.
    // Physical panel: 480x800 portrait -> LVGL sees: 800x480 landscape.
    int16_t touch_x = map(ts.points[0].x, TOUCH_MAP_X1, TOUCH_MAP_X2, 0, 479);
    int16_t touch_y = map(ts.points[0].y, TOUCH_MAP_Y1, TOUCH_MAP_Y2, 0, 799);

    if (touch_x < 0) touch_x = 0;
    if (touch_x > 479) touch_x = 479;
    if (touch_y < 0) touch_y = 0;
    if (touch_y > 799) touch_y = 799;

    // 90° rotation to match the display: portrait (x, y) -> landscape (y, 479 - x)
    *x = touch_y;
    *y = 479 - touch_x;
    return true;
}

#else  // SCREEN_SIZE == 7
// ============================================================================
// 7" GT911 — native landscape sensor (1024×600). No rotation: raw coordinates
// map directly to LVGL's landscape framebuffer.
// ============================================================================
TAMC_GT911 ts = TAMC_GT911(TOUCH_GT911_SDA, TOUCH_GT911_SCL, TOUCH_GT911_INT, TOUCH_GT911_RST,
                           TOUCH_PANEL_WIDTH, TOUCH_PANEL_HEIGHT);

static void touch_begin_hw(void) {
    if (Wire.setBufferSize(TOUCH_WIRE_BUFFER) != TOUCH_WIRE_BUFFER) {
        Serial.println("[Touch] WARNING: could not enlarge the I2C buffer");
    }
    Wire.begin(TOUCH_GT911_SDA, TOUCH_GT911_SCL);
    ts.begin();
    ts.setRotation(ROTATION_INVERTED);
}

static bool touch_sample(int32_t* x, int32_t* y) {
    ts.read();
    if (!ts.isTouched || ts.touches <= 0) return false;

    int16_t rx = map(ts.points[0].x, 0, TOUCH_PANEL_WIDTH - 1, 0, DISPLAY_WIDTH - 1);
    int16_t ry = map(ts.points[0].y, 0, TOUCH_PANEL_HEIGHT - 1, 0, DISPLAY_HEIGHT - 1);
    *x = constrain(rx, 0, DISPLAY_WIDTH - 1);
    *y = constrain(ry, 0, DISPLAY_HEIGHT - 1);
    return true;
}

#endif  // SCREEN_SIZE

// The sampler and the UI task share the latch. Only copy or update its state
// under the lock: no I2C, LVGL or screen wake inside the critical section.
static portMUX_TYPE touch_mux = portMUX_INITIALIZER_UNLOCKED;
static TouchLatch latch;

// ── Why the wake is latched instead of called ──────────────────────────────
// This task samples on core 0; mainAppTask renders on core 1. resetScreenTimeout()
// calls lv_anim_delete() and, on the night path, lv_anim_start() — both of which
// mutate LVGL's global animation list. lv_conf.h sets LV_USE_OS LV_OS_NONE, so
// LVGL takes no internal lock, and lv_timer_handler() on core 1 is walking that
// same list and dereferencing its nodes. Freeing one from here is a use-after-free.
//
// Harmless until v2.0.8: before night hours, resetScreenTimeout() contained no
// lv_* call at all, which is why sampling from another core was safe to begin with.
//
// So the press is latched and mainAppTask performs the wake. Cost is at most one
// 3ms iteration of latency — still sooner than the LV_EVENT_PRESSED path, which
// waits for the LVGL indev poll. It also keeps LVGL and PSRAM untouched while an
// OTA flash write has the cache disabled, which the direct call did not.

static lv_indev_t* indev = NULL;

static void touchSamplerTask(void*) {
    for (;;) {
        int32_t x = 0, y = 0;
        const bool down = touch_sample(&x, &y);
        taskENTER_CRITICAL(&touch_mux);
        latch.sample(down, x, y, millis());
        taskEXIT_CRITICAL(&touch_mux);
        vTaskDelay(pdMS_TO_TICKS(TOUCH_SAMPLE_MS));
    }
}

void touch_set_dark(bool dark) {
    taskENTER_CRITICAL(&touch_mux);
    latch.dark = dark;
    taskEXIT_CRITICAL(&touch_mux);
}

TouchWake touch_take_wake_request(void) {
    taskENTER_CRITICAL(&touch_mux);
    const TouchWake wake = latch.takeWake();
    taskEXIT_CRITICAL(&touch_mux);
    return wake;
}

// Both writers take millis() under the same lock: a delayed store on one
// core must not roll back a newer sample on the other.
void touch_note_activity(void) {
    taskENTER_CRITICAL(&touch_mux);
    latch.last_touch_time = millis();
    taskEXIT_CRITICAL(&touch_mux);
}

uint32_t touch_last_activity_ms(void) {
    taskENTER_CRITICAL(&touch_mux);
    const uint32_t last = latch.last_touch_time;
    taskEXIT_CRITICAL(&touch_mux);
    return last;
}

void touch_read(lv_indev_t *indev_drv, lv_indev_data_t *data) {
    taskENTER_CRITICAL(&touch_mux);
    const bool pressed = latch.read(data->point.x, data->point.y);
    taskEXIT_CRITICAL(&touch_mux);
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool touch_init(void) {
    Serial.printf("[Touch] Initializing GT911 for %s...\n", DISPLAY_MODEL);

    touch_begin_hw();
    Serial.println("[Touch] GT911 initialized!");

    indev = lv_indev_create();
    if (!indev) {
        Serial.println("[Touch] ERROR: Failed to create input device");
        return false;
    }
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read);

    BaseType_t ok = xTaskCreatePinnedToCore(touchSamplerTask, "Touch", TOUCH_TASK_STACK, NULL,
                                            TOUCH_TASK_PRIORITY, NULL, TOUCH_TASK_CORE);
    if (ok != pdPASS) {
        // Not fatal: without the sampler no touches are reported, so say so
        // loudly rather than leaving a dead touchscreen looking like a hang.
        Serial.println("[Touch] ERROR: sampler task failed to start — touch will not work");
        return false;
    }
    Serial.printf("[Touch] Sampler task on core %d, every %dms\n",
                  TOUCH_TASK_CORE, TOUCH_SAMPLE_MS);
    return true;
}
