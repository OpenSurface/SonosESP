/**
 * Aura settings - the frame: rail, card rows, dialogs, the number pad and the
 * full-screen text entry. The sections live in aura_settings_<section>.cpp.
 *
 * Design source: design2/screens/_settings.py and _settings2.py. Every number
 * below is a design pixel at 800x480 and goes through the kit (SX/SY/SMIN).
 */
#include "aura_settings_int.h"
#include "ui_common.h"
#include "config.h"
#include <string.h>

// ── tones (not palette roles: aura.h ok / warn / bad) ───────────────────────
static lv_style_t s_st_ok, s_st_warn, s_st_bad, s_st_bad_fill;
static bool s_styles_ready = false;

static void initStyles(void) {
    if (s_styles_ready) return;
    s_styles_ready = true;
    lv_style_init(&s_st_ok);
    lv_style_set_text_color(&s_st_ok, lv_color_hex(AURA_HEX_OK));
    lv_style_init(&s_st_warn);
    lv_style_set_text_color(&s_st_warn, lv_color_hex(AURA_HEX_WARN));
    lv_style_init(&s_st_bad);
    lv_style_set_text_color(&s_st_bad, lv_color_hex(AURA_HEX_BAD));
    lv_style_init(&s_st_bad_fill);
    lv_style_set_bg_color(&s_st_bad_fill, lv_color_hex(AURA_HEX_BAD));
    lv_style_set_bg_opa(&s_st_bad_fill, LV_OPA_COVER);
}

void asSetTone(lv_obj_t* lbl, AsTone tone) {
    if (!lbl) return;
    initStyles();
    lv_obj_remove_style(lbl, &s_st_ok, LV_PART_MAIN);
    lv_obj_remove_style(lbl, &s_st_warn, LV_PART_MAIN);
    lv_obj_remove_style(lbl, &s_st_bad, LV_PART_MAIN);
    // A data-layer write may have left a local colour behind; it would beat
    // every shared style (map_gaps G2).
    lv_obj_remove_local_style_prop(lbl, LV_STYLE_TEXT_COLOR, LV_PART_MAIN);
    switch (tone) {
        case AS_TONE_TEXT2:  auraSetInk(lbl, AU_TEXT2); return;
        case AS_TONE_TEXT3:  auraSetInk(lbl, AU_TEXT3); return;
        case AS_TONE_ACCENT: auraSetInk(lbl, AU_ACCENT); return;
        case AS_TONE_TEXT:   auraSetInk(lbl, AU_TEXT); return;
        default: break;
    }
    auraSetInk(lbl, AU_TEXT);
    lv_obj_remove_style(lbl, &aura_st_text, LV_PART_MAIN);
    lv_obj_add_style(lbl, tone == AS_TONE_OK ? &s_st_ok : tone == AS_TONE_WARN ? &s_st_warn : &s_st_bad,
                     LV_PART_MAIN);
}

void asSetEdgeBad(lv_obj_t* outer, bool bad) {
    if (!outer) return;
    initStyles();
    lv_obj_remove_style(outer, &s_st_bad_fill, LV_PART_MAIN);
    auraSetFill(outer, bad ? AU_FILL_NONE : AU_FILL_ACCENT);
    if (bad) lv_obj_add_style(outer, &s_st_bad_fill, LV_PART_MAIN);
}

void asPos(lv_obj_t* o, int x, int y) { lv_obj_set_pos(o, SX(x), SY(y)); }

bool asWakeGrace(void) {
    return night_wake_ms && (millis() - night_wake_ms) < NIGHT_WAKE_GRACE_MS;
}

// ── rail ────────────────────────────────────────────────────────────────────
// One rail per settings screen; only the active one is refreshed, by a single
// shared timer (the same shape as the legacy dock in ui_sidebar.cpp).
#define AS_MAX_RAILS 16

typedef struct {
    lv_obj_t* scr;
    lv_obj_t* art;      // the cover, bound to art_dsc while something plays
    lv_obj_t* note;     // music glyph behind it
    lv_obj_t* play;     // disc
    lv_obj_t* next;
    String    track;    // what `art` was last re-bound for
    int8_t    state;    // last painted transport state, -1 = never
} AsRail;

static AsRail      s_rails[AS_MAX_RAILS];
static uint8_t     s_rail_count = 0;
static lv_timer_t* s_rail_timer = nullptr;
static lv_obj_t*   s_sections[AURA_SET_COUNT];

static const char* const NAV_NAME[AURA_SET_COUNT] = { "Appearance", "Screen", "Clock", "Speakers", "Network",
                                                      "System" };
static const char* const NAV_ICON[AURA_SET_COUNT] = { AU_IC_PALETTE, AU_IC_SUN, AU_IC_CLOCK, AU_IC_GROUP,
                                                      AU_IC_WIFI, AU_IC_SLIDERS };

static void railWrite(AsRail& r) {
    // Snapshot under deviceMutex, LVGL only after it is released. Before
    // sonos.begin() there is no device and no mutex (G7): nothing to show.
    SonosDevice* dev = sonos.getCurrentDevice();
    String track;
    bool playing = false;
    if (dev && sonos.getDeviceMutex()) {
        if (!xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(30))) return;
        track = dev->currentTrack;
        playing = dev->isPlaying;
        xSemaphoreGive(sonos.getDeviceMutex());
    }
    const bool have = track.length() > 0;
    const int8_t state = (int8_t)((have ? 1 : 0) | (playing ? 2 : 0));
    if (state != r.state) {
        r.state = state;
        lv_obj_t* glyph = lv_obj_get_child(r.play, 0);
        auraSetFill(r.play, have ? AU_FILL_ACCENT : AU_FILL_SURFACE);
        auraSetInk(glyph, have ? AU_ON_ACCENT : AU_TEXT3);
        lv_label_set_text(glyph, (have && playing) ? AU_IC_PAUSE : AU_IC_PLAY);
        auraSetInk(lv_obj_get_child(r.next, 0), have ? AU_TEXT : AU_LINE);
    }
    // art_dsc is rewritten in place for every cover, so the pointer never
    // changes: re-bind when the track changes or LVGL keeps the old pixels (G15).
    if (have && art_dsc.data != nullptr) {
        if (r.track != track) {
            r.track = track;
            lv_image_set_src(r.art, &art_dsc);
            lv_obj_invalidate(r.art);
        }
        lv_obj_set_hidden(r.art, false);
        lv_obj_set_hidden(r.note, true);
    } else {
        r.track = "";
        lv_obj_set_hidden(r.art, true);
        lv_obj_set_hidden(r.note, false);
    }
}

