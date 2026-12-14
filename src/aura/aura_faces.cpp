/**
 * Aura clock faces: Aura (the big clock with the player in it) and Quiet (just
 * the time). Duo and Dial live in aura_face_duo.cpp / aura_face_dial.cpp; the
 * parts all four share are in aura_face_kit.cpp.
 *
 * Design: design2/screens/Clock.py (Clock), ClockFaces.py (ClockIdle, Clock12h,
 * ClockPhoto, ClockNight, ClockQuiet) and Extras.py (ClockSleep).
 *
 * Contract (clock_face.h): built once, never destroyed, root created hidden,
 * everything inert except the transport keys, the tick only runs while the
 * clock is up and NTP has synced.
 */
#include <Arduino.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include "aura_face_kit.h"
#include "ui_common.h"
#include "clock_screen.h"

// ═══════════════════════════════ Aura ═══════════════════════════════════════
// Player bar (_clock.py player_bar), in coordinates relative to the bar.
#define AB_X        16
#define AB_Y        384
#define AB_W        768
#define AB_H        80
#define AB_TX       88      // text column: 8 + 64 cover + 16
#define AB_TW       528     // text width with no sleep chip
#define AB_TW_SLEEP 380     // ...and with the 132 px "Until 22:15" chip beside it
#define AB_CHIP_W   132

static struct {
    lv_obj_t* root;
    lv_obj_t* day;
    // Plain ground (Clock, ClockIdle, Clock12h, ClockSleep)
    lv_obj_t* date;
    AfDigits  dg;
    AfForecast fc_line;       // while a track is loaded
    AfForecast fc_cols;       // nothing playing
    lv_obj_t* hair;
    lv_obj_t* details;
    lv_obj_t* det_val[4];
    // Over the daily photo (ClockPhoto): the date and a 175 px clock low left
    lv_obj_t* p_date;
    AfDigits  p_dg;
    AfWxNow   wx;
    // Player bar
    lv_obj_t* bar;
    AfCover   cover;
    lv_obj_t* title;
    lv_obj_t* artist;
    AfBar     prog;
    lv_obj_t* chip;
    lv_obj_t* chip_txt;
    lv_obj_t* play;
    lv_obj_t* next;
    AfNight   night;
    bool      photo;
    int       tw;             // current text width (design px)
    uint32_t  np_gen;
} A;

static void auraDeleted(lv_event_t*) {
    // The build guard keys off A.root, and every cached child dies with it.
    memset(&A, 0, sizeof(A));
}

static lv_obj_t* detailCell(lv_obj_t* parent, int x, const char* glyph, const char* label) {
    lv_obj_t* cell = afRow(parent, x, 0, 184, 32, 8, LV_FLEX_ALIGN_CENTER);
    auraIcon(cell, &font_aura_24, AU_TEXT3, glyph);
    auraLabel(cell, &font_text_14, AU_TEXT3, label, 0);
    return auraLabel(cell, &font_text_16, AU_TEXT, "", 0);
}

