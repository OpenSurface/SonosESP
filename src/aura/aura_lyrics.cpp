/**
 * Aura lyrics - the reel over the cover.
 *
 * lyrics.cpp owns the fetch and the clock; this file only draws. Its own
 * overlay is created into a hidden sink, as Immersive does, because
 * updateLyricsDisplay() does nothing without one, and that call is what
 * records the position this reel follows.
 *
 * ── What it looks like ──────────────────────────────────────────────────────
 * Every line in one size, so a line never changes shape as it moves. The
 * current line is white, the next two are dimmed, what has been sung dimmer
 * still, all over the ground at 88 % so the cover glows through. When the line
 * changes the reel slides up as a wave - each line below the current a beat
 * behind the one above - and the outgoing and incoming lines trade brightness
 * on the same curve. The lines at the rim are the dimmest by role, so the
 * reel needs no gradient edges (which band in RGB565: tried, and they did).
 *
 * A break: a line stays lit for a reading time (LY_HOLD_*). If the next line
 * is still LY_GAP_MIN_MS or more away after that, three dots take the current
 * place and fill one by one as the next line comes, breathing while they wait.
 * A break longer than LY_LEAD_MS gives the cover back until the dots are due;
 * so does the intro, and the end of the song.
 *
 * ── How the motion stays continuous ─────────────────────────────────────────
 * The reel is a window of LY_SLOTS lines around the current one, rebuilt on
 * every change. Items carry keys in song order: line i is 2i+1, the dots
 * standing before line i are 2i. Before a rebuild the pivot (the new current
 * key, or the nearest key above it that is on screen) is measured where it is
 * DRAWN, in-flight translation included, with every item's opacity; after it,
 * everything is translated by the difference and eased back to rest, starting
 * from the opacity it had. A fast verse that changes line mid-slide carries on
 * from where it is, rather than snapping back to restart.
 *
 * Cost: one 40 ms timer that compares a key and returns, plus the slide itself
 * (~0.7 s per line change, the cover area only).
 */
#include "ui_common.h"
#include "ui_fonts.h"
#include "aura.h"
#include "aura_ui.h"
#include "lyrics.h"
#include "aura_devnav.h"
#include <limits.h>
#include <math.h>
#include <string.h>

// ── Geometry, design px inside the 420 px cover ─────────────────────────────
#define LY_PAD        28      // the text column is 364 px
#define LY_W          364
#define LY_GAP        20      // between lines
#define LY_ANCHOR     120     // the current line's top
#define LY_DOT        12
#define LY_DOT_GAP    12
#define LY_DOTS_H     40      // the dots' row: about one line of text
#define LY_RISE       32      // an entrance rises this far as it fades in

// ── Timing ──────────────────────────────────────────────────────────────────
#define LY_TICK_MS    40
#define LY_SLIDE_MS   560
#define LY_STAGGER_MS 50      // each line below the current starts this much later
#define LY_STAGGER_N  4
#define LY_SHOW_MS    320
#define LY_LEAD_MS    8000    // dots come up at most this long before a line
#define LY_GAP_MIN_MS 5000    // a break shorter than this keeps the line lit
#define LY_HOLD_MIN   3000    // a line's reading time: 3 s + 45 ms a character,
#define LY_HOLD_CHAR  45      // at most 6.5 s
#define LY_HOLD_MAX   6500
#define LY_END_HOLD   5000    // the last line, at least this long
#define LY_BREATH_MS  1600

// ── Ink ─────────────────────────────────────────────────────────────────────
#define LY_SCRIM_OPA  224     // the ground at 88 % over the cover
#define OPA_CUR       255
#define OPA_NEXT      120
#define OPA_FAR       80
#define OPA_PAST      66
#define OPA_DOT_DIM   70

#define LY_SLOTS      8       // two back, the current, five ahead
#define LY_BACK       2
#define LY_ITEMS      (LY_SLOTS + 1)   // the labels, then the dots
#define KEY_NONE      INT_MIN

