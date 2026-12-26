// src/aura/clock_face_orbit.cpp - Orbit: analogue hands inside a ring that is the track.
// Design: clockdesign/faces/orbit/ (full, photo, minimal, night, weather-only,
// player-only, night-playing), result.json faces[orbit].final.notes.
//
// The face
//   A 6 px ring with a 14 px "planet" riding it. Music with a known length: the
//   ring fill and the planet are the cover accent and go round once per track.
//   Otherwise (player off, nothing queued, a stream) the fill is ink 32% from 12
//   o'clock to the minute hand and the ink planet sits where the minute hand
//   points. Accent goes on exactly three things: ring fill, planet, play key.
//
// States (re-laid out only when the layout key changes, see layKey()):
//   full          dial (240,240) + right column: date rail, weather line, player
//   player only   the weather block goes, nothing else moves
//   weather only  temperature steps to 48, the bottom rail carries High / Low /
//                 Sunrise / Sunset pairs
//   minimal       dial slides to x400 (x only), "Tue 16 Dec" 20 px inside it
//   photo         40% scrim (+ a 0 -> 72% ramp x352-472 behind the column),
//                 no planet halo, no room label
//   night         r168 2 px ring, one 12 o'clock tick, short hands, date at y408;
//                 while a timed track plays the date gives way to a 2 px
//                 progress fill and the dial re-centres from y209 to y240
//
// Cadence: hands, echo and the hour-ring move on the minute. The track ring and
// planet move on POS, only when the integer angle changed (<= 1 Hz, sector-only
// invalidation by lv_arc, and a 14 px object move for the planet).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "clock_kit.h"
#include "i18n.h"

// ── geometry (DESIGN px, 800x480) ──────────────────────────────────────────
#define OB_R            208     // day ring centre-line radius
#define OB_RING_W       6
#define OB_HALF         224     // half side of the day dial box (ring + planet halo)
#define OB_TICK_OUT     190
#define OB_TICK_MINOR   176
#define OB_TICK_QUART   166
#define OB_HOUR_LEN     104
#define OB_MIN_LEN      160
#define OB_HOUR_W       10
#define OB_MIN_W        6
#define OB_HUB          16
#define OB_PIN          4
#define OB_PLANET       14
#define OB_HALO         20

#define OB_N_R          168     // night ring
#define OB_N_HALF       172
#define OB_N_TICK_IN    132
#define OB_N_TICK_OUT   152
#define OB_N_HOUR_LEN   88
#define OB_N_MIN_LEN    132
#define OB_N_HOUR_W     8
#define OB_N_MIN_W      4
#define OB_N_HUB        10

#define OB_COL_X        472     // right column
#define OB_COL_R        776
#define OB_PL_X0        456     // player box origin (the prev key's hit box starts at x456)

static struct {
    lv_obj_t* root;
    // photo scrims (first children of root)
    lv_obj_t* scr_all;
    lv_obj_t* scr_ramp;
    lv_obj_t* scr_flat;
    // day dial
    lv_obj_t* dial;
    lv_obj_t* ring;
    lv_obj_t* tick[12];
    lv_obj_t* halo;
    lv_obj_t* planet;
    lv_obj_t* hand_m;
    lv_obj_t* hand_h;
    lv_obj_t* hub;
    lv_obj_t* pin;
    lv_obj_t* mdate;        // minimal: "Tue 16 Dec"
    // night dial
    lv_obj_t* ndial;
    lv_obj_t* nring;
    lv_obj_t* ntick;
    lv_obj_t* nhand_m;
    lv_obj_t* nhand_h;
    lv_obj_t* nhub;
    lv_obj_t* ndate;
    // right column, top rail
    lv_obj_t* top;
    lv_obj_t* wday;
    lv_obj_t* date;
    lv_obj_t* echo;
    // weather line (with the player)
    lv_obj_t* wx;
    lv_obj_t* wx_icon;
    lv_obj_t* wx_temp;
    lv_obj_t* wx_cond;
    lv_obj_t* wx_hl;
    // weather solo (player off): hero line + bottom rail pairs
    lv_obj_t* ws;
    lv_obj_t* ws_icon;
    lv_obj_t* ws_temp;
    lv_obj_t* ws_cond;
    lv_obj_t* rail;
    lv_obj_t* rail_k[4];
    lv_obj_t* rail_v[4];
    // player, anchored to the bottom rail
    lv_obj_t* pl;
    lv_obj_t* room;
    lv_obj_t* title;
    lv_obj_t* artist;
    CkCover   cover;
    lv_obj_t* key[3];
    lv_obj_t* elapsed;
    // state
    int32_t half;           // real px half side of the day dial box
    int32_t nhalf;          // same, night
    int  lay;               // last layout key (-1 = none)
    bool ring_track;        // day ring shows the track (else the hour)
    bool night_ring;        // night ring shows the track (date hidden)
    int  ring_deg;          // last angles written (-1 = force)
    int  nring_deg;
    int  hand_key;          // (hour % 12) * 60 + min last drawn
    int  wx_hour;           // hour the weather glyph was picked for
} S;

