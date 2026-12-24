// =============================================================================
//  dev_tools.h  —  the firmware's main doorway into src/dev/
//
//  src/dev/ holds what exists to investigate, test or document the firmware,
//  not to run it: the serial screenshot command, serial navigation, the bench
//  commands, the battery simulator and the memory trace lines. The normal
//  environments do not compile that folder, and with SONOS_DEV_TOOLS at 0
//  (config.h) everything below is an empty inline or macro, so a call site
//  costs nothing and reads the same in both builds.
//
//  To get the tools, build a dev environment:
//      pio run -e esp32_4inch_dev -t upload      (or esp32_7inch_dev)
//  See src/dev/README.md for what each one does.
// =============================================================================
#ifndef DEV_TOOLS_H
#define DEV_TOOLS_H

#include <Arduino.h>
#include "lvgl.h"
#include "config.h"

#if SONOS_DEV_TOOLS

// Main task loop, every pass: reads serial commands, and sends a captured
// screenshot once the display has handed one over.
void devToolsPoll(void);

// display_flush(), every frame. Returns at once unless a screenshot has been
// asked for. `area` confirms the flush is a full frame before anything is
// copied.
void devScreenshotCaptureHook(const uint8_t* px_map, const lv_area_t* area);

// Once at boot, after Wi-Fi and before LVGL: where the memory went.
void devLogMemoryMap(void);

// Cover download, at each step: free memory, and how long since each network
// event the SDIO gates look at. `tag` names the step ("pre-GET", "dl-start").
void devTraceArtMem(const char* tag);
void devTraceArtSdio(const char* tag);

// requestAlbumArt(), every request: the fixed test address the "arttest"
// command set, or nullptr. Lets a bench without the right account run a
// service's cover through the real download path.
const char* devArtTestURL(void);

// One trace line. For steps that are worth a line only while investigating.
#define DEV_TRACE(fmt, ...) Serial.printf(fmt, ##__VA_ARGS__)

#else  // normal firmware: nothing is compiled in

static inline void devToolsPoll(void) {}
static inline void devScreenshotCaptureHook(const uint8_t*, const lv_area_t*) {}
static inline void devLogMemoryMap(void) {}
static inline void devTraceArtMem(const char*) {}
static inline void devTraceArtSdio(const char*) {}
static inline const char* devArtTestURL(void) { return nullptr; }
#define DEV_TRACE(fmt, ...) ((void)0)

#endif // SONOS_DEV_TOOLS

#endif // DEV_TOOLS_H
