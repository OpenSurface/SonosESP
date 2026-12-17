/**
 * Clock faces: registry, per-face options, NVS migration and the dispatcher
 * that turns the clock's 1 Hz tick into CK_CHG_* updates. See clock_face.h.
 */
#include <Arduino.h>
#include <string.h>
#include <stdio.h>
#include "clock_face.h"
#include "clock_screen.h"
#include "config.h"
#include "ui_common.h"          // wifiPrefs, nightNow(), last_touch_time
#include "aura.h"
#include "aura_ui.h"
#include "aura/clock_kit.h"

// ---------------------------------------------------------------------------
// The registry. ORDER IS PERSISTED: clock_style is stored in NVS as an index,
// matching the CLOCK_STYLE_* constants in config.h. Reordering or removing a
// row needs a CLOCK_FACE_SCHEMA bump and a mapping in clockFaceMigrate().
// ---------------------------------------------------------------------------
extern const ClockFaceDef ck_face_aura, ck_face_sleeve, ck_face_almanac, ck_face_tuner, ck_face_orbit,
    ck_face_hairline;

const ClockFaceDef* const CLOCK_FACES[] = {
    &ck_face_aura,     // CLOCK_STYLE_AURA
    &ck_face_sleeve,   // CLOCK_STYLE_SLEEVE
    &ck_face_almanac,  // CLOCK_STYLE_ALMANAC
    &ck_face_tuner,    // CLOCK_STYLE_TUNER
    &ck_face_orbit,    // CLOCK_STYLE_ORBIT
    &ck_face_hairline, // CLOCK_STYLE_HAIRLINE
};
#define FACE_N ((int)(sizeof(CLOCK_FACES) / sizeof(CLOCK_FACES[0])))
const uint8_t CLOCK_FACE_COUNT = (uint8_t)FACE_N;

static uint8_t   s_opt_bits[FACE_N];        // RAM copy of every face's options
static lv_obj_t* s_root = nullptr;          // the one live face root (or null)
static int8_t    s_built = -1;              // which face s_root belongs to
static bool      s_photo_shown = false;     // a photo is on screen this session
static bool      s_shown = false;           // the root has had its first update

// Last values, for the CK_CHG_* diff.
static struct {
    int      minute, day, pos, sleep;
    uint32_t gen, art_gen, accent;
    uint8_t  play, mode, art;
    bool     first;
} s_seen;

#if defined(AURA_DEV_NAV) && AURA_DEV_NAV
static int8_t   s_dev_night = -1;           // -1 auto
static int16_t  s_dev_time = -1;            // minute of day, -1 real
static bool     s_dev_demo = false;
static ClockNow s_demo;
#endif

const ClockFaceDef* clockFaceCurrent(void) {
    int idx = clock_style;
    if (idx < 0 || idx >= FACE_N) idx = CLOCK_DEFAULT_STYLE;
    return CLOCK_FACES[idx];
}

int clockFaceIndexById(const char* id) {
    if (!id) return -1;
    for (int i = 0; i < FACE_N; i++) {
        if (strcmp(CLOCK_FACES[i]->id, id) == 0) return i;
    }
    return -1;
}

// ── NVS ─────────────────────────────────────────────────────────────────────
// Bump when the meaning of a persisted index changes.
//   v0 (<=1.10)  Classic 0, StandBy 1, Horizon 2
//   v1           StandBy 0, Orbit 1, Monolith 2, Horizon 3, Amber 4
//   v2 (Aura)    Aura 0, Duo 1, Dial 2, Quiet 3, Amber 4
//   v3           Aura 0, Sleeve 1, Almanac 2, Tuner 3, Orbit 4, Hairline 5;
//                the global photo switch became a per-face option
#define CLOCK_FACE_SCHEMA 3
#define CK_LEGACY_PICSUM_DEFAULT 1   // the old global switch's default (migration only)

// v0 index -> v1 index, or -1 for "no such face" (the default).
static int faceV0toV1(int v0) {
    switch (v0) {
        case 0:  return 0;   // Classic (removed in 1.11) -> StandBy
        case 1:  return 0;   // StandBy
        case 2:  return 3;   // pre-release Horizon
        default: return -1;
    }
}

