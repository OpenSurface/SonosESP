// src/aura/clock_face_almanac.cpp - Almanac: the day as a sun arc.
// Design: clockdesign/faces/almanac/, result.json faces[almanac].final.notes.
//
// A semicircle (r 280, centred on x400) stands on a horizon line. The day arc
// runs sunrise -> sunset with a sun disc at "now"; from sunset to sunrise (the
// evening and pre-dawn day state, and the night state) it is the night arc
// sunset -> sunrise with a ring (a moon). The elapsed part is heavy, the rest
// light, and both stop short of the marker. The next hours' forecast hangs on
// the part of the arc still to come. Time and date sit inside the arc.
//
// States (MODE re-layout only; everything is built once):
//   weather on  -> weather line + forecast on the arc + 500 @ 128 numerals
//   weather off -> bare arc, solo 500 @ 152 numerals (the freed space goes to the time)
//   player on   -> arc centre y344 + bottom rail (cover, title, artist, progress, keys)
//   player off  -> the whole group moves down: arc centre y376
//   photo       -> one darkening scrim stack under everything, roles do the rest
//   night       -> ground #040303, night arc + moon ring + 152 time, nothing else
// The marker and arcs move on the minute only; the progress bar is the only
// per-second element (ckBarSet writes on a pixel change).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "clock_kit.h"
#include "i18n.h"
#include "ui_fonts.h"

// ── geometry (design px, 800x480) ───────────────────────────────────────────
#define AL_R            280     // arc centre-line radius
#define AL_CX           400
#define AL_CY_PLAYER    344     // arc centre / horizon with the bottom rail
#define AL_CY_SOLO      376     // ... without it (and night)
#define AL_HOR_X0       88      // day horizon x88-712 (the feet labels align to its ends)
#define AL_HOR_X1       712
#define AL_NHOR_X0      104     // night horizon x104-696, 2 px
#define AL_NHOR_X1      696
#define AL_MARK         16      // sun disc / moon ring diameter
#define AL_GAP_F        0.016f  // arcs stop this fraction short of the marker (~6 px clear)
#define AL_SKIP_F       0.06f   // no forecast point this close to the marker
#define AL_FOOT_F       0.06f   // no inside hour label this close to a foot
#define AL_NPT          6       // hourly points
// Numerals: pair boxes, a fixed colon box, and the nominal minutes width the
// group is centred with (final notes, "TIME LAYOUT").
#define AL_N128_CELL    172
#define AL_N128_COLON   30
#define AL_N128_MMNOM   156
#define AL_N152_CELL    204
#define AL_N152_COLON   36
#define AL_N152_MMNOM   186
#define AL_AMPM_SLOT    52      // 12 gap + 40 reserved AM/PM slot
// Offsets from the arc centre y (full layout at cy 344: weather 118, digits 168, date 276;
// solo at cy 376: digits 208, date 333).
#define AL_WX_DY        (-226)
#define AL_D128_DY      (-176)
#define AL_D152_DY      (-168)
#define AL_DATE128_DY   108     // below the digits' ink top
#define AL_DATE152_DY   125
#define AL_WX_MAX       316     // weather line max width (inside the arc's chord)
#define AL_COND_MAX     120

typedef struct {
    lv_obj_t* tick;
    lv_obj_t* temp;
    lv_obj_t* hour;
    lv_point_precise_t p[2];    // the tick's points (LVGL keeps the pointer)
    int32_t key;                // last tick angle (0.1 deg) drawn, INT32_MIN = none
} AlPoint;

// The arc in force: a window [start, start + len) of minutes on a timeline where
// `now` lives (start may be negative: pre-dawn starts at yesterday's sunset).
typedef struct {
    int start, len, now;
    int lmin, rmin;     // the feet: minute of day at the left / right foot
    bool night_arc;     // sunset -> sunrise
    bool known;         // real sun times (else 06:00-18:00)
} AlArc;

