// src/aura/clock_face_hairline.cpp - Hairline: one thin line.
// Design: clockdesign/faces/hairline/, result.json faces[hairline].final.notes.
//
// An ultralight time (Montserrat 300 @ 220, ink-centred on x400) over ONE 2 px
// line, x88-712, that is the same object in every state and does one job at a
// time:
//   - track playing/paused (timed): progress, CK_PLAYFILL (accent / secondary)
//   - no player, nothing queued or a stream: the hour elapsed (min/60), CK_INK
//   - night: a sleep timer running -> what is left of it, shrinking to 0;
//     else music playing -> progress; else no line and the time sits alone.
// Date top-left and weather top-right share the line's two ends; the player
// row (title, artist, play ring, next) sits under the line. Each option removes
// only its own block; without the player row the group drops 32 px to stay
// centred. Photo: one flat 67% black scrim, same layout. Night: time + line only.
//
// Design choice: the time uses natural digit widths and its INK is centred, so
// when the digits' width changes on a minute (10:59 -> 11:00, any '1') the
// group re-centres and moves sideways by up to ~40 design px. Fixed cells (as
// Aura) would hold it still but leave the ink off-centre; ask before changing.
#include <string.h>
#include "clock_kit.h"
#include "i18n.h"
#include "ui_fonts.h"
#include "ui_scale.h"

// Design geometry (800x480).
#define HL_X0        88      // column left (line, date, title)
#define HL_W         624     // column width: x88-712
#define HL_INFO_Y    80      // date / weather row (28 px line box)
#define HL_INFO_H    28
#define HL_TIME_Y    144     // digits' ink top (ink is ~155 tall)
#define HL_LINE_Y    336     // the hairline
#define HL_LINE_H    2
#define HL_PL_Y      352     // player row, 44 tall (title 24 + artist 20)
#define HL_PL_H      44
#define HL_TEXT_W    464     // title / artist width (ellipsis)
#define HL_PLAY_X    616     // 44 ring
#define HL_NEXT_X    668     // 44 hit box, glyph ink flush to x712
#define HL_DROP      32      // the whole group without the player row
#define HL_NIGHT_SOLO_Y 163  // night, no line: the time alone, centred
#define HL_SLEEP_STEP 900    // sleep timer presets come in 15 min steps

enum { J_NONE = 0, J_PROG, J_HOUR, J_SLEEP };

static struct {
    lv_obj_t* root;
    lv_obj_t* scrim;          // photo: one flat 67% black
    lv_obj_t* info;           // date + weather row
    lv_obj_t* date;
    lv_obj_t* pl;             // player row
    lv_obj_t* title;
    lv_obj_t* artist;
    lv_obj_t* play;
    lv_obj_t* next;
    CkTime    t;
    CkWx      wx;
    CkBar     bar;
    int16_t   sig;            // last layout signature, -1 = none
    int8_t    job;            // J_* the line did last
    int8_t    fill_role;      // CkRole on the fill, -1 = none yet
    int32_t   sleep_full;     // the sleep timer's assumed starting length (s)
} S;

// Weather: icon 20 (-> 24), temperature 20 ink, condition 16 secondary on one
// baseline, right edge at x712. A flex row centres its items, so the smaller
// condition is nudged down to the temperature's baseline (translate only: it
// does not change the row's layout or size).
static void wxBaseline(void) {
    if (!S.wx.temp || !S.wx.cond) return;
    const lv_font_t* ft = ckFont(CK_T20);
    const lv_font_t* fc = ckFont(CK_T16);
    const int32_t bt = lv_font_get_line_height(ft) / 2 - ft->base_line;
    const int32_t bc = lv_font_get_line_height(fc) / 2 - fc->base_line;
    lv_obj_set_style_translate_y(S.wx.cond, bt - bc, LV_PART_MAIN);
}