// v1 -> v2: StandBy, Orbit, Monolith and Horizon were removed with the Aura
// redesign and all land on Duo; Amber keeps its slot.
static int faceV1toV2(int v1) {
    return v1 == 4 ? 4 : 1;
}

// v2 -> v3: every old face has a successor.
static int faceV2toV3(int v2) {
    switch (v2) {
        case 0:  return CLOCK_STYLE_AURA;       // Aura
        case 1:  return CLOCK_STYLE_SLEEVE;     // Duo
        case 2:  return CLOCK_STYLE_ORBIT;      // Dial
        case 3:  return CLOCK_STYLE_HAIRLINE;   // Quiet
        case 4:  return CLOCK_STYLE_TUNER;      // Amber
        default: return CLOCK_DEFAULT_STYLE;
    }
}

// "clk_o_<id>" (<= 15 chars: the longest is clk_o_hairline, 14).
static void optKey(int idx, char* out, size_t n) {
    snprintf(out, n, "%s%s", NVS_KEY_CLOCK_FACE_OPT_PREFIX, CLOCK_FACES[idx]->id);
}

// Rewrites the saved index once per schema step, chained so a device that
// skipped releases still lands on the right face. The marker key stops it
// re-running and clobbering a later deliberate choice.
//
// "Upgraded" vs "new": every 2.x boot wrote the schema marker (2), so ver >= 1
// (or any saved face / photo key) means this device ran older firmware. An
// upgraded device keeps what it showed before: a user who never picked a face
// was on Duo (the 2.x default) and lands on Sleeve, its successor; a user who
// never touched the photo switch had it ON (the 2.x default) and keeps it on.
// A new device has none of this and gets the defaults (Aura, photo off).
void clockFaceMigrate(void) {
    const int ver = wifiPrefs.getInt(NVS_KEY_CLOCK_FACE_VER, 0);
    if (ver >= CLOCK_FACE_SCHEMA) return;

    const int old_idx = wifiPrefs.getInt(NVS_KEY_CLOCK_STYLE, -1);
    const bool had_photo_key = wifiPrefs.isKey(NVS_KEY_CLOCK_PICSUM_LEGACY);
    const bool upgraded = ver >= 1 || old_idx >= 0 || had_photo_key;
    if (old_idx >= 0) {
        int idx = old_idx;
        if (ver < 1) idx = faceV0toV1(idx);
        if (ver < 2) idx = (idx < 0) ? -1 : faceV1toV2(idx);
        idx = (idx < 0) ? CLOCK_DEFAULT_STYLE : faceV2toV3(idx);
        clock_style = idx;
        wifiPrefs.putInt(NVS_KEY_CLOCK_STYLE, idx);
        Serial.printf("[CLOCK] Face index migrated (schema %d): %d -> %d (%s)\n", ver, old_idx, idx,
                      CLOCK_FACES[idx]->name);
    } else if (upgraded) {
        clock_style = CLOCK_STYLE_SLEEVE;   // the 2.x default was Duo
        wifiPrefs.putInt(NVS_KEY_CLOCK_STYLE, clock_style);
        Serial.printf("[CLOCK] No face chosen on 2.x (Duo): now %s\n", CLOCK_FACES[clock_style]->name);
    }
    // The photo moves from the global switch to the face the device is on.
    // The old key is kept (no longer read once the marker is 3), so a rollback
    // to 2.5.x through the OTA safety net keeps the user's photo choice.
    if (upgraded) {
        const bool legacy = wifiPrefs.getBool(NVS_KEY_CLOCK_PICSUM_LEGACY, (bool)CK_LEGACY_PICSUM_DEFAULT);
        const int f = (clock_style >= 0 && clock_style < FACE_N) ? clock_style : CLOCK_DEFAULT_STYLE;
        char key[16];
        optKey(f, key, sizeof(key));
        wifiPrefs.putUChar(key, (uint8_t)(CK_OPT_DEFAULT | (legacy ? CK_OPT_PHOTO : 0)));
        Serial.printf("[CLOCK] Photo background %s moved to face %s\n", legacy ? "on" : "off", CLOCK_FACES[f]->id);
    }
    wifiPrefs.putInt(NVS_KEY_CLOCK_FACE_VER, CLOCK_FACE_SCHEMA);
}

