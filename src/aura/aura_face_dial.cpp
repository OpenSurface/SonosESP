/**
 * Dial - an analogue face with the track around the rim
 * (design2/screens/ClockFaces.py dial()).
 *
 * The mock-up draws the dial as SVG. Here the ring is an lv_arc (track +
 * played part), the 60 ticks and both hands are lv_line with computed end
 * points, and the hub is a round box: flat colours, nothing rotated.
 *
 * lv_line and lv_arc take line_color / arc_color, which the shared role styles
 * do not carry, so this file keeps five small styles that mirror aura_pal. The
 * palette cannot move while the clock is up (the art task is stopped), so they
 * are re-read once per tick and rewritten only when it has changed since.
 */
#include <Arduino.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "aura_face_kit.h"
#include "ui_common.h"

#define DL_CX     240      // dial centre, design px
#define DL_CY     240
#define DL_SIZE   440
#define DL_RING_R 208      // stroke centre of the ring
#define DL_RING_W 6
#define DL_TICK_R 184      // ticks run inwards from here...
#define DL_MAJ_R  164      // ...to here every fifth minute
#define DL_MIN_R  176      // ...and to here otherwise
#define DL_HOUR_R 96
#define DL_MINS_R 148
#define DL_COL    492      // right column

static lv_style_t s_ln_text, s_ln_text2, s_ln_line, s_arc_track, s_arc_played;
static bool       s_styles = false;
static AuraPal    s_seen;

static void dialInkSync(void) {
    if (!s_styles) {
        s_styles = true;
        lv_style_t* all[] = { &s_ln_text, &s_ln_text2, &s_ln_line, &s_arc_track, &s_arc_played };
        for (lv_style_t* st : all) lv_style_init(st);
        memset(&s_seen, 0xFF, sizeof(s_seen));
    }
    if (memcmp(&s_seen, &aura_pal, sizeof(s_seen)) == 0) return;
    s_seen = aura_pal;
    lv_style_set_line_color(&s_ln_text, lv_color_hex(aura_pal.text));
    lv_style_set_line_color(&s_ln_text2, lv_color_hex(aura_pal.text2));
    lv_style_set_line_color(&s_ln_line, lv_color_hex(aura_pal.line));
    lv_style_set_arc_color(&s_arc_track, lv_color_hex(aura_pal.raised));
    lv_style_set_arc_color(&s_arc_played, lv_color_hex(aura_pal.accent));
    lv_style_t* all[] = { &s_ln_text, &s_ln_text2, &s_ln_line, &s_arc_track, &s_arc_played };
    for (lv_style_t* st : all) lv_obj_report_style_change(st);
}

// lv_line keeps a pointer to its points, so they live here, not on the stack.
static lv_point_precise_t s_tick_pts[60][2];
static lv_point_precise_t s_hour_pts[2];
static lv_point_precise_t s_min_pts[2];

static struct {
    lv_obj_t* root;
    lv_obj_t* day;
    lv_obj_t* dial;
    lv_obj_t* ring;
    lv_obj_t* hand_h;
    lv_obj_t* hand_m;
    lv_obj_t* weekday;
    lv_obj_t* date;
    AfWxNow   wx;
    lv_obj_t* title;
    lv_obj_t* artist;
    lv_obj_t* album;
    lv_obj_t* prev;
    lv_obj_t* play;
    lv_obj_t* next;
    lv_obj_t* remain;
    AfNight   night;
    int       hand_key;       // hour*60+minute the hands were drawn for
    int32_t   ring_val;
    uint32_t  np_gen;
    bool      np_track;
} G;

static void dialDeleted(lv_event_t*) { memset(&G, 0, sizeof(G)); }

// Angle in degrees clockwise from twelve, radius in panel px, about the dial's
// own centre. Radii go through SMIN so the dial stays round on the 7".
static void dialPoint(float deg, int32_t r, lv_point_precise_t* p) {
    const float a = deg * (float)M_PI / 180.0f;
    const int32_t c = SMIN(DL_SIZE) / 2;
    p->x = (lv_value_precise_t)lroundf(c + r * sinf(a));
    p->y = (lv_value_precise_t)lroundf(c - r * cosf(a));
}

