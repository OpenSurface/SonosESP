/**
 * Aura start-up screen (design board "Boot") - implementation for ui_boot_screen.h.
 *
 *   wordmark      "Sonos" + "ESP", 48 px, centred on y 152
 *   tagline       TOUCHSCREEN SONOS CONTROLLER, 12 px, spaced, y 197
 *   checks        Display · Wi-Fi · Speakers, side by side, centred on y 308:
 *                 a 28 px disc (ring while waiting, tick or cross when known),
 *                 the name over its value
 *   status        one line under the checks, only while something is waited on
 *   footer        version · chip · panel · memory, 12 px, y 452
 *
 * Built in the neutral Aura palette (no cover yet), from the same role styles
 * as every other Aura screen, so the hand-off to the player is one family.
 *
 * ── Why there is no lv_anim here ────────────────────────────────────────────
 * LVGL's clock is not free-running during setup(): time only advances where
 * blocking code calls lv_tick_inc() by hand. An lv_anim started from setup()
 * would crawl ~10 ms per bootScreenProgress() call and land anywhere. So the
 * fades below drive their own frames (bootPump), and the "waiting" ring is
 * drawn at rest - it is replaced by the result the moment the result exists.
 *
 * ── Live mode ────────────────────────────────────────────────────────────────
 * When setup() ends without the saved speaker, the screen stays up and keeps
 * searching (main.cpp, BOOT_SPEAKER_WAIT_MS). By then mainAppTask runs LVGL on
 * a real clock, so bootScreenGoLive() switches the other way: no pumping (it is
 * already inside lv_timer_handler), the waiting rings spin, the final fade
 * is an lv_anim, so nothing here blocks the LVGL task, and a tap skips the
 * wait (bootScreenTapped).
 */

#include "ui_common.h"
#include "i18n.h"
#include "ui_boot_screen.h"
#include "ui_fonts.h"
#include "config.h"
#include "aura.h"
#include "aura_icons.h"

// ── Grid (800 x 480 design space; SX/SY scale it) ───────────────────────────
#define BT_MARK_Y      123     // 48 px wordmark row, centred on 152
#define BT_TAG_Y       190
#define BT_CHECKS_Y    286     // 44 tall row of the three checks
#define BT_CHECKS_H    44
#define BT_CHECKS_GAP  56
#define BT_DISC        28
#define BT_STATUS_Y    366
#define BT_FOOT_Y      444

static lv_obj_t* bt_scr     = nullptr;
static lv_obj_t* bt_body    = nullptr;    // everything, so one fade covers it
static lv_obj_t* bt_status  = nullptr;
static lv_obj_t* bt_ring[BOOT_CHECK_COUNT]  = {};
static lv_obj_t* bt_mark[BOOT_CHECK_COUNT]  = {};   // tick / cross glyph
static lv_obj_t* bt_value[BOOT_CHECK_COUNT] = {};

// Wall-clock at bootScreenCreate(): the wordmark gets a minimum time on screen
// so a fast boot does not flash it past (the hand-off waits out the rest).
static uint32_t  bt_shown_ms = 0;
#define BT_MIN_MS 1600

// The hand-off fade: this many frames, this far apart on LVGL's clock.
#define BT_FADE_STEPS    10
#define BT_FADE_STEP_MS  15
#define BT_SPIN_MS       1000    // one turn of a waiting ring, live mode only

// Set by bootScreenGoLive(): LVGL now runs on mainAppTask (see the top).
static bool      bt_live = false;
static lv_obj_t* bt_next = nullptr;   // where the live fade lands
static bool      bt_tapped = false;   // live only: the user asked to skip the wait

// ── Frame pump ──────────────────────────────────────────────────────────────
// Live, the caller is already inside lv_timer_handler() on a real clock, and
// the next refresh draws whatever changed; pumping from there would be a
// nested handler call and a forced redraw for nothing.
static void bootPump(uint32_t ms) {
    if (bt_live) return;
    lv_tick_inc(ms);
    lv_timer_handler();
    lv_refr_now(NULL);
}

static void bootFade(lv_obj_t* obj, lv_opa_t from, lv_opa_t to, int steps) {
    if (!obj || steps < 1) return;
    for (int i = 1; i <= steps; i++) {
        lv_obj_set_style_opa(obj, (lv_opa_t)(from + (to - from) * i / steps), 0);
        bootPump(BT_FADE_STEP_MS);
    }
}

// ── Live mode helpers ───────────────────────────────────────────────────────
static void spinExec(void* ring, int32_t deg) {
    lv_arc_set_rotation((lv_obj_t*)ring, deg);
}

