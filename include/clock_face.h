/**
 * Screensaver clock faces: the face API, the registry and the per-face options.
 *
 * A face is ONE file, src/aura/clock_face_<id>.cpp, exporting one ClockFaceDef
 * (ck_face_<id>). The registry (CLOCK_FACES[] in src/clock_face.cpp) lists them
 * in NVS-index order; Settings > Clock, the dev-nav commands and the NVS clamp
 * all iterate it. Faces draw with the shared kit (src/aura/clock_kit.h).
 *
 * Lifecycle: only the current face exists, and only while the clock is up. The
 * framework builds it on clock entry (clockFaceShow), drives it once a second
 * (clockFaceTick -> face->update with CK_CHG_* bits) and deletes it when the
 * clock is left (clockFaceHide). A face owns no timer and polls no global: all
 * it knows arrives in the ClockCtx handed to update().
 *
 * Per-face options (Player, Weather, Photo, Low light) persist as one byte per
 * face, NVS "clk_o_<id>". The framework collapses them with what is actually
 * available (a track, a forecast, a photo on screen, night hours) into the
 * ClockCtx booleans a face shows.
 */
#ifndef CLOCK_FACE_H
#define CLOCK_FACE_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "lvgl.h"

// ── per-face options (NVS "clk_o_<id>", one byte) ───────────────────────────
typedef struct {
    bool player;     // now playing: cover, title, artist, progress, transport
    bool weather;    // weather blocks (still needs the Weather master + data)
    bool photo;      // Bing daily photo behind the face
    bool low_light;  // night state inside night hours (Settings > Screen)
} ClockFaceOpts;

#define CK_OPT_PLAYER   0x01
#define CK_OPT_WEATHER  0x02
#define CK_OPT_PHOTO    0x04
#define CK_OPT_LOW      0x08
#define CK_OPT_DEFAULT  (CK_OPT_PLAYER | CK_OPT_WEATHER | CK_OPT_LOW)   // photo off

// ── what is playing (snapshot, LVGL thread) ─────────────────────────────────
typedef struct {
    bool     dev;            // a speaker is selected
    bool     track;          // a title is loaded
    bool     playing;        // polled state, or the optimistic one after a tap (2.5 s)
    bool     timed;          // track && dur > 0 (streams: false -> no progress)
    bool     art;            // the player's cover is on screen for this track
    int      pos, dur;       // seconds, pos runs on between polls
    int      sleep_left;     // sleep timer seconds left, 0 = none
    uint32_t gen;            // bumps when title/artist/album/room text changed
    uint32_t art_gen;        // aura_art_gen ^ session, bumps on a new cover
    char     title[160], artist[128], album[128], room[48];
} ClockNow;

// ── what a face is told each update ─────────────────────────────────────────
typedef struct {
    const struct tm* now;        // local time (or the dev override)
    ClockFaceOpts    opts;       // the stored options for this face
    // Derived, already collapsed by the framework. A face shows exactly these:
    bool  night;      // opts.low_light && nightNow() && !peek (10 s after a tap)  [or dev override]
    bool  photo;      // opts.photo && a photo is on screen this session && !night
    bool  player;     // opts.player && np->track   ("nothing queued" == option off)
    bool  weather;    // opts.weather && auraWeatherValid()
    bool  twelve_h;   // clock_12h
    const ClockNow* np;          // valid always; zeroed when opts.player is off
    uint32_t accent;             // 0xRRGGBB, normalised cover accent; = theme ink when no cover/player off
    // Sun + daily (from the weather fetch; -1 / false when unknown). Independent
    // of opts.weather: a face may draw the sun with its weather option off.
    int   rise_min, set_min;     // minutes after midnight today
    int   rise_next_min;         // tomorrow's sunrise (evening arc), -1 unknown
    bool  hilo;  int hi, lo;     // today's high/low
} ClockCtx;