static void build(lv_obj_t* root) {
    memset(&S, 0, sizeof(S));
    S.root = root;
    S.sig = -1;
    S.job = -1;
    S.fill_role = -1;

    // Photo scrim first, under everything.
    S.scrim = ckScrimRect(root, 0, 0, UI_DESIGN_W, UI_DESIGN_H, 67, CK_HEX_BLACK);
    ckShow(S.scrim, false);

    // Info row: date left, weather right, both on the column's ends.
    S.info = ckBox(root, HL_X0, HL_INFO_Y, HL_W, HL_INFO_H);
    S.date = ckText(S.info, CK_T20, CK_INK2, 0, 0, 0, LV_TEXT_ALIGN_LEFT);
    static const CkWxSpec wxs = { 24, CK_T20, CK_T16, CK_INK, CK_INK2, 8, 220, 0, true };
    ckWxBuild(&S.wx, S.info, &wxs);
    wxBaseline();
    ckWxPlace(&S.wx, HL_W, HL_INFO_H / 2, CK_MR);

    // The time: one style, natural widths, the INK of the whole group centred.
    static const CkTimeSpec ts = { CK_N300_220, CK_N300_220, CK_TIME_RUN, 0, LV_TEXT_ALIGN_LEFT, 0, 19, 0, 0, 0,
                                   true };
    ckTimeBuild(&S.t, root, &ts, CK_INK, CK_INK, CK_INK);

    // The hairline: one bar in every state.
    ckBarBuild(&S.bar, root, HL_X0, HL_LINE_Y, HL_W, HL_LINE_H, CK_BAR_H, CK_TRACK, CK_PLAYFILL);
    S.fill_role = CK_PLAYFILL;

    // Player row under the line: text left, play ring then next on the right.
    S.pl = ckBox(root, HL_X0, HL_PL_Y, HL_W, HL_PL_H);
    S.title = ckText(S.pl, CK_T18, CK_INK, 0, 0, HL_TEXT_W, LV_TEXT_ALIGN_LEFT);
    S.artist = ckText(S.pl, CK_T14, CK_INK2, 0, ckLineH(CK_T18), HL_TEXT_W, LV_TEXT_ALIGN_LEFT);
    S.play = ckKey(S.pl, CK_KEY_PLAY, CK_PLAY_COMPACT, HL_PLAY_X - HL_X0, 0);
    S.next = ckKey(S.pl, CK_KEY_NEXT, CK_PLAY_COMPACT, HL_NEXT_X - HL_X0, 0);
    // "next" ink flush to the column's right end (x712), not centred in its box.
    lv_obj_t* ng = lv_obj_get_child(S.next, 0);
    if (ng) lv_obj_align(ng, LV_ALIGN_RIGHT_MID, 0, 0);
    ckShow(S.pl, false);
}

// What the line shows now.
static int lineJob(const ClockCtx* c) {
    const ClockNow* np = c->np;
    if (c->night) {
        if (np->sleep_left > 0) return J_SLEEP;
        if (c->player && np->playing && np->timed) return J_PROG;
        return J_NONE;
    }
    if (c->player && np->timed) return J_PROG;
    return J_HOUR;
}

static void layout(const ClockCtx* c, int job) {
    const bool night = c->night;
    const int dy = (!night && !c->player) ? HL_DROP : 0;
    ckShow(S.scrim, c->photo);
    ckShow(S.info, !night);
    if (!night) lv_obj_set_y(S.info, SY(HL_INFO_Y + dy));
    ckShow(S.pl, !night && c->player);
    const bool line = !night || job != J_NONE;
    int ty = HL_TIME_Y + dy;
    if (night) ty = line ? HL_TIME_Y : HL_NIGHT_SOLO_Y;
    ckTimePlace(&S.t, UI_DESIGN_W / 2, ty, CK_TC);
    lv_obj_set_y(S.bar.track, SY((night ? HL_LINE_Y : HL_LINE_Y + dy)));
    ckShow(S.bar.track, line);
}