static void spinStart(lv_obj_t* ring) {
    if (!ring || !bt_live) return;
    lv_anim_delete(ring, spinExec);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ring);
    lv_anim_set_exec_cb(&a, spinExec);
    lv_anim_set_values(&a, 0, 360);
    lv_anim_set_duration(&a, BT_SPIN_MS);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

static void spinStop(lv_obj_t* ring) {
    if (ring) lv_anim_delete(ring, spinExec);
}

static void fadeExec(void* obj, int32_t opa) {
    lv_obj_set_style_opa((lv_obj_t*)obj, (lv_opa_t)opa, 0);
}

static void forgetWidgets(void) {
    bt_scr = bt_body = bt_status = nullptr;
    for (int i = 0; i < BOOT_CHECK_COUNT; i++) {
        bt_ring[i] = nullptr; bt_mark[i] = nullptr; bt_value[i] = nullptr;
    }
}

// End of the live fade: the same swap the blocking path makes. The screen is
// deleted asynchronously because this runs inside an animation on one of its
// own children.
static void fadeDone(lv_anim_t*) {
    lv_obj_t* old = bt_scr;
    if (bt_next) lv_screen_load(bt_next);
    bt_next = nullptr;
    forgetWidgets();
    bt_live = false;
    if (old) lv_obj_delete_async(old);
}

static lv_obj_t* centredLabel(lv_obj_t* parent, const lv_font_t* f, AuraInk k, const char* txt, int y) {
    lv_obj_t* l = auraLabel(parent, f, k, txt, 800);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(l, 0, SY(y));
    return l;
}