static lv_obj_t* dialLine(lv_obj_t* parent, int width, lv_style_t* ink) {
    lv_obj_t* l = lv_line_create(parent);
    lv_obj_remove_style_all(l);
    lv_obj_set_style_line_width(l, SMIN(width), LV_PART_MAIN);
    lv_obj_set_style_line_rounded(l, true, LV_PART_MAIN);
    lv_obj_add_style(l, ink, LV_PART_MAIN);
    return l;
}

static void dialHands(int hour, int minute) {
    dialPoint(0, 0, &s_hour_pts[0]);
    dialPoint(((hour % 12) + minute / 60.0f) * 30.0f, SMIN(DL_HOUR_R), &s_hour_pts[1]);
    dialPoint(0, 0, &s_min_pts[0]);
    dialPoint(minute * 6.0f, SMIN(DL_MINS_R), &s_min_pts[1]);
    // Re-setting the same arrays is what refreshes the line's size and redraw.
    lv_line_set_points(G.hand_h, s_hour_pts, 2);
    lv_line_set_points(G.hand_m, s_min_pts, 2);
}

void buildDialFace(lv_obj_t* parent) {
    if (G.root) return;
    G.root = afRoot(parent, &G.day);
    lv_obj_add_event_cb(G.root, dialDeleted, LV_EVENT_DELETE, nullptr);
    dialInkSync();
    lv_obj_t* d = G.day;

    const int32_t ds = SMIN(DL_SIZE);
    G.dial = auraBox(d, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(G.dial, ds, ds);
    lv_obj_set_pos(G.dial, SX(DL_CX) - ds / 2, SY(DL_CY) - ds / 2);

    // The ring: the whole track, and the played part from twelve o'clock.
    G.ring = lv_arc_create(G.dial);
    lv_obj_remove_style_all(G.ring);
    lv_obj_set_size(G.ring, SMIN(2 * DL_RING_R + DL_RING_W), SMIN(2 * DL_RING_R + DL_RING_W));
    lv_obj_center(G.ring);
    lv_arc_set_rotation(G.ring, 270);
    lv_arc_set_bg_angles(G.ring, 0, 360);
    lv_arc_set_range(G.ring, 0, 1000);
    lv_arc_set_value(G.ring, 0);
    lv_obj_set_style_arc_width(G.ring, SMIN(DL_RING_W), LV_PART_MAIN);
    lv_obj_set_style_arc_width(G.ring, SMIN(DL_RING_W), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(G.ring, true, LV_PART_INDICATOR);
    lv_obj_add_style(G.ring, &s_arc_track, LV_PART_MAIN);
    lv_obj_add_style(G.ring, &s_arc_played, LV_PART_INDICATOR);
    G.ring_val = 0;

    // Ticks: each line sits at its own corner so its box (and every redraw it
    // takes part in) is only as big as the tick, not the whole dial.
    for (int i = 0; i < 60; i++) {
        const bool major = (i % 5) == 0;
        lv_point_precise_t a, b;
        dialPoint(i * 6.0f, SMIN(DL_TICK_R), &a);
        dialPoint(i * 6.0f, SMIN(major ? DL_MAJ_R : DL_MIN_R), &b);
        const int32_t pad = SMIN(major ? 4 : 2);
        const int32_t ox = (a.x < b.x ? a.x : b.x) - pad;
        const int32_t oy = (a.y < b.y ? a.y : b.y) - pad;
        s_tick_pts[i][0].x = a.x - ox;  s_tick_pts[i][0].y = a.y - oy;
        s_tick_pts[i][1].x = b.x - ox;  s_tick_pts[i][1].y = b.y - oy;
        lv_obj_t* t = dialLine(G.dial, major ? 4 : 2, major ? &s_ln_text2 : &s_ln_line);
        lv_line_set_points(t, s_tick_pts[i], 2);
        lv_obj_set_pos(t, ox, oy);
    }

    G.hand_h = dialLine(G.dial, 10, &s_ln_text);
    G.hand_m = dialLine(G.dial, 6, &s_ln_text);
    G.hand_key = -1;
    dialHands(0, 0);
    // Hands stay hidden until the first real time (the tick waits for NTP).
    lv_obj_set_hidden(G.hand_h, true);
    lv_obj_set_hidden(G.hand_m, true);

    lv_obj_t* hub = auraBox(G.dial, -1, -1, -1, -1, AU_FILL_ACCENT, 999);
    lv_obj_set_size(hub, SMIN(18), SMIN(18));
    lv_obj_center(hub);

    // ── right column ──
    G.weekday = afText(d, &font_text_20, AU_TEXT2, "", DL_COL, 36, 284, 26, LV_TEXT_ALIGN_LEFT);
    G.date    = afText(d, &font_text_32, AU_TEXT, "", DL_COL, 64, 284, 40, LV_TEXT_ALIGN_LEFT);
    afWxNowBuild(&G.wx, d, DL_COL, 120, 284, false);
    auraHair(d, DL_COL, 176, 284);
    lv_obj_t* cap = afText(d, &font_text_12, AU_TEXT3, "NOW PLAYING", DL_COL, 198, 284, 16,
                           LV_TEXT_ALIGN_LEFT);
    lv_obj_set_style_text_letter_space(cap, SMIN(2), LV_PART_MAIN);
    G.title  = afText(d, &font_text_20, AU_TEXT, "", DL_COL, 222, 284, 26, LV_TEXT_ALIGN_LEFT);
    G.artist = afText(d, &font_text_16, AU_ACCENT, "", DL_COL, 252, 284, 20, LV_TEXT_ALIGN_LEFT);
    G.album  = afText(d, &font_text_14, AU_TEXT3, "", DL_COL, 278, 284, 18, LV_TEXT_ALIGN_LEFT);

    G.prev = afKey(d, AF_PREV, DL_COL - 12, 372, 56);
    G.play = afKey(d, AF_PLAY, DL_COL + 60, 364, 72);
    G.next = afKey(d, AF_NEXT, DL_COL + 148, 372, 56);
    G.remain = afText(d, &font_text_16, AU_TEXT3, "", DL_COL + 204, 390, 80, 20, LV_TEXT_ALIGN_RIGHT);

    afNightBuild(&G.night, G.root);
    G.np_gen = UINT32_MAX;
    afInert(G.root);
}

lv_obj_t* dialFaceRoot(void) { return G.root; }

void dialFaceBackdrop(lv_obj_t* root, bool over_photo) { afBackdrop(root, over_photo); }

void dialFaceTick(const struct tm* now) {
    if (!G.root || !now) return;
    if (afNightSync(&G.night, G.day, now)) return;
    dialInkSync();

    const int key = now->tm_hour * 60 + now->tm_min;
    if (key != G.hand_key) {
        G.hand_key = key;
        dialHands(now->tm_hour, now->tm_min);
        afShow(G.hand_h, true);
        afShow(G.hand_m, true);
    }

    // "Sunday" over "13 December": the one date string, split at its first space.
    char buf[48];
    auraDateText(now, buf, sizeof(buf));
    char* sp = strchr(buf, ' ');
    if (sp) {
        *sp = 0;
        afSet(G.date, sp + 1);
    }
    afSet(G.weekday, buf);
    afWxNowSet(&G.wx, now);

    const AfNow* np = afNowRead();
    if (np->gen != G.np_gen || np->track != G.np_track) {
        G.np_gen = np->gen;
        G.np_track = np->track;
        if (np->track) {
            lv_label_set_text(G.title, np->title);
            lv_label_set_text(G.artist, np->artist);
            lv_label_set_text(G.album, np->album);
            auraSetInk(G.title, AU_TEXT);
            auraSetInk(G.artist, AU_ACCENT);
        } else {
            lv_label_set_text(G.title, np->dev ? "Nothing playing" : "No speaker");
            lv_label_set_text(G.artist, np->room);
            lv_label_set_text(G.album, "");
            auraSetInk(G.title, AU_TEXT3);
            auraSetInk(G.artist, AU_TEXT3);
        }
    }
    afKeySync(G.prev, AF_PREV, np);
    afKeySync(G.play, AF_PLAY, np);
    afKeySync(G.next, AF_NEXT, np);

    // The rim is the track: the played part in the accent, nothing for a live
    // stream or an empty queue.
    const bool timed = np->track && np->dur > 0;
    const int32_t v = timed ? (int32_t)((int64_t)np->pos * 1000 / np->dur) : 0;
    if (v != G.ring_val) {
        G.ring_val = v;
        lv_arc_set_value(G.ring, v);
    }
    afShow(G.remain, timed);
    if (timed) {
        buf[0] = '-';
        afFmtTime(np->dur - np->pos, buf + 1, sizeof(buf) - 1);
        afSet(G.remain, buf);
    }
}