static void railTick(lv_timer_t*) {
    lv_obj_t* act = lv_screen_active();
    for (uint8_t i = 0; i < s_rail_count; i++) {
        if (s_rails[i].scr == act) { railWrite(s_rails[i]); return; }
    }
}

static void railLoaded(lv_event_t* e) {
    lv_obj_t* scr = (lv_obj_t*)lv_event_get_target(e);
    for (uint8_t i = 0; i < s_rail_count; i++) {
        if (s_rails[i].scr == scr) { railWrite(s_rails[i]); return; }
    }
}

// On the screen, and on its play disc: a successful install runs
// lv_obj_clean(lv_screen_active()) on scr_ota, which frees the rail's widgets
// but not the screen, so the entry must go when its widgets do.
static void railDeleted(lv_event_t* e) {
    lv_obj_t* scr = (lv_obj_t*)lv_event_get_user_data(e);
    for (uint8_t i = 0; i < s_rail_count; i++) {
        if (s_rails[i].scr != scr) continue;
        s_rails[i] = s_rails[--s_rail_count];
        return;
    }
}

static void railNav(lv_event_t* e) {
    int s = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t* scr = asSectionScreen((AuraSection)s);
    if (scr && scr != lv_screen_active()) asLoad(scr);
}

static void railPlay(lv_event_t* e) {
    if (asWakeGrace() || !sonos.getCurrentDevice()) return;
    ev_play(e);
}

static void railNext(lv_event_t* e) {
    if (asWakeGrace() || !sonos.getCurrentDevice()) return;
    ev_next(e);
}

static void railBack(lv_event_t* e) {
    asDialogClose();
    ev_back_main(e);
}

static void buildRail(lv_obj_t* scr, AuraSection active) {
    lv_obj_t* back = auraIconBtn(scr, 16, 16, 48, AU_FILL_SURFACE, &font_aura_24, AU_TEXT2, AU_IC_ARROW_L,
                                 railBack, nullptr);
    (void)back;
    lv_obj_t* t = auraLabel(scr, &font_text_20, AU_TEXT, "Settings", 130);
    asPos(t, 76, 29);

    for (int i = 0; i < AURA_SET_COUNT; i++) {
        const bool on = (i == (int)active);
        // Six sections at 52 px end at y 396, clear of the mini transport at 416.
        lv_obj_t* item = auraTap(scr, 12, 84 + i * 52, 192, 48, on ? AU_FILL_RAISED : AU_FILL_NONE, 14,
                                 railNav, (void*)(intptr_t)i);
        lv_obj_t* ic = auraIcon(item, &font_aura_24, on ? AU_ACCENT : AU_TEXT2, NAV_ICON[i]);
        lv_obj_align(ic, LV_ALIGN_LEFT_MID, SX(16), 0);
        lv_obj_t* l = auraLabel(item, &font_text_16, on ? AU_TEXT : AU_TEXT2, NAV_NAME[i], 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, SX(54), 0);
    }

    if (s_rail_count >= AS_MAX_RAILS) return;
    AsRail& r = s_rails[s_rail_count];

    // Mini transport: cover, play/pause, next.
    lv_obj_t* tile = auraBox(scr, 12, 416, 48, 48, AU_FILL_SURFACE, 0);
    lv_obj_set_size(tile, SMIN(48), SMIN(48));
    lv_obj_set_style_clip_corner(tile, true, LV_PART_MAIN);
    r.note = auraIcon(tile, &font_aura_24, AU_TEXT3, AU_IC_MUSIC);
    lv_obj_center(r.note);
    // No src until there is art: binding the zeroed art_dsc makes LVGL cache an
    // unusable descriptor for that pointer (see the legacy dock).
    r.art = lv_image_create(tile);
    lv_image_set_scale(r.art, (LV_SCALE_NONE * SMIN(48)) / ART_PX);
    lv_obj_set_size(r.art, SMIN(48), SMIN(48));
    lv_obj_center(r.art);
    lv_obj_set_hidden(r.art, true);

    r.play = auraIconBtn(scr, 76, 416, 48, AU_FILL_SURFACE, &font_aura_24, AU_TEXT3, AU_IC_PLAY, railPlay,
                         nullptr);
    r.next = auraIconBtn(scr, 136, 416, 48, AU_FILL_NONE, &font_aura_24, AU_LINE, AU_IC_NEXT, railNext, nullptr);
    r.scr = scr;
    r.track = "";
    r.state = -1;
    s_rail_count++;

    lv_obj_add_event_cb(scr, railLoaded, LV_EVENT_SCREEN_LOADED, nullptr);
    lv_obj_add_event_cb(scr, railDeleted, LV_EVENT_DELETE, scr);
    lv_obj_add_event_cb(r.play, railDeleted, LV_EVENT_DELETE, scr);
    // Created at boot, so it can fire inside setup() (bootPump, G7): railTick
    // only acts on a settings screen, and railWrite copes with no device.
    if (!s_rail_timer) s_rail_timer = lv_timer_create(railTick, 500, nullptr);
}