static struct {
    lv_obj_t* root;
    lv_obj_t* scrim;           // photo scrims (first child of root)
    lv_obj_t* arc_left;        // remaining part, 2 px
    lv_obj_t* arc_done;        // elapsed part, 4 px (2 at night)
    lv_obj_t* horizon;
    lv_obj_t* day;             // everything that is not in the night state
    lv_obj_t* sun;             // 16 disc
    lv_obj_t* moon;            // 16 ring, 2 px
    CkTime    t128, t152;
    lv_obj_t* date;
    // feet: [0] left row, [1] right row; word + value each
    lv_obj_t* foot[2];
    lv_obj_t* fword[2];
    lv_obj_t* fval[2];
    char      fkey[48];
    // weather line
    lv_obj_t* wx;
    lv_obj_t* wx_icon;
    lv_obj_t* wx_temp;
    lv_obj_t* wx_cond;
    lv_obj_t* wx_rule;
    lv_obj_t* wx_h;
    lv_obj_t* wx_hv;
    lv_obj_t* wx_l;
    lv_obj_t* wx_lv;
    char      wx_key[96];
    lv_area_t wx_area;         // real px, for the hour-label rule
    lv_area_t tm_area;         // real px, the digits' ink box
    AlPoint   pt[AL_NPT];
    // player rail
    lv_obj_t* rail;
    CkCover   cv;
    lv_obj_t* title;
    lv_obj_t* artist;
    CkBar     bar;
    lv_obj_t* kprev;
    lv_obj_t* kplay;
    lv_obj_t* knext;
    // state
    AlArc arc;
    float fnow;
    int   cy;
    bool  night, photo, player, weather, solo;
} S;

// ── small helpers ───────────────────────────────────────────────────────────
// Sum of advances (real px): where a right-aligned numeral string starts.
static int advW(const lv_font_t* f, const char* s) {
    int pen = 0;
    for (size_t i = 0; s && s[i]; i++) {
        lv_font_glyph_dsc_t g;
        if (lv_font_get_glyph_dsc(f, &g, (uint8_t)s[i], (uint8_t)s[i + 1])) pen += g.adv_w;
    }
    return pen;
}

