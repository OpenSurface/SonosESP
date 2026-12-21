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
 *       | lyr 0|1 (lyrics over the cover, not saved)
 *       | tap X Y (a click on whatever is at that point, drawers first)
 *       | scroll X Y DY (the page or list under that point, down by DY px)
 *   Clock faces (nothing below writes NVS):
 *       | face <id or N> (the clock face, rebuilt in place when the clock is up)
 *       | clockopt <id> <player 0|1> <weather 0|1> <photo 0|1> <low 0|1>
 *       | clockshow 0|1|2 (Settings > Clock > Show the clock: Never / When music stops / Always, RAM only)
 *       | night 0|1|auto (force the night state) | demo 0|1 (sample track, weather, 10:42)
 *       | time HH:MM|off (fixed displayed time) | pause 0|1 (demo: paused state)
 *       | fakephoto (a synthetic photo, no network)
 *       | clock (opens the clock; when it is already up, re-applies the face at once)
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

// A face by registry id ("aura") or index ("0").
static int faceArg(const char* s) {
    if (!s || !*s) return -1;
    if (*s >= '0' && *s <= '9') {
        const int i = atoi(s);
        return (i >= 0 && i < CLOCK_FACE_COUNT) ? i : -1;
    }
    return clockFaceIndexById(s);
}

static void toPlayer(void) {
    if (s_boot_up) { s_boot_up = false; bootScreenFinish(scr_main); }
    if (clock_state != CLOCK_IDLE) exitClockScreen();   // never strand the clock state machine
    auraCloseDrawer();
    if (scr_main && lv_screen_active() != scr_main) lv_screen_load(scr_main);
}

bool auraDevNavCommand(const char* cmd) {
    if (strncmp(cmd, "nav ", 4) != 0) return false;
    const char* a = cmd + 4;
    // The real boot screen, still waiting for the saved speaker (main.cpp,
    // bootWaitTick), owns the screen until it hands over: loading scr_main
    // under it would leave bootScreenActive() holding the loop back, and
    // `nav boot` would orphan it. Only a dev-nav boot screen is ours to drive.
    if (bootScreenActive() && !s_boot_up) {
        Serial.println("[nav] boot screen still up - try again after the hand-off");
        return true;
    }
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
    else if (!strncmp(a, "clockshow ", 10)) {   // Settings > Clock > Show the clock, RAM only
        extern void asClockDevShow(int v);
        asClockDevShow(atoi(a + 10));
    }
    else if (!strcmp(a, "clock")) {
        // Already up: re-apply in place, so a capture a few seconds later is ready.
        if (clock_state == CLOCK_ACTIVE) clockStyleChanged();
        else { toPlayer(); aura_dev_force_clock = true; }
    }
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
        const int i = faceArg(a + 5);
        if (i < 0) { Serial.println("[nav] face <id|N>"); return true; }
        clock_style = i;
        clockFaceClampStyle();
        clockStyleChanged();
    }
    else if (!strncmp(a, "clockopt ", 9)) {
        char id[16];
        int p, w, ph, lo;
        if (sscanf(a + 9, "%15s %d %d %d %d", id, &p, &w, &ph, &lo) != 5 || faceArg(id) < 0) {
            Serial.println("[nav] clockopt <id> <player> <weather> <photo> <low>");
            return true;
        }
        ClockFaceOpts o;
        o.player = p != 0;
        o.weather = w != 0;
        o.photo = ph != 0;
        o.low_light = lo != 0;
        clockFaceSetOpts(faceArg(id), o, false);   // RAM only; re-applies a live clock
    }
    else if (!strncmp(a, "night ", 6)) {
        clockFaceDevNight(!strcmp(a + 6, "auto") ? -1 : atoi(a + 6));
    }
    else if (!strncmp(a, "demo ", 5)) {
        clockFaceDevDemo(atoi(a + 5) != 0);
        if (clock_state == CLOCK_ACTIVE) clockStyleChanged();
    }
    else if (!strncmp(a, "pause ", 6)) {
        clockFaceDevPause(atoi(a + 6) != 0);
    }
    else if (!strncmp(a, "time ", 5)) {
        int h, m;
        if (sscanf(a + 5, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) clockFaceDevTime(h * 60 + m);
        else clockFaceDevTime(-1);
    }
    else if (!strncmp(a, "h12 ", 4)) {
        clock_12h = atoi(a + 4) != 0;     // RAM only, like every dev command
        if (clock_state == CLOCK_ACTIVE) clockStyleChanged();
    }
    else if (!strcmp(a, "fakephoto")) {
        extern void clockDevFakePhoto(void);
        clockDevFakePhoto();
    }
    else if (!strncmp(a, "lyr ", 4)) {
        lyrics_enabled = atoi(a + 4) != 0;
        setLyricsVisible(lyrics_enabled && lyrics_ready);
        auraPlayerSync();
    }
    else if (!strcmp(a, "toast"))   { updateToastHide(); updateToastShow(FIRMWARE_VERSION); }
    else if (!strncmp(a, "bar check ", 10)) {
        if (btn_check_update) auraPillProgress(btn_check_update, atoi(a + 10));
    }
    else if (!strncmp(a, "tap ", 4)) {
        // A click on whatever is under (x, y), for the screens no other
        // command reaches (a sub-page, a row's own button). Drawers and
        // popups sit on the top layer, so that is searched first. It sends
        // the click only: no press, drag or swipe.
        int x = 0, y = 0;
        if (sscanf(a + 4, "%d %d", &x, &y) == 2) {
            lv_point_t p = { (int32_t)x, (int32_t)y };
            lv_obj_t* o = lv_indev_search_obj(lv_layer_top(), &p);
            if (!o) o = lv_indev_search_obj(lv_screen_active(), &p);
            if (o) lv_obj_send_event(o, LV_EVENT_CLICKED, NULL);
            Serial.printf("[nav] tap %d,%d: %s\n", x, y, o ? "clicked" : "nothing there");
        }
    }
    else if (!strncmp(a, "scroll ", 7)) {
        // Scroll the list or page under (x, y) down by dy pixels (negative =
        // back up), for the rows below the fold.
        int x = 0, y = 0, dy = 0;
        if (sscanf(a + 7, "%d %d %d", &x, &y, &dy) == 3) {
            lv_point_t p = { (int32_t)x, (int32_t)y };
            lv_obj_t* o = lv_indev_search_obj(lv_layer_top(), &p);
            if (!o) o = lv_indev_search_obj(lv_screen_active(), &p);
            while (o && !(lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) &&
                          (lv_obj_get_scroll_top(o) > 0 || lv_obj_get_scroll_bottom(o) > 0))) {
                o = lv_obj_get_parent(o);
            }
            if (o) lv_obj_scroll_by_bounded(o, 0, -dy, LV_ANIM_OFF);
            Serial.printf("[nav] scroll %d: %s\n", dy, o ? "moved" : "nothing scrolls there");
        }
    }
    else if (!strncmp(a, "theme ", 6)) {
        int t = atoi(a + 6);
        if (t >= 0 && t < THEME_COUNT) { toPlayer(); themeSet((uint8_t)t); }
    }
    else {
        Serial.println("[nav] player|rooms|queue|sleep|library|update|set N|clock|theme N|boot|lyrics|scan");
        Serial.println("[nav] face ID|clockopt ID P W PH L|night 0|1|auto|demo 0|1|time HH:MM|off|pause 0|1|h12 0|1|fakephoto");
        return true;
    }
    Serial.printf("[nav] %s\n", a);
    return true;
}
#endif
