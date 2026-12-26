// src/aura/clock_face_tuner.cpp - Tuner: the time read off hi-fi receiver bands.
// Design: clockdesign/faces/tuner/ (build.py has the exact geometry), result.json
// faces[tuner].final.notes. Amber theme: the kit roles carry the amber hexes,
// the accent is fixed to the amber ink, the needle is CK_SIGNAL.
//
// Anatomy (800x480 design px):
//  - The time: ONE left-aligned numeral group at x24. Montserrat 600 @160 while the
//    player is up; the "solo" 600 @256 when it is not. It moves in y only.
//  - Up to two bands (64 high): DAY (00-24 h, minor tick every 30 min, the
//    daylight segment on the baseline, signal needle at the current time) and
//    TRACK (the track's own scale; the baseline fills up to an ink needle, so it
//    doubles as the progress bar). Each band is ONE object that paints its ticks
//    and scale labels in LV_EVENT_DRAW_MAIN_END; the needle is a small separate
//    object, so a needle step invalidates only the needle and the strip of ticks
//    whose past/future brightness changed.
//  - One weather line: "7°" 32 in the label column, then icon, condition, H/L
//    and feels-like at 14 from the scale's left edge.
//  - The player block top right: cover 96 r12, title/artist right-aligned to
//    x664, compact transport under them.
//  - Night: the time centred, a label-less 24 h band under it, one needle.
//  - Photo: 64% ground over the photo plus two 30% ramps (below y96-176 and right
//    of x360-448); the amber roles turn every text single-ink by themselves.
//
// Collapse rules (notes + combo boards): player off or nothing queued -> no
// player block, no TRACK band, the solo numerals. A stream (no duration) keeps
// the player block but drops the TRACK band. Weather off -> no line. Every
// combination re-centres the group vertically on the 8 grid.
#include <stdio.h>
#include <string.h>
#include "clock_kit.h"
#include "i18n.h"

enum { B_DAY = 0, B_TRACK, B_NIGHT, B_COUNT };

typedef struct {
    lv_obj_t* box;      // full-width band; the scale is painted in its DRAW_MAIN_END
    lv_obj_t* ndl;      // needle group: stem + cap
    int32_t   x0, x1;   // scale ends, real px relative to the box (the box sits at x 0)
    int32_t   pitch;    // DAY / NIGHT tick pitch, real px (integer: no moire)
    int32_t   nx;       // needle centre, real px relative to the box; -1 = not placed
} Band;

static struct {
    lv_obj_t* root;
    lv_obj_t* photo;          // scrims (below everything)
    lv_obj_t* day;            // every day/photo block
    lv_obj_t* night;          // the night group
    CkTime    t_main;         // 600 @160 (player up)
    CkTime    t_solo;         // 600 @256 (player off)
    CkTime    t_night;        // 600 @160, centred
    CkTime*   t_on;           // the day time in use
    lv_obj_t* date;
    // player block
    lv_obj_t* player;
    CkCover   cover;
    lv_obj_t* title;
    lv_obj_t* artist;
    lv_obj_t* k_prev;
    lv_obj_t* k_play;
    lv_obj_t* k_next;
    int16_t   title_w;
    // bands
    Band      b[B_COUNT];
    lv_obj_t* day_val;        // "Sunset 16:40"
    lv_obj_t* trk_val;        // "2:14"
    int16_t   rise, set;      // the daylight segment drawn (minutes; -1 none)
    int32_t   dur;            // the TRACK scale drawn (seconds; 0 none)
    int32_t   major, minor;   // TRACK steps (seconds)
    // weather line
    lv_obj_t* wx;
    lv_obj_t* wx_temp;
    lv_obj_t* wx_icon;
    lv_obj_t* wx_cond;
    lv_obj_t* wx_hl;
    lv_obj_t* wx_feels;
    // layout key: night | photo | player | weather | timed | 12h
    uint8_t   key;
    bool      laid;
} S;

// ── small helpers ───────────────────────────────────────────────────────────
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

