/**
 * Memory trace: the lines that exist to investigate where internal (DMA) memory
 * goes, not to report what the panel is doing. Dev-tools builds only.
 *
 *   === MEMORY MAP ===     once at boot, after Wi-Fi and before LVGL
 *   [ART/<step>] MEM:      free memory at each step of a cover download
 *   [ART/<step>] SDIO:     time since each network event the SDIO gates read
 *
 * The other trace lines ([ART/burst], [LYRICS] PRE / Mutex / HTTPS open and
 * closed, [POLL] Skip) are DEV_TRACE() calls where they happen.
 *
 * Every one of these was in the normal firmware until v2.6.1. They moved here
 * because a line printed on every track change, on every panel, is a cost with
 * no reader; tools/serial_capture.py and a dev-tools build give the same log
 * when it is wanted.
 */
#include "dev_tools.h"

#if SONOS_DEV_TOOLS
#include <esp_heap_caps.h>
#include "ui_common.h"

void devLogMemoryMap(void) {
    {
        size_t dma_free    = heap_caps_get_free_size(MALLOC_CAP_DMA);
        size_t dma_total   = heap_caps_get_total_size(MALLOC_CAP_DMA);
        size_t psram_free  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
        size_t int_free    = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        size_t int_total   = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
        size_t wifi_used   = dma_total > dma_free ? dma_total - dma_free : 0;
        Serial.println("\n=== MEMORY MAP (post-WiFi, pre-LVGL) ===");
        Serial.printf("  DMA SRAM:   %4uKB free / %4uKB total  (WiFi permanent: %uKB)\n",
                      dma_free/1024, dma_total/1024, wifi_used/1024);
        Serial.printf("  PSRAM:      %4uKB free / %4uKB total\n",
                      psram_free/1024, psram_total/1024);
        Serial.printf("  IRAM/DRAM:  %4uKB free / %4uKB total\n",
                      int_free/1024, int_total/1024);
        Serial.println("  --- DMA SRAM consumer estimates ---");
        Serial.printf("  WiFi/SDIO permanent:     ~%uKB (hosted RX pool, DMA descs, HMAC, LMAC)\n",
                      wifi_used/1024);
        Serial.printf("  lwIP TIME_WAIT PCBs:     0-??KB (variable; use [SOAP/DMA] logs)\n");
        Serial.printf("  Art TCP SO_RCVBUF=%uKB:   ~9KB  (during art HTTP download only)\n",
                      ART_TCP_RCVBUF/1024);
        Serial.printf("  JPEG HW decode output:   ~??KB (log [ART/pre-decode vs post-decode] MEM)\n");
        Serial.printf("  mbedTLS HTTPS session:   ~5KB  (during lyrics/clock HTTPS only)\n");
        // ART_MIN_DMA_PRE_BURST is the gate a download must actually clear.
        // ART_MIN_FREE_DMA (8KB) was printed here for years and is not a gate at
        // all -- config.h says so in as many words -- which understated the real
        // floor sevenfold to anyone diagnosing DMA depletion from a pasted log.
        Serial.printf("  Download gate:           ~%uKB (ART_MIN_DMA_PRE_BURST)\n",
                      ART_MIN_DMA_PRE_BURST/1024);
        Serial.printf("  Abort floor:             ~%uKB (ART_TCP_RCVBUF_DL_SAFETY)\n",
                      ART_TCP_RCVBUF_DL_SAFETY/1024);
        Serial.println("  --- PSRAM consumer estimates ---");
        // The 7" is native landscape and allocates two. The 4" allocates ONE with
        // partial render (DIRECT mode, areas rotated straight into the panel FB),
        // and three without it: buf1, buf2 and rotate_buf for the full-frame path.
#if SCREEN_SIZE == 7
        const unsigned fb_count = 2;
#elif DISPLAY_PARTIAL_RENDER
        const unsigned fb_count = 1;
#else
        const unsigned fb_count = 3;
#endif
        Serial.printf("  LVGL frame bufs: ~%uKB (%u x %ux%ux2)\n",
                      fb_count*DISPLAY_WIDTH*DISPLAY_HEIGHT*2/1024,
                      fb_count, DISPLAY_WIDTH, DISPLAY_HEIGHT);
        // Derived, not remembered: this said "~230KB (2 slots x 240x240x2)" while
        // art is decoded at ART_PX -- 420 on the 4", 525 on the 7" -- so the true
        // figure was three to four times larger.
        Serial.printf("  Art LRU cache:   ~%uKB (2 slots x %ux%ux2)\n",
                      2*ART_PX*ART_PX*2/1024, ART_PX, ART_PX);
        Serial.printf("  Art task stack:    %uKB\n", ART_TASK_STACK_SIZE/1024);
        Serial.printf("  Art download buf:  %uKB max (alloc+free per download)\n",
                      ART_MAX_DOWNLOAD_SIZE/1024);
        // mainAppTask is the ONLY task on an internal stack, and deliberately so:
        // NVS writes assert if the calling task's stack is in cache-mapped PSRAM.
        // The other four are static PSRAM allocations, which is the whole reason
        // there is DMA SRAM headroom for SDIO at all. Listing them under "Internal
        // SRAM" implied five tasks competing for the crash-critical pool, which is
        // the opposite of the truth.
        Serial.println("  --- Task stacks ---");
        Serial.printf("  mainAppTask: %uKB (internal SRAM — NVS-write safe)\n",
                      MAIN_APP_TASK_STACK/1024);
        Serial.printf("  PSRAM stacks: SonosPoll %uKB  SonosNet %uKB  Lyrics %uKB  ClockBG %uKB\n",
                      SONOS_POLL_TASK_STACK/1024, SONOS_NET_TASK_STACK/1024,
                      LYRICS_TASK_STACK/1024, CLOCK_BG_TASK_STACK/1024);
        Serial.println("=========================================\n");
    }
}

void devTraceArtSdio(const char* tag) {
    unsigned long now = millis();
    Serial.printf("[ART/%s] SDIO: 500=%ldms net=%ldms https=%ldms q=%ldms art_end=%ldms adlp=%d\n", tag,
        last_transient_500_ms    ? (long)(now - last_transient_500_ms)    : -1L,
        last_network_end_ms      ? (long)(now - last_network_end_ms)      : -1L,
        last_https_end_ms        ? (long)(now - last_https_end_ms)        : -1L,
        last_queue_fetch_time    ? (long)(now - last_queue_fetch_time)    : -1L,
        last_art_download_end_ms ? (long)(now - last_art_download_end_ms) : -1L,
        (int)art_download_in_progress);
}
void devTraceArtMem(const char* tag) {
    Serial.printf("[ART/%s] MEM: heap=%u dma=%u psram=%u stk=%u\n", tag,
        heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
        heap_caps_get_free_size(MALLOC_CAP_DMA),
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        uxTaskGetStackHighWaterMark(NULL));
}

#endif // SONOS_DEV_TOOLS