// ── change bits (a face touches only what depends on a set bit) ─────────────
#define CK_CHG_BUILD     (1u << 0)   // first update after build / session start: everything
#define CK_CHG_MODE      (1u << 1)   // night/photo/player/weather/12h presence changed -> re-layout
#define CK_CHG_MINUTE    (1u << 2)   // hh:mm (and AM/PM) text
#define CK_CHG_DATE      (1u << 3)   // the day changed
#define CK_CHG_TRACK     (1u << 4)   // np->gen: title/artist/album/room
#define CK_CHG_PLAY      (1u << 5)   // playing/paused, or controls enabled/disabled
#define CK_CHG_POS       (1u << 6)   // np->pos changed (only while np->timed && player)
#define CK_CHG_COVER     (1u << 7)   // cover appeared / changed / went away
#define CK_CHG_ACCENT    (1u << 8)   // ctx.accent changed (kit styles already repainted)
#define CK_CHG_WEATHER   (1u << 9)   // new forecast landed (values may have changed)
#define CK_CHG_SLEEP     (1u << 10)  // sleep timer started/stopped/minute changed
#define CK_CHG_ALL       0x7FFu

typedef enum { CK_THEME_DAY = 0, CK_THEME_AMBER } CkTheme;

typedef struct ClockFaceDef {
    const char* id;        // "aura" .. "hairline": NVS key suffix and dev-nav name (<= 8 chars)
    const char* name;      // settings list
    const char* desc;      // one line under the name
    uint8_t     theme;     // CkTheme: palette the kit applies (day, photo and night variants)
    // Creates the face's objects inside `root` (made by the framework: full-bleed,
    // ground painted, hidden until the first update). No data yet: create hidden or
    // empty. Must NOT create timers. The framework makes everything inert after.
    void (*build)(lv_obj_t* root);
    // Applies `chg` (CK_CHG_*). Called at most once a second, only when chg != 0.
    // Re-layout (move/hide blocks) only on CK_CHG_BUILD|CK_CHG_MODE.
    void (*update)(const ClockCtx* c, uint32_t chg);
    // Called AFTER the framework deleted `root`: zero the face's static pointers and
    // reset any face-owned lv_style_t. Must not touch LVGL objects.
    void (*destroy)(void);
    // Optional: paints a 120x72 (design px) sketch into `box` for Settings > Clock > Face,
    // in the Aura settings palette (auraBox/auraLabel/AU_*). NULL = name only.
    void (*thumb)(lv_obj_t* box);
} ClockFaceDef;

extern const ClockFaceDef* const CLOCK_FACES[];
extern const uint8_t             CLOCK_FACE_COUNT;

const ClockFaceDef* clockFaceCurrent(void);
int   clockFaceIndexById(const char* id);           // -1 when unknown
void  clockFaceClampStyle(void);                    // boot, after NVS load
void  clockFaceMigrate(void);                       // boot, before clamp (schema 3)
void  clockFaceLoadOpts(void);                      // boot, after migrate: NVS -> RAM for every face
ClockFaceOpts clockFaceOpts(int idx);
void  clockFaceSetOpts(int idx, ClockFaceOpts o, bool persist);  // RAM (+NVS); live-applies
bool  clockFaceWantsPhoto(void);                    // current face's opts.photo. Read by clockBgTask:
                                                    // RAM only (int + byte, no NVS, no lock needed)
// Lifecycle (LVGL thread, called by ui_clock_screen.cpp only)
void  clockFaceShow(lv_obj_t* scr);    // build the current face if needed (deleting any other),
                                       // start a session (next tick = CK_CHG_ALL)
void  clockFaceHide(void);             // delete the face root (clock left), photo flag off
void  clockFaceTick(const struct tm* now);  // the 1 Hz timer; computes chg, calls update
void  clockFacePhotoShown(bool shown); // the clock screen put a photo on screen / took it away
#if defined(AURA_DEV_NAV) && AURA_DEV_NAV
void  clockFaceDevNight(int v);        // -1 auto, 0 day, 1 night
void  clockFaceDevDemo(bool on);       // sample track/weather/time 10:42
void  clockFaceDevPause(bool paused);  // demo only: the paused state
void  clockFaceDevTime(int min_of_day);// -1 = real time
#endif

#endif // CLOCK_FACE_H