// Moves a ckText label: y = top of its SYSTEM line box (same rule as ckText).
static void textAt(lv_obj_t* l, CkTextSize s, int x, int y) {
    const int32_t lh = lv_font_get_line_height(ckFont(s));
    lv_obj_set_pos(l, SX(x), SY(y) + (SY(ckLineH(s)) - lh) / 2);
}

// Label text through ckSetText, reporting whether it changed.
static bool setText(lv_obj_t* l, const char* s) {
    const char* cur = lv_label_get_text(l);
    if (cur && strcmp(cur, s) == 0) return false;
    lv_label_set_text(l, s);
    return true;
}

static bool showCh(lv_obj_t* o, bool show) {
    const bool ch = lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == show;
    ckShow(o, show);
    return ch;
}

// ── band painting ───────────────────────────────────────────────────────────
static bool inClip(const lv_layer_t* L, const lv_area_t* a) {
    const lv_area_t* c = &L->_clip_area;
    return !(a->x2 < c->x1 || a->x1 > c->x2 || a->y2 < c->y1 || a->y1 > c->y2);
}

static void fillRect(lv_layer_t* L, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, lv_opa_t opa,
                     int32_t radius) {
    if (w <= 0 || h <= 0 || opa <= LV_OPA_MIN) return;
    const lv_area_t a = { x, y, x + w - 1, y + h - 1 };
    if (!inClip(L, &a)) return;
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.color = lv_color_hex(rgb);
    d.opa = opa;
    d.radius = radius;
    lv_draw_fill(L, &d, &a);
}

// A tick centred on x, standing on `base`, clamped inside [lo, hi].
static void tick(lv_layer_t* L, int32_t x, int32_t base, int32_t w, int32_t h, int32_t lo, int32_t hi,
                 uint32_t rgb, lv_opa_t opa) {
    const int32_t xl = clampi(x - w / 2, lo, hi - w);
    fillRect(L, xl, base - h, w, h, rgb, opa, 0);
}