void clockFaceClampStyle(void) {
    if (clock_style < 0 || clock_style >= FACE_N) clock_style = CLOCK_DEFAULT_STYLE;
}

void clockFaceLoadOpts(void) {
    for (int i = 0; i < FACE_N; i++) {
        char key[16];
        optKey(i, key, sizeof(key));
        s_opt_bits[i] = wifiPrefs.getUChar(key, CK_OPT_DEFAULT);
    }
}

static ClockFaceOpts unpack(uint8_t b) {
    ClockFaceOpts o;
    o.player = (b & CK_OPT_PLAYER) != 0;
    o.weather = (b & CK_OPT_WEATHER) != 0;
    o.photo = (b & CK_OPT_PHOTO) != 0;
    o.low_light = (b & CK_OPT_LOW) != 0;
    return o;
}

ClockFaceOpts clockFaceOpts(int idx) {
    if (idx < 0 || idx >= FACE_N) return unpack(CK_OPT_DEFAULT);
    return unpack(s_opt_bits[idx]);
}

void clockFaceSetOpts(int idx, ClockFaceOpts o, bool persist) {
    if (idx < 0 || idx >= FACE_N) return;
    const uint8_t b = (uint8_t)((o.player ? CK_OPT_PLAYER : 0) | (o.weather ? CK_OPT_WEATHER : 0) |
                                (o.photo ? CK_OPT_PHOTO : 0) | (o.low_light ? CK_OPT_LOW : 0));
    s_opt_bits[idx] = b;
    if (persist) {
        char key[16];
        optKey(idx, key, sizeof(key));
        wifiPrefs.putUChar(key, b);
    }
    clockStyleChanged();
}

bool clockFaceWantsPhoto(void) {
    int idx = clock_style;
    if (idx < 0 || idx >= FACE_N) idx = CLOCK_DEFAULT_STYLE;
    return (s_opt_bits[idx] & CK_OPT_PHOTO) != 0;
}

// ── lifecycle ───────────────────────────────────────────────────────────────
void clockFaceHide(void) {
    if (s_root) {
        lv_obj_delete(s_root);
        s_root = nullptr;
        if (s_built >= 0 && s_built < FACE_N) CLOCK_FACES[s_built]->destroy();
    }
    s_built = -1;
    s_shown = false;
    s_photo_shown = false;
}

void clockFaceShow(lv_obj_t* scr) {
    if (!scr) return;
    clockFaceClampStyle();
    const ClockFaceDef* f = CLOCK_FACES[clock_style];
    if (s_built != clock_style || !s_root) {
        // Delete the other face first: only one exists at a time.
        const bool photo = s_photo_shown;
        clockFaceHide();
        s_photo_shown = photo;
        s_root = ckRootCreate(scr, (CkTheme)f->theme);
        f->build(s_root);
        ckInert(s_root);
        s_built = (int8_t)clock_style;
        s_shown = false;
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    }
    ckPalReset((CkTheme)f->theme);
    ckRootMode(s_root, CK_GROUND_DAY);
    ckSessionStart();
    memset(&s_seen, 0, sizeof(s_seen));
    s_seen.first = true;
    lv_obj_move_foreground(s_root);
}

void clockFacePhotoShown(bool shown) {
    s_photo_shown = shown;
}

