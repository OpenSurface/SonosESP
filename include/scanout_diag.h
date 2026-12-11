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
// Serial commands (typed into the monitor, handled from screenshotPoll()):
//   scanout        counters, and the worst frame gap since the last "scanout"
//   scanout nvs    bench test: a burst of NVS writes, then the same counters
//   scanout erase  bench test: 4 x 64 KB block erases at the end of the
//                  inactive OTA slot (past any image in it), then the counters

void scanoutLogBoot(void);                    // after display_init()
void scanoutCheck(void);                      // from logHeapStatus(); silent unless an underrun
bool scanoutSerialCommand(const char* cmd);   // true if cmd was a "scanout" command

#endif // SCANOUT_DIAG_H
