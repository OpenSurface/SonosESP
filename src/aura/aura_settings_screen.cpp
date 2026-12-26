/**
 * Aura settings - Screen: brightness, auto-dim, and night mode.
 * Design: screens/SettingsScreen.py. Semantics: legacy ui_display_screen.cpp
 * (deleted in 2.5.0; see git history).
 *
 * Sliders preview on VALUE_CHANGED and persist once on release (the NVS storm
 * the legacy screen documents), selections persist once per pick.
 * The "Blurred album art" toggle is gone on purpose: no Aura theme blurs.
 */
#include "aura_settings_int.h"
#include "i18n.h"
#include "ui_common.h"
#include "clock_screen.h"
#include "display_driver.h"
#include "config.h"

#define NIGHT_SLOTS  (24 * 60 / NIGHT_STEP_MIN)   // 48 half hours
#define CHIP_W       96

typedef struct { const char* key; const int* value; } AsPersist;

static lv_obj_t* s_brightness_val = nullptr;
static lv_obj_t* s_dim_val = nullptr;
static lv_obj_t* s_night_val = nullptr;
static lv_obj_t* s_touch_val = nullptr;
static lv_obj_t* s_chip_from = nullptr;
static lv_obj_t* s_chip_to = nullptr;

static const int AUTODIM_SECS[] = { 0, 15, 30, 60, 120, 300 };
#define AUTODIM_N ((int)(sizeof(AUTODIM_SECS) / sizeof(AUTODIM_SECS[0])))

static void persistCb(lv_event_t* e) {
    const AsPersist* p = (const AsPersist*)lv_event_get_user_data(e);
    wifiPrefs.putInt(p->key, *p->value);
}

// "21:00", or "9:00 PM" when the clock is 12-hour (legacy nightTimeText).
static void nightTimeText(char* out, size_t n, int minutes) {
    const int h = (minutes / 60) % 24, m = minutes % 60;
    if (!clock_12h) { snprintf(out, n, "%02d:%02d", h, m); return; }
    const int h12 = (h % 12) == 0 ? 12 : h % 12;
    snprintf(out, n, "%d:%02d %s", h12, m, h < 12 ? "AM" : "PM");
}

static void pct(lv_obj_t* l, int v) { lv_label_set_text_fmt(l, "%d%%", v); }

static void nightLevelText(lv_obj_t* l, int v) {
    if (v <= 0) lv_label_set_text(l, tr("Off"));   // the backlight is off, and saying so is the point
    else pct(l, v);
}

static int slotOf(int minutes) {
    int s = minutes / NIGHT_STEP_MIN;
    if (s < 0) s = 0;
    if (s >= NIGHT_SLOTS) s = NIGHT_SLOTS - 1;
    return s;
}

static void chipsRefresh(void) {
    char t[16];
    nightTimeText(t, sizeof(t), night_from_min);
    lv_label_set_text(lv_obj_get_child(s_chip_from, 0), t);
    nightTimeText(t, sizeof(t), night_to_min);
    lv_label_set_text(lv_obj_get_child(s_chip_to, 0), t);
}

// ── handlers ────────────────────────────────────────────────────────────────
static void brightnessChanged(lv_event_t* e) {
    const int val = lv_slider_get_value((lv_obj_t*)lv_event_get_current_target(e));
    brightness_level = constrain(val, MIN_BRIGHTNESS, MAX_BRIGHTNESS);
    display_set_brightness(brightness_level);
    pct(s_brightness_val, brightness_level);
}

static void dimChanged(lv_event_t* e) {
    brightness_dimmed = lv_slider_get_value((lv_obj_t*)lv_event_get_current_target(e));
    pct(s_dim_val, brightness_dimmed);
    // display_set_brightness(), not setBrightness(): a preview must not touch
    // brightness_level or its NVS key.
    if (screen_dimmed) display_set_brightness(brightness_dimmed);
}

static void autodimChanged(lv_event_t* e) {
    const int i = auraSegGet((lv_obj_t*)lv_event_get_current_target(e));
    if (i < 0 || i >= AUTODIM_N) return;
    autodim_timeout = AUTODIM_SECS[i];
    wifiPrefs.putInt(NVS_KEY_AUTODIM, autodim_timeout);
}

static void nightChanged(lv_event_t* e) {
    night_enabled = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_NIGHT_ON, night_enabled);
}

static void nightLevelChanged(lv_event_t* e) {
    night_level = lv_slider_get_value((lv_obj_t*)lv_event_get_current_target(e));
    nightLevelText(s_night_val, night_level);
    if (screen_dimmed) display_set_brightness(night_level);
}

static void touchChanged(lv_event_t* e) {
    night_touch_level = lv_slider_get_value((lv_obj_t*)lv_event_get_current_target(e));
    pct(s_touch_val, night_touch_level);
}

static void slotText(int i, char* buf, size_t n) { nightTimeText(buf, n, i * NIGHT_STEP_MIN); }

static void slotPicked(int i, void* user) {
    const bool from = user != nullptr;
    int* minutes = from ? &night_from_min : &night_to_min;
    *minutes = i * NIGHT_STEP_MIN;
    wifiPrefs.putInt(from ? NVS_KEY_NIGHT_FROM : NVS_KEY_NIGHT_TO, *minutes);
    chipsRefresh();
}

