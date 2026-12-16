// src/aura/clock_face_aura.cpp - Aura: the music colours the room.
// Design: clockdesign/faces/aura/ (full, photo, minimal, night, variant-12h-paused),
// result.json faces[aura].final.notes (the spec; it wins over the first idea).
//
// Heavy hour (Montserrat 800 @ 200), light colon + minutes (300 @ 200), the
// digits' ink at y144-284 in EVERY state, so a state change moves the time on x
// only. With a cover playing (or paused) the whole day ground takes a flat 12 %
// tint of the cover accent - opaque, so it cannot band on the RGB565 panel.
//
// States (all built once, MODE only shows/hides and moves along x):
//   FULL    player on: date top-left, weather line top-right, time left at x24,
//           progress y376, cover + title/artist + transport in the bottom rail.
//   player off (weather on or off): time centred on x400, the date hangs under
//           it from the group's left edge; the weather line stays top-right.
//   PHOTO   the same layout over the photo with the scrims from the notes; the
//           bottom scrim is tinted with 20 % of the accent (per cover).
//   NIGHT   time centred, 24 px date at 60 % 32 below the digits, nothing else.
//
// Accent uses: ground tint, progress fill, play button (CK_PLAYFILL). The colon
// is ink in every state.
#include <string.h>
#include "clock_kit.h"

// Design geometry (800x480 artboard px).
#define AU_TIME_TOP    144   // digits' ink top, every state
#define AU_TIME_LEFT   24    // FULL / PHOTO with the player
#define AU_TIME_CX     400   // centred states
#define AU_COLON_CELL  56
#define AU_DIGIT_CELL  132
#define AU_AMPM_GAP    12    // AM/PM label box, right of the minute cells
#define AU_RAIL_Y      40    // top rail centre line (y24-56)

static struct {
    lv_obj_t* root;
    // photo scrims (first children of root: below everything)
    lv_obj_t* photo;
    lv_obj_t* scr_top;      // solid 60 %, y0-64
    lv_obj_t* scr_top_r;    // 60 -> 0 %, y64-128
    lv_obj_t* scr_bot_r;    // 0 -> 72 % (accent-tinted), y272-384
    lv_obj_t* scr_bot;      // flat 72 % (accent-tinted), y384-480
    uint32_t  scr_rgb;
    bool      scr_low;      // bottom ramp raised (player off: the date sits under the time)
    // day
    lv_obj_t* day;
    lv_obj_t* date_top;     // top rail (player on)
    lv_obj_t* date_mid;     // under the time (player off)
    CkWx      wx;
    lv_obj_t* pl;           // player block
    CkBar     bar;
    CkCover   cover;
    lv_obj_t* title;
    lv_obj_t* artist;
    lv_obj_t* k_prev;
    lv_obj_t* k_play;
    lv_obj_t* k_next;
    // night
    lv_obj_t* night;
    lv_obj_t* date_night;
    // the time (shared by every state)
    CkTime    t;
    bool      centred;      // the time group is centred on x400 (else left at x24)
    int32_t   gx, gy;       // last real-px position of the time box
} S;

// ── helpers ─────────────────────────────────────────────────────────────────
// Pen advance of `s` in `f` (real px).
static int32_t numAdvance(const lv_font_t* f, const char* s) {
    int32_t pen = 0;
    for (size_t i = 0; s && s[i]; i++) pen += lv_font_get_glyph_width(f, (uint8_t)s[i], (uint8_t)s[i + 1]);
    return pen;
}

static void setX(lv_obj_t* o, int32_t x) {
    if (o && lv_obj_get_x(o) != x) lv_obj_set_x(o, x);
}

