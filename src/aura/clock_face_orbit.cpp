// src/aura/clock_face_orbit.cpp - Orbit: hands, track ring (stub uses a numeral placeholder).
// Design: clockdesign/faces/orbit/, result.json faces[orbit].final.notes.
// STUB from the framework commit: shows the time and the face name so the face
// is selectable. The orbit face builder replaces the bodies (FACE_GUIDE.md).
#include <string.h>
#include "clock_kit.h"

static struct {
    lv_obj_t* root;
    lv_obj_t* day;
    lv_obj_t* name;
    CkTime    t;
} S;

static void build(lv_obj_t* root) {
    S.root = root;
    S.day = ckBox(root, 0, 0, 800, 480);
    static const CkTimeSpec spec = { CK_N500_128, CK_N500_128, CK_TIME_RUN, 0, LV_TEXT_ALIGN_LEFT, 0, 0, 0, 0, 0, true };
    ckTimeBuild(&S.t, S.day, &spec, CK_INK, CK_INK, CK_INK);
    S.name = ckText(S.day, CK_T20, CK_INK2, 0, 360, 800, LV_TEXT_ALIGN_CENTER);
    ckSetText(S.name, "Orbit (stub)");
}

static void update(const ClockCtx* c, uint32_t chg) {
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE)) ckTimePlace(&S.t, 400, 160, CK_TC);
    if (chg & CK_CHG_MINUTE) ckTimeSet(&S.t, c->now);
}

static void destroy(void) { memset(&S, 0, sizeof(S)); }

extern const ClockFaceDef ck_face_orbit = { "orbit", "Orbit", "Hands inside a ring that is the track", CK_THEME_DAY, build, update, destroy, nullptr };
