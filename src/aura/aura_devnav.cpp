/**
 * Dev-only serial navigation, so every Aura screen can be screenshotted with
 * tools/screenshot.py without tapping through the UI. COMPILED OUT unless the
 * build sets -DAURA_DEV_NAV=1 (e.g. PLATFORMIO_BUILD_FLAGS="-DAURA_DEV_NAV=1"):
 * the project does not ship a remote-navigation surface (tools/capture_tour.py).
 *
 *   nav player | rooms | queue | sleep | library | update | set <0-4> | clock
 *
 * Runs on the LVGL thread (screenshotPoll), so screen loads are legal here.
 */
#include "aura_devnav.h"

#if AURA_DEV_NAV
#include <Arduino.h>
#include <string.h>
#include <stdlib.h>
#include "ui_common.h"
#include "clock_screen.h"
#include "aura_ui.h"

volatile bool aura_dev_force_clock = false;

static void toPlayer(void) {
    if (clock_state != CLOCK_IDLE) exitClockScreen();   // never strand the clock state machine
    auraCloseDrawer();
    if (scr_main && lv_screen_active() != scr_main) lv_screen_load(scr_main);
}

bool auraDevNavCommand(const char* cmd) {
    if (strncmp(cmd, "nav ", 4) != 0) return false;
    const char* a = cmd + 4;
    resetScreenTimeout();   // keep auto-dim and the clock out of the capture
    if      (!strcmp(a, "player"))  toPlayer();
    else if (!strcmp(a, "rooms"))   { toPlayer(); auraShowRooms(); }
    else if (!strcmp(a, "queue"))   { toPlayer(); auraShowQueue(); }
    else if (!strcmp(a, "sleep"))   { toPlayer(); auraShowSleep(); }
    else if (!strcmp(a, "library")) { toPlayer(); auraOpenLibrary(); }
    else if (!strcmp(a, "update"))  { toPlayer(); auraOpenUpdate(); }
    else if (!strncmp(a, "set ", 4)) {
        int s = atoi(a + 4);
        if (s >= 0 && s < AURA_SET_COUNT) { toPlayer(); auraOpenSettings((AuraSection)s); }
    }
    else if (!strcmp(a, "clock"))   { toPlayer(); aura_dev_force_clock = true; }
    else { Serial.println("[nav] player|rooms|queue|sleep|library|update|set N|clock"); return true; }
    Serial.printf("[nav] %s\n", a);
    return true;
}
#endif