void buildAuraFace(lv_obj_t* parent) {
    if (A.root) return;
    A.root = afRoot(parent, &A.day);
    lv_obj_add_event_cb(A.root, auraDeleted, LV_EVENT_DELETE, nullptr);
    lv_obj_t* d = A.day;

    // Top line: date left, weather right.
    A.date = afText(d, &font_text_20, AU_TEXT2, "", 32, 22, 400, 32, LV_TEXT_ALIGN_LEFT);
    afWxNowBuild(&A.wx, d, 448, 22, 320, true);
    // 240 px digits, centred: line box at y 44, so the ink runs 79..253.
    afDigitsBuild(&A.dg, d, 240, 0, 44, 800, AF_CENTRE, AU_TEXT, AU_ACCENT);

    afForecastBuild(&A.fc_line, d, 32, 300, 736, false);
    afForecastBuild(&A.fc_cols, d, 32, 298, 736, true);
    A.hair = auraHair(d, 32, 396, 736);
    A.details = auraBox(d, 32, 412, 736, 32, AU_FILL_NONE, 0);
    A.det_val[0] = detailCell(A.details, 0,   AU_IC_SUNRISE, "Sunrise");
    A.det_val[1] = detailCell(A.details, 184, AU_IC_SUNSET,  "Sunset");
    A.det_val[2] = detailCell(A.details, 368, AU_IC_DROP,    "Humidity");
    A.det_val[3] = detailCell(A.details, 552, AU_IC_WIND,    "Wind");
    lv_obj_set_hidden(A.hair, true);
    lv_obj_set_hidden(A.details, true);

    // Over a photo the colon stays white: an accent dot reads as a stain on a
    // busy picture.
    A.p_date = afText(d, &font_text_20, AU_TEXT, "", 36, 176, 500, 26, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_hidden(A.p_date, true);
    afDigitsBuild(&A.p_dg, d, 175, 32, 198, 560, AF_LEFT, AU_TEXT, AU_TEXT);
    afDigitsShow(&A.p_dg, false);

    // ── player bar ──
    A.bar = auraBox(d, AB_X, AB_Y, AB_W, AB_H, AU_FILL_SURFACE, 20);
    afCoverBuild(&A.cover, A.bar, 8, 8, 64, &font_aura_24);
    A.tw = AB_TW;
    A.title  = afText(A.bar, &font_text_20, AU_TEXT, "", AB_TX, 13, AB_TW, 26, LV_TEXT_ALIGN_LEFT);
    A.artist = afText(A.bar, &font_text_16, AU_ACCENT, "", AB_TX, 43, AB_TW, 20, LV_TEXT_ALIGN_LEFT);
    afBarBuild(&A.prog, A.bar, AB_TX, AB_H - 9, AB_TW, 3);

    A.chip = auraBox(A.bar, AB_TX + AB_TW_SLEEP + 16, 20, AB_CHIP_W, 40, AU_FILL_RAISED, 20);
    lv_obj_set_flex_flow(A.chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(A.chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(A.chip, SX(8), LV_PART_MAIN);
    auraIcon(A.chip, &font_aura_24, AU_ACCENT, AU_IC_TIMER);
    A.chip_txt = auraLabel(A.chip, &font_text_14, AU_TEXT, "", 0);
    lv_obj_set_hidden(A.chip, true);

    const int bx = AB_W - 16 - 56;
    A.next = afKey(A.bar, AF_NEXT, bx, 12, 56);
    A.play = afKey(A.bar, AF_PLAY, bx - 8 - 56, 12, 56);
    lv_obj_set_hidden(A.bar, true);

    afNightBuild(&A.night, A.root);
    A.np_gen = UINT32_MAX;
    afInert(A.root);
}

lv_obj_t* auraFaceRoot(void) { return A.root; }

void auraFaceBackdrop(lv_obj_t* root, bool over_photo) {
    A.photo = over_photo;
    afBackdrop(root, over_photo);
}

static void auraBarSync(const AfNow* np) {
    afCoverSync(&A.cover, np);

    // A running sleep timer takes a chip out of the text column (ClockSleep).
    char until[16], buf[32];
    const int left = sonos.sleepTimerRemaining();
    const bool timer = left > 0 && auraStopTimeText(left, until, sizeof(until));
    const int tw = timer ? AB_TW_SLEEP : AB_TW;
    if (tw != A.tw) {
        A.tw = tw;
        lv_obj_set_width(A.title, SX(tw));
        lv_obj_set_width(A.artist, SX(tw));
        afBarWidth(&A.prog, tw);
    }
    if (timer) {
        snprintf(buf, sizeof(buf), "Until %s", until);
        afSet(A.chip_txt, buf);
    }
    afShow(A.chip, timer);

    // Track text only on a change: LONG_DOT rewrites the label's own copy, so
    // comparing against it would re-set (and redraw) a long title every second.
    if (np->gen != A.np_gen) {
        A.np_gen = np->gen;
        lv_label_set_text(A.title, np->title);
        lv_label_set_text(A.artist, np->artist);
    }
    afBarSet(&A.prog, np);
    afKeySync(A.play, AF_PLAY, np);
    afKeySync(A.next, AF_NEXT, np);
}

void auraFaceTick(const struct tm* now) {
    if (!A.root || !now) return;
    if (afNightSync(&A.night, A.day, now)) return;

    const AfNow* np = afNowRead();
    const bool photo = A.photo;
    const bool track = np->track;
    char buf[48];

    auraDateText(now, buf, sizeof(buf));
    afSet(photo ? A.p_date : A.date, buf);
    afShow(A.date, !photo);
    afShow(A.p_date, photo);
    afDigitsShow(&A.dg, !photo);
    afDigitsShow(&A.p_dg, photo);
    afDigitsSet(photo ? &A.p_dg : &A.dg, now);
    afWxNowSet(&A.wx, now);

    // The middle band: the next hours inline above the player while something
    // is loaded; with nothing playing, columns plus the sun / humidity / wind
    // row in the space the bar would take (ClockIdle). The photo layout keeps
    // the picture clear and shows neither.
    if (!photo && track) afForecastSet(&A.fc_line);
    else                 afShow(A.fc_line.box, false);

    const bool idle_wx = !photo && !track && auraWeatherValid();
    if (idle_wx) {
        afForecastSet(&A.fc_cols);
        afSunText(clock_wx_sunrise, buf, sizeof(buf));
        afSet(A.det_val[0], buf);
        afSunText(clock_wx_sunset, buf, sizeof(buf));
        afSet(A.det_val[1], buf);
        snprintf(buf, sizeof(buf), "%d%%", clock_wx_humidity);
        afSet(A.det_val[2], buf);
        // Open-Meteo is asked for km/h whatever the temperature unit.
        snprintf(buf, sizeof(buf), "%d km/h", clock_wx_wind);
        afSet(A.det_val[3], buf);
    } else {
        afShow(A.fc_cols.box, false);
    }
    afShow(A.hair, idle_wx);
    afShow(A.details, idle_wx);

    afShow(A.bar, track);
    if (track) auraBarSync(np);
}

// ═══════════════════════════════ Quiet ══════════════════════════════════════
static struct {
    lv_obj_t* root;
    lv_obj_t* day;
    lv_obj_t* date;
    AfDigits  dg;
    lv_obj_t* row;
    lv_obj_t* title;
    lv_obj_t* artist;
    AfBar     prog;
    AfNight   night;
    uint32_t  np_gen;
} Q;

static void quietDeleted(lv_event_t*) { memset(&Q, 0, sizeof(Q)); }

void buildQuietFace(lv_obj_t* parent) {
    if (Q.root) return;
    Q.root = afRoot(parent, &Q.day);
    lv_obj_add_event_cb(Q.root, quietDeleted, LV_EVENT_DELETE, nullptr);
    lv_obj_t* d = Q.day;

    Q.date = afText(d, &font_text_14, AU_TEXT3, "", 0, 58, 800, 18, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_letter_space(Q.date, SMIN(3), LV_PART_MAIN);
    afDigitsBuild(&Q.dg, d, 240, 0, 88, 800, AF_CENTRE, AU_TEXT, AU_ACCENT);

    Q.row = afRow(d, 0, 352, 800, 24, 10, LV_FLEX_ALIGN_CENTER);
    auraIcon(Q.row, &font_aura_24, AU_TEXT3, AU_IC_MUSIC);
    Q.title  = auraLabel(Q.row, &font_text_16, AU_TEXT2, "", 0);
    Q.artist = auraLabel(Q.row, &font_text_16, AU_TEXT3, "", 0);
    lv_obj_set_hidden(Q.row, true);
    afBarBuild(&Q.prog, d, 280, 396, 240, 4);

    afNightBuild(&Q.night, Q.root);
    Q.np_gen = UINT32_MAX;
    afInert(Q.root);
}

lv_obj_t* quietFaceRoot(void) { return Q.root; }

void quietFaceBackdrop(lv_obj_t* root, bool over_photo) { afBackdrop(root, over_photo); }

void quietFaceTick(const struct tm* now) {
    if (!Q.root || !now) return;
    if (afNightSync(&Q.night, Q.day, now)) return;

    char buf[48];
    auraDateText(now, buf, sizeof(buf));
    for (char* c = buf; *c; c++) *c = (char)toupper((unsigned char)*c);
    afSet(Q.date, buf);
    afDigitsSet(&Q.dg, now);

    const AfNow* np = afNowRead();
    afShow(Q.row, np->track);
    if (np->track && np->gen != Q.np_gen) {
        Q.np_gen = np->gen;
        // Content-sized so the row stays centred on what it actually shows.
        afFit(Q.title, np->title, 440);
        char who[140];
        snprintf(who, sizeof(who), "· %s", np->artist);
        afFit(Q.artist, who, 240);
        afShow(Q.artist, np->artist[0] != 0);
    }
    afBarSet(&Q.prog, np);
}