// 12 px scale label (caps tracking) in a 16 px line box at `top`.
// al: 0 left edge at x, 1 centred on x, 2 right edge at x.
static void scaleLabel(lv_layer_t* L, const char* s, int32_t x, int32_t top, int al) {
    const lv_font_t* f = ckFontAscii(CK_T12);
    const int32_t ls = SMIN(2);
    lv_point_t sz;
    lv_text_get_size(&sz, s, f, ls, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int32_t w = sz.x;
    const int32_t lh = lv_font_get_line_height(f);
    const int32_t lx = (al == 0) ? x : (al == 1) ? x - w / 2 : x - w;
    const int32_t ty = top + (SY(16) - lh) / 2;
    const lv_area_t a = { lx, ty, lx + w + 2, ty + lh - 1 };   // +2: never wrap on rounding
    if (!inClip(L, &a)) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = s;
    d.text_local = 1;          // s lives on the stack; the draw is deferred
    d.font = f;
    d.letter_space = ls;
    d.color = lv_color_hex(ckRoleHex(CK_INK3));
    d.opa = ckRoleOpa(CK_INK3);
    lv_draw_label(L, &d, &a);
}

// Scale label at a tick: the first hugs the scale's left end, the last its right end.
static void scaleLabelAt(lv_layer_t* L, const char* s, int32_t x, int32_t top, int32_t lo, int32_t hi) {
    if (x - lo < SX(4))      scaleLabel(L, s, lo, top, 0);
    else if (hi - x < SX(4)) scaleLabel(L, s, hi, top, 2);
    else                     scaleLabel(L, s, x, top, 1);
}

static void bandDraw(lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
    const int kind = (int)(intptr_t)lv_event_get_user_data(e);
    lv_layer_t* L = lv_event_get_layer(e);
    if (!o || !L || kind < 0 || kind >= B_COUNT) return;
    const Band* b = &S.b[kind];
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int32_t x0 = a.x1 + b->x0, x1 = a.x1 + b->x1, W = b->x1 - b->x0;
    const int32_t nx = b->nx >= 0 ? a.x1 + b->nx : INT32_MIN;
    const int32_t w1 = SMIN(1) > 0 ? SMIN(1) : 1;
    const int32_t w2 = SMIN(2);

    if (kind == B_NIGHT) {
        // 24 h x one tick per hour, 2 px, every third one long; no labels.
        const int32_t base = a.y1 + SY(30);
        const uint32_t c = ckRoleHex(CK_TICK);
        const lv_opa_t op = ckRoleOpa(CK_TICK);
        fillRect(L, x0, base, W, w2, c, op, 0);
        for (int h = 0; h <= 24; h++) {
            const bool maj = (h % 3) == 0;
            tick(L, x0 + h * b->pitch, base, w2, maj ? SY(16) : SY(8), x0, x1, c, op);
        }
        return;
    }

    // Day palette: past ticks brighter than future ones (100/56 majors, 56/32 minors);
    // over a photo the dim tier is 56 too (the roles cover the rest).
    const bool photo = ckPalMode() == CK_MODE_PHOTO;
    const uint32_t ink = ckRoleHex(CK_INK);
    const lv_opa_t HI = LV_OPA_COVER, MID = CK_OPA(56), LO = photo ? CK_OPA(56) : CK_OPA(32);
    const int32_t base = a.y1 + SY(28);
    const int32_t lab = a.y1 + SY(36);
    fillRect(L, x0, base, W, w2, ckRoleHex(CK_TRACK), ckRoleOpa(CK_TRACK), 0);

    if (kind == B_DAY) {
        if (S.rise >= 0 && S.set > S.rise) {     // daylight: sunrise -> sunset, 4 px on the baseline
            const int32_t xa = x0 + (S.rise * W + 720) / 1440, xb = x0 + (S.set * W + 720) / 1440;
            fillRect(L, xa, base, xb - xa, SMIN(4), ckRoleHex(CK_TICK), ckRoleOpa(CK_TICK), SMIN(2));
        }
        for (int i = 0; i <= 48; i++) {
            const int32_t x = x0 + i * b->pitch;
            const bool lit = x <= nx;
            if (i % 6 == 0)      tick(L, x, base, w2, SY(16), x0, x1, ink, lit ? HI : MID);
            else if (i % 2 == 0) tick(L, x, base, w1, SY(10), x0, x1, ink, lit ? MID : LO);
            else                 tick(L, x, base, w1, SY(6), x0, x1, ink, lit ? MID : LO);
        }
        char t[4];
        for (int h = 0; h <= 24; h += 3) {
            snprintf(t, sizeof(t), "%02d", h);
            scaleLabelAt(L, t, x0 + h * 2 * b->pitch, lab, x0, x1);
        }
        return;
    }

    // TRACK: the scale is the track; the baseline fills to the needle.
    const int32_t dur = S.dur;
    if (dur <= 0 || S.major <= 0 || S.minor <= 0) return;
    if (nx > x0) {
        const lv_opa_t fo = photo ? LV_OPA_COVER : CK_OPA(56);
        fillRect(L, x0, base, nx - x0, w2, ckRoleHex(CK_PLAYFILL), fo, 0);
    }
    for (int32_t s = 0; s <= dur; s += S.minor) {
        const int32_t x = x0 + (int32_t)((int64_t)s * W / dur);
        const bool lit = x <= nx;
        if (s % S.major == 0 && x1 - x >= SX(24)) tick(L, x, base, w2, SY(16), x0, x1, ink, lit ? HI : MID);
        else if (x1 - x >= SX(6))                  tick(L, x, base, w1, SY(6), x0, x1, ink, lit ? MID : LO);
    }
    tick(L, x1, base, w2, SY(16), x0, x1, ink, MID);    // the end of the track
    char t[16];
    for (int32_t s = 0; s <= dur; s += S.major) {
        const int32_t x = x0 + (int32_t)((int64_t)s * W / dur);
        if (x1 - x < SX(64)) continue;                  // keep clear of the end label
        ckFmtDur(s, t, sizeof(t));
        scaleLabelAt(L, t, x, lab, x0, x1);
    }
    ckFmtDur(dur, t, sizeof(t));                        // the end is the real duration
    scaleLabel(L, t, x1, lab, 2);
}

// ── needles ─────────────────────────────────────────────────────────────────
static lv_obj_t* needleBuild(lv_obj_t* parent, int h, CkRole r) {
    lv_obj_t* n = ckBox(parent, 0, 0, 8, h);
    lv_obj_set_size(n, SMIN(8), SY(h));
    lv_obj_t* stem = ckBox(n, 0, 0, 2, h);
    lv_obj_set_size(stem, SMIN(2), SY(h));
    lv_obj_set_pos(stem, (SMIN(8) - SMIN(2)) / 2, 0);
    ckFill(stem, r);
    lv_obj_t* cap = ckBox(n, 0, 0, 8, 8);
    lv_obj_set_size(cap, SMIN(8), SMIN(8));
    lv_obj_set_style_radius(cap, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    ckFill(cap, r);
    lv_obj_add_flag(n, LV_OBJ_FLAG_HIDDEN);
    return n;
}

// Puts the needle at nx (real px in the band); invalidates only what changed:
// the needle moves itself, and the ticks between the old and the new x change
// brightness (and the TRACK fill grows).
static void needleTo(Band* b, int32_t nx, bool full) {
    if (!b->box) return;
    nx = clampi(nx, b->x0 + 1, b->x1 - 1);
    if (b->nx == nx && !full) return;
    const int32_t old = b->nx;
    b->nx = nx;
    lv_obj_set_x(b->ndl, nx - SMIN(8) / 2);
    ckShow(b->ndl, true);
    if (full || old < 0) {
        lv_obj_invalidate(b->box);
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(b->box, &a);
    const int32_t m = SMIN(2) + 1;
    lv_area_t s;
    s.x1 = a.x1 + (old < nx ? old : nx) - m;
    s.x2 = a.x1 + (old < nx ? nx : old) + m;
    s.y1 = a.y1 + SY(12);
    s.y2 = a.y1 + SY(34);
    lv_obj_invalidate_area(b->box, &s);
}

static int32_t dayX(const Band* b, int min_of_day) {
    return b->x0 + (int32_t)((min_of_day * (b->x1 - b->x0) + 720) / 1440);
}

// ── band blocks ─────────────────────────────────────────────────────────────
static void bandBuild(int k, lv_obj_t* parent, int y, int h) {
    Band* b = &S.b[k];
    b->box = ckBox(parent, 0, y, 800, h);
    b->nx = -1;
    if (k == B_NIGHT) {
        b->pitch = SMIN(18);
        b->x0 = SX(400) - 12 * b->pitch;
        b->x1 = b->x0 + 24 * b->pitch;
        b->ndl = needleBuild(b->box, 32, CK_INK);
    } else {
        // Integer pitch (48 half-hours): 13 px on the 4", 16 on the 7" (not x1.28).
        // The scale ends on the right margin like the cover and the title.
        b->pitch = SX(624) / 48;
        b->x1 = SX(776);
        b->x0 = b->x1 - 48 * b->pitch;
        b->ndl = needleBuild(b->box, 34, k == B_DAY ? CK_SIGNAL : CK_PLAYFILL);
    }
    lv_obj_add_event_cb(b->box, bandDraw, LV_EVENT_DRAW_MAIN_END, (void*)(intptr_t)k);
}

static void bandMove(int k, int y) {
    lv_obj_set_y(S.b[k].box, SY(y));
    lv_obj_invalidate(S.b[k].box);
}

// Major step from {1, 2, 5, 10, 15, 30...} min so there are at most 6 labels;
// minor = 10 s for the 1-min step, otherwise a quarter of the major.
static void trackSteps(int32_t dur) {
    static const int16_t M[] = { 1, 2, 5, 10, 15, 30, 60, 120, 240, 480 };
    S.major = 0;
    for (size_t i = 0; i < sizeof(M) / sizeof(M[0]); i++) {
        if (dur / (M[i] * 60) + 1 <= 6) {
            S.major = M[i] * 60;
            S.minor = (M[i] == 1) ? 10 : M[i] * 15;
            break;
        }
    }
    if (!S.major) { S.major = (dur / 5 / 3600 + 1) * 3600; S.minor = S.major / 4; }
}

// ── data ────────────────────────────────────────────────────────────────────
static int nowMin(const ClockCtx* c) { return c->now ? c->now->tm_hour * 60 + c->now->tm_min : 0; }

// Daylight segment + "Sunset 16:40" (the next sun event). Needs the fetch's sun
// times; without them both are omitted and the column shows only "DAY".
static void sunSync(const ClockCtx* c) {
    const bool ok = c->rise_min >= 0 && c->set_min > c->rise_min;
    const int16_t r = ok ? (int16_t)c->rise_min : -1, s = ok ? (int16_t)c->set_min : -1;
    if (r != S.rise || s != S.set) {
        S.rise = r;
        S.set = s;
        lv_obj_invalidate(S.b[B_DAY].box);
    }
    if (!ok) { ckShow(S.day_val, false); return; }
    const int now = nowMin(c);
    const char* word;
    int at;
    if (now < c->rise_min)     { word = tr("Sunrise"); at = c->rise_min; }
    else if (now < c->set_min) { word = tr("Sunset"); at = c->set_min; }
    else { word = tr("Sunrise"); at = c->rise_next_min >= 0 ? c->rise_next_min : c->rise_min; }
    char hm[16], buf[32];
    ckFmtHM(at, hm, sizeof(hm));
    snprintf(buf, sizeof(buf), "%s %s", word, hm);
    ckSetText(S.day_val, buf);
    ckShow(S.day_val, true);
}

// The weather line's row: icon, condition, H/L, feels, laid out from the scale's
// left edge (the face's second left edge) on the row's centre line.
static void wxRow(void) {
    lv_obj_t* items[4] = { S.wx_icon, S.wx_cond, S.wx_hl, S.wx_feels };
    static const int16_t GAP[4] = { 0, 8, 24, 24 };
    int32_t x = S.b[B_DAY].x0;
    const int32_t cy = SY(26);
    bool first = true;
    for (int i = 0; i < 4; i++) {
        lv_obj_t* it = items[i];
        if (lv_obj_has_flag(it, LV_OBJ_FLAG_HIDDEN)) continue;
        lv_obj_update_layout(it);
        if (!first) x += SX(GAP[i]);
        first = false;
        lv_obj_set_pos(it, x, cy - lv_obj_get_height(it) / 2);
        x += lv_obj_get_width(it);
    }
}

static void wxSync(const ClockCtx* c, bool force) {
    if (!c->weather) return;
    int wmo = 0, temp = 0, feels = 0;
    ckWxNow(&wmo, &temp, &feels, nullptr, nullptr);
    char buf[32];
    ckFmtTemp(temp, buf, sizeof(buf));
    ckSetText(S.wx_temp, buf);
    bool ch = setText(S.wx_icon, ckWxGlyph(wmo, c->now ? c->now->tm_hour : 12));
    ch |= setText(S.wx_cond, ckWxCond(wmo));
    if (c->hilo) {
        snprintf(buf, sizeof(buf), "H %d\xC2\xB0  L %d\xC2\xB0", c->hi, c->lo);
        ch |= setText(S.wx_hl, buf);
    }
    ch |= showCh(S.wx_hl, c->hilo);
    char ft[12];
    ckFmtTemp(feels, ft, sizeof(ft));
    snprintf(buf, sizeof(buf), tr("Feels %s"), ft);
    ch |= setText(S.wx_feels, buf);
    if (ch || force) wxRow();
}

// Title/artist end at x664 and start 24 right of the time; at least 142 wide.
static void titleWidth(void) {
    int w = 0;
    ckTimeInk(&S.t_main, &w, nullptr);
    int tw = 664 - (24 + w + 24);
    if (tw < 142) tw = 142;
    if (tw == S.title_w) return;
    S.title_w = (int16_t)tw;
    lv_obj_set_width(S.title, SX(tw));
    lv_obj_set_x(S.title, SX(664 - tw));
    lv_obj_set_width(S.artist, SX(tw));
    lv_obj_set_x(S.artist, SX(664 - tw));
}

static void trackText(const ClockCtx* c) {
    const ClockNow* np = c->np;
    ckSetText(S.title, np->title);
    // Streams often carry no artist; the station/album line is the next best.
    ckSetText(S.artist, np->artist[0] ? np->artist : np->album);
}

static void trackSync(const ClockCtx* c, bool force) {
    if (!(c->player && c->np->timed)) return;
    const int32_t dur = c->np->dur, pos = c->np->pos;
    if (dur != S.dur) {
        S.dur = dur;
        trackSteps(dur);
        force = true;
    }
    char buf[16];
    ckFmtDur(pos, buf, sizeof(buf));
    ckSetText(S.trk_val, buf);
    Band* b = &S.b[B_TRACK];
    needleTo(b, b->x0 + (int32_t)((int64_t)pos * (b->x1 - b->x0) / (dur > 0 ? dur : 1)), force);
}

// ── layout (BUILD / MODE / a layout-key change only) ────────────────────────
static void layout(const ClockCtx* c) {
    const bool night = c->night;
    ckShow(S.photo, c->photo && !night);
    ckShow(S.day, !night);
    ckShow(S.night, night);
    if (night) {
        ckTimeSet(&S.t_night, c->now);
        ckTimePlace(&S.t_night, 400, 152, CK_TC);
        lv_obj_invalidate(S.b[B_NIGHT].box);
        return;
    }
    const bool pl = c->player, trk = pl && c->np->timed, wx = c->weather;
    CkTime* on = pl ? &S.t_main : &S.t_solo;
    ckTimeShow(pl ? &S.t_solo : &S.t_main, false);
    ckTimeShow(on, true);
    S.t_on = on;
    ckTimeSet(on, c->now);
    // Digit tops per combination (boards: full 48, combo-player 96, minimal 96,
    // combo-weather 56); the stream variants are centred the same way.
    int top;
    if (pl) top = trk ? (wx ? 48 : 96) : (wx ? 96 : 120);
    else    top = wx ? 56 : 96;
    ckTimePlace(on, 24, top, CK_TL);
    int ih = 0;
    ckTimeInk(on, nullptr, &ih);
    if (ih <= 0) ih = pl ? 112 : 180;
    int y = top + ih;
    textAt(S.date, CK_T12, 24, y + 16);
    y += 64;
    bandMove(B_DAY, y);
    y += 64;
    ckShow(S.b[B_TRACK].box, trk);
    if (trk) {
        bandMove(B_TRACK, y);
        y += 64;
    }
    ckShow(S.wx, wx);
    if (wx) lv_obj_set_y(S.wx, SY(y + 24));
    ckShow(S.player, pl);
    if (pl) {
        lv_obj_set_y(S.player, SY(top));
        titleWidth();
    }
}

// ── face API ────────────────────────────────────────────────────────────────
static void build(lv_obj_t* root) {
    memset(&S, 0, sizeof(S));
    S.root = root;
    S.rise = S.set = -1;
    S.key = 0xFF;

    // Photo scrims first (below everything): 64% ground, then +30% below y96-176
    // and +30% right of x360-448, all in the amber ground so the photo is graded
    // warm into the palette.
    S.photo = ckBox(root, 0, 0, 800, 480);
    ckScrimRect(S.photo, 0, 0, 800, 480, 64, CK_HEX_AMB_GROUND);
    ckScrimV(S.photo, 96, 176, 0, 30, CK_HEX_AMB_GROUND);
    ckScrimRect(S.photo, 0, 176, 800, 304, 30, CK_HEX_AMB_GROUND);
    ckScrimH(S.photo, 360, 448, 0, 30, CK_HEX_AMB_GROUND);
    ckScrimRect(S.photo, 448, 0, 360, 480, 30, CK_HEX_AMB_GROUND);
    lv_obj_add_flag(S.photo, LV_OBJ_FLAG_HIDDEN);

    // Day / photo.
    S.day = ckBox(root, 0, 0, 800, 480);
    static const CkTimeSpec SP_MAIN = { CK_N600_160, CK_N600_160, CK_TIME_RUN, 0, LV_TEXT_ALIGN_LEFT, 0, 0, 0, 0, 0,
                                        true };
    static const CkTimeSpec SP_SOLO = { CK_N600_256, CK_N600_256, CK_TIME_RUN, 0, LV_TEXT_ALIGN_LEFT, 0, 0, 0, 0, 0,
                                        true };
    ckTimeBuild(&S.t_main, S.day, &SP_MAIN, CK_INK, CK_INK, CK_INK);
    ckTimeBuild(&S.t_solo, S.day, &SP_SOLO, CK_INK, CK_INK, CK_INK);
    S.date = ckTextA(S.day, CK_T12, CK_INK2, 24, 176, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(S.date);

    // Player block; its box origin is the digit-top line, x 0.
    S.player = ckBox(S.day, 0, 48, 800, 96);
    ckCoverBuild(&S.cover, S.player, 680, 0, 96, 12);
    S.title = ckText(S.player, CK_T20, CK_INK, 664 - 142, -6, 142, LV_TEXT_ALIGN_RIGHT);
    S.artist = ckText(S.player, CK_T14, CK_INK2, 664 - 142, 26, 142, LV_TEXT_ALIGN_RIGHT);
    S.k_prev = ckKey(S.player, CK_KEY_PREV, CK_PLAY_COMPACT, 516, 52);
    S.k_play = ckKey(S.player, CK_KEY_PLAY, CK_PLAY_COMPACT, 568, 52);
    S.k_next = ckKey(S.player, CK_KEY_NEXT, CK_PLAY_COMPACT, 620, 52);
    ckBorder(S.k_play, CK_PLAYFILL, 2);     // the ring drops to secondary when paused
    lv_obj_add_flag(S.player, LV_OBJ_FLAG_HIDDEN);

    // DAY band.
    bandBuild(B_DAY, S.day, 224, 64);
    lv_obj_t* l = ckTextA(S.b[B_DAY].box, CK_T12, CK_INK3, 24, 12, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(l);
    ckSetCaps(l, tr("Day"));
    S.day_val = ckText(S.b[B_DAY].box, CK_T14, CK_INK2, 24, 34, 0, LV_TEXT_ALIGN_LEFT);
    lv_obj_add_flag(S.day_val, LV_OBJ_FLAG_HIDDEN);

    // TRACK band.
    bandBuild(B_TRACK, S.day, 288, 64);
    l = ckTextA(S.b[B_TRACK].box, CK_T12, CK_INK3, 24, 12, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(l);
    ckSetCaps(l, tr("Track"));
    S.trk_val = ckText(S.b[B_TRACK].box, CK_T14, CK_INK, 24, 34, 0, LV_TEXT_ALIGN_LEFT);
    lv_obj_add_flag(S.b[B_TRACK].box, LV_OBJ_FLAG_HIDDEN);

    // Weather line (box origin = the top of the 40 px row).
    S.wx = ckBox(S.day, 0, 376, 800, 40);
    S.wx_temp = ckText(S.wx, CK_T32, CK_INK, 24, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.wx_icon = ckIcon(S.wx, 24, CK_INK2, AU_IC_CLOUD);
    S.wx_cond = ckText(S.wx, CK_T14, CK_INK2, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.wx_hl = ckText(S.wx, CK_T14, CK_INK2, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.wx_feels = ckText(S.wx, CK_T14, CK_INK2, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    lv_obj_add_flag(S.wx, LV_OBJ_FLAG_HIDDEN);

    // Night: the time centred, the label-less 24 h band under it.
    S.night = ckBox(root, 0, 0, 800, 480);
    ckTimeBuild(&S.t_night, S.night, &SP_MAIN, CK_INK, CK_INK, CK_INK);
    bandBuild(B_NIGHT, S.night, 288, 40);
    lv_obj_add_flag(S.night, LV_OBJ_FLAG_HIDDEN);
}

static void update(const ClockCtx* c, uint32_t chg) {
    const bool timed = c->player && c->np->timed;
    const uint8_t key = (uint8_t)((c->night ? 1 : 0) | (c->photo ? 2 : 0) | (c->player ? 4 : 0) |
                                  (c->weather ? 8 : 0) | (timed ? 16 : 0) | (c->twelve_h ? 32 : 0));
    // A stream <-> timed track switch changes the layout without a MODE bit.
    const bool lay = (chg & (CK_CHG_BUILD | CK_CHG_MODE)) || key != S.key || !S.laid;

    if (chg & (CK_CHG_TRACK | CK_CHG_BUILD)) trackText(c);
    if (lay) {
        S.key = key;
        S.laid = true;
        layout(c);
    }
    if (chg & CK_CHG_MINUTE) {
        if (c->night) {
            ckTimeSet(&S.t_night, c->now);
        } else if (S.t_on && ckTimeSet(S.t_on, c->now) && S.t_on == &S.t_main) {
            titleWidth();
        }
    }
    if (chg & (CK_CHG_DATE | CK_CHG_BUILD)) {
        char buf[48];
        ckDateLong(c->now, buf, sizeof(buf));
        ckSetCaps(S.date, buf);
    }
    if (lay || (chg & (CK_CHG_MINUTE | CK_CHG_WEATHER))) {
        sunSync(c);
        const int m = nowMin(c);
        if (c->night) needleTo(&S.b[B_NIGHT], dayX(&S.b[B_NIGHT], m), false);
        else          needleTo(&S.b[B_DAY], dayX(&S.b[B_DAY], m), false);
        wxSync(c, lay);
    }
    if (chg & (CK_CHG_PLAY | CK_CHG_BUILD)) {
        ckKeySync(S.k_prev, CK_KEY_PREV, c->np);
        ckKeySync(S.k_play, CK_KEY_PLAY, c->np);
        ckKeySync(S.k_next, CK_KEY_NEXT, c->np);
        // The TRACK fill is painted in PLAYFILL: repaint the filled stretch.
        Band* b = &S.b[B_TRACK];
        if (!lay && timed && b->nx > b->x0) {
            lv_area_t a, s;
            lv_obj_get_coords(b->box, &a);
            s.x1 = a.x1 + b->x0;
            s.x2 = a.x1 + b->nx;
            s.y1 = a.y1 + SY(26);
            s.y2 = a.y1 + SY(32);
            lv_obj_invalidate_area(b->box, &s);
        }
    }
    if (lay || (chg & (CK_CHG_POS | CK_CHG_TRACK))) trackSync(c, lay);
    if (chg & (CK_CHG_COVER | CK_CHG_BUILD)) ckCoverSync(&S.cover, c->np);
}

static void destroy(void) { memset(&S, 0, sizeof(S)); }

// Settings sketch (Aura settings palette): the time over a tuner band with a needle.
static void thumb(lv_obj_t* box) {
    lv_obj_t* tm = auraLabel(box, &font_text_24, AU_TEXT, "10:42", 0);
    lv_obj_set_pos(tm, SX(12), SY(8));
    auraBox(box, 12, 52, 96, 2, AU_FILL_LINE, 0);
    for (int i = 0; i <= 8; i++) {
        const bool maj = (i % 4) == 0;
        auraBox(box, 12 + i * 12 - (i == 8 ? 1 : 0), maj ? 42 : 47, 1, maj ? 10 : 5, maj ? AU_FILL_TEXT2 : AU_FILL_LINE,
                0);
    }
    auraBox(box, 64, 38, 2, 16, AU_FILL_ACCENT, 0);
    auraBox(box, 62, 35, 6, 6, AU_FILL_ACCENT, 999);
}

extern const ClockFaceDef ck_face_tuner = { "tuner", "Tuner", TR_N("Warm hi-fi bands with a needle"), CK_THEME_AMBER,
                                            build, update, destroy, thumb };