// One check: disc (ring / tick / cross) + name over value.
static void buildCheck(lv_obj_t* row, int i, const char* name, const char* waiting) {
    lv_obj_t* item = auraBox(row, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(item, LV_SIZE_CONTENT, SY(BT_CHECKS_H));
    lv_obj_set_flex_flow(item, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(item, SX(12), LV_PART_MAIN);

    lv_obj_t* disc = auraBox(item, -1, -1, -1, -1, AU_FILL_SURFACE, 999);
    lv_obj_set_size(disc, SMIN(BT_DISC), SMIN(BT_DISC));

    // Waiting: a quarter of a ring over the full ring's line.
    lv_obj_t* ring = lv_arc_create(disc);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, SMIN(BT_DISC), SMIN(BT_DISC));
    lv_obj_center(ring);
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_angles(ring, 200, 300);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(ring, SMIN(3), LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, SMIN(3), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(ring, lv_color_hex(aura_pal.line), LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring, lv_color_hex(aura_pal.text2), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(ring, true, LV_PART_INDICATOR);
    bt_ring[i] = ring;

    lv_obj_t* mark = auraIcon(disc, &font_aura_16, AU_TEXT2, AU_IC_CHECK);
    lv_obj_center(mark);
    lv_obj_set_hidden(mark, true);
    bt_mark[i] = mark;

    lv_obj_t* col = auraBox(item, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    auraLabel(col, &font_text_16, AU_TEXT, name, 0);
    bt_value[i] = auraLabel(col, &font_text_14, AU_TEXT2, waiting, 0);
    lv_obj_set_style_max_width(bt_value[i], SX(180), LV_PART_MAIN);
    lv_label_set_long_mode(bt_value[i], LV_LABEL_LONG_DOT);
}

void bootScreenCreate(void) {
    auraInit();                     // idempotent; the neutral palette until a cover arrives
    bt_shown_ms = millis();
    bt_live = false;                // pumped mode until bootScreenGoLive()
    bt_tapped = false;
    bt_scr = auraScreen();
    lv_screen_load(bt_scr);

    bt_body = auraBox(bt_scr, 0, 0, 800, 480, AU_FILL_NONE, 0);

    // Wordmark: "Sonos" in text, "ESP" in text3, joined as one word.
    lv_obj_t* mark = auraBox(bt_body, 0, BT_MARK_Y, 800, -1, AU_FILL_NONE, 0);
    lv_obj_set_height(mark, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(mark, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(mark, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* a = auraLabel(mark, &font_text_48, AU_TEXT, "Sonos", 0);
    lv_obj_t* b = auraLabel(mark, &font_text_48, AU_TEXT3, "ESP", 0);
    lv_obj_set_style_text_letter_space(a, -1, LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(b, -1, LV_PART_MAIN);

    lv_obj_t* tag = centredLabel(bt_body, &font_text_12, AU_TEXT3, "TOUCHSCREEN SONOS CONTROLLER", BT_TAG_Y);
    lv_obj_set_style_text_letter_space(tag, 4, LV_PART_MAIN);

    lv_obj_t* row = auraBox(bt_body, 0, BT_CHECKS_Y, 800, BT_CHECKS_H, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, SX(BT_CHECKS_GAP), LV_PART_MAIN);
    buildCheck(row, BOOT_CHECK_DISPLAY,  tr("Display"),  tr("Starting"));
    buildCheck(row, BOOT_CHECK_WIFI,     "Wi-Fi",    tr("Connecting..."));
    buildCheck(row, BOOT_CHECK_SPEAKERS, tr("Speakers"), tr("Searching..."));

    bt_status = centredLabel(bt_body, &font_text_14, AU_TEXT2, "", BT_STATUS_Y);
    lv_obj_set_hidden(bt_status, true);

    centredLabel(bt_body, &font_text_12, AU_TEXT3,
                 FIRMWARE_VERSION " · ESP32-P4 · " PANEL_SIZE_LABEL " · 16 MB flash / 32 MB PSRAM", BT_FOOT_Y);

    lv_refr_now(NULL);
}

// No progress bar in this design: the three checks are the progress. Still
// pumps a frame, which is what setup() relies on it for.
void bootScreenProgress(int percent) {
    (void)percent;
    bootPump(10);
}

void bootScreenCheck(BootCheck which, const char* value, bool ok) {
    if (which < 0 || which >= BOOT_CHECK_COUNT || !bt_value[which]) return;
    if (value) lv_label_set_text(bt_value[which], value);
    spinStop(bt_ring[which]);
    lv_obj_set_hidden(bt_ring[which], true);
    lv_label_set_text(bt_mark[which], ok ? AU_IC_CHECK : AU_IC_X);
    // The tick is the OK tone; a failed check says so in plain grey, not red:
    // "Not connected" is a state to fix in Settings, not an alarm.
    if (ok) lv_obj_set_style_text_color(bt_mark[which], lv_color_hex(AURA_HEX_OK), LV_PART_MAIN);
    else    auraSetInk(bt_mark[which], AU_TEXT3);
    lv_obj_set_hidden(bt_mark[which], false);
    bootPump(15);
}

// A tap anywhere on a live boot screen: only noted here; the wait's own timer
// (main.cpp) acts on it, so the hand-off stays in one place. Every child is
// non-clickable (auraBox, labels, the ring), so the press reaches the screen.
static void onTap(lv_event_t*) {
    bt_tapped = true;
}

void bootScreenGoLive(void) {
    if (!bt_scr || bt_live) return;
    bt_live = true;
    for (int i = 0; i < BOOT_CHECK_COUNT; i++) {
        if (bt_ring[i] && !lv_obj_has_flag(bt_ring[i], LV_OBJ_FLAG_HIDDEN)) spinStart(bt_ring[i]);
    }
    lv_obj_add_event_cb(bt_scr, onTap, LV_EVENT_CLICKED, nullptr);
}

bool bootScreenTapped(void) {
    return bt_live && bt_tapped;
}

bool bootScreenActive(void) {
    return bt_scr != nullptr;
}

void bootScreenStatus(const char* msg) {
    if (!bt_status) return;
    if (!msg) {
        lv_obj_set_hidden(bt_status, true);
    } else {
        lv_label_set_text(bt_status, msg);
        lv_obj_set_hidden(bt_status, false);
    }
    // Live, this runs inside lv_timer_handler(), whose next refresh draws it.
    if (!bt_live) lv_refr_now(NULL);
}

void bootScreenFinish(lv_obj_t* next) {
    if (!bt_scr) return;
    if (bt_live) {
        // The same dissolve, run by LVGL's own clock instead of a blocking
        // loop. A live screen has been up for far longer than BT_MIN_MS.
        if (bt_next) return;   // already fading
        bt_next = next;
        for (int i = 0; i < BOOT_CHECK_COUNT; i++) spinStop(bt_ring[i]);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, bt_body);
        lv_anim_set_exec_cb(&a, fadeExec);
        lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
        lv_anim_set_duration(&a, BT_FADE_STEPS * BT_FADE_STEP_MS);
        lv_anim_set_completed_cb(&a, fadeDone);
        lv_anim_start(&a);
        return;
    }
    // A fast boot would flash the screen past; hold it for its minimum.
    while (millis() - bt_shown_ms < BT_MIN_MS) bootPump(20);
    // Fade the content down before the swap, so the hand-off is a dissolve
    // (the player is loaded only after, or it would show through at full).
    bootFade(bt_body, LV_OPA_COVER, LV_OPA_TRANSP, BT_FADE_STEPS);
    if (next) lv_screen_load(next);
    lv_obj_delete(bt_scr);
    forgetWidgets();
}
