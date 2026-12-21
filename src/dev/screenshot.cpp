/**
 * Serial frame grab, for documentation screenshots. Dev-tools builds only.
 *
 * Type "screenshot" into the serial monitor and the next completed frame is
 * base64'd out of the port. tools/screenshot.py drives it and writes a PNG.
 *
 * The frame already exists: LVGL keeps one contiguous RGB565 buffer of the
 * whole screen (RENDER_MODE_DIRECT on the 4" with partial render, FULL
 * otherwise), and display_flush() hands it over complete on the last flush of
 * a refresh. Nothing is re-rendered; we copy bytes that are already there.
 *
 * Cost when idle is one bool test per flush. The frame is copied ONLY after a
 * request arrives. Copying every frame unconditionally would be ~768KB of
 * memcpy at frame rate for a feature used a handful of times; keeping a bare
 * pointer to px_map instead would be worse, because the draw buffers are
 * double-buffered and the frame you kept a pointer to is being overwritten
 * while you dump it.
 *
 * The dump blocks the calling task for a second or two, so the UI freezes for
 * its duration. That is fine for a deliberate command and is why nothing calls
 * it automatically.
 *
 * Not in the firmware people install after v2.6.1: it is a command that
 * listens on the serial port, and its USB write timeout handling froze a panel
 * (see USB_TX_TIMEOUT_NORMAL_MS below).
 */
#include "dev_tools.h"

#if SONOS_DEV_TOOLS
#include "dev_internal.h"
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>

// The Arduino core's own default for HWCDC (cores/esp32/HWCDC.cpp,
// tx_timeout_ms), and what the port must go back to after a dump.
//
// NOT 0. This file used to end a dump with setTxTimeoutMs(0), meaning "never
// wait". In the core this project is pinned to, HWCDC::write() counts its
// retries down from that value in an unsigned and tests for zero after the
// decrement, so 0 wraps to four billion: the write then waits for ever when a
// computer is plugged in and nothing is reading the port. A panel that had
// taken one screenshot froze at the next burst of log lines once the serial
// program was closed with the cable still in, and the task watchdog restarted
// it 30 s later (2026-12-21, 7", coredump: mainAppTask in HWCDC::write).
// With 100 a write gives up after 100 ms and the port marks itself not
// connected, which is what every boot has always run with.
static const uint32_t USB_TX_TIMEOUT_NORMAL_MS = 100;
// While a frame is going out, wait for buffer space instead of dropping lines.
static const uint32_t USB_TX_TIMEOUT_DUMP_MS   = 1000;

// ── State shared between the flush callback and the main task ───────────────
// s_request is set by the serial command and cleared by the flush callback;
// s_ready is set by the flush callback and cleared by the dump. Both are single
// writer / single reader in each direction, so a plain volatile bool is enough
// and no mutex is needed on the flush path (which must stay cheap).
static volatile bool s_request = false;
static volatile bool s_ready   = false;
static uint8_t*      s_buf     = nullptr;
static size_t        s_len     = 0;
static uint32_t      s_w = 0, s_h = 0;

// Base64 payload per line. MUST be a multiple of 4: a base64 group is 4
// characters encoding 3 bytes, and splitting a group across a newline shifts
// every byte that follows it.
static const int kLineLen = 76;
static const int kPerLine = (kLineLen / 4) * 3;   // 57 source bytes per line

// Every payload line carries its own index: "0A3F:AAAA...".
//
// Other FreeRTOS tasks print to this same port and nothing prevents one landing
// in the middle of a payload line. That line is then unrecoverable — and
// without an index there is no way to know WHICH line was damaged, so the frame
// simply arrives short. With an index the host knows exactly which lines it is
// missing and asks for those again, so a stray log line costs one retransmitted
// line instead of the entire capture.
static void emitLine(uint32_t idx, const char* payload) {
    char out[8 + kLineLen + 1];
    snprintf(out, sizeof(out), "%04X:%s", (unsigned)idx, payload);
    Serial.println(out);
}

// Encode one line's worth of source bytes (57 -> 76 base64 characters).
static void encodeLine(size_t byteOff, char* dst) {
    static const char* B64 =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const uint8_t* p = s_buf;
    int col = 0;
    size_t end = byteOff + kPerLine;
    if (end > s_len) end = s_len;

    for (size_t i = byteOff; i < end; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16;
        if (i + 1 < s_len) v |= (uint32_t)p[i + 1] << 8;
        if (i + 2 < s_len) v |= p[i + 2];
        dst[col++] = B64[(v >> 18) & 63];
        dst[col++] = B64[(v >> 12) & 63];
        dst[col++] = (i + 1 < s_len) ? B64[(v >> 6) & 63] : '=';
        dst[col++] = (i + 2 < s_len) ? B64[ v        & 63] : '=';
    }
    dst[col] = 0;
}