// ── dev ─────────────────────────────────────────────────────────────────────
#if defined(AURA_DEV_NAV) && AURA_DEV_NAV
void clockFaceDevNight(int v) { s_dev_night = (int8_t)(v < 0 ? -1 : v ? 1 : 0); }
void clockFaceDevTime(int m)  { s_dev_time = (int16_t)(m < 0 ? -1 : m % 1440); }
void clockFaceDevPause(bool paused) {
    s_demo.playing = !paused;
    if (s_dev_demo) ckNowDemo(&s_demo);
}
void clockFaceDevDemo(bool on) {
    s_dev_demo = on;
    if (!on) {
        // The sample weather stays on purpose: "demo 1; demo 0" is how a capture
        // gets a real track over sample weather (docs/SCREENSHOT.md). It lasts
        // until the next timed fetch (CLOCK_WX_REFRESH_MIN) or a reboot.
        ckNowDemo(nullptr);
        s_dev_time = -1;
        return;
    }
    memset(&s_demo, 0, sizeof(s_demo));
    s_demo.dev = s_demo.track = s_demo.playing = s_demo.timed = true;
    s_demo.pos = 134;
    s_demo.dur = 245;
    s_demo.gen = 0x5EED;
    strlcpy(s_demo.title, "Northern Lights", sizeof(s_demo.title));
    strlcpy(s_demo.artist, "Aurora Fields", sizeof(s_demo.artist));
    strlcpy(s_demo.album, "Long Evenings", sizeof(s_demo.album));
    strlcpy(s_demo.room, "Living Room", sizeof(s_demo.room));
    ckNowDemo(&s_demo);
    // Sample weather, no city (captures may be published). The sun times are made
    // up on purpose: never paste in a live fetch, a sunset next to a date locates the panel.
    static const ClockWxHour HOURS[6] = { { 2, 7, 11 }, { 2, 8, 12 }, { 3, 9, 13 },
                                          { 3, 9, 14 }, { 2, 8, 15 }, { 61, 6, 16 } };
    clock_wx_temp = 7;
    clock_wx_wmo = 2;
    clock_wx_apparent = 5;
    clock_wx_humidity = 82;
    clock_wx_wind = 14;
    clock_wx_uv = 1;
    strlcpy(clock_wx_sunrise, "08:05", sizeof(clock_wx_sunrise));
    strlcpy(clock_wx_sunset, "16:40", sizeof(clock_wx_sunset));
    strlcpy(clock_wx_sunrise_next, "08:06", sizeof(clock_wx_sunrise_next));
    clock_wx_hi = 9;
    clock_wx_lo = 3;
    clock_wx_hilo_valid = true;
    memcpy(clock_wx_hourly, HOURS, sizeof(HOURS));
    clock_wx_valid = true;
    clock_weather_updated = true;
    s_dev_time = 10 * 60 + 42;
}
#endif

// ── the tick ────────────────────────────────────────────────────────────────
static ClockNow s_np_off;   // zeroed: what a face sees with its player option off

