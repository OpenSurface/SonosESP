// src/aura/clock_face_sleeve.cpp - Sleeve: the cover is half the screen, the stacked
// time is the label beside it, and the seam between them is the progress bar.
// Design: clockdesign/faces/sleeve/ (full, photo, minimal, night, combo-player,
// combo-weather) and result.json faces[sleeve].final.notes.
//
// States (each one built once, swapped on CK_CHG_MODE):
//   FULL   player on: 480 sleeve (cover, scrim, title, artist, elapsed) at (0,0),
//          seam progress x476-480, column x504: 152 stack, date, weather line,
//          H / L / Feels, transport. Weather off = the two weather rows go, nothing moves.
//   SOLO   player off or nothing queued: the sleeve is a surface plate with the
//          280 stack printed on it; column: "Tuesday" 48 / "16 December" 24 on the
//          minutes baseline; weather on = hero temp, condition and H / L / Feels at the top.
//   PHOTO  same layouts over the photo: 40% global scrim, plus the column scrim
//          (FULL) or bottom/top ramps (SOLO, where the plate goes so the photo shows).
//   NIGHT  the 152 stack and the date at 18, one ink, group centred on (400, 240).
//
// 7": the sleeve is sized by SMIN (600x600 on 1024x600) and the column starts at
// the sleeve edge + 24 design px, not at a scaled 504 (S.slv below).
#include <string.h>
#include <stdio.h>
#include "clock_kit.h"
#include "i18n.h"


// Design geometry (800x480). Column numbers are offsets from the sleeve edge.
#define SLV_SIZE        480     // the sleeve square (SMIN)
#define SLV_TIME_DX     22      // 152 stack pen start: CSS left 502 = edge + 22
#define SLV_COL_DX      24      // column text left edge: 504
#define SLV_TIME_Y      32      // hours digit top (FULL and SOLO)
#define SLV_DATE_Y      280     // FULL date line box
#define SLV_WXL_CY      332     // FULL weather line centre (line box 320-344)
#define SLV_HL_Y_FULL   352     // H / L / Feels row (FULL)
#define SLV_HL_Y_SOLO   100     // H / L / Feels row (SOLO, under the hero)
#define SLV_WXH_CY      43      // SOLO hero row centre (CSS top 23, height 40)
#define SLV_COND_Y      68      // SOLO condition line box
#define SLV_WDAY_Y      366     // SOLO "Tuesday" 48 line box
#define SLV_DMON_Y      425     // SOLO "16 December" 24 line box
#define SLV_SOLO_X      20      // 280 stack pen start (CSS left 20)
#define SLV_N_TOP       126     // NIGHT hours digit top
#define SLV_N_WDAY_Y    313     // NIGHT date line boxes (18 -> 20, line 24)
#define SLV_N_DMON_Y    337
#define SLV_N_GAP       26      // NIGHT time box -> date column
#define SLV_KEY_Y       406     // prev / next hit boxes (44)
#define SLV_PLAY_Y      400     // play circle (56)

enum { ST_NONE = 0, ST_FULL, ST_SOLO, ST_NIGHT };