void devScreenshotCaptureHook(const uint8_t* px_map, const lv_area_t* area) {
    // The entire cost of this feature on the hot path.
    if (!s_request || s_ready) return;

    // The caller passes the whole screen: FULL mode always flushes it, and the
    // 4" partial path (DIRECT mode) passes its full buffer on the last flush of
    // a refresh. Anything smaller would mean copying DISPLAY_WIDTH*DISPLAY_HEIGHT
    // out of a smaller buffer — a read overrun. Leave the request pending and
    // try again on the next flush rather than capture a torn or short frame.
    const uint32_t w = (uint32_t)(area->x2 - area->x1 + 1);
    const uint32_t h = (uint32_t)(area->y2 - area->y1 + 1);
    if (w != DISPLAY_WIDTH || h != DISPLAY_HEIGHT) return;

    const size_t need = (size_t)w * h * 2;   // RGB565, LV_COLOR_DEPTH 16

    if (!s_buf) {
        // PSRAM deliberately: this is 768KB on the 4" and 1.2MB on the 7", and
        // internal DMA-capable heap is the scarce resource on this board.
        s_buf = (uint8_t*)heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
        if (!s_buf) {
            s_request = false;
            Serial.println("[shot-err] could not allocate capture buffer");
            return;
        }
    }

    memcpy(s_buf, px_map, need);
    s_w = w; s_h = h; s_len = need;

    s_request = false;
    s_ready   = true;
}

static void releaseBuffer(void) {
    if (s_buf) { heap_caps_free(s_buf); s_buf = nullptr; }
    s_len   = 0;
    s_ready = false;
}

static void dumpScreenshot(void) {
    const uint32_t nLines = (uint32_t)((s_len + kPerLine - 1) / kPerLine);

    // The byte and line counts go in the header so the host can prove it
    // received everything. A truncated transfer otherwise decodes into a
    // plausible-looking image with a corrupt tail — worse than a clear failure.
    Serial.printf("[shot] %u %u %u %u\n",
                  (unsigned)s_w, (unsigned)s_h, (unsigned)s_len, (unsigned)nLines);

    // USB-CDC drops writes it cannot place in the TX buffer — it does not block
    // and does not retry — so a host that falls behind silently loses whole
    // lines. Raising the TX timeout makes write() wait for space instead of
    // discarding; flushing periodically stops the buffer ever filling.
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(USB_TX_TIMEOUT_DUMP_MS);
#endif

    char payload[kLineLen + 1];
    for (uint32_t i = 0; i < nLines; i++) {
        encodeLine((size_t)i * kPerLine, payload);
        emitLine(i, payload);

        // Deliberately NO vTaskDelay here. Yielding hands the CPU to tasks that
        // then print into the middle of a line, and every such line costs a
        // retransmit. The watchdog needs the reset, not a yield.
        //
        // Reset every line, not every 32. USB_TX_TIMEOUT_DUMP_MS above means one
        // emitLine() can block for a full second when the host stops draining,
        // so a 32-line cadence is up to 32s between feeds against a 30s
        // WATCHDOG_TIMEOUT_SEC - closing the terminal mid-dump was enough to
        // panic the device, and a 4" frame is 13,474 lines. The reset is a
        // couple of instructions and does not yield, so this does not weaken
        // the reasoning above. The flush stays on the 32-line cadence.
        esp_task_wdt_reset();
        if ((i & 0x1F) == 0) {
            Serial.flush();
        }
    }

    Serial.println("[/shot]");
    Serial.flush();
    esp_task_wdt_reset();
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(USB_TX_TIMEOUT_NORMAL_MS);   // the boot value. Never 0: see the constant
#endif

    s_ready = false;   // buffer deliberately kept, for "shotline" retransmits
}

// Resend one line. The host asks for these when a log line has landed inside
// one. The capture buffer is still held from the dump.
static void resendLine(uint32_t idx) {
    if (!s_buf || (size_t)idx * kPerLine >= s_len) {
        Serial.printf("[shot-err] line %u unavailable\n", (unsigned)idx);
        return;
    }
    char payload[kLineLen + 1];
    encodeLine((size_t)idx * kPerLine, payload);
    emitLine(idx, payload);
    Serial.flush();
}

// A frame captured on a previous pass is ready: ship it. True if it did.
bool devScreenshotService(void) {
    if (!s_ready) return false;
    dumpScreenshot();
    return true;
}

// "screenshot" | "shotline <hex>" | "shotfree". True if cmd was one of them.
bool devScreenshotCommand(const char* cmd) {
    if (strcmp(cmd, "screenshot") == 0) {
        if (s_request) {
            Serial.println("[shot-busy] request already queued");
        } else {
            releaseBuffer();                    // drop any previous frame
            s_request = true;
            lv_obj_t* scr = lv_screen_active();
            if (scr) lv_obj_invalidate(scr);    // force a flush to capture
        }
        return true;
    }
    if (strncmp(cmd, "shotline ", 9) == 0) {
        resendLine((uint32_t)strtoul(cmd + 9, nullptr, 16));
        return true;
    }
    if (strcmp(cmd, "shotfree") == 0) {
        releaseBuffer();
        return true;
    }
    return false;
}

#endif // SONOS_DEV_TOOLS