// lv_line keeps the pointer: point arrays live here (ckLineSet rewrites them).
static lv_point_precise_t s_tick_pts[12][2];
static lv_point_precise_t s_hand_pts[2][2];
static lv_point_precise_t s_ntick_pts[2];
static lv_point_precise_t s_nhand_pts[2][2];
static lv_point_precise_t s_thumb_pts[2][2];

// ── helpers ────────────────────────────────────────────────────────────────
// SMIN as a float factor, so radii keep their sub-pixel precision.
static float kmin(void) { return (float)SMIN(1000) / 1000.0f; }

// Point at design radius r and CLOCK angle deg (0 = 12 o'clock, clockwise),
// real px, relative to a dial box whose centre is (half, half).
static void pol(int32_t half, float r, float deg, lv_point_precise_t* o) {
    const float a = deg * 3.14159265f / 180.0f;
    const float rr = r * kmin();
    o->x = (lv_value_precise_t)lroundf((float)half + rr * sinf(a));
    o->y = (lv_value_precise_t)lroundf((float)half - rr * cosf(a));
}

// Square dial container, real px half side, overflow visible.
static lv_obj_t* dialBox(lv_obj_t* parent, int32_t half) {
    lv_obj_t* b = ckBox(parent, 0, 0, 1, 1);
    lv_obj_set_size(b, 2 * half, 2 * half);
    return b;
}

// Centre a dial box on design (cx, cy).
static void dialPlace(lv_obj_t* b, int32_t half, int cx, int cy) {
    lv_obj_set_pos(b, SX(cx) - half, SY(cy) - half);
}

// Disc of design diameter d (SMIN), role fill, centred on the box centre.
static lv_obj_t* disc(lv_obj_t* parent, int d, CkRole r, int32_t half) {
    lv_obj_t* o = auraBox(parent, 0, 0, -1, -1, AU_FILL_NONE, 999);
    const int32_t px = SMIN(d);
    lv_obj_set_size(o, px, px);
    lv_obj_set_pos(o, half - px / 2, half - px / 2);
    ckFill(o, r);
    return o;
}

static void discTo(lv_obj_t* o, const lv_point_precise_t* c) {
    const int32_t w = lv_obj_get_width(o);
    lv_obj_set_pos(o, (int32_t)c->x - w / 2, (int32_t)c->y - w / 2);
}

static lv_obj_t* radial(lv_obj_t* parent, CkRole r, int w, lv_point_precise_t* pts, int32_t half,
                        float r0, float r1, float deg) {
    lv_obj_t* l = ckLine(parent, r, w, true);
    pol(half, r0, deg, &pts[0]);
    pol(half, r1, deg, &pts[1]);
    ckLineSet(l, pts, 2);
    return l;
}

static void handSet(lv_obj_t* l, lv_point_precise_t* pts, int32_t half, float len, float deg) {
    pts[0].x = (lv_value_precise_t)half;
    pts[0].y = (lv_value_precise_t)half;
    pol(half, len, deg, &pts[1]);
    ckLineSet(l, pts, 2);
}

// Ring arc inside a dial box: full-circle track, indicator from 12 o'clock.
static lv_obj_t* ringArc(lv_obj_t* parent, int32_t half, int r, int w, CkRole track, CkRole ind) {
    lv_obj_t* a = ckArc(parent, 0, 0, r, w, track, ind, true);
    const int32_t sz = lv_obj_get_style_width(a, LV_PART_MAIN);
    lv_obj_set_pos(a, half - sz / 2, half - sz / 2);
    lv_arc_set_rotation(a, 270);
    ckArcSpan(a, 0, 360, 0, 0);
    return a;
}