static void screenUnloaded(lv_event_t*) { asDialogClose(); }

lv_obj_t* asScreen(AuraSection active, const char* title, bool back_chevron, lv_event_cb_t back_cb) {
    initStyles();
    lv_obj_t* scr = auraScreen();
    buildRail(scr, active);
    if (back_chevron) {
        lv_obj_t* b = auraIconBtn(scr, AS_X0, 17, 40, AU_FILL_SURFACE, &font_aura_24, AU_TEXT2, AU_IC_CHEV_L,
                                  back_cb, nullptr);
        lv_obj_set_ext_click_area(b, SMIN(6));
        lv_obj_t* t = auraLabel(scr, &font_text_24, AU_TEXT, title, 340);
        asPos(t, AS_X0 + 52, 22);
    } else {
        lv_obj_t* t = auraLabel(scr, &font_text_24, AU_TEXT, title, 400);
        asPos(t, AS_X0 + 4, 22);
    }
    lv_obj_add_event_cb(scr, screenUnloaded, LV_EVENT_SCREEN_UNLOADED, nullptr);
    return scr;
}

lv_obj_t* asList(lv_obj_t* scr) {
    // 10 px wider than a card so the thin scrollbar sits clear of it (x 790).
    lv_obj_t* col = auraScrollCol(scr, AS_X0, AS_LIST_Y, AS_CW + 10, 480 - AS_LIST_Y, AS_GAP);
    lv_obj_set_style_pad_bottom(col, SY(AS_GAP), LV_PART_MAIN);
    lv_obj_set_clickable(col, true);
    return col;
}

void asRegisterSection(AuraSection s, lv_obj_t* scr) {
    if ((int)s >= 0 && s < AURA_SET_COUNT) s_sections[s] = scr;
}

lv_obj_t* asSectionScreen(AuraSection s) {
    return ((int)s >= 0 && s < AURA_SET_COUNT) ? s_sections[s] : nullptr;
}

void asLoad(lv_obj_t* scr) {
    if (!scr) return;
    asDialogClose();
    lv_screen_load(scr);
}

// ── cards and rows ──────────────────────────────────────────────────────────
lv_obj_t* asCard(lv_obj_t* list) {
    lv_obj_t* c = auraBox(list, -1, -1, AS_CW, LV_SIZE_CONTENT, AU_FILL_SURFACE, 16);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    // A pressed row is a raised fill; clip it to the card's rounded corners.
    lv_obj_set_style_clip_corner(c, true, LV_PART_MAIN);
    return c;
}

static lv_obj_t* rowCreate(lv_obj_t* card, int h, lv_event_cb_t cb, void* user) {
    const bool first = lv_obj_get_child_count(card) == 0;
    lv_obj_t* row = cb ? auraTap(card, -1, -1, AS_CW, h, AU_FILL_NONE, 0, cb, user)
                       : auraBox(card, -1, -1, AS_CW, h, AU_FILL_NONE, 0);
    if (!first) auraHair(row, AS_PAD, 0, AS_CW - 2 * AS_PAD);
    return row;
}

lv_obj_t* asRow(lv_obj_t* card, int h) { return rowCreate(card, h, nullptr, nullptr); }

lv_obj_t* asRowText(lv_obj_t* row, int h, const char* label, const char* desc, int reserve,
                    lv_obj_t** label_out) {
    const int w = AS_CW - 2 * AS_PAD - reserve;
    lv_obj_t* l = auraLabel(row, &font_text_16, AU_TEXT, label, w);
    lv_obj_t* d = nullptr;
    if (desc) {
        asPos(l, AS_PAD, (h - 42) / 2);
        d = auraLabel(row, &font_text_14, AU_TEXT3, desc, w);
        asPos(d, AS_PAD, (h - 42) / 2 + 24);
    } else {
        asPos(l, AS_PAD, (h - 20) / 2);
    }
    if (label_out) *label_out = l;
    return d;
}

lv_obj_t* asToggle(lv_obj_t* card, const char* label, const char* desc, bool on, lv_event_cb_t cb,
                   lv_obj_t** desc_out) {
    const int h = desc ? 72 : 64;
    lv_obj_t* row = asRow(card, h);
    lv_obj_t* d = asRowText(row, h, label, desc, 80, nullptr);
    if (desc_out) *desc_out = d;
    lv_obj_t* sw = auraSwitch(row, AS_CW - AS_PAD - 56, (h - 32) / 2);
    lv_obj_set_state(sw, LV_STATE_CHECKED, on);
    if (cb) lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return sw;
}

lv_obj_t* asSlider(lv_obj_t* card, const char* label, int min, int max, int value, lv_obj_t** readout) {
    lv_obj_t* row = asRow(card, 88);
    lv_obj_t* l = auraLabel(row, &font_text_16, AU_TEXT, label, AS_CW - 2 * AS_PAD - 110);
    asPos(l, AS_PAD, 16);
    lv_obj_t* v = auraLabel(row, &font_text_16, AU_ACCENT, "", 100);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    asPos(v, AS_CW - AS_PAD - 100, 16);
    if (readout) *readout = v;
    lv_obj_t* s = auraSlider(row, AS_PAD, 54, AS_CW - 2 * AS_PAD, 8, 28, AU_FILL_ACCENT);
    lv_slider_set_range(s, min, max);
    lv_slider_set_value(s, value, LV_ANIM_OFF);
    return s;
}

void asOnSliderEnd(lv_obj_t* slider, lv_event_cb_t cb, void* user) {
    lv_obj_add_event_cb(slider, cb, LV_EVENT_RELEASED, user);
    lv_obj_add_event_cb(slider, cb, LV_EVENT_PRESS_LOST, user);
}