// ── State. Nulled by onViewDelete(). ────────────────────────────────────────
static lv_obj_t*   s_view  = nullptr;  // the scrim over the cover; clips the reel
static lv_obj_t*   s_reel  = nullptr;  // flex column of lines
static lv_obj_t*   s_line[LY_SLOTS] = { nullptr };
static lv_obj_t*   s_dots  = nullptr;
static lv_obj_t*   s_dot[3] = { nullptr };
static lv_timer_t* s_timer = nullptr;
static int         s_key[LY_SLOTS];
static bool        s_allow = false;    // the toggle and the player's mode
static bool        s_shown = false;    // the view is up or on its way up
static int         s_cur   = KEY_NONE; // the key in the current place
static int         s_dots_line = -1;   // the line the dots stand before; keeps its space once passed
static uint32_t    s_gen   = 0;
static int         s_gap_from = 0, s_gap_to = 1;   // the dots fill across this, ms
static uint8_t     s_dot_opa[3] = { 0, 0, 0 };

// The slide: item j starts s_delay[j] ms in, runs LY_SLIDE_MS, from s_off px
// below its rest and s_from[j] opacity, to rest and s_to[j].
static int32_t     s_off = 0;
static uint16_t    s_delay[LY_ITEMS];
static uint8_t     s_from[LY_ITEMS], s_to[LY_ITEMS];

static inline float easeOut(float p) {
    const float q = 1.0f - p;
    return 1.0f - q * q * q;
}

static lv_obj_t* item(int j) { return j < LY_SLOTS ? s_line[j] : s_dots; }

static int itemKey(int j) {
    if (j < LY_SLOTS) return s_key[j];
    return (s_dots_line >= 0 && !lv_obj_has_flag(s_dots, LV_OBJ_FLAG_HIDDEN)) ? 2 * s_dots_line : KEY_NONE;
}