static struct {
    lv_obj_t* root;
    int16_t   slv;          // sleeve edge, design px (480 on the 4", 469 on the 7")
    int16_t   colx, colw;   // column text left edge and width, design px
    // Photo scrims (first children of root, under everything else)
    lv_obj_t* ph_dim;       // 40% global
    lv_obj_t* ph_col[2];    // FULL: column ramp 0 -> 72% (y144-272), hold 72% to 480
    lv_obj_t* ph_low[2];    // SOLO: bottom ramp 0 -> 72% (y300-400), hold to 480
    lv_obj_t* ph_top;       // SOLO + weather: 60% -> 0% (y0-140)
    // The sleeve
    lv_obj_t* plate;        // SOLO: blank surface square
    lv_obj_t* sleeve;       // FULL: cover group, clips to the square
    CkCover   cv;
    lv_obj_t* title;
    lv_obj_t* artist;
    lv_obj_t* elapsed;
    CkBar     seam;
    lv_obj_t* key[3];
    // Time
    CkTime    t152;         // FULL column + NIGHT
    CkTime    t280;         // SOLO
    // Column
    lv_obj_t* date;         // FULL "Tuesday 16 December" 20
    lv_obj_t* wday;         // SOLO "Tuesday" 48
    lv_obj_t* dmon;         // SOLO "16 December" 24
    CkWx      wxl;          // FULL line: icon, 7deg 16, condition 16
    CkWx      wxh;          // SOLO hero: icon 32 + 7deg 32
    lv_obj_t* wx_cond;      // SOLO condition 16
    lv_obj_t* hl;           // H / L / Feels row (12 caps)
    lv_obj_t* hl_h;
    lv_obj_t* hl_l;
    lv_obj_t* hl_f;
    // Night
    lv_obj_t* n_wday;
    lv_obj_t* n_dmon;
    int16_t   n_left;       // last night group left (design px), -1 = not placed
    // State
    uint8_t   st;
    bool      photo, wx, timed;
    int8_t    wday_t48;     // SOLO weekday size in use: 1 = 48, 0 = the 32 fallback, -1 unset
} S;

// ── helpers ─────────────────────────────────────────────────────────────────
// Positions a label like ckText does: (x, y) = left / top of the SYSTEM line box
// of `sz`, the glyph line centred in it. Also (re)sets the font, so a label can
// step down a size and keep its box.
static void textAt(lv_obj_t* l, CkTextSize sz, int x, int y) {
    const lv_font_t* f = ckFont(sz);
    if (lv_obj_get_style_text_font(l, LV_PART_MAIN) != f) {
        lv_obj_set_style_text_font(l, f, LV_PART_MAIN);
        if (lv_label_get_long_mode(l) == LV_LABEL_LONG_DOT) lv_obj_set_height(l, lv_font_get_line_height(f));
    }
    const int32_t lh = lv_font_get_line_height(f);
    lv_obj_set_pos(l, SX(x), SY(y) + (SY(ckLineH(sz)) - lh) / 2);
}

// Fixed white text on the cover scrim (title 100%, artist and elapsed 80%): the
// cover is never shown at night and is white over a photo anyway.
static void onCover(lv_obj_t* l, uint8_t opa_pct) {
    lv_obj_set_style_text_color(l, lv_color_hex(CK_HEX_WHITE), LV_PART_MAIN);
    lv_obj_set_style_text_opa(l, CK_OPA(opa_pct), LV_PART_MAIN);
}

// A scrim limited to x >= the sleeve edge (ckScrimV/Rect are full width / SX-sized).
static void toColumn(lv_obj_t* o) {
    lv_obj_set_x(o, SX(S.slv));
    lv_obj_set_width(o, SX(UI_DESIGN_W) - SX(S.slv));
}

// A scrim limited to the sleeve square (children of the sleeve group).
static void toSleeve(lv_obj_t* o) {
    lv_obj_set_x(o, 0);
    lv_obj_set_width(o, SMIN(SLV_SIZE));
}

