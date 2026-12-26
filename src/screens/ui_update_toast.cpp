/**
 * Update toast — "Version 2.5.0 is ready", top centre, tap to open
 * Settings > System, where the install starts. Drawn with the Aura kit (an
 * Aura surface pill, accent disc, Update chip), so it follows the palette.
 *
 * ── Why lv_layer_top() and not a child of scr_main ──────────────────────────
 * The toast has to outlive whatever is on screen. themeSet() deletes and
 * rebuilds the entire player, every settings screen is its own lv_obj, and the
 * clock screensaver loads a different screen again — a toast parented to any of
 * them would either vanish mid-animation or leave a dangling pointer behind,
 * which is the bug class the sb_docks registry exists to work around.
 *
 * lv_layer_top() is per-display, not per-screen: it draws above every screen and
 * nothing deletes it. That also means the toast survives the user navigating
 * while it is up, which is the correct behaviour — the notice is about the
 * device, not about the page.
 *
 * ── Why it is click-through when hidden ─────────────────────────────────────
 * The top layer covers the whole display. Left clickable it would swallow every
 * touch on the player underneath, so the layer itself never takes input and only
 * the pill is clickable, and only while it is shown.
 */

#include "ui_common.h"
#include "i18n.h"
#include "ui_fonts.h"
#include "aura.h"
#include "aura_ui.h"

// Lives here, not in config.h: SY() comes from ui_scale.h, which includes
// config.h and not the other way round, so this was the one macro in
// config.h that only compiled because every user happened to pull in
// ui_scale.h first. It is layout, not configuration.
#define UPDATE_TOAST_Y  SY(14)   // resting distance from the top edge
#define UPDATE_TOAST_H  64       // design px; the disc inside is 44
#define UPDATE_TOAST_HIDDEN_Y  (-SY(UPDATE_TOAST_H + 16))   // fully above the top edge

static lv_obj_t*  toast     = nullptr;
static lv_timer_t* hide_tmr = nullptr;

// Remembers which version was already announced, so a background check that
// keeps finding the same release does not re-toast every few hours. Cleared
// only by a newer version appearing.
static String announced_version = "";

static void toastDismiss(bool animate);

// ── Animation ───────────────────────────────────────────────────────────────
// Slides down from behind the top edge and fades in together; the reverse on
// the way out. Two properties on one object, so they share a timeline.
static void toastYCb(void* obj, int32_t v) {
    lv_obj_set_y((lv_obj_t*)obj, v);
}
static void toastOpaCb(void* obj, int32_t v) {
    lv_obj_set_style_opa((lv_obj_t*)obj, (lv_opa_t)v, 0);
}
// Deliberately a second, identical function rather than reusing toastOpaCb:
// lv_anim_get() matches on (var, exec_cb), so sharing one callback makes the
// dismiss guard below unable to tell an entrance fade from an exit fade.
static void toastOpaOutCb(void* obj, int32_t v) {
    lv_obj_set_style_opa((lv_obj_t*)obj, (lv_opa_t)v, 0);
}
static void toastDeleteCb(lv_anim_t* a) {
    lv_obj_t* o = (lv_obj_t*)a->var;
    if (o == toast) toast = nullptr;
    if (o) lv_obj_delete(o);
}

static void hideTimerCb(lv_timer_t* t) {
    LV_UNUSED(t);
    hide_tmr = nullptr;      // one-shot; LVGL deletes it for us below
    toastDismiss(true);
}

static void toastDismiss(bool animate) {
    if (hide_tmr) { lv_timer_delete(hide_tmr); hide_tmr = nullptr; }
    if (!toast) return;

    if (!animate) {
        lv_obj_delete(toast);
        toast = nullptr;
        return;
    }

    // Guard against a second dismiss landing mid-flight: an in-progress EXIT
    // fade already owns the object and will delete it. Matching on the exit
    // callback specifically - the previous version matched toastOpaCb, which
    // the entrance fade also uses, so if UPDATE_TOAST_HOLD_MS were ever dropped
    // below UPDATE_TOAST_FADE_MS the dismiss would no-op against its own
    // entrance animation, with hide_tmr already deleted, and the toast would
    // stay on screen forever.
    if (lv_anim_get(toast, toastOpaOutCb)) return;
    // Splitting the callbacks also means lv_anim_start() no longer implicitly
    // replaces an in-flight entrance fade, so kill it explicitly or the two
    // opacity animations fight.
    lv_anim_delete(toast, toastOpaCb);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, toast);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_duration(&a, UPDATE_TOAST_FADE_MS);
    lv_anim_set_exec_cb(&a, toastOpaOutCb);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_completed_cb(&a, toastDeleteCb);   // frees the object, clears `toast`
    lv_anim_start(&a);

    lv_anim_t b;
    lv_anim_init(&b);
    lv_anim_set_var(&b, toast);
    lv_anim_set_values(&b, UPDATE_TOAST_Y, UPDATE_TOAST_HIDDEN_Y);
    lv_anim_set_duration(&b, UPDATE_TOAST_FADE_MS);
    lv_anim_set_exec_cb(&b, toastYCb);
    lv_anim_set_path_cb(&b, lv_anim_path_ease_in);
    lv_anim_start(&b);
}

