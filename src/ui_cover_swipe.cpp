/**
 * Swipe left / right on the album cover = next / previous track.
 *
 * ── How it hooks in without changing what a tap does ───────────────────────
 * Nothing is made clickable. On all three players the cover and everything
 * drawn over it (placeholder, mode heroes, lyrics) is NOT clickable, so a press
 * on the cover already lands on the player screen itself, where nothing
 * listens. Two callbacks go on that screen:
 *
 *   PRESSED  - the press landed on the screen: note whether it started inside
 *              img_album's square (every theme keeps img_album at the cover's
 *              size and place, Aura's included).
 *   GESTURE  - LVGL's own swipe detection, sent to the screen once per press.
 *              Children bubble their gestures up to the screen (the Aura
 *              drawers stop theirs), so this also arrives for drags that began
 *              on a slider, a button or a modal scrim; those are refused
 *              because the press is not the screen's (lv_indev_get_active_obj()).
 *
 * A tap never moves far enough to be a gesture, so taps are untouched, and so
 * is everything that is clickable, scrollable or draggable: none of them ever
 * gets here.
 *
 * ── Guards, in order ───────────────────────────────────────────────────────
 *   left / right only; up / down are ignored
 *   a swipe that woke the screen at night only wakes it (same window and
 *     consume-once rule as Aura's wakeTap())
 *   the theme's skip button must be shown and live: hidden for radio, TV and
 *     line-in on Immersive / Amber, hidden or dimmed on Aura
 *   at most one swipe skip per COVER_SWIPE_MIN_MS
 * and then ev_next() / ev_prev(), the buttons' own handlers, so the command
 * debounce and the command queue are exactly the buttons'.
 *
 * LVGL task only, like every event callback.
 */
#include "ui_common.h"
#include "config.h"

static CoverSwipeButtons s_global_buttons = { &btn_prev, &btn_next };

static bool     s_on_cover   = false;   // the current press began on the cover
static uint32_t s_last_skip  = 0;       // millis() of the last swipe skip

static bool skipLive(lv_obj_t* b) {
    return b && !lv_obj_has_flag(b, LV_OBJ_FLAG_HIDDEN) &&
           lv_obj_has_flag(b, LV_OBJ_FLAG_CLICKABLE) &&
           !lv_obj_has_state(b, LV_STATE_DISABLED);
}

static void onPress(lv_event_t* e) {
    lv_obj_t* scr = (lv_obj_t*)lv_event_get_current_target(e);
    s_on_cover = false;
    if ((lv_obj_t*)lv_event_get_target(e) != scr) return;
    // Screens are not press-locked in LVGL, so a slider the finger slides onto
    // would take the press over (and set volume / seek on release). Lock the
    // screen for a press that starts on the cover only; every other press on
    // the bare screen gets today's behaviour back here.
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_PRESS_LOCK);
    if (!img_album || lv_obj_get_screen(img_album) != scr) return;
    lv_indev_t* in = lv_indev_active();
    if (!in) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    lv_area_t a;
    lv_obj_get_coords(img_album, &a);
    s_on_cover = (p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2);
    if (s_on_cover) lv_obj_add_flag(scr, LV_OBJ_FLAG_PRESS_LOCK);
}

static void onGesture(lv_event_t* e) {
    if (!s_on_cover) return;
    lv_obj_t* scr = (lv_obj_t*)lv_event_get_current_target(e);
    // The press belongs to a control (slider, button, drawer, scrim), not to
    // the bare screen: not a cover swipe.
    if (lv_indev_get_active_obj() != scr) return;
    lv_indev_t* in = lv_indev_active();
    if (!in) return;
    // One decision per press: LVGL can raise a second gesture in the same press
    // if the finger crosses a control and comes back.
    s_on_cover = false;
    const lv_dir_t dir = lv_indev_get_gesture_dir(in);
    if (dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) return;
    const bool next = (dir == LV_DIR_LEFT);

    if (night_wake_ms && millis() - night_wake_ms < NIGHT_WAKE_GRACE_MS) {
        night_wake_ms = 0;
        Serial.println("[SWIPE] Ignored: this touch woke the screen");
        return;
    }

    CoverSwipeButtons* b = (CoverSwipeButtons*)lv_event_get_user_data(e);
    if (!b) b = &s_global_buttons;
    lv_obj_t* btn = next ? (b->next ? *b->next : nullptr) : (b->prev ? *b->prev : nullptr);
    if (!skipLive(btn)) {
        Serial.println("[SWIPE] Ignored: this source cannot skip");
        return;
    }

    const uint32_t now = millis();
    if (s_last_skip && now - s_last_skip < COVER_SWIPE_MIN_MS) {
        Serial.println("[SWIPE] Ignored: too soon after the last swipe");
        return;
    }
    s_last_skip = now;

    Serial.printf("[SWIPE] %s\n", next ? "Next track" : "Previous track");
    if (next) ev_next(e);
    else      ev_prev(e);
}

void coverSwipeAttach(lv_obj_t* scr, CoverSwipeButtons* buttons) {
    if (!scr) return;
    lv_obj_add_event_cb(scr, onPress, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(scr, onGesture, LV_EVENT_GESTURE, buttons ? buttons : &s_global_buttons);
}