// Places the time group. The kit's own placement measures the AM/PM slot from
// the minutes' INK, so in 12 h the slot (and a centred group) would move a few
// px whenever the last minute digit changes. Here the slot sits 12 right of the
// minute CELLS and the centred width is hours + 56 + 264 (+ 12 + AM/PM), which
// only changes when the hour does. Runs after every ckTimeSet() that changed
// text, and on MODE.
static void placeTime(void) {
    if (!S.t.box || !S.t.ready) return;
    int ofs = 0;
    ckNumInk(CK_N800_200, S.t.t_hh, &ofs, nullptr, nullptr, nullptr);
    // Box (0,0) is the hours' ink left; the cells start at the hours' advance.
    const int32_t cells_end = numAdvance(CK_N800_200, S.t.t_hh) - ofs + SMIN(AU_COLON_CELL) + 2 * SMIN(AU_DIGIT_CELL);
    int32_t gw = cells_end;
    if (S.t.ampm && S.t.t_ap[0]) {
        const int32_t ax = cells_end + SMIN(AU_AMPM_GAP);
        setX(S.t.ampm, ax);
        lv_point_t p;
        lv_text_get_size(&p, S.t.t_ap, &font_text_24, SMIN(2), 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        gw = ax + p.x;
    }
    const int32_t x = S.centred ? SX(AU_TIME_CX) - gw / 2 : SX(AU_TIME_LEFT);
    const int32_t y = SY(AU_TIME_TOP);
    if (x != S.gx || y != S.gy) {
        lv_obj_set_pos(S.t.box, x, y);
        S.gx = x;
        S.gy = y;
    }
    // MINIMAL / NIGHT: the date hangs from the group's left edge.
    setX(S.date_mid, x);
    setX(S.date_night, x);
}

// Ground tint and photo bottom-scrim tint: from the cover accent, plain when
// nothing with a cover is loaded (the accent then equals ink).
static void applyTints(const ClockCtx* c) {
    const bool cover = c->player && c->accent != CK_HEX_INK;
    ckRootTint(S.root, cover ? ckMix(CK_HEX_GROUND, c->accent, 12) : 0);
    const uint32_t srgb = cover ? ckMix(CK_HEX_BLACK, c->accent, 20) : CK_HEX_BLACK;
    if (srgb != S.scr_rgb) {
        S.scr_rgb = srgb;
        ckScrimTint(S.scr_bot_r, srgb);
        ckScrimTint(S.scr_bot, srgb);
    }
}

// Player off over a photo: the date drops under the time (y308-336), so the
// bottom ramp starts 32 higher to keep that small text on >= 65 % darkening.
static void photoScrims(const ClockCtx* c) {
    ckShow(S.scr_top, c->player || c->weather);
    ckShow(S.scr_top_r, c->player || c->weather);
    const bool low = !c->player;
    if (low == S.scr_low) return;
    S.scr_low = low;
    const int ry = low ? 240 : 272;     // ramp top; 112 tall in both
    const int fy = ry + 112;            // flat 72 % from here to the bottom
    lv_obj_set_y(S.scr_bot_r, SY(ry));
    lv_obj_set_pos(S.scr_bot, 0, SY(fy));
    lv_obj_set_height(S.scr_bot, SY(UI_DESIGN_H) - SY(fy));
}

static void layout(const ClockCtx* c) {
    const bool night = c->night;
    ckShow(S.photo, c->photo);
    ckShow(S.day, !night);
    ckShow(S.night, night);
    if (c->photo) photoScrims(c);
    if (!night) {
        ckShow(S.date_top, c->player);
        ckShow(S.date_mid, !c->player);
        ckShow(S.pl, c->player);
    }
    S.centred = night || !c->player;
    placeTime();
}

static void syncTrack(const ClockCtx* c) {
    const ClockNow* np = c->np;
    ckSetText(S.title, np->title);
    // Artist; an album-only stream line falls back to the album.
    ckSetText(S.artist, np->artist[0] ? np->artist : np->album);
}

static void syncBar(const ClockCtx* c) {
    const bool on = c->player && c->np->timed;
    ckShow(S.bar.track, on);
    if (on) ckBarSet(&S.bar, c->np->pos, c->np->dur);
}

static void syncDate(const ClockCtx* c) {
    char buf[48];
    ckDateLong(c->now, buf, sizeof(buf));
    ckSetText(S.date_top, buf);
    ckSetText(S.date_mid, buf);
    ckSetText(S.date_night, buf);
}

// ── face API ────────────────────────────────────────────────────────────────
static void build(lv_obj_t* root) {
    memset(&S, 0, sizeof(S));
    S.root = root;
    S.gx = S.gy = INT32_MIN;
    S.scr_rgb = CK_HEX_BLACK;

    // Photo scrims first, so they sit under everything (shown only over a photo).
    S.photo = ckBox(root, 0, 0, UI_DESIGN_W, UI_DESIGN_H);
    ckScrimRect(S.photo, 0, 0, UI_DESIGN_W, UI_DESIGN_H, 40, CK_HEX_BLACK);   // global
    S.scr_top = ckScrimRect(S.photo, 0, 0, UI_DESIGN_W, 64, 60, CK_HEX_BLACK);
    S.scr_top_r = ckScrimV(S.photo, 64, 128, 60, 0, CK_HEX_BLACK);
    S.scr_bot_r = ckScrimV(S.photo, 272, 384, 0, 72, CK_HEX_BLACK);
    S.scr_bot = ckScrimRect(S.photo, 0, 384, UI_DESIGN_W, 96, 72, CK_HEX_BLACK);
    lv_obj_add_flag(S.photo, LV_OBJ_FLAG_HIDDEN);

    // ── day ──
    S.day = ckBox(root, 0, 0, UI_DESIGN_W, UI_DESIGN_H);
    S.date_top = ckText(S.day, CK_T20, CK_INK2, 24, 26, 360, LV_TEXT_ALIGN_LEFT);
    S.date_mid = ckText(S.day, CK_T20, CK_INK2, 24, 308, 480, LV_TEXT_ALIGN_LEFT);
    lv_obj_add_flag(S.date_mid, LV_OBJ_FLAG_HIDDEN);

    // Weather line, right-aligned to x776 on the top rail: 24 icon (secondary),
    // "7°" 16 ink, "Partly cloudy" 16 secondary, "H 9°  L 3°" 14 secondary 16 after.
    static const CkWxSpec wx = { 24, CK_T16, CK_T16, CK_INK, CK_INK2, 8, 200, 1, true };
    ckWxBuild(&S.wx, S.day, &wx);
    if (S.wx.hl) lv_obj_set_style_margin_left(S.wx.hl, SX(8), LV_PART_MAIN);   // 8 gap + 8 = 16
    ckWxPlace(&S.wx, 776, AU_RAIL_Y, CK_MR);

    // Player block: progress over the bottom rail, cover, text, transport.
    S.pl = ckBox(S.day, 0, 0, UI_DESIGN_W, UI_DESIGN_H);
    ckBarBuild(&S.bar, S.pl, 24, 376, 752, 4, CK_BAR_H, CK_TRACK, CK_PLAYFILL);
    lv_obj_add_flag(S.bar.track, LV_OBJ_FLAG_HIDDEN);
    ckCoverBuild(&S.cover, S.pl, 24, 392, 64, 12);
    S.title = ckText(S.pl, CK_T20, CK_INK, 104, 398, 480, LV_TEXT_ALIGN_LEFT);
    S.artist = ckText(S.pl, CK_T14, CK_INK2, 104, 430, 480, LV_TEXT_ALIGN_LEFT);
    // prev 616 | 8 | play 668 (56) | 8 | next 732, ending at x776; centres on y424.
    S.k_prev = ckKey(S.pl, CK_KEY_PREV, CK_PLAY_PRIMARY, 616, 402);
    S.k_play = ckKey(S.pl, CK_KEY_PLAY, CK_PLAY_PRIMARY, 668, 396);
    S.k_next = ckKey(S.pl, CK_KEY_NEXT, CK_PLAY_PRIMARY, 732, 402);
    lv_obj_add_flag(S.pl, LV_OBJ_FLAG_HIDDEN);

    // ── night: the time plus one 24 px date line at 60 %, 32 below the digits ──
    S.night = ckBox(root, 0, 0, UI_DESIGN_W, UI_DESIGN_H);
    S.date_night = ckText(S.night, CK_T24, CK_INK2, 24, 316, 480, LV_TEXT_ALIGN_LEFT);
    lv_obj_add_flag(S.night, LV_OBJ_FLAG_HIDDEN);

    // ── the time, last (on top), shared by every state ──
    // Hours natural width; colon in a 56 cell raised 18; each minute digit
    // centred in its own 132 cell, so a minute tick moves nothing.
    static const CkTimeSpec spec = { CK_N800_200, CK_N300_200, CK_TIME_RUN, 0, LV_TEXT_ALIGN_LEFT,
                                     AU_COLON_CELL, 18, 0, AU_DIGIT_CELL, 0, true };
    ckTimeBuild(&S.t, root, &spec, CK_INK, CK_INK, CK_INK);
    if (S.t.ampm) lv_obj_set_style_text_letter_space(S.t.ampm, SMIN(2), LV_PART_MAIN);   // +0.08 em
}

static void update(const ClockCtx* c, uint32_t chg) {
    const bool relayout = (chg & (CK_CHG_BUILD | CK_CHG_MODE)) != 0;

    // Time text first: placeTime() measures the hour that is on screen.
    bool time_ch = false;
    if (chg & (CK_CHG_MINUTE | CK_CHG_BUILD)) time_ch = ckTimeSet(&S.t, c->now);

    if (relayout) layout(c);
    else if (time_ch) placeTime();

    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_ACCENT)) applyTints(c);
    if (chg & (CK_CHG_BUILD | CK_CHG_DATE)) syncDate(c);
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_WEATHER | CK_CHG_MINUTE)) ckWxSet(&S.wx, c);
    if (chg & (CK_CHG_BUILD | CK_CHG_TRACK)) syncTrack(c);
    if (chg & (CK_CHG_BUILD | CK_CHG_COVER)) ckCoverSync(&S.cover, c->np);
    if (chg & (CK_CHG_BUILD | CK_CHG_PLAY)) {
        ckKeySync(S.k_prev, CK_KEY_PREV, c->np);
        ckKeySync(S.k_play, CK_KEY_PLAY, c->np);
        ckKeySync(S.k_next, CK_KEY_NEXT, c->np);
    }
    // The bar: shown only for a timed track; ckBarSet writes only on a pixel change.
    if (chg & (CK_CHG_BUILD | CK_CHG_MODE | CK_CHG_TRACK | CK_CHG_POS)) syncBar(c);
}

static void destroy(void) { memset(&S, 0, sizeof(S)); }

// 120x72 sketch in the settings palette: date stroke and weather dots on the
// top rail, the time, the progress line with an accent fill, cover + play disc.
static void thumb(lv_obj_t* box) {
    auraBox(box, 8, 8, 34, 3, AU_FILL_TEXT2, 2);
    auraBox(box, 92, 8, 20, 3, AU_FILL_TEXT2, 2);
    lv_obj_t* tm = auraLabel(box, &font_text_24, AU_TEXT, "10:42", 0);
    lv_obj_set_pos(tm, SX(8), SY(16));
    auraBox(box, 8, 50, 104, 2, AU_FILL_LINE, 1);
    auraBox(box, 8, 50, 58, 2, AU_FILL_ACCENT, 1);
    auraBox(box, 8, 56, 12, 12, AU_FILL_RAISED, 3);
    auraBox(box, 100, 56, 12, 12, AU_FILL_ACCENT, 999);
}

extern const ClockFaceDef ck_face_aura = { "aura", "Aura", "Heavy hour, light minute, the cover's colour", CK_THEME_DAY,
                                           build, update, destroy, thumb };