static void toastClicked(lv_event_t* e) {
    LV_UNUSED(e);
    // Dismiss without animating: the screen is about to change underneath it,
    // and a pill fading out over a screen it was never placed on looks wrong.
    toastDismiss(false);
    // Settings > System clears its last result on load, so that it never shows
    // a stale version as current. We are carrying a fresh one, the whole point
    // of the tap, so auraOpenUpdate() suppresses that reset exactly once, and
    // only when the load will really happen (the toast can be up on System
    // itself, where nothing would consume the flag).
    auraOpenUpdate();
}

void updateToastShow(const char* version) {
    if (!version || !version[0]) return;
    if (announced_version == version) return;   // already told them about this one
    announced_version = version;

    // Replace any toast still up, rather than stacking two.
    if (toast) toastDismiss(false);

    lv_obj_t* layer = lv_layer_top();
    // The layer spans the display. Without this it eats every touch meant for
    // the player sitting underneath it.
    lv_obj_set_clickable(layer, false);
    lv_obj_set_style_bg_opa(layer, LV_OPA_TRANSP, 0);

    // An Aura surface pill: accent disc with the download glyph, the message,
    // and an "Update" chip. The whole pill is the tap target; the parts inside
    // are plain boxes (auraBox is not clickable), so every tap reaches it.
    toast = auraTap(layer, -1, -1, -1, UPDATE_TOAST_H, AU_FILL_SURFACE, 999, toastClicked, nullptr);
    lv_obj_set_width(toast, LV_SIZE_CONTENT);
    lv_obj_add_style(toast, &aura_st_border, LV_PART_MAIN);
    lv_obj_set_flex_flow(toast, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(toast, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(toast, SX(10), LV_PART_MAIN);
    lv_obj_set_style_pad_right(toast, SX(10), LV_PART_MAIN);
    lv_obj_set_style_pad_column(toast, SX(14), LV_PART_MAIN);
    // A real shadow, because this floats over arbitrary artwork and needs to
    // separate from it. Everything else in the UI is flat by design.
    lv_obj_set_style_shadow_width(toast, SMIN(24), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(toast, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(toast, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(toast, SY(6), LV_PART_MAIN);

    lv_obj_t* disc = auraBox(toast, -1, -1, -1, -1, AU_FILL_ACCENT, 999);
    lv_obj_set_size(disc, SMIN(44), SMIN(44));
    lv_obj_center(auraIcon(disc, &font_aura_24, AU_ON_ACCENT, AU_IC_DOWNLOAD));

    char msg[48];
    snprintf(msg, sizeof(msg), tr("Version %s is ready"), version);
    auraLabel(toast, &font_text_16, AU_TEXT, msg, 0);

    lv_obj_t* chip = auraBox(toast, -1, -1, -1, 40, AU_FILL_RAISED, 999);
    lv_obj_set_width(chip, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(chip, SX(18), LV_PART_MAIN);
    lv_obj_t* cta = auraLabel(chip, &font_text_14, AU_ACCENT, tr("Update"), 0);
    lv_obj_center(cta);

    // Position before the entrance animation so the first painted frame is
    // already correct, rather than a flash at the centre of the layer.
    lv_obj_update_layout(toast);
    lv_obj_align(toast, LV_ALIGN_TOP_MID, 0, UPDATE_TOAST_HIDDEN_Y);
    lv_obj_set_style_opa(toast, LV_OPA_TRANSP, 0);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, toast);
    lv_anim_set_values(&a, UPDATE_TOAST_HIDDEN_Y, UPDATE_TOAST_Y);
    lv_anim_set_duration(&a, UPDATE_TOAST_FADE_MS);
    lv_anim_set_exec_cb(&a, toastYCb);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);

    lv_anim_t b;
    lv_anim_init(&b);
    lv_anim_set_var(&b, toast);
    lv_anim_set_values(&b, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_duration(&b, UPDATE_TOAST_FADE_MS);
    lv_anim_set_exec_cb(&b, toastOpaCb);
    lv_anim_start(&b);

    hide_tmr = lv_timer_create(hideTimerCb, UPDATE_TOAST_HOLD_MS, NULL);
    lv_timer_set_repeat_count(hide_tmr, 1);

    Serial.printf("[UPDATE] Toast: v%s available\n", version);
}

void updateToastHide(void) {
    // Clear the dedupe. This path is the SYSTEM taking the notice away, not the
    // user dealing with it.
    //
    // announced_version is set the moment the toast is created, so without this
    // a notice that appears and is then hidden by the screensaver a second later
    // is gone for good: updateToastShow() early-returns on that version for the
    // rest of the boot, and the daily re-check finds the same version and
    // returns too. The user is never told a release exists.
    //
    // The two paths where the user DID get their chance - tapping it, and the
    // UPDATE_TOAST_HOLD_MS timer expiring - deliberately leave it set, so an
    // ignored notice is not nagged.
    announced_version = "";
    toastDismiss(false);
}
