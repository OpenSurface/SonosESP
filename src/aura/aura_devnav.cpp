/**
 * Dev-only serial navigation, so every Aura screen can be screenshotted with
 * tools/screenshot.py without tapping through the UI. COMPILED OUT unless the
 * build sets -DAURA_DEV_NAV=1 (e.g. PLATFORMIO_BUILD_FLAGS="-DAURA_DEV_NAV=1"):
 * the project does not ship a remote-navigation surface (tools/capture_tour.py).
 *
 *   nav player | rooms | queue | sleep | library | update | set <0-5> | clock
 *       | boot | theme N | lyrics (a made-up song over the cover, now) | scan (find speakers)
 *       | bar rooms|check N (a search / check pill frozen at N%, for a capture)
 *       | toast (the "new version" popup, as a background check would raise it)
 *       | do wifiscan | do check (run the real Wi-Fi scan / update check)
 *       | face N (clock face N for this boot, not saved) | photo 0|1 (photo ground, not saved)
 *       | lyr 0|1 (lyrics over the cover, not saved)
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
#include "clock_face.h"
#include "aura_ui.h"
#include "ui_theme.h"
#include "ui_boot_screen.h"
#include "aura.h"
#include "lyrics.h"
#include <WiFi.h>

volatile bool aura_dev_force_clock = false;

static bool s_boot_up = false;

static void toPlayer(void) {
    if (s_boot_up) { s_boot_up = false; bootScreenFinish(scr_main); }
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
    else if (!strcmp(a, "lyrics"))  { extern void lyricsDevInject(void); toPlayer(); lyricsDevInject(); }
    else if (!strcmp(a, "scan"))    { toPlayer(); sonos.discoverDevices(); sonos.refreshGroupTopology(true); }
    else if (!strcmp(a, "boot")) {
        // The start-up screen as it looks mid-boot: display and Wi-Fi known,
        // speakers still searching. `nav player` dismisses it.
        toPlayer();
        bootScreenCreate();
        bootScreenCheck(BOOT_CHECK_DISPLAY, "Ready");
        bootScreenCheck(BOOT_CHECK_WIFI, WiFi.SSID().c_str());
        s_boot_up = true;
    }
    else if (!strncmp(a, "bar rooms ", 10)) {
        extern void auraRoomsDevBar(int pct);
        auraRoomsDevBar(atoi(a + 10));
    }
    else if (!strcmp(a, "do wifiscan")) { extern void auraNetDevScan(void); toPlayer(); auraNetDevScan(); }
    else if (!strcmp(a, "do check"))    { extern void auraSysDevCheck(void); toPlayer(); auraSysDevCheck(); }
    else if (!strcmp(a, "about"))       { extern void auraSysDevAbout(void); toPlayer(); auraSysDevAbout(); }
    else if (!strncmp(a, "face ", 5)) {
        clock_style = atoi(a + 5);
        clockFaceClampStyle();
        clockStyleChanged();
    }
    else if (!strncmp(a, "photo ", 6)) {
        clock_picsum_enabled = atoi(a + 6) != 0;
        clockStyleChanged();
    }
    else if (!strncmp(a, "lyr ", 4)) {
        lyrics_enabled = atoi(a + 4) != 0;
        setLyricsVisible(lyrics_enabled && lyrics_ready);
        auraPlayerSync();
    }
    else if (!strcmp(a, "toast"))   { updateToastHide(); updateToastShow("2.5.0"); }
    else if (!strncmp(a, "bar check ", 10)) {
        if (btn_check_update) auraPillProgress(btn_check_update, atoi(a + 10));
    }
    else if (!strncmp(a, "theme ", 6)) {
        int t = atoi(a + 6);
        if (t >= 0 && t < THEME_COUNT) { toPlayer(); themeSet((uint8_t)t); }
    }
    else { Serial.println("[nav] player|rooms|queue|sleep|library|update|set N|clock|theme N|boot|lyrics|scan"); return true; }
    Serial.printf("[nav] %s\n", a);
    return true;
}
#endif
