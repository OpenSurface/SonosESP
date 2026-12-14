#include "clock_face.h"
#include "clock_screen.h"
#include "config.h"
#include "ui_common.h"   // wifiPrefs
#include "aura_ui.h"     // the Aura faces
#include <string.h>
#include <stdio.h>

// The Amber face (ui_clock_amber.cpp), kept for the Amber player theme.
void buildAmberFace(lv_obj_t* parent);
void amberFaceTick(const struct tm* now);
lv_obj_t* amberFaceRoot(void);
void amberFaceBackdrop(lv_obj_t* root, bool over_photo);

// ---------------------------------------------------------------------------
// The registry. Adding a face is one row.
//
// ORDER IS PERSISTED: clock_style is stored in NVS as an index, matching the
// CLOCK_STYLE_* constants in config.h. Reordering or removing a row needs a
// CLOCK_FACE_SCHEMA bump and a mapping in clockFaceMigrate().
//
// Every face takes the photo backdrop: the photo is an option on top of a face,
// and each one turns its ground into a scrim when it is on.
// ---------------------------------------------------------------------------
const ClockFaceDef CLOCK_FACES[] = {
    { "Aura",  "Big digits, forecast and the player",
      true, buildAuraFace,  auraFaceTick,  auraFaceRoot,  auraFaceBackdrop },
    { "Duo",   "The cover beside the clock",
      true, buildDuoFace,   duoFaceTick,   duoFaceRoot,   duoFaceBackdrop },
    { "Dial",  "Hands, with the track around the rim",
      true, buildDialFace,  dialFaceTick,  dialFaceRoot,  dialFaceBackdrop },
    { "Quiet", "Just the time",
      true, buildQuietFace, quietFaceTick, quietFaceRoot, quietFaceBackdrop },
    { "Amber", "Warm flat clock with weather, forecast and the paused track",
      true, buildAmberFace, amberFaceTick, amberFaceRoot, amberFaceBackdrop },
};

const uint8_t CLOCK_FACE_COUNT = (uint8_t)(sizeof(CLOCK_FACES) / sizeof(CLOCK_FACES[0]));

const ClockFaceDef* clockFaceCurrent(void) {
    int idx = clock_style;
    if (idx < 0 || idx >= (int)CLOCK_FACE_COUNT) idx = CLOCK_DEFAULT_STYLE;
    return &CLOCK_FACES[idx];
}

// Bump when the meaning of a persisted index changes.
//   v0 (<=1.10)  Classic 0, StandBy 1, Horizon 2
//   v1           StandBy 0, Orbit 1, Monolith 2, Horizon 3, Amber 4
//   v2 (Aura)    Aura 0, Duo 1, Dial 2, Quiet 3, Amber 4
#define CLOCK_FACE_SCHEMA 2

// v0 index -> v1 index, or -1 for "no such face" (the default).
static int faceV0toV1(int v0) {
    switch (v0) {
        case 0:  return 0;   // Classic (removed in 1.11) -> StandBy
        case 1:  return 0;   // StandBy
        case 2:  return 3;   // pre-release Horizon
        default: return -1;
    }
}

// v1 index -> v2 index. StandBy, Orbit, Monolith and Horizon were removed with
// the Aura redesign; all four land on Duo, the face that keeps the clock and the
// player together. Amber keeps its slot.
static int faceV1toV2(int v1) {
    if (v1 == 4) return CLOCK_STYLE_AMBER;
    return CLOCK_STYLE_DUO;
}

// Rewrites the saved index once per schema step, chained so a device that
// skipped releases still lands on the right face. The marker key stops it
// re-running and clobbering a later deliberate choice. A device with no saved
// index has never chosen, so it simply gets CLOCK_DEFAULT_STYLE.
void clockFaceMigrate(void) {
    const int ver = wifiPrefs.getInt(NVS_KEY_CLOCK_FACE_VER, 0);
    if (ver >= CLOCK_FACE_SCHEMA) return;

    const int old_idx = wifiPrefs.getInt(NVS_KEY_CLOCK_STYLE, -1);
    if (old_idx >= 0) {
        int idx = old_idx;
        if (ver < 1) idx = faceV0toV1(idx);
        idx = (idx < 0) ? CLOCK_DEFAULT_STYLE : faceV1toV2(idx);
        clock_style = idx;
        wifiPrefs.putInt(NVS_KEY_CLOCK_STYLE, idx);
        Serial.printf("[CLOCK] Face index migrated (schema %d): %d -> %d (%s)\n",
                      ver, old_idx, idx, CLOCK_FACES[idx].name);
    }
    wifiPrefs.putInt(NVS_KEY_CLOCK_FACE_VER, CLOCK_FACE_SCHEMA);
}

void clockFaceClampStyle(void) {
    if (clock_style < 0 || clock_style >= (int)CLOCK_FACE_COUNT)
        clock_style = CLOCK_DEFAULT_STYLE;
}

lv_obj_t* clockFaceActiveRoot(void) {
    const ClockFaceDef* f = clockFaceCurrent();
    return f->root ? f->root() : nullptr;
}

bool clockFaceUsesPhotoBg(void) {
    return clockFaceCurrent()->photo_bg;
}

const char* clockFaceOptions(void) {
    // lv_dropdown copies the string it is given, but the options are also read
    // back while the dropdown is alive, so keep it in a static buffer rather
    // than a temporary.
    static char buf[256];
    buf[0] = '\0';
    size_t used = 0;
    for (uint8_t i = 0; i < CLOCK_FACE_COUNT; i++) {
        int n = snprintf(buf + used, sizeof(buf) - used, "%s%s",
                         i ? "\n" : "", CLOCK_FACES[i].name);
        if (n < 0 || (size_t)n >= sizeof(buf) - used) break;   // truncate, don't overrun
        used += (size_t)n;
    }
    return buf;
}
