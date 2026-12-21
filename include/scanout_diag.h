#ifndef SCANOUT_DIAG_H
#define SCANOUT_DIAG_H

// ---------------------------------------------------------------------------
// Display scan-out health: the counters kept by lib/sonos_scanout.
// ---------------------------------------------------------------------------
// The panel is refreshed by a DMA that an interrupt restarts after every
// frame. Stock ESP-IDF masks that interrupt while flash is being written, so a
// write longer than a frame (an NVS page erase, OTA's erases) starves the DSI
// bridge and the panel shows blue. lib/sonos_scanout keeps the interrupt
// running; these report whether that took, and what the panel actually saw.
//
//   [SCANOUT] cache_safe_irqs=1 control_internal=1     once, after display init
//   [SCANOUT] N new underrun(s) ...                    only when one happened
//
// The bench commands ("scanout", "scanout nvs", "scanout erase") write to flash
// on purpose and are in dev-tools builds only: src/dev/scanout_bench.cpp.

void scanoutLogBoot(void);                    // after display_init()
void scanoutCheck(void);                      // from logHeapStatus(); silent unless an underrun

#if defined(SONOS_DEV_TOOLS) && SONOS_DEV_TOOLS
bool scanoutSerialCommand(const char* cmd);   // true if cmd was a "scanout" command
#endif

#endif // SCANOUT_DIAG_H
