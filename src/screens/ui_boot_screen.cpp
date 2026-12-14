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
 */

#include "ui_common.h"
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

// ── Frame pump ──────────────────────────────────────────────────────────────
static void bootPump(uint32_t ms) {
    lv_tick_inc(ms);
    lv_timer_handler();
    lv_refr_now(NULL);
}

static void bootFade(lv_obj_t* obj, lv_opa_t from, lv_opa_t to, int steps) {
    if (!obj || steps < 1) return;
    for (int i = 1; i <= steps; i++) {
        lv_obj_set_style_opa(obj, (lv_opa_t)(from + (to - from) * i / steps), 0);
        bootPump(15);
    }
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
    buildCheck(row, BOOT_CHECK_DISPLAY,  "Display",  "Starting");
    buildCheck(row, BOOT_CHECK_WIFI,     "Wi-Fi",    "Connecting...");
    buildCheck(row, BOOT_CHECK_SPEAKERS, "Speakers", "Searching...");

    bt_status = centredLabel(bt_body, &font_text_14, AU_TEXT2, "", BT_STATUS_Y);
    lv_obj_set_hidden(bt_status, true);

    centredLabel(bt_body, &font_text_12, AU_TEXT3,
                 FIRMWARE_VERSION " · ESP32-P4 · " PANEL_SIZE_LABEL " · 16 MB flash / 32 MB PSRAM", BT_FOOT_Y);

    lv_refr_now(NULL);
}

// One screen now, so there is nothing to reveal. Kept for the call in setup().
void bootScreenReveal(void) {}

// No progress bar in this design: the three checks are the progress. Still
// pumps a frame, which is what setup() relies on it for.
void bootScreenProgress(int percent) {
    (void)percent;
    bootPump(10);
}

void bootScreenCheck(BootCheck which, const char* value, bool ok) {
    if (which < 0 || which >= BOOT_CHECK_COUNT || !bt_value[which]) return;
    if (value) lv_label_set_text(bt_value[which], value);
    lv_obj_set_hidden(bt_ring[which], true);
    lv_label_set_text(bt_mark[which], ok ? AU_IC_CHECK : AU_IC_X);
    // The tick is the OK tone; a failed check says so in plain grey, not red:
    // "Not connected" is a state to fix in Settings, not an alarm.
    if (ok) lv_obj_set_style_text_color(bt_mark[which], lv_color_hex(AURA_HEX_OK), LV_PART_MAIN);
    else    auraSetInk(bt_mark[which], AU_TEXT3);
    lv_obj_set_hidden(bt_mark[which], false);
    bootPump(15);
}

void bootScreenStatus(const char* msg) {
    if (!bt_status) return;
    if (!msg) {
        lv_obj_set_hidden(bt_status, true);
    } else {
        lv_label_set_text(bt_status, msg);
        lv_obj_set_hidden(bt_status, false);
    }
    lv_refr_now(NULL);
}

void bootScreenFinish(lv_obj_t* next) {
    if (!bt_scr) return;
    // A fast boot would flash the screen past; hold it for its minimum.
    while (millis() - bt_shown_ms < BT_MIN_MS) bootPump(20);
    // Fade the content down before the swap, so the hand-off is a dissolve
    // (the player is loaded only after, or it would show through at full).
    bootFade(bt_body, LV_OPA_COVER, LV_OPA_TRANSP, 10);
    if (next) lv_screen_load(next);
    lv_obj_delete(bt_scr);
    bt_scr = bt_body = bt_status = nullptr;
    for (int i = 0; i < BOOT_CHECK_COUNT; i++) {
        bt_ring[i] = nullptr; bt_mark[i] = nullptr; bt_value[i] = nullptr;
    }
}