static bool itemLive(int j) {
    lv_obj_t* o = item(j);
    return o && itemKey(j) != KEY_NONE && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static uint8_t itemOpa(int j) {
    return j < LY_SLOTS ? lv_obj_get_style_text_opa(s_line[j], LV_PART_MAIN)
                        : lv_obj_get_style_opa(s_dots, LV_PART_MAIN);
}

static void setItemOpa(int j, uint8_t o) {
    if (itemOpa(j) == o) return;
    if (j < LY_SLOTS) lv_obj_set_style_text_opa(s_line[j], o, LV_PART_MAIN);
    else              lv_obj_set_style_opa(s_dots, o, LV_PART_MAIN);
}

static int32_t topOf(lv_obj_t* o) {
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    return a.y1;
}

// The brightness a key has with `cur` in the current place. Passed dots go
// dark but keep their room, so the lines around them do not jump.
static uint8_t roleOpa(int key, int cur) {
    if (cur == KEY_NONE || key == KEY_NONE) return 0;
    if (key == cur) return OPA_CUR;
    if ((key & 1) == 0) return 0;
    if (key < cur) return OPA_PAST;
    return key - cur <= 4 ? OPA_NEXT : OPA_FAR;   // the next two lines
}

// ── Where the song is ───────────────────────────────────────────────────────
static int holdFor(int i) {
    int h = LY_HOLD_MIN + (int)strlen(lyricsLineText(i)) * LY_HOLD_CHAR;
    return h > LY_HOLD_MAX ? LY_HOLD_MAX : h;
}

// The key for the current place, or KEY_NONE to give the cover back. Sets the
// dots' span when the answer is a break.
static int wantKey(int pos) {
    const int n = lyric_count;
    int idx = -1;
    for (int i = 0; i < n; i++) {
        if (lyricsLineTimeMs(i) <= pos) idx = i;
        else break;
    }
    if (idx < 0) {   // the intro
        const int t0 = lyricsLineTimeMs(0);
        if (t0 - pos > LY_LEAD_MS) return KEY_NONE;
        s_gap_from = t0 > LY_LEAD_MS ? t0 - LY_LEAD_MS : 0;
        s_gap_to = t0;
        return 0;
    }
    const int t = lyricsLineTimeMs(idx);
    const int hold = holdFor(idx);
    if (idx == n - 1) return pos - t > (hold > LY_END_HOLD ? hold : LY_END_HOLD) ? KEY_NONE : 2 * idx + 1;
    const int tn = lyricsLineTimeMs(idx + 1);
    if (tn - t - hold < LY_GAP_MIN_MS || pos - t < hold) return 2 * idx + 1;
    if (tn - pos > LY_LEAD_MS) return KEY_NONE;
    s_gap_from = (t + hold > tn - LY_LEAD_MS) ? t + hold : tn - LY_LEAD_MS;
    s_gap_to = tn;
    return 2 * (idx + 1);
}

// ── The window ──────────────────────────────────────────────────────────────
static void fillWindow(int cur) {
    const int n = lyric_count;
    int first = (cur >> 1) - LY_BACK;
    if (first < 0) first = 0;
    for (int s = 0; s < LY_SLOTS; s++) {
        const int line = first + s;
        lv_obj_t* l = s_line[s];
        if (line < n) {
            const char* t = lyricsLineText(line);
            if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
            lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
            s_key[s] = 2 * line + 1;
        } else {
            lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
            s_key[s] = KEY_NONE;
        }
    }
    if ((cur & 1) == 0) s_dots_line = cur >> 1;   // a new break: the dots move to it
    const int dl = s_dots_line;
    if (dl >= first && dl < first + LY_SLOTS && dl < n) {
        // Children are the labels in order with the dots among them, so the
        // dots' index is the number of labels above them.
        lv_obj_move_to_index(s_dots, dl - first);
        lv_obj_remove_flag(s_dots, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_dots, LV_OBJ_FLAG_HIDDEN);
    }
}

// ── The slide ───────────────────────────────────────────────────────────────
static void slideStep(void* var, int32_t ms) {
    (void)var;
    for (int j = 0; j < LY_ITEMS; j++) {
        if (!itemLive(j)) continue;
        float p = (float)(ms - s_delay[j]) / LY_SLIDE_MS;
        if (p < 0) p = 0;
        if (p > 1) p = 1;
        const float e = easeOut(p);
        lv_obj_t* o = item(j);
        const int32_t ty = (int32_t)(s_off * (1.0f - e));
        if (lv_obj_get_style_translate_y(o, LV_PART_MAIN) != ty)
            lv_obj_set_style_translate_y(o, ty, LV_PART_MAIN);
        setItemOpa(j, (uint8_t)(s_from[j] + (s_to[j] - s_from[j]) * e));
    }
}

static void slideDone(lv_anim_t*) {
    slideStep(nullptr, LY_SLIDE_MS + LY_STAGGER_N * LY_STAGGER_MS);
}

// Put `cur` in the current place. `slide` = the view is on screen, so move
// from where things are drawn; otherwise rise into place as the view fades in.
static void goTo(int cur, bool slide) {
    // 1. The old state, as drawn.
    int     wasKey[LY_ITEMS];
    uint8_t wasOpa[LY_ITEMS];
    int     nw = 0;
    int     pivot = KEY_NONE;
    int32_t pivotY = 0;
    if (slide && s_cur != KEY_NONE) {
        for (int j = 0; j < LY_ITEMS; j++) {
            if (!itemLive(j)) continue;
            wasKey[nw] = itemKey(j);
            wasOpa[nw] = itemOpa(j);
            nw++;
            const int k = itemKey(j);
            if (k <= cur && (pivot == KEY_NONE || k > pivot)) {
                pivot = k;
                pivotY = topOf(item(j));
            }
        }
    }
    lv_anim_delete(s_reel, slideStep);
    const int prev = s_cur;
    s_cur = cur;

    // 2. The new window at rest, the current item on the anchor.
    fillWindow(cur);
    for (int j = 0; j < LY_ITEMS; j++) lv_obj_set_style_translate_y(item(j), 0, LV_PART_MAIN);
    lv_obj_update_layout(s_reel);
    int32_t curTop = 0;
    for (int j = 0; j < LY_ITEMS; j++)
        if (itemLive(j) && itemKey(j) == cur) curTop = topOf(item(j)) - topOf(s_reel);
    lv_obj_set_y(s_reel, SMIN(LY_ANCHOR) - curTop);
    lv_obj_update_layout(s_reel);

    // 3. Where everything starts from.
    bool moved = false;
    if (pivot != KEY_NONE) {
        for (int j = 0; j < LY_ITEMS; j++) {
            if (itemLive(j) && itemKey(j) == pivot) {
                s_off = pivotY - topOf(item(j));
                moved = true;
            }
        }
    }
    if (!moved) s_off = SMIN(LY_RISE);

    for (int j = 0; j < LY_ITEMS; j++) {
        if (!itemLive(j)) continue;
        const int k = itemKey(j);
        s_to[j] = roleOpa(k, cur);
        s_from[j] = moved ? roleOpa(k, prev) : 0;
        for (int w = 0; w < nw; w++)
            if (wasKey[w] == k) s_from[j] = wasOpa[w];
        s_delay[j] = 0;
    }
    // The wave: an item below the current starts one beat later for each
    // live item between them, the dots counted among the lines.
    for (int j = 0; j < LY_ITEMS; j++) {
        if (!itemLive(j) || itemKey(j) <= cur) continue;
        int rank = 0;
        for (int i = 0; i < LY_ITEMS; i++)
            if (itemLive(i) && itemKey(i) > cur && itemKey(i) <= itemKey(j)) rank++;
        if (rank > LY_STAGGER_N) rank = LY_STAGGER_N;
        s_delay[j] = (uint16_t)(rank * LY_STAGGER_MS);
    }

    slideStep(nullptr, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_reel);
    lv_anim_set_exec_cb(&a, slideStep);
    lv_anim_set_values(&a, 0, LY_SLIDE_MS + LY_STAGGER_N * LY_STAGGER_MS);
    lv_anim_set_duration(&a, LY_SLIDE_MS + LY_STAGGER_N * LY_STAGGER_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_set_completed_cb(&a, slideDone);
    lv_anim_start(&a);
}

// ── The dots: fill one by one across the break, breathing ──────────────────
static void paintDots(int pos) {
    const int span = s_gap_to - s_gap_from;
    float p = span > 0 ? (float)(pos - s_gap_from) / span : 1.0f;
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    const float ph = (float)(lv_tick_get() % LY_BREATH_MS) / LY_BREATH_MS;
    const float breath = 0.80f + 0.20f * (0.5f - 0.5f * cosf(ph * 6.2831853f));
    for (int k = 0; k < 3; k++) {
        float f = p * 3 - k;
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        const uint8_t o = (uint8_t)((OPA_DOT_DIM + (255 - OPA_DOT_DIM) * f) * breath);
        if (o != s_dot_opa[k]) {
            s_dot_opa[k] = o;
            lv_obj_set_style_bg_opa(s_dot[k], o, LV_PART_MAIN);
        }
    }
}

// ── Showing and hiding the whole view ───────────────────────────────────────
static void viewOpa(void* v, int32_t o) {
    lv_obj_set_style_opa((lv_obj_t*)v, (lv_opa_t)o, LV_PART_MAIN);
}

static void viewHidden(lv_anim_t* a) {
    lv_obj_add_flag((lv_obj_t*)a->var, LV_OBJ_FLAG_HIDDEN);
}

static void showView(bool on) {
    if (!s_view || on == s_shown) return;
    s_shown = on;
    lv_anim_delete(s_view, viewOpa);
    const bool hidden = lv_obj_has_flag(s_view, LV_OBJ_FLAG_HIDDEN);
    if (on && hidden) lv_obj_set_style_opa(s_view, LV_OPA_TRANSP, LV_PART_MAIN);
    if (!on && hidden) return;
    lv_obj_remove_flag(s_view, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_view);
    lv_anim_set_exec_cb(&a, viewOpa);
    lv_anim_set_values(&a, lv_obj_get_style_opa(s_view, LV_PART_MAIN), on ? LV_OPA_COVER : LV_OPA_TRANSP);
    lv_anim_set_duration(&a, LY_SHOW_MS);
    lv_anim_set_path_cb(&a, on ? lv_anim_path_ease_out : lv_anim_path_ease_in);
    if (!on) lv_anim_set_completed_cb(&a, viewHidden);
    lv_anim_start(&a);
}

// ── The clock ───────────────────────────────────────────────────────────────
static void tickCb(lv_timer_t*) {
    if (!s_view || lv_obj_get_screen(s_view) != lv_screen_active()) return;
    if (lyrics_gen != s_gen) {
        // A new song (or none): start clean. What is on screen fades with it.
        s_gen = lyrics_gen;
        lv_anim_delete(s_reel, slideStep);
        s_cur = KEY_NONE;
        s_dots_line = -1;
    }
    const bool have = s_allow && lyrics_enabled && lyrics_ready && lyric_count > 0;
    const int pos = lyricsPositionMs();
    const int key = have ? wantKey(pos) : KEY_NONE;
#if AURA_DEV_NAV
    static int s_dbg_key = -12345;
    if (key != s_dbg_key) {
        s_dbg_key = key;
        Serial.printf("[LYR] key=%d pos=%d allow=%d en=%d ready=%d n=%d t0=%d\n", key == KEY_NONE ? -1 : key, pos,
                      s_allow, lyrics_enabled, (int)lyrics_ready, lyric_count, lyricsLineTimeMs(0));
    }
#endif
    if (key == KEY_NONE) {
        showView(false);
        return;
    }
    // Up first (at nothing, if it was hidden), so the window is measured on a
    // laid-out view; slide only if it was already being seen.
    const bool seen = s_shown && !lv_obj_has_flag(s_view, LV_OBJ_FLAG_HIDDEN);
    showView(true);
    if (key != s_cur) goTo(key, seen);
    if ((s_cur & 1) == 0) paintDots(pos);
}

static void onViewDelete(lv_event_t* e) {
    if ((lv_obj_t*)lv_event_get_target(e) != s_view) return;
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = nullptr;
    s_view = s_reel = s_dots = nullptr;
    for (lv_obj_t*& l : s_line) l = nullptr;
    for (lv_obj_t*& d : s_dot) d = nullptr;
    s_shown = false;
    s_cur = KEY_NONE;
    s_dots_line = -1;
}

// ── Public ──────────────────────────────────────────────────────────────────
void auraLyricsAllow(bool on) {
    s_allow = on;
    if (!on) showView(false);
}

void auraLyricsBuild(lv_obj_t* cover) {
    // lyrics.cpp's overlay, never shown: updateLyricsDisplay() needs it to run.
    lv_obj_t* sink = auraBox(cover, -1, -1, 2, 2, AU_FILL_NONE, 0);
    lv_obj_add_flag(sink, LV_OBJ_FLAG_HIDDEN);
    createLyricsOverlay(sink);   // exactly once per build: lyrics.cpp keeps one pointer

    s_view = auraBox(cover, -1, -1, -1, -1, AU_FILL_BG, 0);
    lv_obj_set_size(s_view, ART_PX, ART_PX);
    lv_obj_set_pos(s_view, 0, 0);
    lv_obj_set_style_bg_opa(s_view, LY_SCRIM_OPA, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, SMIN(16), LV_PART_MAIN);
    lv_obj_set_style_clip_corner(s_view, true, LV_PART_MAIN);
    lv_obj_add_flag(s_view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_view, onViewDelete, LV_EVENT_DELETE, nullptr);

    s_reel = auraBox(s_view, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_pos(s_reel, SMIN(LY_PAD), SMIN(LY_ANCHOR));
    lv_obj_set_size(s_reel, SMIN(LY_W), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_reel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_reel, SMIN(LY_GAP), LV_PART_MAIN);
    for (int s = 0; s < LY_SLOTS; s++) {
        lv_obj_t* l = auraLabel(s_reel, &font_text_32, AU_TEXT, "", 0);
        lv_obj_set_width(l, SMIN(LY_W));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_line_space(l, SMIN(2), LV_PART_MAIN);
        lv_obj_set_style_text_opa(l, 0, LV_PART_MAIN);
        lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        s_line[s] = l;
        s_key[s] = KEY_NONE;
    }
    s_dots = auraBox(s_reel, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(s_dots, SMIN(LY_W), SMIN(LY_DOTS_H));
    lv_obj_set_flex_flow(s_dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_dots, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_dots, SMIN(LY_DOT_GAP), LV_PART_MAIN);
    lv_obj_set_style_pad_left(s_dots, SMIN(2), LV_PART_MAIN);
    for (int k = 0; k < 3; k++) {
        s_dot[k] = auraBox(s_dots, -1, -1, -1, -1, AU_FILL_TEXT2, 999);
        lv_obj_set_size(s_dot[k], SMIN(LY_DOT), SMIN(LY_DOT));
        lv_obj_set_style_bg_opa(s_dot[k], OPA_DOT_DIM, LV_PART_MAIN);
        s_dot_opa[k] = OPA_DOT_DIM;
    }
    lv_obj_set_style_opa(s_dots, 0, LV_PART_MAIN);
    lv_obj_add_flag(s_dots, LV_OBJ_FLAG_HIDDEN);

    s_shown = false;
    s_cur = KEY_NONE;
    s_dots_line = -1;
    s_gen = lyrics_gen - 1;   // the first tick starts clean
    s_timer = lv_timer_create(tickCb, LY_TICK_MS, nullptr);
}