static void chipClick(lv_event_t* e) {
    const bool from = lv_event_get_user_data(e) != nullptr;
    asOptionDialog(from ? tr("Night mode starts") : tr("Night mode ends"), nullptr, NIGHT_SLOTS,
                   slotOf(from ? night_from_min : night_to_min), slotText, slotPicked, from ? (void*)1 : nullptr);
}

// 12/24-hour is set on the Clock page; the chips follow it on every visit.
static void screenLoadStart(lv_event_t*) { chipsRefresh(); }

// ── build ───────────────────────────────────────────────────────────────────
static lv_obj_t* chip(lv_obj_t* row, int x, bool from) {
    lv_obj_t* c = auraTap(row, x, 12, CHIP_W, 40, AU_FILL_RAISED, 999, chipClick, from ? (void*)1 : nullptr);
    lv_obj_add_style(c, &aura_st_line_fill, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_center(auraLabel(c, &font_text_16, AU_TEXT, "", 0));
    return c;
}

void asBuildScreen(void) {
    lv_obj_t* scr = asScreen(AURA_SET_SCREEN, tr("Screen"), false, nullptr);
    lv_obj_t* list = asList(scr);

    // Brightness (legacy range 10-100; the value is clamped to MIN..MAX).
    lv_obj_t* c1 = asCard(list);
    lv_obj_t* sl = asSlider(c1, tr("Brightness"), 10, 100, brightness_level, &s_brightness_val);
    pct(s_brightness_val, brightness_level);
    lv_obj_add_event_cb(sl, brightnessChanged, LV_EVENT_VALUE_CHANGED, nullptr);
    static const AsPersist p_bright = { NVS_KEY_BRIGHTNESS, &brightness_level };
    asOnSliderEnd(sl, persistCb, (void*)&p_bright);

    // Auto-dim: the legacy slider was 0-300 s. A value saved off these steps
    // shows as the nearest one and is only rewritten when a step is picked.
    lv_obj_t* c2 = asCard(list);
    int sel = 0;
    for (int i = 1; i < AUTODIM_N; i++)
        if (abs(AUTODIM_SECS[i] - autodim_timeout) < abs(AUTODIM_SECS[sel] - autodim_timeout)) sel = i;
    asSegRow(c2, tr("Auto-dim after"), tr("Off\n15 s\n30 s\n1 min\n2 min\n5 min"), sel, autodimChanged);
    lv_obj_t* sd = asSlider(c2, tr("Dim to"), BRIGHTNESS_DIM_MIN, 50, brightness_dimmed, &s_dim_val);
    pct(s_dim_val, brightness_dimmed);
    lv_obj_add_event_cb(sd, dimChanged, LV_EVENT_VALUE_CHANGED, nullptr);
    static const AsPersist p_dim = { NVS_KEY_BRIGHTNESS_DIM, &brightness_dimmed };
    asOnSliderEnd(sd, persistCb, (void*)&p_dim);

    // Night mode (#172).
    lv_obj_t* c3 = asCard(list);
    asToggle(c3, tr("Night mode"), tr("Dims the screen between two times"), night_enabled, nightChanged, nullptr);
    lv_obj_t* hours = asRow(c3, 64);
    asRowText(hours, 64, tr("Hours"), nullptr, 2 * CHIP_W + 28 + 16, nullptr);
    s_chip_from = chip(hours, AS_CW - AS_PAD - CHIP_W - 28 - CHIP_W, true);
    lv_obj_t* to = auraLabel(hours, &font_text_14, AU_TEXT3, tr("to"), 28);
    lv_obj_set_style_text_align(to, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    asPos(to, AS_CW - AS_PAD - CHIP_W - 28, 22);
    s_chip_to = chip(hours, AS_CW - AS_PAD - CHIP_W, false);
    chipsRefresh();

    lv_obj_t* sn = asSlider(c3, tr("Night brightness"), 0, 20, night_level, &s_night_val);
    nightLevelText(s_night_val, night_level);
    lv_obj_add_event_cb(sn, nightLevelChanged, LV_EVENT_VALUE_CHANGED, nullptr);
    static const AsPersist p_night = { NVS_KEY_NIGHT_LEVEL, &night_level };
    asOnSliderEnd(sn, persistCb, (void*)&p_night);

    // The design's "A touch at night opens Player / Clock" has no behaviour
    // behind it; the real setting is how bright that touch makes the screen.
    lv_obj_t* st = asSlider(c3, tr("A touch at night wakes to"), NIGHT_TOUCH_MIN, NIGHT_TOUCH_MAX, night_touch_level,
                            &s_touch_val);
    pct(s_touch_val, night_touch_level);
    lv_obj_add_event_cb(st, touchChanged, LV_EVENT_VALUE_CHANGED, nullptr);
    static const AsPersist p_touch = { NVS_KEY_NIGHT_TOUCH, &night_touch_level };
    asOnSliderEnd(st, persistCb, (void*)&p_touch);
    lv_obj_t* note = auraLabel(list, &font_text_14, AU_TEXT3, tr("The clock stays up. Tap again for the player."),
                               AS_CW - 8);
    lv_obj_set_style_margin_left(note, SX(4), LV_PART_MAIN);

    lv_obj_add_event_cb(scr, screenLoadStart, LV_EVENT_SCREEN_LOAD_START, nullptr);
    asRegisterSection(AURA_SET_SCREEN, scr);
}