static int32_t textW(const char* s, const lv_font_t* f, int32_t letter_space) {
    if (!s || !s[0]) return 0;
    lv_point_t p;
    lv_text_get_size(&p, s, f, letter_space, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

// Label y (real px) for a SYSTEM line box whose top is at design `top`.
static int32_t boxY(int top, CkTextSize s) {
    return SY(top) + (SY(ckLineH(s)) - lv_font_get_line_height(ckFont(s))) / 2;
}

static bool areaHit(const lv_area_t* a, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t pad) {
    if (a->x2 <= a->x1) return false;   // empty
    return x1 < a->x2 + pad && x2 > a->x1 - pad && y1 < a->y2 + pad && y2 > a->y1 - pad;
}

static float fracOf(const AlArc* a, int m) { return (float)(m - a->start) / (float)a->len; }

// LVGL degrees (0 = 3 o'clock, clockwise): the upper half runs 180 (left foot) -> 360.
static float degOf(float f) { return 180.0f + 180.0f * f; }

// ── the arc model ───────────────────────────────────────────────────────────
static AlArc arcFor(const ClockCtx* c) {
    AlArc a;
    a.now = c->now->tm_hour * 60 + c->now->tm_min;
    a.known = c->rise_min >= 0 && c->set_min > c->rise_min;
    const int rise = a.known ? c->rise_min : 6 * 60;
    const int set = a.known ? c->set_min : 18 * 60;
    const int rise_next = (a.known && c->rise_next_min >= 0) ? c->rise_next_min : rise;
    if (a.now >= rise && a.now < set) {             // daylight
        a.start = rise;
        a.len = set - rise;
        a.lmin = rise;
        a.rmin = set;
        a.night_arc = false;
    } else if (a.now >= set) {                      // evening: tonight's arc
        a.start = set;
        a.len = 1440 - set + rise_next;
        a.lmin = set;
        a.rmin = rise_next;
        a.night_arc = true;
    } else {                                        // pre-dawn: since yesterday's sunset
        a.start = set - 1440;
        a.len = 1440 - set + rise;
        a.lmin = set;
        a.rmin = rise;
        a.night_arc = true;
    }
    if (a.len <= 0) a.len = 1;
    return a;
}

// ── the numerals ────────────────────────────────────────────────────────────
// The group [HH as drawn][colon box][nominal MM] (+ the AM/PM slot) is centred
// on x400. HH is right-aligned in its cell, so the group moves only when the
// hour text changes: nothing shifts inside an hour.
static void timePlace(CkTime* t, int cell, int colon, int mmnom, int digit_top) {
    if (!t->ready) return;
    const lv_font_t* f = t->spec.hh_font;
    int ofs = 0;
    ckNumInk(f, t->t_hh, &ofs, nullptr, nullptr, nullptr);
    const int32_t c = SMIN(cell);
    const int32_t ink_l = c - advW(f, t->t_hh) + ofs;
    const bool ap = t->ampm && t->t_ap[0];
    const int32_t right = c + SMIN(colon) + SMIN(mmnom) + (ap ? SMIN(AL_AMPM_SLOT) : 0);
    const int32_t w = right - ink_l;
    const int32_t bx = SX(AL_CX) - w / 2 - ink_l;
    const int32_t by = SY(digit_top);
    lv_obj_set_pos(t->box, bx, by);
    // AM/PM: 12 right of the minutes' pair box (not their ink), on the baseline
    // the kit already gave it.
    // LVGL 9.5 clips even an OVERFLOW_VISIBLE box's children to the box (+ its
    // ext draw size), so the box is widened to take the moved label in.
    if (ap) {
        int aofs = 0;
        ckNumInk(ckFontAscii(CK_T24), t->t_ap, &aofs, nullptr, nullptr, nullptr);
        const int32_t ax = c + SMIN(colon) + SMIN(cell) + SMIN(12) - aofs;
        lv_obj_set_x(t->ampm, ax);
        const int32_t need = ax + textW(t->t_ap, ckFontAscii(CK_T24), 0) + SMIN(4);
        lv_obj_set_width(t->box, need > t->px_w ? need : t->px_w);
    } else {
        lv_obj_set_width(t->box, t->px_w);
    }
    S.tm_area.x1 = bx + ink_l;
    S.tm_area.x2 = bx + right;
    S.tm_area.y1 = by;
    S.tm_area.y2 = by + t->px_h;
}

static void timeSync(const ClockCtx* c) {
    if (S.solo) {
        ckTimeSet(&S.t152, c->now);
        timePlace(&S.t152, AL_N152_CELL, AL_N152_COLON, AL_N152_MMNOM, S.cy + AL_D152_DY);
    } else {
        ckTimeSet(&S.t128, c->now);
        timePlace(&S.t128, AL_N128_CELL, AL_N128_COLON, AL_N128_MMNOM, S.cy + AL_D128_DY);
    }
}

// ── arcs, marker, feet ──────────────────────────────────────────────────────
static void footSet(int side, const char* word, const char* val) {
    ckShow(S.fword[side], word != nullptr);
    if (word) ckSetCaps(S.fword[side], word);
    ckSetCaps(S.fval[side], val);
}

static void feetSync(const ClockCtx* c) {
    char l[16], r[16];
    if (S.arc.known) {
        ckFmtHM(S.arc.lmin, l, sizeof(l));
        ckFmtHM(S.arc.rmin, r, sizeof(r));
    } else {
        // No sun times: the arc maps 06:00-18:00 and the feet say so, without
        // the words (they would claim a sunrise we do not know).
        const bool day = !S.arc.night_arc;
        if (c->twelve_h) {
            snprintf(l, sizeof(l), "%s", day ? "6 AM" : "6 PM");
            snprintf(r, sizeof(r), "%s", day ? "6 PM" : "6 AM");
        } else {
            snprintf(l, sizeof(l), "%s", day ? "06" : "18");
            snprintf(r, sizeof(r), "%s", day ? "18" : "06");
        }
    }
    char key[sizeof(S.fkey)];
    snprintf(key, sizeof(key), "%d%d|%s|%s|%d", S.arc.known, S.arc.night_arc, l, r, S.cy);
    if (strcmp(key, S.fkey) == 0) return;
    strlcpy(S.fkey, key, sizeof(S.fkey));
    const char* lw = S.arc.known ? (S.arc.night_arc ? tr("Set") : tr("Rise")) : nullptr;
    const char* rw = S.arc.known ? (S.arc.night_arc ? tr("Rise") : tr("Set")) : nullptr;
    footSet(0, lw, l);
    footSet(1, rw, r);
    ckPlace(S.foot[0], AL_HOR_X0, S.cy + 8, CK_TL);
    ckPlace(S.foot[1], AL_HOR_X1, S.cy + 8, CK_TR);
}

static void arcSync(const ClockCtx* c) {
    S.arc = arcFor(c);
    float f = fracOf(&S.arc, S.arc.now);
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    S.fnow = f;
    const float deg = degOf(f);
    const float gap = 180.0f * AL_GAP_F;
    const int e1 = (int)floorf(deg - gap);
    const int r0 = (int)ceilf(deg + gap);
    if (e1 > 180) ckArcSpan(S.arc_done, 180, e1, 0, 0);
    else          ckArcSpan(S.arc_done, 180, 180, 0, 0);
    if (r0 < 360) ckArcSpan(S.arc_left, r0, 360, 0, 0);
    else          ckArcSpan(S.arc_left, 360, 360, 0, 0);
    // Sun disc by day; a ring (moon) on the night arc and in the night state.
    const bool ring = S.night || S.arc.night_arc;
    lv_point_precise_t p;
    ckPolar(AL_CX, S.cy, AL_R, deg, &p);
    const int32_t d = SMIN(AL_MARK);
    lv_obj_t* m = ring ? S.moon : S.sun;
    lv_obj_set_pos(m, (int32_t)p.x - d / 2, (int32_t)p.y - d / 2);
    ckShow(S.sun, !ring);
    ckShow(S.moon, ring);
    if (!S.night) feetSync(c);
}

// ── weather line ────────────────────────────────────────────────────────────
// [24 icon] 8 [temp 24 ink] 12 [condition 16 secondary] 12 [1x16 rule] 12
// [H] 4 [9°] 12 [L] 4 [3°], baselines aligned, centred on x400. H/L go first
// when the row is too wide for the arc's chord.
static void wxSync(const ClockCtx* c) {
    int wmo = 0, temp = 0;
    if (!S.weather || !ckWxNow(&wmo, &temp, nullptr, nullptr, nullptr)) {
        ckShow(S.wx, false);
        S.wx_key[0] = 0;
        S.wx_area.x1 = S.wx_area.y1 = 1;
        S.wx_area.x2 = S.wx_area.y2 = 0;
        return;
    }
    const char* glyph = ckWxGlyph(wmo, c->now->tm_hour);
    const char* cond = ckWxCond(wmo);
    char t[16], hv[16], lv[16];
    ckFmtTemp(temp, t, sizeof(t));
    ckFmtTemp(c->hi, hv, sizeof(hv));
    ckFmtTemp(c->lo, lv, sizeof(lv));
    const int top = S.cy + AL_WX_DY;
    char key[sizeof(S.wx_key)];
    snprintf(key, sizeof(key), "%s|%s|%s|%d|%s|%s|%d", glyph, t, cond ? cond : "", c->hilo, hv, lv, top);
    ckShow(S.wx, true);
    if (strcmp(key, S.wx_key) == 0) return;
    strlcpy(S.wx_key, key, sizeof(S.wx_key));

    ckSetText(S.wx_icon, glyph);
    ckSetText(S.wx_temp, t);
    ckSetText(S.wx_cond, cond ? cond : "");
    ckSetText(S.wx_hv, hv);
    ckSetText(S.wx_lv, lv);

    const lv_font_t* f24 = ckFontAscii(CK_T24);
    const lv_font_t* f16 = ckFont(CK_T16);
    const int32_t lh24 = lv_font_get_line_height(f24), lh16 = lv_font_get_line_height(f16);
    const int32_t row_h = SY(32);
    const int32_t w_icon = textW(glyph, &font_aura_24, 0);
    const int32_t w_temp = textW(t, f24, 0);
    int32_t w_cond = textW(cond, f16, 0) + 1;    // +1: exactly the text width can wrap on rounding
    if (w_cond > SX(AL_COND_MAX)) w_cond = SX(AL_COND_MAX);
    lv_obj_set_size(S.wx_cond, w_cond, lh16);
    const int32_t w_h = textW("H", f16, 0), w_hv = textW(hv, f16, 0);
    const int32_t w_l = textW("L", f16, 0), w_lv = textW(lv, f16, 0);
    const int32_t base = w_icon + SX(8) + w_temp + SX(12) + w_cond;
    const int32_t hl = SX(12) + 1 + SX(12) + w_h + SX(4) + w_hv + SX(12) + w_l + SX(4) + w_lv;
    const bool show_hl = c->hilo && base + hl <= SX(AL_WX_MAX);
    const int32_t total = base + (show_hl ? hl : 0);

    // One baseline: the 24 px temperature centred in the 32 row, the 16 px
    // labels on its baseline; icon and rule centred in the row.
    const int32_t top24 = (row_h - lh24) / 2;
    const int32_t baseline = top24 + lh24 - f24->base_line;
    const int32_t top16 = baseline - (lh16 - f16->base_line);
    int32_t x = SX(AL_CX) - total / 2;
    lv_obj_set_pos(S.wx_icon, x, (row_h - lv_font_get_line_height(&font_aura_24)) / 2);
    x += w_icon + SX(8);
    lv_obj_set_pos(S.wx_temp, x, top24);
    x += w_temp + SX(12);
    lv_obj_set_pos(S.wx_cond, x, top16);
    x += w_cond;
    if (show_hl) {
        x += SX(12);
        lv_obj_set_pos(S.wx_rule, x, (row_h - SY(16)) / 2);
        x += 1 + SX(12);
        lv_obj_set_pos(S.wx_h, x, top16);
        x += w_h + SX(4);
        lv_obj_set_pos(S.wx_hv, x, top16);
        x += w_hv + SX(12);
        lv_obj_set_pos(S.wx_l, x, top16);
        x += w_l + SX(4);
        lv_obj_set_pos(S.wx_lv, x, top16);
    }
    ckShow(S.wx_rule, show_hl);
    ckShow(S.wx_h, show_hl);
    ckShow(S.wx_hv, show_hl);
    ckShow(S.wx_l, show_hl);
    ckShow(S.wx_lv, show_hl);
    lv_obj_set_y(S.wx, SY(top));
    S.wx_area.x1 = SX(AL_CX) - total / 2;
    S.wx_area.x2 = SX(AL_CX) + total / 2;
    S.wx_area.y1 = SY(top);
    S.wx_area.y2 = SY(top) + row_h;
}

// ── the forecast on the arc ─────────────────────────────────────────────────
// Each future hour still on the visible arc gets a 2x8 tick across the arc, its
// temperature at R+22 outside and (even hours only) its hour at R-20 inside.
// No point within 0.06 of the marker; fewer than 3 points -> none at all.
static void ptHide(AlPoint* p) {
    ckShow(p->tick, false);
    ckShow(p->temp, false);
    ckShow(p->hour, false);
    p->key = INT32_MIN;
}

static void forecastSync(const ClockCtx* c) {
    struct { float f; int hour; int temp; } cand[AL_NPT];
    int n = 0;
    if (S.weather) {
        for (int i = 0; i < AL_NPT; i++) {
            int h = 0, wmo = 0, t = 0;
            if (!ckWxHour(i, &h, &wmo, &t)) break;
            if (h < 0 || h > 23) continue;
            // Onto the arc's timeline: the occurrence of h:00 nearest ahead of now.
            int m = h * 60;
            while (m < S.arc.now - 180) m += 1440;
            while (m >= S.arc.now + 1260) m -= 1440;
            if (m <= S.arc.now) continue;                       // already past (stale fetch)
            const float f = fracOf(&S.arc, m);
            if (f < 0.0f || f > 1.0f) continue;
            if (fabsf(f - S.fnow) < AL_SKIP_F) continue;
            cand[n].f = f;
            cand[n].hour = h;
            cand[n].temp = t;
            n++;
        }
    }
    if (n < 3) n = 0;

    const lv_font_t* f14 = ckFont(CK_T14);
    const lv_font_t* f12 = ckFontAscii(CK_T12);
    const int32_t lh14 = lv_font_get_line_height(f14), lh12 = lv_font_get_line_height(f12);
    for (int k = 0; k < AL_NPT; k++) {
        AlPoint* p = &S.pt[k];
        if (k >= n) { ptHide(p); continue; }
        const float deg = degOf(cand[k].f);
        // Tick: only redrawn when its angle moved.
        const int32_t key = (int32_t)lroundf(deg * 10.0f) + S.cy * 4000;
        if (key != p->key) {
            ckPolar(AL_CX, S.cy, AL_R - 4, deg, &p->p[0]);
            ckPolar(AL_CX, S.cy, AL_R + 4, deg, &p->p[1]);
            ckLineSet(p->tick, p->p, 2);
            p->key = key;
        }
        ckShow(p->tick, true);
        // Temperature, the number centred on the point (the degree sign hangs).
        char buf[16], num[12];
        ckFmtTemp(cand[k].temp, buf, sizeof(buf));
        snprintf(num, sizeof(num), "%d", cand[k].temp);
        ckSetText(p->temp, buf);
        lv_point_precise_t q;
        ckPolar(AL_CX, S.cy, AL_R + 22, deg, &q);
        lv_obj_set_pos(p->temp, (int32_t)q.x - textW(num, f14, 0) / 2, (int32_t)q.y - lh14 / 2);
        ckShow(p->temp, true);
        // Hour inside: even hours, clear of the feet, the weather line and the digits.
        bool hour_on = (cand[k].hour % 2) == 0 && cand[k].f >= AL_FOOT_F && cand[k].f <= 1.0f - AL_FOOT_F;
        if (hour_on) {
            int hv = cand[k].hour;
            if (c->twelve_h) { hv %= 12; if (hv == 0) hv = 12; }
            char hb[8];
            snprintf(hb, sizeof(hb), c->twelve_h ? "%d" : "%02d", hv);
            const int32_t w = textW(hb, f12, SMIN(2));
            ckPolar(AL_CX, S.cy, AL_R - 20, deg, &q);
            const int32_t x1 = (int32_t)q.x - w / 2, y1 = (int32_t)q.y - lh12 / 2;
            if (areaHit(&S.wx_area, x1, y1, x1 + w, y1 + lh12, SMIN(16)) ||
                areaHit(&S.tm_area, x1, y1, x1 + w, y1 + lh12, SMIN(8))) {
                hour_on = false;
            } else {
                ckSetText(p->hour, hb);
                lv_obj_set_pos(p->hour, x1, y1);
            }
        }
        ckShow(p->hour, hour_on);
    }
}

// ── player rail ─────────────────────────────────────────────────────────────
static void trackSync(const ClockCtx* c) {
    const ClockNow* np = c->np;
    ckSetText(S.title, np->title);
    const char* sub = np->artist[0] ? np->artist : np->album[0] ? np->album : np->room;
    ckSetText(S.artist, sub);
    ckShow(S.bar.track, np->timed);
}

// ── layout (BUILD / MODE only) ──────────────────────────────────────────────
static void layout(const ClockCtx* c) {
    S.night = c->night;
    S.photo = c->photo && !c->night;
    S.player = c->player && !c->night;
    S.weather = c->weather && !c->night;
    S.solo = !S.weather;
    S.cy = S.player ? AL_CY_PLAYER : AL_CY_SOLO;

    ckShow(S.scrim, S.photo);
    ckShow(S.day, !S.night);
    ckShow(S.rail, S.player);
    ckTimeShow(&S.t128, !S.solo);
    ckTimeShow(&S.t152, S.solo);

    // Arcs: elapsed 4 px ink 56% / remaining 2 px ink 32% by day; white 80% / 40%
    // over a photo; night: both 2 px, elapsed full night ink, the rest 40%.
    ckArcMove(S.arc_done, AL_CX, S.cy, AL_R, S.night ? 2 : 4);
    ckArcMove(S.arc_left, AL_CX, S.cy, AL_R, 2);
    const lv_opa_t done_opa = S.night ? LV_OPA_COVER : S.photo ? LV_OPA_80 : (lv_opa_t)143;   // 56%
    const lv_opa_t left_opa = (S.night || S.photo) ? LV_OPA_40 : (lv_opa_t)82;                 // 32%
    lv_obj_set_style_arc_opa(S.arc_done, done_opa, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(S.arc_left, left_opa, LV_PART_MAIN);

    // Horizon: 1 px line colour by day (white 16% over a photo); 2 px at 40%, shorter, at night.
    if (S.night) {
        lv_obj_set_pos(S.horizon, SX(AL_NHOR_X0), SY(S.cy) - SMIN(2) / 2);
        lv_obj_set_size(S.horizon, SX(AL_NHOR_X1 - AL_NHOR_X0), SMIN(2));
        lv_obj_set_style_bg_opa(S.horizon, LV_OPA_40, LV_PART_MAIN);
    } else {
        lv_obj_set_pos(S.horizon, SX(AL_HOR_X0), SY(S.cy));
        lv_obj_set_size(S.horizon, SX(AL_HOR_X1 - AL_HOR_X0), 1);
        lv_obj_set_style_bg_opa(S.horizon, S.photo ? (lv_opa_t)41 : LV_OPA_COVER, LV_PART_MAIN);   // 16%
    }

    // Date under the digits (cap top 24 below the digit bottom).
    const int date_top = S.solo ? S.cy + AL_D152_DY + AL_DATE152_DY : S.cy + AL_D128_DY + AL_DATE128_DY;
    lv_obj_set_y(S.date, boxY(date_top, CK_T20));

    // Over a photo the forecast temperatures step up to ink (hierarchy over the
    // white-80 hour labels).
    for (int k = 0; k < AL_NPT; k++) ckText(S.pt[k].temp, S.photo ? CK_INK : CK_INK2);
    for (int k = 0; k < AL_NPT; k++) S.pt[k].key = INT32_MIN;   // cy may have moved

    S.fkey[0] = 0;
    S.wx_key[0] = 0;
    S.wx_area.x1 = S.wx_area.y1 = 1;
    S.wx_area.x2 = S.wx_area.y2 = 0;   // empty until the weather line is laid out
}

// ── build ───────────────────────────────────────────────────────────────────
static lv_obj_t* plainLabel(lv_obj_t* parent, const lv_font_t* f, CkRole r) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, LV_PART_MAIN);
    ckText(l, r);
    lv_label_set_text(l, "");
    return l;
}

static lv_obj_t* footRow(lv_obj_t* parent, int side) {
    lv_obj_t* row = ckBox(parent, 0, 0, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, SX(8), LV_PART_MAIN);
    S.fword[side] = plainLabel(row, ckFontAscii(CK_T12), CK_INK3);
    ckCaps(S.fword[side]);
    S.fval[side] = plainLabel(row, ckFontAscii(CK_T12), CK_INK2);
    ckCaps(S.fval[side]);
    return row;
}

static void build(lv_obj_t* root) {
    memset(&S, 0, sizeof(S));
    S.root = root;

    // Photo: the 40% global layer and the 44% -> 72% vertical gradient of the
    // design, merged into one stack (66% to y280, ramp to 83% at y380, held).
    S.scrim = ckBox(root, 0, 0, 800, 480);
    ckScrimRect(S.scrim, 0, 0, 800, 280, 66, CK_HEX_BLACK);
    ckScrimV(S.scrim, 280, 380, 66, 83, CK_HEX_BLACK);
    ckScrimRect(S.scrim, 0, 380, 800, 100, 83, CK_HEX_BLACK);
    lv_obj_add_flag(S.scrim, LV_OBJ_FLAG_HIDDEN);

    // Arc: remaining under elapsed; both draw their MAIN part only (indicator 0-0).
    S.arc_left = ckArc(root, AL_CX, AL_CY_PLAYER, AL_R, 2, CK_INK, CK_INK, false);
    S.arc_done = ckArc(root, AL_CX, AL_CY_PLAYER, AL_R, 4, CK_INK, CK_INK, false);
    ckArcSpan(S.arc_left, 180, 180, 0, 0);
    ckArcSpan(S.arc_done, 180, 180, 0, 0);
    S.horizon = auraBox(root, AL_HOR_X0, AL_CY_PLAYER, AL_HOR_X1 - AL_HOR_X0, -1, AU_FILL_NONE, 0);
    lv_obj_set_height(S.horizon, 1);
    ckFill(S.horizon, CK_LINE);

    // Day furniture (hidden at night).
    S.day = ckBox(root, 0, 0, 800, 480);

    // Weather line: a full-width 32 row, items placed by wxSync.
    S.wx = ckBox(S.day, 0, 0, 800, 32);
    S.wx_icon = ckIcon(S.wx, 24, CK_INK, AU_IC_CLOUD);
    S.wx_temp = plainLabel(S.wx, ckFontAscii(CK_T24), CK_INK);
    S.wx_cond = plainLabel(S.wx, ckFont(CK_T16), CK_INK2);
    lv_label_set_long_mode(S.wx_cond, LV_LABEL_LONG_DOT);
    S.wx_rule = auraBox(S.wx, 0, 0, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(S.wx_rule, 1, SY(16));
    ckFill(S.wx_rule, CK_LINE);
    S.wx_h = plainLabel(S.wx, ckFont(CK_T16), CK_INK3);
    lv_label_set_text(S.wx_h, "H");
    S.wx_hv = plainLabel(S.wx, ckFont(CK_T16), CK_INK2);
    S.wx_l = plainLabel(S.wx, ckFont(CK_T16), CK_INK3);
    lv_label_set_text(S.wx_l, "L");
    S.wx_lv = plainLabel(S.wx, ckFont(CK_T16), CK_INK2);
    lv_obj_add_flag(S.wx, LV_OBJ_FLAG_HIDDEN);

    // Forecast points.
    for (int k = 0; k < AL_NPT; k++) {
        AlPoint* p = &S.pt[k];
        p->tick = ckLine(S.day, CK_INK2, 2, true);
        p->temp = plainLabel(S.day, ckFont(CK_T14), CK_INK2);
        p->hour = plainLabel(S.day, ckFontAscii(CK_T12), CK_INK3);
        ckCaps(p->hour);
        lv_obj_add_flag(p->tick, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(p->temp, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(p->hour, LV_OBJ_FLAG_HIDDEN);
        p->key = INT32_MIN;
    }

    // Feet: "RISE 08:05" at the left end of the horizon, "SET 16:40" at the right.
    S.foot[0] = footRow(S.day, 0);
    S.foot[1] = footRow(S.day, 1);

    S.date = ckText(S.day, CK_T20, CK_INK2, 0, 276, 800, LV_TEXT_ALIGN_CENTER);

    // Bottom rail: cover 64 r12, title / artist, 2 px progress, prev - play 56 - next.
    S.rail = ckBox(S.day, 0, 0, 800, 480);
    ckCoverBuild(&S.cv, S.rail, 24, 392, 64, 12);
    S.title = ckText(S.rail, CK_T18, CK_INK, 104, 396, 456, LV_TEXT_ALIGN_LEFT);
    S.artist = ckText(S.rail, CK_T14, CK_INK2, 104, 422, 456, LV_TEXT_ALIGN_LEFT);
    ckBarBuild(&S.bar, S.rail, 104, 452, 456, 2, CK_BAR_H, CK_TRACK, CK_PLAYFILL);   // grey when paused
    S.kprev = ckKey(S.rail, CK_KEY_PREV, CK_PLAY_PRIMARY, 616, 402);
    S.kplay = ckKey(S.rail, CK_KEY_PLAY, CK_PLAY_PRIMARY, 668, 396);
    S.knext = ckKey(S.rail, CK_KEY_NEXT, CK_PLAY_PRIMARY, 732, 402);
    lv_obj_add_flag(S.rail, LV_OBJ_FLAG_HIDDEN);

    // Marker: a 16 disc in ink by day (never the accent), a 16 ring, 2 px, on the night arc.
    S.sun = auraBox(root, 0, 0, -1, -1, AU_FILL_NONE, 999);
    lv_obj_set_size(S.sun, SMIN(AL_MARK), SMIN(AL_MARK));
    ckFill(S.sun, CK_INK);
    S.moon = auraBox(root, 0, 0, -1, -1, AU_FILL_NONE, 999);
    lv_obj_set_size(S.moon, SMIN(AL_MARK), SMIN(AL_MARK));
    ckBorder(S.moon, CK_INK, 2);
    lv_obj_add_flag(S.sun, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.moon, LV_OBJ_FLAG_HIDDEN);

    // Numerals: 500 @ 128 with the weather line, solo 500 @ 152 without it (and at night).
    static const CkTimeSpec s128 = { CK_N500_128, CK_N500_128, CK_TIME_RUN, AL_N128_CELL, LV_TEXT_ALIGN_RIGHT,
                                     AL_N128_COLON, 0, AL_N128_CELL, 0, 0, true };
    static const CkTimeSpec s152 = { CK_N500_152, CK_N500_152, CK_TIME_RUN, AL_N152_CELL, LV_TEXT_ALIGN_RIGHT,
                                     AL_N152_COLON, 0, AL_N152_CELL, 0, 0, true };
    ckTimeBuild(&S.t128, root, &s128, CK_INK, CK_INK, CK_INK);
    ckTimeBuild(&S.t152, root, &s152, CK_INK, CK_INK, CK_INK);
    ckTimeShow(&S.t128, false);
    ckTimeShow(&S.t152, false);
}

// ── update ──────────────────────────────────────────────────────────────────
static void update(const ClockCtx* c, uint32_t chg) {
    const bool lay = chg & (CK_CHG_BUILD | CK_CHG_MODE);
    if (lay) layout(c);

    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_MINUTE)) timeSync(c);

    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_MINUTE | CK_CHG_WEATHER)) {
        arcSync(c);
        if (!S.night) {
            wxSync(c);          // first: the hour labels keep clear of it
            forecastSync(c);
        }
    }

    if (S.night) return;        // nothing else is on screen

    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_DATE)) {
        char d[48];
        ckDateLong(c->now, d, sizeof(d));
        ckSetText(S.date, d);
    }

    if (!S.player) return;
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_TRACK)) trackSync(c);
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_TRACK | CK_CHG_POS))
        ckBarSet(&S.bar, c->np->timed ? c->np->pos : 0, c->np->dur);
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_COVER)) ckCoverSync(&S.cv, c->np);
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_PLAY)) {
        ckKeySync(S.kprev, CK_KEY_PREV, c->np);
        ckKeySync(S.kplay, CK_KEY_PLAY, c->np);
        ckKeySync(S.knext, CK_KEY_NEXT, c->np);
    }
}