void clockFaceTick(const struct tm* now_in) {
    if (!s_root || !now_in || s_built < 0) return;
    const ClockFaceDef* f = CLOCK_FACES[s_built];
    struct tm now = *now_in;
    bool dev_night_set = false, dev_night = false;
#if defined(AURA_DEV_NAV) && AURA_DEV_NAV
    if (s_dev_time >= 0) {
        now.tm_hour = s_dev_time / 60;
        now.tm_min = s_dev_time % 60;
        now.tm_sec = 0;
    }
    if (s_dev_night >= 0) { dev_night_set = true; dev_night = s_dev_night == 1; }
#endif

    ClockCtx c;
    memset(&c, 0, sizeof(c));
    c.now = &now;
    c.opts = clockFaceOpts(s_built);
    c.np = c.opts.player ? ckNowRead() : &s_np_off;
    // SYSTEM 6: a tap wakes the day state. The first tap only lights the screen
    // (night_wake grace); the day state then holds CK_NIGHT_PEEK_MS after the
    // last touch, so the transport is usable.
    // clock_activity_ms, not last_touch_time: a new track stamps the latter
    // (screenWake), and the clock can come up seconds after one in Always,
    // which drew the day state for ~10 s in a dark room. Every real touch
    // stamps both.
    const bool peek = (millis() - clock_activity_ms) < CK_NIGHT_PEEK_MS;
    c.night = dev_night_set ? dev_night : (c.opts.low_light && nightNow() && !peek);
    c.photo = c.opts.photo && s_photo_shown && !c.night;
    c.player = c.opts.player && c.np->track;
    c.weather = c.opts.weather && auraWeatherValid();
    c.twelve_h = clock_12h;
    const bool amber = (f->theme == CK_THEME_AMBER);
    if (amber) c.accent = CK_HEX_AMB_INK;
    else if (c.opts.player && c.np->art && aura_colour_from_cover) c.accent = ckAccentFrom(aura_cover_rgb);
    else c.accent = CK_HEX_INK;
    // Sun and daily: from the fetch, whatever the face's weather option says.
    c.rise_min = c.set_min = c.rise_next_min = -1;
    if (auraWeatherValid()) {
        c.rise_min = ckHHMM(clock_wx_sunrise);
        c.set_min = ckHHMM(clock_wx_sunset);
        c.rise_next_min = ckHHMM(clock_wx_sunrise_next);
        if (clock_wx_hilo_valid) { c.hilo = true; c.hi = clock_wx_hi; c.lo = clock_wx_lo; }
    }

    // ── diff ──
    uint32_t chg = 0;
    const int minute = now.tm_hour * 60 + now.tm_min + (c.twelve_h ? 10000 : 0);
    if (minute != s_seen.minute) chg |= CK_CHG_MINUTE;
    if (now.tm_yday != s_seen.day) chg |= CK_CHG_DATE;
    if (c.np->gen != s_seen.gen) chg |= CK_CHG_TRACK;
    const uint8_t play = (uint8_t)((c.np->playing ? 1 : 0) | ((c.np->dev && c.np->track) ? 2 : 0));
    if (play != s_seen.play) chg |= CK_CHG_PLAY;
    const int pos = (c.player && c.np->timed) ? c.np->pos : -1;
    if (pos != s_seen.pos) chg |= CK_CHG_POS;
    const uint8_t art = c.np->art ? 1 : 0;
    if (art != s_seen.art || (c.np->art && c.np->art_gen != s_seen.art_gen)) chg |= CK_CHG_COVER;
    const uint32_t acc_key = c.accent ^ (c.np->playing ? 0x80000000u : 0);
    if (acc_key != s_seen.accent) chg |= CK_CHG_ACCENT;
    if (clock_weather_updated) {
        clock_weather_updated = false;
        chg |= CK_CHG_WEATHER;
    }
    const int sleep = c.np->sleep_left > 0 ? c.np->sleep_left / 60 + 1 : 0;
    if (sleep != s_seen.sleep) chg |= CK_CHG_SLEEP;
    const uint8_t mode = (uint8_t)((c.night ? 1 : 0) | (c.photo ? 2 : 0) | (c.player ? 4 : 0) |
                                   (c.weather ? 8 : 0) | (c.twelve_h ? 16 : 0));
    if (mode != s_seen.mode) chg |= CK_CHG_MODE;
    if (s_seen.first) chg = CK_CHG_ALL;

    s_seen.minute = minute;
    s_seen.day = now.tm_yday;
    s_seen.gen = c.np->gen;
    s_seen.play = play;
    s_seen.pos = pos;
    s_seen.art = art;
    s_seen.art_gen = c.np->art_gen;
    s_seen.accent = acc_key;
    s_seen.sleep = sleep;
    s_seen.mode = mode;
    s_seen.first = false;
    if (!chg) return;

    // Styles first, so the face never recolours anything itself.
    if (chg & (CK_CHG_ACCENT | CK_CHG_MODE | CK_CHG_PLAY | CK_CHG_BUILD)) {
        const CkMode m = c.night ? CK_MODE_NIGHT : c.photo ? CK_MODE_PHOTO : CK_MODE_DAY;
        ckPalApply((CkTheme)f->theme, m, c.accent, c.np->playing);
    }
    if (chg & (CK_CHG_MODE | CK_CHG_BUILD))
        ckRootMode(s_root, c.night ? CK_GROUND_NIGHT : c.photo ? CK_GROUND_PHOTO : CK_GROUND_DAY);

    f->update(&c, chg);

    if (!s_shown) {
        s_shown = true;
        lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    }
}