lv_obj_t* asSegRow(lv_obj_t* card, const char* label, const char* opts, int sel, lv_event_cb_t cb) {
    lv_obj_t* row = asRow(card, 100);
    lv_obj_t* l = auraLabel(row, &font_text_16, AU_TEXT, label, AS_CW - 2 * AS_PAD);
    asPos(l, AS_PAD, 16);
    lv_obj_t* seg = auraSeg(row, AS_PAD, 46, AS_CW - 2 * AS_PAD, 40, opts, sel);
    if (cb) lv_obj_add_event_cb(seg, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return seg;
}

lv_obj_t* asPick(lv_obj_t* card, const char* label, const char* desc, const char* opts, int sel, int seg_w,
                 lv_event_cb_t cb) {
    const int h = desc ? 72 : 64;
    lv_obj_t* row = asRow(card, h);
    asRowText(row, h, label, desc, seg_w + 16, nullptr);
    lv_obj_t* seg = auraSeg(row, AS_CW - AS_PAD - seg_w, (h - 40) / 2, seg_w, 40, opts, sel);
    if (cb) lv_obj_add_event_cb(seg, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return seg;
}

lv_obj_t* asChoice(lv_obj_t* card, const char* label, const char* desc, const char* value, lv_event_cb_t cb,
                   void* user, lv_obj_t** row_out, lv_obj_t** desc_out) {
    const int h = desc ? 72 : 64;
    lv_obj_t* row = rowCreate(card, h, cb, user);
    lv_obj_t* d = asRowText(row, h, label, desc, 240, nullptr);
    lv_obj_t* v = auraLabel(row, &font_text_16, AU_TEXT2, value, 200);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    asPos(v, AS_CW - AS_PAD - 24 - 8 - 200, (h - 20) / 2);
    lv_obj_t* chev = auraIcon(row, &font_aura_24, AU_TEXT3, AU_IC_CHEV_R);
    asPos(chev, AS_CW - AS_PAD - 24, (h - 24) / 2);
    if (row_out) *row_out = row;
    if (desc_out) *desc_out = d;
    return v;
}

lv_obj_t* asInfo(lv_obj_t* card, const char* label, const char* value) {
    lv_obj_t* row = asRow(card, 64);
    asRowText(row, 64, label, nullptr, 308, nullptr);
    lv_obj_t* v = auraLabel(row, &font_text_16, AU_TEXT2, value, 300);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    asPos(v, AS_CW - AS_PAD - 300, 22);
    return v;
}

lv_obj_t* asAction(lv_obj_t* card, const char* label, const char* desc, const char* btn, bool primary,
                   lv_event_cb_t cb, lv_obj_t** desc_out) {
    const int h = desc ? 72 : 64;
    const int bw = 28 + (int)strlen(btn) * 9;
    lv_obj_t* row = asRow(card, h);
    lv_obj_t* d = asRowText(row, h, label, desc, bw + 16, nullptr);
    if (desc_out) *desc_out = d;
    return asPill(row, AS_CW - AS_PAD - bw, (h - 40) / 2, bw, 40, btn, primary, nullptr, &font_text_14, cb,
                  nullptr);
}

lv_obj_t* asPill(lv_obj_t* parent, int x, int y, int w, int h, const char* label, bool primary,
                 const char* glyph, const lv_font_t* font, lv_event_cb_t cb, void* user) {
    lv_obj_t* b = auraTap(parent, x, y, w, h, primary ? AU_FILL_ACCENT : AU_FILL_RAISED, 999, cb, user);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b, SX(8), LV_PART_MAIN);
    lv_obj_set_user_data(b, primary ? (void*)1 : nullptr);
    if (glyph) auraIcon(b, &font_aura_24, primary ? AU_ON_ACCENT : AU_TEXT2, glyph);
    auraLabel(b, font, primary ? AU_ON_ACCENT : AU_TEXT, label, 0);
    return b;
}

lv_obj_t* asPillLabel(lv_obj_t* pill) {
    const uint32_t n = lv_obj_get_child_count(pill);
    return n ? lv_obj_get_child(pill, (int32_t)n - 1) : nullptr;
}

void asPillBusy(lv_obj_t* pill, bool busy) {
    if (!pill) return;
    lv_obj_set_disabled(pill, busy);
    const bool primary = lv_obj_get_user_data(pill) != nullptr;
    auraSetInk(asPillLabel(pill), busy ? AU_TEXT3 : (primary ? AU_ON_ACCENT : AU_TEXT));
}

lv_obj_t* asEdgedBox(lv_obj_t* parent, int x, int y, int w, int h, int radius, int edge, AuraFill outer,
                     AuraFill inner, lv_obj_t** outer_out) {
    lv_obj_t* o = auraBox(parent, x, y, w, h, outer, radius);
    // The edge is panel px on purpose: a 2 px border stays 2 px on the 7".
    lv_obj_t* i = auraBox(o, -1, -1, -1, -1, inner, 0);
    lv_obj_set_pos(i, edge, edge);
    lv_obj_set_size(i, SX(w) - 2 * edge, SY(h) - 2 * edge);
    lv_obj_set_style_radius(i, SMIN(radius) - edge, LV_PART_MAIN);
    if (outer_out) *outer_out = o;
    return i;
}

// ── dialogs ─────────────────────────────────────────────────────────────────
static lv_obj_t*   s_dlg = nullptr;   // the scrim; the dialog is its child
static AsOptPicked s_opt_picked = nullptr;
static void*       s_opt_user = nullptr;
static AsTextDone  s_pad_done = nullptr;
static void*       s_pad_user = nullptr;
static lv_obj_t*   s_pad_value = nullptr;
static char        s_pad_buf[16];

bool asDialogOpen(void) { return s_dlg != nullptr; }

void asDialogClose(void) {
    if (!s_dlg) return;
    lv_obj_t* d = s_dlg;
    s_dlg = nullptr;
    s_pad_value = nullptr;
    // Async: this is usually called from a click inside the dialog itself.
    lv_obj_delete_async(d);
}

static void scrimClick(lv_event_t* e) {
    if (lv_event_get_target(e) == lv_event_get_current_target(e)) asDialogClose();
}

static void closeClick(lv_event_t*) { asDialogClose(); }

static lv_obj_t* dialogBase(int x, int y, int w, int h) {
    asDialogClose();
    lv_obj_t* scrim = auraBox(lv_screen_active(), 0, 0, 800, 480, AU_FILL_BG, 0);
    lv_obj_set_style_bg_opa(scrim, 184, LV_PART_MAIN);   // the design's 72 % ground
    lv_obj_set_clickable(scrim, true);
    lv_obj_add_event_cb(scrim, scrimClick, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* d = auraBox(scrim, x, y, w, h, AU_FILL_SURFACE, 24);
    lv_obj_add_style(d, &aura_st_border, LV_PART_MAIN);
    lv_obj_set_clickable(d, true);   // a tap on the card is not a tap on the scrim
    s_dlg = scrim;
    return d;
}

static void dialogClose(lv_obj_t* d, int w, int y) {
    lv_obj_t* b = auraIconBtn(d, w - 20 - 44, y, 44, AU_FILL_RAISED, &font_aura_24, AU_TEXT2, AU_IC_X,
                              closeClick, nullptr);
    lv_obj_set_ext_click_area(b, SMIN(6));
}

static void optClick(lv_event_t* e) {
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    AsOptPicked cb = s_opt_picked;
    void* user = s_opt_user;
    asDialogClose();
    if (cb) cb(i, user);
}

void asOptionDialog(const char* title, const char* sub, int count, int sel, AsOptText text, AsOptPicked picked,
                    void* user) {
    const int w = 440, x = 180, y = 32;
    int h = 72 + count * 56 + 8;
    if (h > 416) h = 416;
    lv_obj_t* d = dialogBase(x, y, w, h);
    s_opt_picked = picked;
    s_opt_user = user;

    lv_obj_t* t = auraLabel(d, &font_text_20, AU_TEXT, title, 300);
    asPos(t, 24, sub ? 14 : 23);
    if (sub) {
        lv_obj_t* s = auraLabel(d, &font_text_14, AU_TEXT3, sub, 300);
        asPos(s, 24, 42);
    }
    dialogClose(d, w, 14);

    lv_obj_t* list = auraScrollCol(d, 8, 72, w - 16, h - 80, 4);
    lv_obj_set_clickable(list, true);
    lv_obj_t* sel_row = nullptr;
    char buf[64];
    for (int i = 0; i < count; i++) {
        const bool on = (i == sel);
        lv_obj_t* row = auraTap(list, -1, -1, w - 24, 52, on ? AU_FILL_RAISED : AU_FILL_NONE, 14, optClick,
                                (void*)(intptr_t)i);
        buf[0] = 0;
        text(i, buf, sizeof(buf));
        lv_obj_t* l = auraLabel(row, &font_text_16, on ? AU_ACCENT : AU_TEXT, buf, w - 24 - 32 - 40);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, SX(16), 0);
        if (on) {
            lv_obj_t* c = auraIcon(row, &font_aura_24, AU_ACCENT, AU_IC_CHECK);
            lv_obj_align(c, LV_ALIGN_RIGHT_MID, -SX(16), 0);
            sel_row = row;
        }
    }
    // Open on the current value, roughly centred, not at the top of 80 zones.
    if (sel_row) {
        lv_obj_update_layout(list);
        int32_t target = lv_obj_get_y(sel_row) - (lv_obj_get_height(list) - lv_obj_get_height(sel_row)) / 2;
        if (target > 0) lv_obj_scroll_to_y(list, target, LV_ANIM_OFF);
    }
}

static void confirmCancel(lv_event_t*) { asDialogClose(); }

void asConfirmDialog(const char* title, const char* body, const char* action, lv_event_cb_t on_action) {
    lv_obj_t* d = dialogBase(180, 128, 440, 220);
    lv_obj_t* t = auraLabel(d, &font_text_24, AU_TEXT, title, 384);
    asPos(t, 28, 28);
    lv_obj_t* b = auraLabel(d, &font_text_16, AU_TEXT2, body, 0);
    lv_obj_set_width(b, SX(384));
    lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
    asPos(b, 28, 70);
    asPill(d, 28, 144, 186, 48, "Cancel", false, nullptr, &font_text_16, confirmCancel, nullptr);
    asPill(d, 226, 144, 186, 48, action, true, nullptr, &font_text_16, on_action, nullptr);
}

// ── number pad (Coordinates) ────────────────────────────────────────────────
static void padRefresh(void) {
    if (s_pad_value) lv_label_set_text(s_pad_value, s_pad_buf);
}

static void padKey(lv_event_t* e) {
    const char* k = (const char*)lv_event_get_user_data(e);
    size_t n = strlen(s_pad_buf);
    if (strcmp(k, "DEL") == 0) {
        if (n) s_pad_buf[n - 1] = 0;
    } else if (strcmp(k, "OK") == 0) {
        char out[sizeof(s_pad_buf)];
        strlcpy(out, s_pad_buf, sizeof(out));
        AsTextDone cb = s_pad_done;
        void* user = s_pad_user;
        asDialogClose();
        if (cb) cb(out, user);
        return;
    } else if (n < 12) {   // the legacy field's max length
        s_pad_buf[n] = k[0];
        s_pad_buf[n + 1] = 0;
    }
    padRefresh();
}

static lv_obj_t* padKeyBox(lv_obj_t* d, int x, int y, int w, int h, AuraFill fill, AuraInk ink,
                           const lv_font_t* font, const char* label, const char* key) {
    lv_obj_t* k = auraTap(d, x, y, w, h, fill, 12, padKey, (void*)key);
    if (fill != AU_FILL_ACCENT) lv_obj_add_style(k, &aura_st_line_fill, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_t* l = auraLabel(k, font, ink, label, 0);
    lv_obj_center(l);
    return k;
}

void asNumberPad(const char* title, const char* sub, const char* initial, AsTextDone done, void* user) {
    const int w = 360;
    lv_obj_t* d = dialogBase(220, 20, w, 440);
    s_pad_done = done;
    s_pad_user = user;
    strlcpy(s_pad_buf, initial ? initial : "", sizeof(s_pad_buf));

    lv_obj_t* t = auraLabel(d, &font_text_20, AU_TEXT, title, 240);
    asPos(t, 24, 20);
    lv_obj_t* s = auraLabel(d, &font_text_14, AU_TEXT3, sub, 240);
    asPos(s, 24, 48);
    dialogClose(d, w, 16);

    lv_obj_t* field = asEdgedBox(d, 24, 84, w - 48, 64, 16, 2, AU_FILL_ACCENT, AU_FILL_RAISED, nullptr);
    lv_obj_set_flex_flow(field, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(field, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(field, SX(18), LV_PART_MAIN);
    lv_obj_set_style_pad_column(field, 2, LV_PART_MAIN);
    s_pad_value = auraLabel(field, &font_text_32, AU_TEXT, s_pad_buf, 0);
    lv_obj_t* cur = auraBox(field, -1, -1, -1, 34, AU_FILL_ACCENT, 0);
    lv_obj_set_width(cur, 2);

    static const char* const KEYS[3][4] = { { "7", "8", "9", "DEL" }, { "4", "5", "6", "-" },
                                            { "1", "2", "3", "." } };
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            const char* k = KEYS[r][c];
            const int kx = 24 + c * 80, ky = 172 + r * 64;
            const bool digit = k[0] >= '0' && k[0] <= '9';
            if (strcmp(k, "DEL") == 0) {
                lv_obj_t* b = padKeyBox(d, kx, ky, 72, 56, AU_FILL_LINE, AU_TEXT2, &font_text_20, "", k);
                lv_obj_t* g = lv_obj_get_child(b, 0);
                lv_obj_set_style_text_font(g, &font_aura_24, LV_PART_MAIN);
                lv_label_set_text(g, AU_IC_ARROW_L);
            } else {
                padKeyBox(d, kx, ky, 72, 56, digit ? AU_FILL_RAISED : AU_FILL_LINE, digit ? AU_TEXT : AU_TEXT2,
                          &font_text_20, k, k);
            }
        }
    }
    padKeyBox(d, 24, 364, 152, 56, AU_FILL_RAISED, AU_TEXT, &font_text_20, "0", "0");
    lv_obj_t* ok = padKeyBox(d, 184, 364, 152, 56, AU_FILL_ACCENT, AU_ON_ACCENT, &font_aura_24, AU_IC_CHECK, "OK");
    (void)ok;
}

// ── full-screen text entry ──────────────────────────────────────────────────
// Design: WifiPassword / WifiFailed. Built once and reused for the Wi-Fi
// password and the location name. The keyboard is kit tap targets rather than
// lv_keyboard so every key takes the shared role styles and the design's
// geometry (row insets, wide keys) exactly.
#define TE_MAX 64

static lv_obj_t*     s_te_scr = nullptr;
static lv_obj_t*     s_te_caption = nullptr;
static lv_obj_t*     s_te_title = nullptr;
static lv_obj_t*     s_te_action = nullptr;
static lv_obj_t*     s_te_edge = nullptr;    // outer box of the field = its 2 px edge
static lv_obj_t*     s_te_clip = nullptr;
static lv_obj_t*     s_te_line = nullptr;    // text + cursor, slid left when long
static lv_obj_t*     s_te_text = nullptr;
static lv_obj_t*     s_te_cursor = nullptr;
static lv_obj_t*     s_te_help_icon = nullptr;
static lv_obj_t*     s_te_help = nullptr;
static lv_obj_t*     s_te_keys[26];
static lv_obj_t*     s_te_shift_glyph = nullptr;
static lv_obj_t*     s_te_shift_text = nullptr;
static lv_obj_t*     s_te_mode_lbl = nullptr;
static char          s_te_buf[TE_MAX + 1];
static int           s_te_max = TE_MAX;
static int           s_te_mode = 0;          // 0 lower, 1 upper (one-shot), 2 symbols, 3 more symbols
static AsTextDone    s_te_done = nullptr;
static void*         s_te_user = nullptr;
static lv_event_cb_t s_te_back = nullptr;

static const char* const TE_ROWS[4][3] = {
    { "qwertyuiop", "asdfghjkl", "zxcvbnm" },
    { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" },
    { "1234567890", "-/:;()$&@", "_?!'\"+=" },
    { "[]{}#%^*<>", "\\|~`'\"_+=", ".,?!&@$" },
};

static void teShowText(void) {
    lv_label_set_text(s_te_text, s_te_buf);
    // Keep the end of a long entry in view, the way a phone field does.
    lv_obj_update_layout(s_te_line);
    const int32_t lw = lv_obj_get_width(s_te_line);
    const int32_t cw = lv_obj_get_content_width(s_te_clip);
    lv_obj_set_x(s_te_line, lw > cw ? cw - lw : 0);
}

static void tePaintKeys(void) {
    for (int r = 0, k = 0; r < 3; r++) {
        const char* row = TE_ROWS[s_te_mode][r];
        for (int c = 0; row[c]; c++, k++) {
            char s[2] = { row[c], 0 };
            lv_label_set_text(lv_obj_get_child(s_te_keys[k], 0), s);
        }
    }
    const bool letters = s_te_mode < 2;
    lv_obj_set_hidden(s_te_shift_glyph, !letters);
    lv_obj_set_hidden(s_te_shift_text, letters);
    lv_label_set_text(s_te_shift_text, s_te_mode == 2 ? "#+=" : "123");
    auraSetInk(s_te_shift_glyph, s_te_mode == 1 ? AU_ACCENT : AU_TEXT2);
    lv_label_set_text(s_te_mode_lbl, letters ? "123" : "abc");
}

static void teAppend(const char* s) {
    const size_t n = strlen(s_te_buf), add = strlen(s);
    if ((int)(n + add) > s_te_max) return;
    memcpy(s_te_buf + n, s, add + 1);
    teShowText();
}

static void teKey(lv_event_t* e) {
    const int k = (int)(intptr_t)lv_event_get_user_data(e);
    int r = k < 10 ? 0 : (k < 19 ? 1 : 2);
    int c = k - (r == 0 ? 0 : (r == 1 ? 10 : 19));
    char s[2] = { TE_ROWS[s_te_mode][r][c], 0 };
    teAppend(s);
    if (s_te_mode == 1) { s_te_mode = 0; tePaintKeys(); }   // shift is one-shot
}

static void teChar(lv_event_t* e) { teAppend((const char*)lv_event_get_user_data(e)); }

static void teDelete(lv_event_t*) {
    size_t n = strlen(s_te_buf);
    if (!n) return;
    // A whole UTF-8 sequence: the location name can arrive with accents.
    do { n--; } while (n > 0 && ((uint8_t)s_te_buf[n] & 0xC0) == 0x80);
    s_te_buf[n] = 0;
    teShowText();
}

static void teShift(lv_event_t*) {
    s_te_mode = s_te_mode == 0 ? 1 : s_te_mode == 1 ? 0 : s_te_mode == 2 ? 3 : 2;
    tePaintKeys();
}

static void teMode(lv_event_t*) {
    s_te_mode = s_te_mode < 2 ? 2 : 0;
    tePaintKeys();
}

static void teGo(lv_event_t*) {
    if (lv_obj_has_state(s_te_action, LV_STATE_DISABLED)) return;
    if (s_te_done) s_te_done(s_te_buf, s_te_user);
}

static void teBack(lv_event_t* e) {
    if (s_te_back) s_te_back(e);
}

static lv_obj_t* teKeyBox(int x, int y, int w, AuraFill fill, lv_event_cb_t cb, void* user) {
    lv_obj_t* k = auraTap(s_te_scr, x, y, w, 62, fill, 12, cb, user);
    if (fill == AU_FILL_SURFACE)
        lv_obj_add_style(k, &aura_st_raised, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
    else if (fill == AU_FILL_RAISED)
        lv_obj_add_style(k, &aura_st_line_fill, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
    return k;
}

void asTextEntryBuild(void) {
    if (s_te_scr) return;
    initStyles();
    s_te_scr = auraScreen();
    lv_obj_add_event_cb(s_te_scr, screenUnloaded, LV_EVENT_SCREEN_UNLOADED, nullptr);

    auraIconBtn(s_te_scr, 16, 16, 48, AU_FILL_SURFACE, &font_aura_24, AU_TEXT2, AU_IC_ARROW_L, teBack, nullptr);
    s_te_caption = auraLabel(s_te_scr, &font_text_14, AU_TEXT3, "", 400);
    asPos(s_te_caption, 80, 14);
    s_te_title = auraLabel(s_te_scr, &font_text_24, AU_TEXT, "", 552);
    asPos(s_te_title, 80, 32);
    s_te_action = asPill(s_te_scr, 652, 16, 132, 48, "", true, nullptr, &font_text_16, teGo, nullptr);

    lv_obj_t* inner = asEdgedBox(s_te_scr, 16, 80, 768, 56, 16, 2, AU_FILL_ACCENT, AU_FILL_SURFACE, &s_te_edge);
    lv_obj_t* lock = auraIcon(inner, &font_aura_24, AU_TEXT3, AU_IC_LOCK);
    lv_obj_align(lock, LV_ALIGN_LEFT_MID, SX(16), 0);
    s_te_clip = auraBox(inner, 52, 0, 768 - 4 - 52 - 18, 52, AU_FILL_NONE, 0);
    s_te_line = auraBox(s_te_clip, 0, 0, LV_SIZE_CONTENT, 52, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(s_te_line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_te_line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_te_line, SX(4), LV_PART_MAIN);
    s_te_text = auraLabel(s_te_line, &font_text_20, AU_TEXT, "", 0);
    s_te_cursor = auraBox(s_te_line, -1, -1, -1, 26, AU_FILL_ACCENT, 0);
    lv_obj_set_width(s_te_cursor, 2);

    lv_obj_t* help = auraBox(s_te_scr, 20, 144, 760, 24, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(help, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(help, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(help, SX(8), LV_PART_MAIN);
    s_te_help_icon = auraIcon(help, &font_aura_24, AU_TEXT3, AU_IC_ALERT);
    s_te_help = auraLabel(help, &font_text_14, AU_TEXT3, "", 720);

    // Keyboard: four rows of 62 px keys with 6 px gaps from y 196 (design keyboard()).
    const int y0 = 196, kw = 71, g = 6;
    int k = 0;
    for (int i = 0; i < 10; i++, k++) {
        s_te_keys[k] = teKeyBox(18 + i * (kw + g), y0, kw, AU_FILL_SURFACE, teKey, (void*)(intptr_t)k);
        lv_obj_center(auraLabel(s_te_keys[k], &font_text_20, AU_TEXT, "", 0));
    }
    for (int i = 0; i < 9; i++, k++) {
        s_te_keys[k] = teKeyBox(56 + i * (kw + g), y0 + 68, kw, AU_FILL_SURFACE, teKey, (void*)(intptr_t)k);
        lv_obj_center(auraLabel(s_te_keys[k], &font_text_20, AU_TEXT, "", 0));
    }
    const int y2 = y0 + 2 * 68;
    lv_obj_t* shift = teKeyBox(18, y2, 109, AU_FILL_RAISED, teShift, nullptr);
    s_te_shift_glyph = auraIcon(shift, &font_aura_24, AU_TEXT2, AU_IC_CHEV_U);
    lv_obj_center(s_te_shift_glyph);
    s_te_shift_text = auraLabel(shift, &font_text_14, AU_TEXT2, "#+=", 0);
    lv_obj_center(s_te_shift_text);
    for (int i = 0; i < 7; i++, k++) {
        s_te_keys[k] = teKeyBox(133 + i * (kw + g), y2, kw, AU_FILL_SURFACE, teKey, (void*)(intptr_t)k);
        lv_obj_center(auraLabel(s_te_keys[k], &font_text_20, AU_TEXT, "", 0));
    }
    lv_obj_t* del = teKeyBox(672, y2, 110, AU_FILL_RAISED, teDelete, nullptr);
    lv_obj_center(auraIcon(del, &font_aura_24, AU_TEXT2, AU_IC_ARROW_L));

    const int y3 = y0 + 3 * 68;
    lv_obj_t* mode = teKeyBox(18, y3, 109, AU_FILL_RAISED, teMode, nullptr);
    s_te_mode_lbl = auraLabel(mode, &font_text_14, AU_TEXT2, "123", 0);
    lv_obj_center(s_te_mode_lbl);
    lv_obj_t* comma = teKeyBox(133, y3, kw, AU_FILL_SURFACE, teChar, (void*)",");
    lv_obj_center(auraLabel(comma, &font_text_20, AU_TEXT, ",", 0));
    lv_obj_t* space = teKeyBox(210, y3, 379, AU_FILL_RAISED, teChar, (void*)" ");
    lv_obj_center(auraLabel(space, &font_text_14, AU_TEXT2, "space", 0));
    lv_obj_t* dot = teKeyBox(595, y3, kw, AU_FILL_SURFACE, teChar, (void*)".");
    lv_obj_center(auraLabel(dot, &font_text_20, AU_TEXT, ".", 0));
    lv_obj_t* go = teKeyBox(672, y3, 110, AU_FILL_ACCENT, teGo, nullptr);
    lv_obj_center(auraIcon(go, &font_aura_24, AU_ON_ACCENT, AU_IC_CHECK));

    s_te_mode = 0;
    tePaintKeys();
}

void asTextEntryOpen(const char* caption, const char* title, const char* action, const char* initial,
                     int max_len, const char* helper, AsTextDone done, void* user, lv_event_cb_t back) {
    asTextEntryBuild();
    lv_label_set_text(s_te_caption, caption ? caption : "");
    lv_label_set_text(s_te_title, title ? title : "");
    lv_label_set_text(asPillLabel(s_te_action), action ? action : "");
    asPillBusy(s_te_action, false);
    s_te_max = (max_len > 0 && max_len <= TE_MAX) ? max_len : TE_MAX;
    strlcpy(s_te_buf, initial ? initial : "", (size_t)s_te_max + 1);
    s_te_done = done;
    s_te_user = user;
    s_te_back = back;
    s_te_mode = 0;
    tePaintKeys();
    asTextEntryHelper(nullptr, helper ? helper : "", AS_TONE_TEXT3);
    asLoad(s_te_scr);
    teShowText();
}

const char* asTextEntryText(void) { return s_te_buf; }

void asTextEntryClear(void) {
    s_te_buf[0] = 0;
    if (s_te_text) teShowText();
}

void asTextEntryHelper(const char* glyph, const char* text, AsTone tone) {
    if (!s_te_help) return;
    lv_obj_set_hidden(s_te_help_icon, glyph == nullptr);
    if (glyph) lv_label_set_text(s_te_help_icon, glyph);
    lv_label_set_text(s_te_help, text ? text : "");
    asSetTone(s_te_help, tone);
    asSetTone(s_te_help_icon, tone);
    asSetEdgeBad(s_te_edge, tone == AS_TONE_BAD);
}

lv_obj_t* asTextEntryAction(void) { return s_te_action; }
lv_obj_t* asTextEntryScreen(void) { return s_te_scr; }

// ── the contract (aura_ui.h) ────────────────────────────────────────────────
void createAuraSettings(void) {
    auraInit();   // idempotent; the shared role styles must exist first
    initStyles();
    asTextEntryBuild();
    // System first: it assigns scr_ota and every OTA global and loads
    // ota_channel, which the boot-OTA block right after this call depends on.
    asBuildSystem();
    asBuildAppearance();
    asBuildScreen();
    asBuildClock();
    asBuildSpeakers();
    asBuildNetwork();
    // The legacy entry points keep landing somewhere sensible: ev_settings
    // loads scr_general (falling back to scr_settings).
    scr_general  = asSectionScreen(AURA_SET_APPEARANCE);
    scr_settings = scr_general;
    scr_display  = asSectionScreen(AURA_SET_SCREEN);
    scr_clock_settings = asSectionScreen(AURA_SET_CLOCK);
    // ev_devices loads scr_devices: the rooms and groups, as it always did.
    if (!scr_devices) scr_devices = asSectionScreen(AURA_SET_SPEAKERS);
}

void auraOpenSettings(AuraSection s) {
    asLoad(asSectionScreen(s));
}
