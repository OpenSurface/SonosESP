/**
 * Aura start-up screen (design board "Boot"): the wordmark, and three
 * subsystem checks side by side that land as each subsystem actually reports,
 * then a fade into the player.
 *
 * The check lines are DRIVEN BY EVENTS, not by a timeline. That is the whole
 * point of the design note ("a slow Wi-Fi join holds the timeline at its line
 * instead of faking progress"): bootScreenCheck() is called from setup() at the
 * moment a subsystem is known-good, and carries the real value it resolved to,
 * so a stalled join visibly stalls on the Wi-Fi row.
 */
#ifndef UI_BOOT_SCREEN_H
#define UI_BOOT_SCREEN_H

#include "lvgl.h"

// Only things the boot actually determines. There WAS a fourth line, "Lyrics &
// weather", which reported the provider names — but nothing at boot contacts
// LRCLIB or Open-Meteo, so it was a constant dressed up as a result. A check
// line that always says the same thing teaches the user to ignore all of them.
typedef enum {
    BOOT_CHECK_DISPLAY = 0,   // panel driver + resolution
    BOOT_CHECK_WIFI,          // SSID + RSSI, or why not
    BOOT_CHECK_SPEAKERS,      // room that answered, or why none did
    BOOT_CHECK_COUNT
} BootCheck;

// Builds the start-up screen and loads it: wordmark, and the three checks in
// their waiting state.
void bootScreenCreate(void);

// Pumps one LVGL frame (setup() has no free-running tick). The design has no
// progress bar - the checks are the progress - so the percent is unused.
void bootScreenProgress(int percent);

// Lands one check with the value it resolved to. `value` may be NULL for a
// check with nothing to report.
//
// `ok` is whether the subsystem actually came up. It defaults to true because
// most checks cannot fail (the display is up by definition — it is what this is
// drawn on), but Wi-Fi and Speakers can, and a row that reports "Not connected"
// must not wear the same gold tick as one that succeeded. A failed line keeps
// its value text and takes the palette's disabled treatment instead.
void bootScreenCheck(BootCheck which, const char* value, bool ok = true);

// A transient message under the checks (the boot-OTA "Waiting for WiFi ..."
// line). Pass NULL to clear it.
void bootScreenStatus(const char* msg);

// The boot screen outlives setup() when the saved speaker is not found yet
// (main.cpp, BOOT_SPEAKER_WAIT_MS). A check that setup() left unlanded keeps
// its waiting ring and text ("Connecting...", "Searching...") until it lands.
// From then on LVGL runs on mainAppTask with a real clock, so the screen stops
// pumping its own frames. Call this from the LVGL thread (an lv_timer), once
// mainAppTask is running. After it:
//   - waiting rings spin, since there is now a clock to spin them;
//   - bootScreenCheck() only changes widgets;
//   - bootScreenFinish() fades with an lv_anim and returns at once.
//   - a tap anywhere on the screen is noted for bootScreenTapped().
// Idempotent.
void bootScreenGoLive(void);

// True once the user has tapped the live boot screen to skip the wait. Never
// true in pumped mode (setup() hands over on its own there).
bool bootScreenTapped(void);

// True from bootScreenCreate() until bootScreenFinish() has loaded the next
// screen. mainAppTask holds back the player sync, auto-dim, the clock trigger
// and the update check while it is true.
bool bootScreenActive(void);

// Cross-fades to `next`, loads it, and frees the boot screen. Pass the screen
// that should be visible afterwards (scr_main). Blocks for the fade during
// setup(); after bootScreenGoLive() it starts the fade and returns.
void bootScreenFinish(lv_obj_t* next);

#endif // UI_BOOT_SCREEN_H
