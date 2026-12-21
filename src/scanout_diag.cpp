#include "scanout_diag.h"
#include "config.h"
#include <Arduino.h>
#include "sonos_scanout.h"   // also what links lib/sonos_scanout in (lib_ldf_mode = deep)

// The bench commands that used to live here ("scanout", "scanout nvs",
// "scanout erase") are in src/dev/scanout_bench.cpp, dev-tools builds only.

// Microseconds as "16.7" ms, without dragging float formatting in.
static void printMs(uint32_t us) {
    Serial.printf("%u.%u ms", (unsigned)(us / 1000), (unsigned)((us % 1000) / 100));
}

void scanoutLogBoot(void) {
    sonos_scanout_stats_t s;
    sonos_scanout_get_stats(&s, false);
    // The two flags the bench checks first. 0 is not a failure - the driver
    // fell back to the stock interrupt flags or allocation caps and the panel
    // runs exactly as it did before this library - but it does mean flash
    // writes can still blank it.
    Serial.printf("[SCANOUT] cache_safe_irqs=%d control_internal=%d%s\n",
                  s.cache_safe_irqs ? 1 : 0, s.control_internal ? 1 : 0,
                  s.cache_safe_irqs ? "" : " (stock fallback: flash writes may still flash blue)");
}

void scanoutCheck(void) {
    static uint32_t last_underruns = 0;
    sonos_scanout_stats_t s;
    sonos_scanout_get_stats(&s, false);
    DMA_LOG("[SCANOUT] frames=%u underruns=%u max_gap=%uus\n", (unsigned)s.dma_frames,
            (unsigned)s.underruns, (unsigned)s.max_frame_gap_us);
    // An underrun is a visibly blue frame, so it is worth a line even with
    // telemetry off. Called once a minute at most, and silent otherwise.
    if (s.underruns != last_underruns) {
        Serial.printf("[SCANOUT] %u new underrun(s), %u since boot - worst frame gap ",
                      (unsigned)(s.underruns - last_underruns), (unsigned)s.underruns);
        printMs(s.max_frame_gap_us);
        Serial.println(" since boot");
        last_underruns = s.underruns;
    }
}