// Label that follows `lead` on its baseline, `gap` design px after it, and is
// cut with an ellipsis at `right` (real px, in the shared parent).
static void followBaseline(lv_obj_t* lead, lv_obj_t* l, int gap, int32_t right) {
    lv_obj_update_layout(lead);
    const lv_font_t* fa = lv_obj_get_style_text_font(lead, LV_PART_MAIN);
    const lv_font_t* fb = lv_obj_get_style_text_font(l, LV_PART_MAIN);
    const int32_t base = lv_obj_get_y(lead) + fa->line_height - fa->base_line;
    const int32_t x = lv_obj_get_x(lead) + lv_obj_get_width(lead) + SX(gap);
    lv_point_t sz;
    lv_text_get_size(&sz, lv_label_get_text(l), fb, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t w = sz.x + 1;
    if (x + w > right) w = right - x;
    if (w < 0) w = 0;
    lv_obj_set_size(l, w, fb->line_height);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, x, base - (fb->line_height - fb->base_line));
}

static int trackDeg(const ClockNow* np) {
    if (!np || np->dur <= 0) return 0;
    int p = np->pos;
    if (p < 0) p = 0;
    if (p > np->dur) p = np->dur;
    return (int)((int64_t)p * 360 / np->dur);
}

// ── build ──────────────────────────────────────────────────────────────────
static void buildDay(lv_obj_t* root) {
    S.half = SMIN(OB_HALF);
    const int32_t h = S.half;
    S.dial = dialBox(root, h);
    dialPlace(S.dial, h, 240, 240);
    S.ring = ringArc(S.dial, h, OB_R, OB_RING_W, CK_LINE, CK_ACCENT);
    for (int i = 0; i < 12; i++) {
        const bool q = (i % 3) == 0;
        S.tick[i] = radial(S.dial, q ? CK_INK : CK_TICK, q ? 3 : 2, s_tick_pts[i], h,
                           q ? OB_TICK_QUART : OB_TICK_MINOR, OB_TICK_OUT, i * 30.0f);
    }
    S.halo = disc(S.dial, OB_HALO, CK_ON_ACCENT, h);     // 3 px ground gap round the planet
    S.planet = disc(S.dial, OB_PLANET, CK_ACCENT, h);
    S.hand_m = ckLine(S.dial, CK_INK, OB_MIN_W, true);
    S.hand_h = ckLine(S.dial, CK_INK, OB_HOUR_W, true);
    S.hub = disc(S.dial, OB_HUB, CK_INK, h);
    S.pin = disc(S.dial, OB_PIN, CK_ON_ACCENT, h);
    S.mdate = ckText(root, CK_T20, CK_INK2, 300, 296, 200, LV_TEXT_ALIGN_CENTER);
}

static void buildNight(lv_obj_t* root) {
    S.nhalf = SMIN(OB_N_HALF);
    const int32_t h = S.nhalf;
    S.ndial = dialBox(root, h);
    dialPlace(S.ndial, h, 400, 209);
    S.nring = ringArc(S.ndial, h, OB_N_R, 2, CK_LINE, CK_ACCENT);
    S.ntick = radial(S.ndial, CK_TICK, 2, s_ntick_pts, h, OB_N_TICK_IN, OB_N_TICK_OUT, 0.0f);
    S.nhand_m = ckLine(S.ndial, CK_INK, OB_N_MIN_W, true);
    S.nhand_h = ckLine(S.ndial, CK_INK, OB_N_HOUR_W, true);
    S.nhub = disc(S.ndial, OB_N_HUB, CK_INK, h);
    S.ndate = ckTextA(root, CK_T24, CK_INK2, 200, 408, 400, LV_TEXT_ALIGN_CENTER);
    lv_obj_add_flag(S.ndial, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.ndate, LV_OBJ_FLAG_HIDDEN);
}

