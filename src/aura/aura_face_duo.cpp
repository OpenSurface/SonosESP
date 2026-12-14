/**
 * Duo - the cover beside the clock, with full play controls. The default face:
 * the clock and the player in one screen (design2/screens/ClockFaces.py duo()).
 *
 * The cover is a second view of art_dsc at 296 px. The art task is stopped for
 * the clock session, so when the track changes under the clock the cover gives
 * way to the placeholder rather than showing the previous album.
 */
#include <Arduino.h>
#include <string.h>
#include <stdio.h>
#include "aura_face_kit.h"
#include "ui_common.h"

#define DUO_CX 352     // right column

static struct {
    lv_obj_t* root;
    lv_obj_t* day;
    AfCover   cover;
    lv_obj_t* date;
    AfDigits  dg;
    AfWxNow   wx;
    AfForecast fc;
    lv_obj_t* title;
    lv_obj_t* artist;
    lv_obj_t* prev;
    lv_obj_t* play;
    lv_obj_t* next;
    AfBar     prog;
    lv_obj_t* elapsed;
    lv_obj_t* remain;
    AfNight   night;
    uint32_t  np_gen;
    bool      np_track;
} D;

static void duoDeleted(lv_event_t*) { memset(&D, 0, sizeof(D)); }

void buildDuoFace(lv_obj_t* parent) {
    if (D.root) return;
    D.root = afRoot(parent, &D.day);
    lv_obj_add_event_cb(D.root, duoDeleted, LV_EVENT_DELETE, nullptr);
    lv_obj_t* d = D.day;

    afCoverBuild(&D.cover, d, 24, 24, 296, &font_aura_40);
    // A 1 px line keeps a pale cover from bleeding into the ground.
    lv_obj_t* edge = auraBox(d, 24, 24, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(edge, SMIN(296), SMIN(296));
    lv_obj_add_style(edge, &aura_st_border, LV_PART_MAIN);

    D.date = afText(d, &font_text_20, AU_TEXT2, "", DUO_CX + 6, 26, 400, 26, LV_TEXT_ALIGN_LEFT);
    afDigitsBuild(&D.dg, d, 140, DUO_CX, 52, 424, AF_LEFT, AU_TEXT, AU_ACCENT);
    afWxNowBuild(&D.wx, d, DUO_CX + 6, 190, 400, false);
    afForecastBuild(&D.fc, d, DUO_CX, 240, 424, true);

    D.title  = afText(d, &font_text_24, AU_TEXT, "", 24, 340, 500, 30, LV_TEXT_ALIGN_LEFT);
    D.artist = afText(d, &font_text_20, AU_ACCENT, "", 24, 374, 500, 26, LV_TEXT_ALIGN_LEFT);
    D.prev = afKey(d, AF_PREV, 568, 342, 56);
    D.play = afKey(d, AF_PLAY, 636, 338, 64);
    D.next = afKey(d, AF_NEXT, 712, 342, 56);

    afBarBuild(&D.prog, d, 24, 428, 752, 4);
    D.elapsed = afText(d, &font_text_14, AU_TEXT2, "", 24, 442, 100, 18, LV_TEXT_ALIGN_LEFT);
    D.remain  = afText(d, &font_text_14, AU_TEXT3, "", 676, 442, 100, 18, LV_TEXT_ALIGN_RIGHT);

    afNightBuild(&D.night, D.root);
    D.np_gen = UINT32_MAX;
    afInert(D.root);
}

lv_obj_t* duoFaceRoot(void) { return D.root; }

void duoFaceBackdrop(lv_obj_t* root, bool over_photo) { afBackdrop(root, over_photo); }

void duoFaceTick(const struct tm* now) {
    if (!D.root || !now) return;
    if (afNightSync(&D.night, D.day, now)) return;

    char buf[48];
    auraDateText(now, buf, sizeof(buf));
    afSet(D.date, buf);
    afDigitsSet(&D.dg, now);
    afWxNowSet(&D.wx, now);
    afForecastSet(&D.fc);

    const AfNow* np = afNowRead();
    afCoverSync(&D.cover, np);

    // Nothing loaded: the room in place of the artist, the keys greyed out (a
    // tap on them then leaves the clock like anywhere else).
    if (np->gen != D.np_gen || np->track != D.np_track) {
        D.np_gen = np->gen;
        D.np_track = np->track;
        if (np->track) {
            lv_label_set_text(D.title, np->title);
            lv_label_set_text(D.artist, np->artist);
            auraSetInk(D.title, AU_TEXT);
            auraSetInk(D.artist, AU_ACCENT);
        } else {
            lv_label_set_text(D.title, np->dev ? "Nothing playing" : "No speaker");
            lv_label_set_text(D.artist, np->room);
            auraSetInk(D.title, AU_TEXT3);
            auraSetInk(D.artist, AU_TEXT3);
        }
    }
    afKeySync(D.prev, AF_PREV, np);
    afKeySync(D.play, AF_PLAY, np);
    afKeySync(D.next, AF_NEXT, np);

    afBarSet(&D.prog, np);
    const bool timed = np->track && np->dur > 0;
    afShow(D.elapsed, timed);
    afShow(D.remain, timed);
    if (timed) {
        afFmtTime(np->pos, buf, sizeof(buf));
        afSet(D.elapsed, buf);
        buf[0] = '-';
        afFmtTime(np->dur - np->pos, buf + 1, sizeof(buf) - 1);
        afSet(D.remain, buf);
    }
}