static void destroy(void) { memset(&S, 0, sizeof(S)); }

// ── Settings > Clock > Face sketch (120x72, Aura settings palette) ──────────
static void thumb(lv_obj_t* box) {
    // Half circle standing on a horizon, a sun on the left shoulder, the time inside.
    lv_obj_t* clip = auraBox(box, 0, 0, 120, 58, AU_FILL_NONE, 0);    // clips the lower half
    lv_obj_t* ring = auraBox(clip, -1, -1, -1, -1, AU_FILL_NONE, 999);
    lv_obj_set_size(ring, SMIN(88), SMIN(88));
    lv_obj_set_pos(ring, SX(60) - SMIN(44), SY(56) - SMIN(44));
    lv_obj_add_style(ring, &aura_st_border, LV_PART_MAIN);
    auraHair(box, 10, 56, 100);
    lv_obj_t* sun = auraBox(box, -1, -1, -1, -1, AU_FILL_TEXT2, 999);
    lv_obj_set_size(sun, SMIN(8), SMIN(8));
    // ~35% along the arc: 243 deg -> (-20, -39) from the centre.
    lv_obj_set_pos(sun, SX(60) - SMIN(20) - SMIN(4), SY(56) - SMIN(39) - SMIN(4));
    lv_obj_t* tm = auraLabel(box, &font_text_20, AU_TEXT, "10:42", 0);
    lv_obj_align(tm, LV_ALIGN_TOP_MID, 0, SY(26));
}

extern const ClockFaceDef ck_face_almanac = { "almanac", "Almanac", TR_N("The day as a sun arc, forecast on it"),
                                              CK_THEME_DAY, build, update, destroy, thumb };