static void buildColumn(lv_obj_t* root) {
    // Top rail: TUESDAY / 16 December ... 10:42
    S.top = ckBox(root, OB_COL_X, 24, OB_COL_R - OB_COL_X, 56);
    S.wday = ckTextA(S.top, CK_T12, CK_INK3, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(S.wday);
    S.date = ckTextA(S.top, CK_T24, CK_INK, 0, 24, 200, LV_TEXT_ALIGN_LEFT);
    S.echo = ckTextA(S.top, CK_T24, CK_INK2, 208, 24, 96, LV_TEXT_ALIGN_RIGHT);

    // Weather line: 32 icon at (472,108), 32 temp at x512/y104, 14 condition on
    // its baseline, "H 9°  L 3°" label at y152.
    S.wx = ckBox(root, OB_COL_X, 104, OB_COL_R - OB_COL_X, 64);
    S.wx_icon = ckIcon(S.wx, 32, CK_INK, AU_IC_CLOUD);
    ckPlace(S.wx_icon, 0, 20, CK_ML);
    S.wx_temp = ckText(S.wx, CK_T32, CK_INK, 40, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.wx_cond = ckText(S.wx, CK_T14, CK_INK2, 120, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.wx_hl = ckTextA(S.wx, CK_T12, CK_INK3, 0, 48, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(S.wx_hl);

    // Weather solo: 32 icon at (472,116), 48 temp at x516/y104, 16 condition.
    S.ws = ckBox(root, OB_COL_X, 104, OB_COL_R - OB_COL_X, 56);
    S.ws_icon = ckIcon(S.ws, 32, CK_INK, AU_IC_CLOUD);
    ckPlace(S.ws_icon, 0, 28, CK_ML);
    S.ws_temp = ckText(S.ws, CK_T48, CK_INK, 44, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.ws_cond = ckText(S.ws, CK_T16, CK_INK2, 140, 0, 0, LV_TEXT_ALIGN_LEFT);
    // Bottom rail: 12 label at y400, 20 value at y420.
    S.rail = ckBox(root, OB_COL_X, 400, OB_COL_R - OB_COL_X, 48);
    static const char* const K[4] = { TR_N("High"), TR_N("Low"), TR_N("Sunrise"), TR_N("Sunset") };
    for (int i = 0; i < 4; i++) {
        S.rail_k[i] = ckTextA(S.rail, CK_T12, CK_INK3, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
        ckCaps(S.rail_k[i]);
        ckSetCaps(S.rail_k[i], tr(K[i]));
        S.rail_v[i] = ckText(S.rail, CK_T20, CK_INK2, 0, 20, 0, LV_TEXT_ALIGN_LEFT);
    }

    // Player, bottom-anchored: room y292, title y316, artist y348, cover 76 r12
    // at (700,292), transport row y392, elapsed right-aligned at y412.
    const int x0 = OB_PL_X0, y0 = 292;
    S.pl = ckBox(root, x0, y0, OB_COL_R - x0, 156);
    S.room = ckText(S.pl, CK_T12, CK_INK3, OB_COL_X - x0, 0, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(S.room);
    S.title = ckText(S.pl, CK_T20, CK_INK, OB_COL_X - x0, 316 - y0, 212, LV_TEXT_ALIGN_LEFT);
    S.artist = ckText(S.pl, CK_T14, CK_INK2, OB_COL_X - x0, 348 - y0, 212, LV_TEXT_ALIGN_LEFT);
    ckCoverBuild(&S.cover, S.pl, 700 - x0, 0, 76, 12);
    S.key[0] = ckKey(S.pl, CK_KEY_PREV, CK_PLAY_PRIMARY, 456 - x0, 398 - y0);
    S.key[1] = ckKey(S.pl, CK_KEY_PLAY, CK_PLAY_PRIMARY, 508 - x0, 392 - y0);
    S.key[2] = ckKey(S.pl, CK_KEY_NEXT, CK_PLAY_PRIMARY, 572 - x0, 398 - y0);
    S.elapsed = ckTextA(S.pl, CK_T12, CK_INK3, OB_COL_R - 160 - x0, 412 - y0, 160, LV_TEXT_ALIGN_RIGHT);
    ckCaps(S.elapsed);

    lv_obj_add_flag(S.top, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.wx, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.ws, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.rail, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.pl, LV_OBJ_FLAG_HIDDEN);
}

static void build(lv_obj_t* root) {
    memset(&S, 0, sizeof(S));
    S.root = root;
    // Photo scrims first, under everything: 40% all over; behind the column a
    // 120 px ramp 0 -> 72% (x352-472) held flat to the right edge.
    S.scr_all = ckScrimRect(root, 0, 0, UI_DESIGN_W, UI_DESIGN_H, 40, CK_HEX_BLACK);
    S.scr_ramp = ckScrimH(root, 352, OB_COL_X, 0, 72, CK_HEX_BLACK);
    S.scr_flat = ckScrimRect(root, OB_COL_X, 0, UI_DESIGN_W - OB_COL_X, UI_DESIGN_H, 72, CK_HEX_BLACK);
    // Butt the flat hold exactly against the ramp's last pixel: SX(352) + SX(120)
    // can fall one short of SX(472) on the 7", which leaves a bright 1 px seam.
    const int32_t seam = lv_obj_get_style_x(S.scr_ramp, LV_PART_MAIN) + lv_obj_get_style_width(S.scr_ramp, LV_PART_MAIN);
    lv_obj_set_x(S.scr_flat, seam);
    lv_obj_set_width(S.scr_flat, SX(UI_DESIGN_W) - seam);
    lv_obj_add_flag(S.scr_all, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.scr_ramp, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.scr_flat, LV_OBJ_FLAG_HIDDEN);
    buildDay(root);
    buildNight(root);
    buildColumn(root);
    S.lay = -1;
    S.ring_deg = S.nring_deg = -1;
    S.hand_key = -1;
    S.wx_hour = -1;
}

// ── update pieces ──────────────────────────────────────────────────────────
static int layKey(const ClockCtx* c) {
    const bool timed = c->player && c->np->timed;
    const bool nring = c->night && timed && c->np->playing;
    return (c->night ? 1 : 0) | (c->photo ? 2 : 0) | (c->player ? 4 : 0) | (c->weather ? 8 : 0) |
           (timed ? 16 : 0) | (nring ? 32 : 0);
}

static void layout(const ClockCtx* c) {
    const bool night = c->night;
    const bool col = !night && (c->player || c->weather);
    S.ring_track = c->player && c->np->timed;
    S.night_ring = night && S.ring_track && c->np->playing;

    ckShow(S.scr_all, c->photo);
    ckShow(S.scr_ramp, c->photo && col);
    ckShow(S.scr_flat, c->photo && col);

    // Day dial: x240 beside the column, x400 alone (x axis only).
    ckShow(S.dial, !night);
    if (!night) dialPlace(S.dial, S.half, col ? 240 : 400, 240);
    ckShow(S.halo, !c->photo);
    ckArcR(S.ring, S.ring_track ? CK_ACCENT : CK_TICK, LV_PART_INDICATOR);
    ckFill(S.planet, S.ring_track ? CK_ACCENT : CK_INK);
    ckShow(S.mdate, !night && !col);

    ckShow(S.top, col);
    ckShow(S.wx, col && c->weather && c->player);
    ckShow(S.ws, col && c->weather && !c->player);
    ckShow(S.rail, col && c->weather && !c->player);
    ckShow(S.pl, col && c->player);
    ckShow(S.room, !c->photo);              // photo drops the room (sacrifice order)
    ckShow(S.elapsed, S.ring_track);

    // Night: the date, or (a timed track playing) the progress ring re-centred.
    ckShow(S.ndial, night);
    ckShow(S.ndate, night && !S.night_ring);
    if (night) dialPlace(S.ndial, S.nhalf, 400, S.night_ring ? 240 : 209);

    S.ring_deg = S.nring_deg = -1;
}

static void handsSync(const struct tm* t) {
    const int key = (t->tm_hour % 12) * 60 + t->tm_min;
    if (key == S.hand_key) return;
    S.hand_key = key;
    const float hdeg = key * 0.5f, mdeg = t->tm_min * 6.0f;
    handSet(S.hand_h, s_hand_pts[0], S.half, OB_HOUR_LEN, hdeg);
    handSet(S.hand_m, s_hand_pts[1], S.half, OB_MIN_LEN, mdeg);
    handSet(S.nhand_h, s_nhand_pts[0], S.nhalf, OB_N_HOUR_LEN, hdeg);
    handSet(S.nhand_m, s_nhand_pts[1], S.nhalf, OB_N_MIN_LEN, mdeg);
}

static void ringSync(const ClockCtx* c) {
    const int deg = S.ring_track ? trackDeg(c->np) : c->now->tm_min * 6;
    if (deg != S.ring_deg) {
        S.ring_deg = deg;
        ckArcSpan(S.ring, 0, 360, 0, deg);
        lv_point_precise_t p;
        pol(S.half, OB_R, (float)deg, &p);
        discTo(S.halo, &p);
        discTo(S.planet, &p);
    }
    const int nd = S.night_ring ? trackDeg(c->np) : 0;
    if (nd != S.nring_deg) {
        S.nring_deg = nd;
        ckArcSpan(S.nring, 0, 360, 0, nd);
    }
}

static void echoSync(const ClockCtx* c) {
    char b[8];
    const int h = c->now->tm_hour, m = c->now->tm_min;
    // 12 h drops AM/PM: the dial already tells morning from evening.
    if (c->twelve_h) snprintf(b, sizeof(b), "%d:%02d", (h % 12) ? h % 12 : 12, m);
    else             snprintf(b, sizeof(b), "%02d:%02d", h, m);
    ckSetText(S.echo, b);
}

static void dateSync(const ClockCtx* c) {
    char b[48];
    ckWeekday(c->now, b, sizeof(b));
    ckSetCaps(S.wday, b);
    ckDayMonth(c->now, b, sizeof(b));
    ckSetText(S.date, b);
    ckDateShort(c->now, b, sizeof(b));
    ckSetText(S.mdate, b);
    ckSetText(S.ndate, b);
}

static void trackSync(const ClockCtx* c) {
    ckSetCaps(S.room, c->np->room);
    ckSetText(S.title, c->np->title);
    ckSetText(S.artist, c->np->artist);
}

static void elapsedSync(const ClockCtx* c) {
    if (!c->np->timed) return;
    char a[16], d[16], b[40];
    ckFmtDur(c->np->pos, a, sizeof(a));
    ckFmtDur(c->np->dur, d, sizeof(d));
    snprintf(b, sizeof(b), "%s / %s", a, d);
    ckSetText(S.elapsed, b);
}

static void wxSync(const ClockCtx* c) {
    S.wx_hour = c->now->tm_hour;
    if (!c->weather) return;
    int wmo = 0, temp = 0;
    if (!ckWxNow(&wmo, &temp, nullptr, nullptr, nullptr)) return;
    char b[32];
    const char* g = ckWxGlyph(wmo, c->now->tm_hour);
    ckFmtTemp(temp, b, sizeof(b));
    const char* cond = ckWxCond(wmo);

    // Line (with the player)
    ckSetText(S.wx_icon, g);
    ckSetText(S.wx_temp, b);
    ckSetText(S.wx_cond, cond);
    followBaseline(S.wx_temp, S.wx_cond, 12, SX(OB_COL_R - OB_COL_X));
    if (c->hilo) {
        char hl[40];
        snprintf(hl, sizeof(hl), "H %d\xC2\xB0   L %d\xC2\xB0", c->hi, c->lo);
        ckSetText(S.wx_hl, hl);
    }
    ckShow(S.wx_hl, c->hilo);

    // Solo (player off)
    ckSetText(S.ws_icon, g);
    ckSetText(S.ws_temp, b);
    ckSetText(S.ws_cond, cond);
    followBaseline(S.ws_temp, S.ws_cond, 12, SX(OB_COL_R - OB_COL_X));
    // Rail pairs: High / Low (pitch 64), Sunrise / Sunset (pitch 96); a missing
    // pair closes up from the left.
    bool have[4] = { c->hilo, c->hilo, c->rise_min >= 0, c->set_min >= 0 };
    int x = 0;
    for (int i = 0; i < 4; i++) {
        ckShow(S.rail_k[i], have[i]);
        ckShow(S.rail_v[i], have[i]);
        if (!have[i]) continue;
        if (i < 2) {
            ckFmtTemp(i == 0 ? c->hi : c->lo, b, sizeof(b));
        } else {
            // Sun times without AM/PM: sunrise and sunset need no suffix, and
            // "4:12 PM" would not fit the 80 px left of the column edge.
            const int m = (i == 2) ? c->rise_min : c->set_min;
            const int hh = m / 60;
            if (c->twelve_h) snprintf(b, sizeof(b), "%d:%02d", (hh % 12) ? hh % 12 : 12, m % 60);
            else             snprintf(b, sizeof(b), "%02d:%02d", hh, m % 60);
        }
        ckSetText(S.rail_v[i], b);
        lv_obj_set_x(S.rail_k[i], SX(x));
        lv_obj_set_x(S.rail_v[i], SX(x));
        x += (i < 2) ? 64 : 96;
    }
}

static void update(const ClockCtx* c, uint32_t chg) {
    if (!S.root || !c || !c->now) return;
    if (chg & CK_CHG_BUILD) {
        S.hand_key = -1;
        S.wx_hour = -1;
    }
    const int key = layKey(c);
    const bool relayout = (chg & (CK_CHG_BUILD | CK_CHG_MODE)) || key != S.lay;
    if (relayout) {
        S.lay = key;
        layout(c);
    }
    if (chg & (CK_CHG_MINUTE | CK_CHG_BUILD)) {
        handsSync(c->now);
        echoSync(c);
    }
    if (chg & (CK_CHG_DATE | CK_CHG_BUILD)) dateSync(c);
    if (chg & (CK_CHG_TRACK | CK_CHG_BUILD)) trackSync(c);
    if (chg & (CK_CHG_PLAY | CK_CHG_BUILD)) {
        for (int k = 0; k < 3; k++) ckKeySync(S.key[k], (CkKey)k, c->np);
    }
    if (chg & (CK_CHG_COVER | CK_CHG_BUILD)) ckCoverSync(&S.cover, c->np);
    if (relayout || (chg & (CK_CHG_POS | CK_CHG_TRACK))) elapsedSync(c);
    if (relayout || (chg & (CK_CHG_POS | CK_CHG_MINUTE))) ringSync(c);
    if (relayout || (chg & CK_CHG_WEATHER) || c->now->tm_hour != S.wx_hour) wxSync(c);
}

static void destroy(void) {
    memset(&S, 0, sizeof(S));
}

// ── Settings thumbnail (120x72, Aura settings palette) ─────────────────────
// A ring with an accent arc and planet, two hands, and a hint of the column.
static void thumb(lv_obj_t* box) {
    const int32_t r = SMIN(28), w = SMIN(3) > 1 ? SMIN(3) : 2;
    const int32_t cx = SX(38), cy = SY(36);
    lv_obj_t* a = lv_arc_create(box);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, 2 * r, 2 * r);
    lv_obj_set_pos(a, cx - r, cy - r);
    lv_obj_set_style_arc_width(a, w, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, w, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, lv_color_hex(aura_pal.line), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, lv_color_hex(aura_pal.accent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_angles(a, 0, 200);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    // Planet at the head (200 deg clockwise from 12).
    const float rr = (float)(r - w / 2);
    const float pa = 200.0f * 3.14159265f / 180.0f;
    lv_obj_t* p = auraBox(box, 0, 0, -1, -1, AU_FILL_ACCENT, 999);
    const int32_t pd = SMIN(7);
    lv_obj_set_size(p, pd, pd);
    lv_obj_set_pos(p, cx + (int32_t)lroundf(rr * sinf(pa)) - pd / 2, cy - (int32_t)lroundf(rr * cosf(pa)) - pd / 2);
    // Hands at 10:42.
    const float hl[2] = { 12.0f, 19.0f }, hd[2] = { 321.0f, 252.0f };
    const int hw[2] = { 3, 2 };
    for (int i = 0; i < 2; i++) {
        const float ang = hd[i] * 3.14159265f / 180.0f, len = hl[i] * kmin();
        s_thumb_pts[i][0].x = (lv_value_precise_t)cx;
        s_thumb_pts[i][0].y = (lv_value_precise_t)cy;
        s_thumb_pts[i][1].x = (lv_value_precise_t)lroundf(cx + len * sinf(ang));
        s_thumb_pts[i][1].y = (lv_value_precise_t)lroundf(cy - len * cosf(ang));
        lv_obj_t* l = lv_line_create(box);
        lv_obj_remove_style_all(l);
        lv_obj_set_size(l, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_line_width(l, SMIN(hw[i]), LV_PART_MAIN);
        lv_obj_set_style_line_rounded(l, true, LV_PART_MAIN);
        lv_obj_set_style_line_color(l, lv_color_hex(aura_pal.text), LV_PART_MAIN);
        lv_obj_set_style_line_opa(l, LV_OPA_COVER, LV_PART_MAIN);
        lv_line_set_points(l, s_thumb_pts[i], 2);
    }
    // The column: date bar, a weather bar, the play disc.
    auraBox(box, 78, 18, 30, 5, AU_FILL_TEXT2, 2);
    auraBox(box, 78, 28, 20, 3, AU_FILL_LINE, 1);
    auraBox(box, 78, 46, 10, 10, AU_FILL_ACCENT, 999);
    auraBox(box, 92, 49, 16, 3, AU_FILL_LINE, 1);
}

extern const ClockFaceDef ck_face_orbit = { "orbit", "Orbit", TR_N("Hands inside a ring that is the track"),
                                            CK_THEME_DAY, build, update, destroy, thumb };