static lv_obj_t* capsLabel(lv_obj_t* parent) {
    lv_obj_t* l = ckTextA(parent, CK_T12, CK_INK3, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    ckCaps(l);
    return l;
}

// ── build ───────────────────────────────────────────────────────────────────
static void build(lv_obj_t* root) {
    memset(&S, 0, sizeof(S));
    S.root = root;
    S.n_left = -1;
    S.wday_t48 = -1;
    // The sleeve is SMIN-square: its edge in design px, then the column from it.
    S.slv = (int16_t)(((int32_t)SMIN(SLV_SIZE) * UI_DESIGN_W + DISPLAY_WIDTH / 2) / DISPLAY_WIDTH);
    S.colx = (int16_t)(S.slv + SLV_COL_DX);
    S.colw = (int16_t)(UI_DESIGN_W - 24 - S.colx);

    // Photo scrims first, so they sit under every other object.
    S.ph_dim = ckScrimRect(root, 0, 0, UI_DESIGN_W, UI_DESIGN_H, 40, CK_HEX_BLACK);
    S.ph_col[0] = ckScrimV(root, 144, 272, 0, 72, CK_HEX_BLACK);
    S.ph_col[1] = ckScrimRect(root, 0, 272, UI_DESIGN_W, UI_DESIGN_H - 272, 72, CK_HEX_BLACK);
    toColumn(S.ph_col[0]);
    toColumn(S.ph_col[1]);
    S.ph_low[0] = ckScrimV(root, 300, 400, 0, 72, CK_HEX_BLACK);
    S.ph_low[1] = ckScrimRect(root, 0, 400, UI_DESIGN_W, UI_DESIGN_H - 400, 72, CK_HEX_BLACK);
    S.ph_top = ckScrimV(root, 0, 140, 60, 0, CK_HEX_BLACK);
    ckShow(S.ph_dim, false);
    for (int i = 0; i < 2; i++) {
        ckShow(S.ph_col[i], false);
        ckShow(S.ph_low[i], false);
    }
    ckShow(S.ph_top, false);

    // SOLO plate: the sleeve as a blank surface square.
    S.plate = ckBox(root, 0, 0, 0, 0);
    lv_obj_set_size(S.plate, SMIN(SLV_SIZE), SMIN(SLV_SIZE));
    ckFill(S.plate, CK_SURFACE);
    ckShow(S.plate, false);

    // FULL sleeve: cover, its 3-stop scrim (0% y288 -> 72% y392, held), the text.
    S.sleeve = ckBox(root, 0, 0, 0, 0);
    lv_obj_set_size(S.sleeve, SMIN(SLV_SIZE), SMIN(SLV_SIZE));
    lv_obj_remove_flag(S.sleeve, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    ckCoverBuild(&S.cv, S.sleeve, 0, 0, SLV_SIZE, 0);
    lv_obj_t* r = ckScrimV(S.sleeve, 288, 392, 0, 72, CK_HEX_BLACK);
    toSleeve(r);
    r = ckScrimRect(S.sleeve, 0, 392, SLV_SIZE, SLV_SIZE - 392, 72, CK_HEX_BLACK);
    toSleeve(r);
    S.title = ckText(S.sleeve, CK_T20, CK_INK, 24, 404, S.slv - 48, LV_TEXT_ALIGN_LEFT);
    onCover(S.title, 100);
    S.artist = ckText(S.sleeve, CK_T14, CK_INK2, 24, 432, S.slv - 48 - 132, LV_TEXT_ALIGN_LEFT);
    onCover(S.artist, 80);
    S.elapsed = ckTextA(S.sleeve, CK_T12, CK_INK2, 0, 434, S.slv - 24, LV_TEXT_ALIGN_RIGHT);
    ckCaps(S.elapsed);
    onCover(S.elapsed, 80);
    ckShow(S.elapsed, false);
    ckShow(S.sleeve, false);

    // The seam: 4 px along the sleeve's right edge, filling bottom to top.
    ckBarBuild(&S.seam, root, S.slv - 4, 0, 4, UI_DESIGN_H, CK_BAR_V_UP, CK_TRACK, CK_PLAYFILL);
    ckShow(S.seam.track, false);

    // Transport: prev 494, play 546 (56), next 610 - edge + 14 / 66 / 130.
    S.key[CK_KEY_PREV] = ckKey(root, CK_KEY_PREV, CK_PLAY_PRIMARY, S.slv + 14, SLV_KEY_Y);
    S.key[CK_KEY_PLAY] = ckKey(root, CK_KEY_PLAY, CK_PLAY_PRIMARY, S.slv + 66, SLV_PLAY_Y);
    S.key[CK_KEY_NEXT] = ckKey(root, CK_KEY_NEXT, CK_PLAY_PRIMARY, S.slv + 130, SLV_KEY_Y);
    for (int k = 0; k < 3; k++) ckShow(S.key[k], false);

    // Time: two stacks, each digit pair in a fixed left-aligned box (no jitter).
    static const CkTimeSpec spec152 = { CK_N700_152, CK_N700_152, CK_TIME_STACK, 208, LV_TEXT_ALIGN_LEFT,
                                        0, 0, 208, 0, 16, true };
    static const CkTimeSpec spec280 = { CK_N700_280, CK_N700_280, CK_TIME_STACK, 384, LV_TEXT_ALIGN_LEFT,
                                        0, 0, 384, 0, 24, true };
    ckTimeBuild(&S.t152, root, &spec152, CK_INK, CK_INK, CK_INK);
    ckTimeBuild(&S.t280, root, &spec280, CK_INK, CK_INK, CK_INK);
    ckTimePlace(&S.t280, SLV_SOLO_X, SLV_TIME_Y, CK_TL);
    ckTimeShow(&S.t152, false);
    ckTimeShow(&S.t280, false);

    // Column text.
    S.date = ckText(root, CK_T20, CK_INK2, S.colx, SLV_DATE_Y, S.colw, LV_TEXT_ALIGN_LEFT);
    S.wday = ckText(root, CK_T48, CK_INK, S.colx - 2, SLV_WDAY_Y, S.colw + 2, LV_TEXT_ALIGN_LEFT);
    S.dmon = ckTextA(root, CK_T24, CK_INK2, S.colx, SLV_DMON_Y, S.colw, LV_TEXT_ALIGN_LEFT);
    ckShow(S.date, false);
    ckShow(S.wday, false);
    ckShow(S.dmon, false);

    // Weather: the FULL line and the SOLO hero (placed once; the kit re-applies).
    static const CkWxSpec line = { 24, CK_T16, CK_T16, CK_INK, CK_INK2, 8, 0, 0, false };
    CkWxSpec ls = line;
    ls.cond_max = (int16_t)(S.colw - 88);
    ckWxBuild(&S.wxl, root, &ls);
    ckWxPlace(&S.wxl, S.colx, SLV_WXL_CY, CK_ML);
    static const CkWxSpec hero = { 32, CK_T32, CK_T16, CK_INK, CK_INK2, 12, -1, 0, false };
    ckWxBuild(&S.wxh, root, &hero);
    ckText(S.wxh.icon, CK_INK);   // the current-conditions icon is ink here
    ckWxPlace(&S.wxh, S.colx, SLV_WXH_CY, CK_ML);
    S.wx_cond = ckText(root, CK_T16, CK_INK2, S.colx, SLV_COND_Y, S.colw, LV_TEXT_ALIGN_LEFT);
    ckShow(S.wx_cond, false);

    S.hl = ckBox(root, S.colx, SLV_HL_Y_FULL, 0, 0);
    lv_obj_set_flex_flow(S.hl, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(S.hl, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(S.hl, SX(24), LV_PART_MAIN);
    S.hl_h = capsLabel(S.hl);
    S.hl_l = capsLabel(S.hl);
    S.hl_f = capsLabel(S.hl);
    ckShow(S.hl, false);

    // Night date (18 -> 20), content-sized, placed with the group.
    S.n_wday = ckText(root, CK_T18, CK_INK, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    S.n_dmon = ckText(root, CK_T18, CK_INK, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    ckShow(S.n_wday, false);
    ckShow(S.n_dmon, false);
}

// ── text ────────────────────────────────────────────────────────────────────
static void setDates(const struct tm* now) {
    char buf[48], wd[16], dm[24];
    ckWeekday(now, wd, sizeof(wd));
    ckDayMonth(now, dm, sizeof(dm));
    // FULL: the long date, stepping down to "Wed 17 September", then "Wed 17 Sep",
    // so a long day + month never ends in an ellipsis.
    ckDateLong(now, buf, sizeof(buf));
    if (ckTextW(buf, CK_T20, false) > S.colw) {
        snprintf(buf, sizeof(buf), "%s %s", ckWeekdayShort(now), dm);
        if (ckTextW(buf, CK_T20, false) > S.colw) ckDateShort(now, buf, sizeof(buf));
    }
    ckSetText(S.date, buf);
    // SOLO: "Wednesday" at 48 is close to the column width on the 4"; step down
    // to 32 (bottom of its box kept) rather than truncate.
    const int8_t big = ckTextW(wd, CK_T48, false) <= S.colw ? 1 : 0;
    if (big != S.wday_t48) {
        S.wday_t48 = big;
        if (big) textAt(S.wday, CK_T48, S.colx - 2, SLV_WDAY_Y);
        else     textAt(S.wday, CK_T32, S.colx - 2, SLV_WDAY_Y + ckLineH(CK_T48) - ckLineH(CK_T32));
    }
    ckSetText(S.wday, wd);
    ckSetText(S.dmon, dm);
    ckSetText(S.n_wday, wd);
    ckSetText(S.n_dmon, dm);
}

// NIGHT: time box + gap + date column, centred on x 400. Re-placed only when the
// width changed (AM/PM appears, a new date).
static void placeNight(bool force) {
    int tw = 0, th = 0;
    ckTimeInk(&S.t152, &tw, &th);
    int dw = ckTextW(lv_label_get_text(S.n_wday), CK_T18, false);
    const int dw2 = ckTextW(lv_label_get_text(S.n_dmon), CK_T18, false);
    if (dw2 > dw) dw = dw2;
    const int left = 400 - (tw + SLV_N_GAP + dw) / 2;
    if (!force && left == S.n_left) return;
    S.n_left = (int16_t)left;
    ckTimePlace(&S.t152, left, SLV_N_TOP, CK_TL);
    textAt(S.n_wday, CK_T18, left + tw + SLV_N_GAP, SLV_N_WDAY_Y);
    textAt(S.n_dmon, CK_T18, left + tw + SLV_N_GAP, SLV_N_DMON_Y);
}

static void setTrack(const ClockNow* np) {
    ckSetText(S.title, np->title);
    ckSetText(S.artist, np->artist[0] ? np->artist : np->album);
}

// Seam fill and the elapsed text: every second while a timed track plays; a
// stream keeps the seam as the sleeve's edge, with no fill and no times.
static void setPos(const ClockCtx* c) {
    const bool timed = S.st == ST_FULL && c->np->timed;
    if (timed) {
        ckBarSet(&S.seam, c->np->pos, c->np->dur);
        char a[12], b[12], buf[32];
        ckFmtDur(c->np->pos, a, sizeof(a));
        ckFmtDur(c->np->dur, b, sizeof(b));
        snprintf(buf, sizeof(buf), "%s / %s", a, b);
        ckSetText(S.elapsed, buf);
    } else {
        ckBarSet(&S.seam, 0, 0);
    }
    if (timed != S.timed) {
        S.timed = timed;
        ckShow(S.elapsed, timed);
    }
}

// Weather values for the state's block (FULL line or SOLO hero) and the shared
// H / L / Feels row. Each label shows only what is known.
static void setWeather(const ClockCtx* c) {
    if (!S.wx) return;
    if (S.st == ST_FULL) ckWxSet(&S.wxl, c);
    else {
        ckWxSet(&S.wxh, c);
        int wmo = 0;
        if (ckWxNow(&wmo, nullptr, nullptr, nullptr, nullptr)) ckSetText(S.wx_cond, ckWxCond(wmo));
    }
    char t[12], buf[24];
    if (c->hilo) {
        ckFmtTemp(c->hi, t, sizeof(t));
        snprintf(buf, sizeof(buf), "H %s", t);
        ckSetCaps(S.hl_h, buf);
        ckFmtTemp(c->lo, t, sizeof(t));
        snprintf(buf, sizeof(buf), "L %s", t);
        ckSetCaps(S.hl_l, buf);
    }
    ckShow(S.hl_h, c->hilo);
    ckShow(S.hl_l, c->hilo);
    int feels = 0;
    const bool f = ckWxNow(nullptr, nullptr, &feels, nullptr, nullptr);
    if (f) {
        ckFmtTemp(feels, t, sizeof(t));
        snprintf(buf, sizeof(buf), tr("Feels %s"), t);
        ckSetCaps(S.hl_f, buf);
    }
    ckShow(S.hl_f, f);
}

// ── layout (BUILD / MODE only) ──────────────────────────────────────────────
static void layout(const ClockCtx* c) {
    const uint8_t st = c->night ? ST_NIGHT : c->player ? ST_FULL : ST_SOLO;
    const bool full = st == ST_FULL, solo = st == ST_SOLO, night = st == ST_NIGHT;
    const bool photo = c->photo && !night;
    const bool wx = c->weather && !night;
    S.st = st;
    S.photo = photo;
    S.wx = wx;

    ckShow(S.ph_dim, photo);
    for (int i = 0; i < 2; i++) {
        ckShow(S.ph_col[i], photo && full);
        ckShow(S.ph_low[i], photo && solo);
    }
    ckShow(S.ph_top, photo && solo && wx);

    // The plate goes over a photo: a 480 square at ground 72% would hide most of it.
    ckShow(S.plate, solo && !photo);
    ckShow(S.sleeve, full);
    ckShow(S.seam.track, full);
    for (int k = 0; k < 3; k++) ckShow(S.key[k], full);

    ckTimeShow(&S.t152, full || night);
    ckTimeShow(&S.t280, solo);
    if (full) ckTimePlace(&S.t152, S.slv + SLV_TIME_DX, SLV_TIME_Y, CK_TL);

    ckShow(S.date, full);
    ckShow(S.wday, solo);
    ckShow(S.dmon, solo);

    // Weather: hide the block this state does not use before filling the other.
    if (!(full && wx)) ckShow(S.wxl.row, false);
    if (!(solo && wx)) ckShow(S.wxh.row, false);
    ckShow(S.wx_cond, solo && wx);
    ckShow(S.hl, wx);
    if (wx) ckPlace(S.hl, S.colx, full ? SLV_HL_Y_FULL : SLV_HL_Y_SOLO, CK_TL);

    ckShow(S.n_wday, night);
    ckShow(S.n_dmon, night);
    if (night) placeNight(true);
    else S.n_left = -1;
}

static void update(const ClockCtx* c, uint32_t chg) {
    const bool lay = (chg & (CK_CHG_BUILD | CK_CHG_MODE)) != 0;
    bool resized = false;
    if (chg & CK_CHG_MINUTE) {
        resized = ckTimeSet(&S.t152, c->now);
        ckTimeSet(&S.t280, c->now);
    }
    if (chg & (CK_CHG_DATE | CK_CHG_BUILD)) {
        setDates(c->now);
        resized = true;
    }
    if (lay) layout(c);
    else if (resized && S.st == ST_NIGHT) placeNight(false);

    if (chg & (CK_CHG_TRACK | CK_CHG_BUILD)) setTrack(c->np);
    if (chg & (CK_CHG_COVER | CK_CHG_BUILD)) ckCoverSync(&S.cv, c->np);
    if (chg & (CK_CHG_PLAY | CK_CHG_BUILD)) {
        for (int k = 0; k < 3; k++) ckKeySync(S.key[k], (CkKey)k, c->np);
    }
    if (lay || (chg & (CK_CHG_POS | CK_CHG_TRACK))) setPos(c);
    if (lay || (chg & (CK_CHG_WEATHER | CK_CHG_MINUTE))) setWeather(c);
}

static void destroy(void) { memset(&S, 0, sizeof(S)); }

// Settings sketch (120x72, Aura settings palette): the square sleeve with its
// seam, and the stacked time beside it.
static void thumb(lv_obj_t* box) {
    lv_obj_t* sq = auraBox(box, 0, 0, -1, -1, AU_FILL_RAISED, 0);
    lv_obj_set_size(sq, SMIN(72), SMIN(72));
    lv_obj_t* seam = auraBox(box, -1, -1, -1, -1, AU_FILL_ACCENT, 0);
    lv_obj_set_pos(seam, SMIN(70), SMIN(30));
    lv_obj_set_size(seam, SMIN(2), SMIN(42));
    lv_obj_t* hh = auraLabel(box, &font_text_24, AU_TEXT, "10", 0);
    lv_obj_set_pos(hh, SMIN(80), SMIN(4));
    lv_obj_t* mm = auraLabel(box, &font_text_24, AU_TEXT, "42", 0);
    lv_obj_set_pos(mm, SMIN(80), SMIN(36));
}

extern const ClockFaceDef ck_face_sleeve = { "sleeve", "Sleeve", TR_N("The cover is half the screen, the time beside it"),
                                             CK_THEME_DAY, build, update, destroy, thumb };
