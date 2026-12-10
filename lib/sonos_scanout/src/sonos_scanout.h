// Cache-safe MIPI-DSI scan-out: read-only diagnostics.
//
// Including this header is also what pulls the library into the link
// (lib_ldf_mode = deep). Its two .c files replace the SDK's
// esp_lcd_panel_dpi.c and dw_gdma.c, so nothing else has to call into it for
// the panel drivers in lib/st7701_lcd and lib/jd9165_lcd to use it.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t dma_frames;          // completed full-frame DMA transfers since boot
    uint32_t max_frame_gap_us;    // largest gap between two of them since boot
    uint32_t window_max_gap_us;   // largest gap since the last reset_window read
    uint32_t underruns;           // DSI bridge FIFO underruns since boot (= blue)
    bool     control_internal;    // panel, bus, DMA channel/group/link lists in internal RAM
    bool     cache_safe_irqs;     // both scan-out interrupts allocated with ESP_INTR_FLAG_IRAM
} sonos_scanout_stats_t;

// Task context only. Counters are written by the scan-out interrupts and read
// here with relaxed atomics; nothing is logged, locked or allocated per frame.
// reset_window clears window_max_gap_us after reading it.
void sonos_scanout_get_stats(sonos_scanout_stats_t *out, bool reset_window);

#ifdef __cplusplus
}
#endif