static void lineValue(const ClockCtx* c, int job) {
    const ClockNow* np = c->np;
    switch (job) {
        case J_PROG:
            ckBarSet(&S.bar, np->pos, np->dur);
            break;
        case J_HOUR:
            ckBarSet(&S.bar, c->now ? c->now->tm_min : 0, 60);
            break;
        case J_SLEEP: {
            // The start length is not known to the panel: take the largest value
            // seen this visit, rounded up to the 15 min preset step, so a timer
            // met half-way reads as half gone. A "+15" grows it.
            const int32_t left = np->sleep_left;
            if (left > S.sleep_full) {
                S.sleep_full = ((left + HL_SLEEP_STEP - 1) / HL_SLEEP_STEP) * HL_SLEEP_STEP;
            }
            ckBarSet(&S.bar, left, S.sleep_full);
            break;
        }
        default:
            break;
    }
}

static void trackText(const ClockNow* np) {
    ckSetText(S.title, np->title);
    const char* sub = np->artist[0] ? np->artist : np->album[0] ? np->album : np->room;
    ckSetText(S.artist, sub);
}

static void update(const ClockCtx* c, uint32_t chg) {
    if (!S.root) return;
    const int job = lineJob(c);
    // Signature of what is laid out: the night line's presence moves the time,
    // so it counts as layout even though PLAY/SLEEP bits announce it.
    const int16_t sig = (int16_t)((c->night ? 1 : 0) | (c->photo ? 2 : 0) | (c->player ? 4 : 0) |
                                  ((c->night && job != J_NONE) ? 8 : 0));
    const bool relayout = (chg & (CK_CHG_BUILD | CK_CHG_MODE)) || sig != S.sig;
    if (relayout) {
        S.sig = sig;
        layout(c, job);
    }

    // The line's job and its colour (role set only when it changes).
    if (job != S.job) {
        const int8_t role = (job == J_PROG) ? CK_PLAYFILL : CK_INK;
        if (role != S.fill_role) {
            ckFill(S.bar.fill, (CkRole)role);
            S.fill_role = role;
        }
        if (job != J_SLEEP) S.sleep_full = 0;
        S.job = (int8_t)job;
    }
    if (c->np->sleep_left <= 0) S.sleep_full = 0;
    lineValue(c, job);   // ckBarSet writes only when the fill's pixel length changed

    if (chg & CK_CHG_MINUTE) ckTimeSet(&S.t, c->now);
    if (!c->night) {
        if ((chg & (CK_CHG_DATE | CK_CHG_MODE)) && c->now) {
            char buf[48];
            ckDateLong(c->now, buf, sizeof(buf));
            ckSetText(S.date, buf);
        }
        if (chg & (CK_CHG_WEATHER | CK_CHG_MODE | CK_CHG_MINUTE)) ckWxSet(&S.wx, c);
        if (c->player) {
            if (chg & (CK_CHG_TRACK | CK_CHG_MODE)) trackText(c->np);
            if (chg & (CK_CHG_PLAY | CK_CHG_MODE)) {
                ckKeySync(S.play, CK_KEY_PLAY, c->np);
                ckKeySync(S.next, CK_KEY_NEXT, c->np);
            }
        }
    }
}

static void destroy(void) { memset(&S, 0, sizeof(S)); }

// Settings > Clock > Face: a light time over one thin line with its fill.
static void thumb(lv_obj_t* box) {
    auraBox(box, 14, 10, 34, 3, AU_FILL_LINE, 2);
    lv_obj_t* tm = auraLabel(box, &font_text_32, AU_TEXT, "10:42", 0);
    lv_obj_align(tm, LV_ALIGN_TOP_MID, 0, SY(16));
    auraBox(box, 14, 54, 92, 1, AU_FILL_LINE, 0);
    auraBox(box, 14, 54, 50, 1, AU_FILL_ACCENT, 0);
}

extern const ClockFaceDef ck_face_hairline = { "hairline", "Hairline", TR_N("Light time and one thin line"), CK_THEME_DAY,
                                               build, update, destroy, thumb };
