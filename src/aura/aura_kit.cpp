/**
 * Aura primitives. Every Aura screen is built from these so the LVGL defaults
 * that are wrong for this design (padding, borders, scrollbars, scroll-on-drag,
 * theme colours) are switched off in ONE place, and every colour comes from a
 * shared role style (aura_palette.cpp) so a new cover repaints everything.
 *
 * All coordinates are DESIGN px (800x480) and pass through SX/SY/SMIN here.
 */
#include "aura.h"
#include "ui_fonts.h"
#include "ui_common.h"   // ui_busy_progress
#include <string.h>

static lv_style_t* fillStyle(AuraFill f) {
    switch (f) {
        case AU_FILL_BG:      return &aura_st_bg;
        case AU_FILL_SURFACE: return &aura_st_surface;
        case AU_FILL_RAISED:  return &aura_st_raised;
        case AU_FILL_LINE:    return &aura_st_line_fill;
        case AU_FILL_ACCENT:  return &aura_st_accent;
        case AU_FILL_TEXT2:   return &aura_st_fill_text2;
        default:              return nullptr;
    }
}

static lv_style_t* inkStyle(AuraInk k) {
    switch (k) {
        case AU_TEXT2:     return &aura_st_text2;
        case AU_TEXT3:     return &aura_st_text3;
        case AU_ACCENT:    return &aura_st_text_accent;
        case AU_ON_ACCENT: return &aura_st_text_on_accent;
        case AU_LINE:      return &aura_st_text_line;
        default:           return &aura_st_text;
    }
}

// LV_SIZE_CONTENT is a large POSITIVE coordinate in LVGL 9, so it must be
// tested before "> 0": scaled by SX/SY it overflows. On the 4" the factor is
// 480/480 and the compiler folds v*480/480 back to v, which hid this; on the
// 7" (600/480) every content-sized card got a garbage height and every
// settings page drew blank (#225).
static void place(lv_obj_t* o, int x, int y, int w, int h) {
    if (x != -1 || y != -1) lv_obj_set_pos(o, x == -1 ? 0 : SX(x), y == -1 ? 0 : SY(y));
    if (w == LV_SIZE_CONTENT) lv_obj_set_width(o, LV_SIZE_CONTENT);
    else if (w > 0) lv_obj_set_width(o, SX(w));
    if (h == LV_SIZE_CONTENT) lv_obj_set_height(o, LV_SIZE_CONTENT);
    else if (h > 0) lv_obj_set_height(o, SY(h));
}

void auraSetFill(lv_obj_t* o, AuraFill f) {
    const AuraFill all[] = { AU_FILL_BG, AU_FILL_SURFACE, AU_FILL_RAISED, AU_FILL_LINE, AU_FILL_ACCENT,
                             AU_FILL_TEXT2 };
    for (AuraFill a : all) lv_obj_remove_style(o, fillStyle(a), LV_PART_MAIN);
    lv_style_t* st = fillStyle(f);
    if (st) lv_obj_add_style(o, st, LV_PART_MAIN);
}

void auraSetInk(lv_obj_t* o, AuraInk k) {
    const AuraInk all[] = { AU_TEXT, AU_TEXT2, AU_TEXT3, AU_ACCENT, AU_ON_ACCENT, AU_LINE };
    for (AuraInk a : all) lv_obj_remove_style(o, inkStyle(a), LV_PART_MAIN);
    lv_obj_add_style(o, inkStyle(k), LV_PART_MAIN);
}

lv_obj_t* auraBox(lv_obj_t* parent, int x, int y, int w, int h, AuraFill fill, int radius) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_add_style(o, &aura_st_plain, LV_PART_MAIN);
    place(o, x, y, w, h);
    if (radius) lv_obj_set_style_radius(o, radius >= 999 ? LV_RADIUS_CIRCLE : SMIN(radius), LV_PART_MAIN);
    lv_style_t* st = fillStyle(fill);
    if (st) lv_obj_add_style(o, st, LV_PART_MAIN);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t* auraScreen(void) {
    lv_obj_t* s = lv_obj_create(NULL);
    lv_obj_remove_style_all(s);
    lv_obj_add_style(s, &aura_st_plain, LV_PART_MAIN);
    lv_obj_add_style(s, &aura_st_bg, LV_PART_MAIN);
    lv_obj_add_style(s, &aura_st_text, LV_PART_MAIN);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    return s;
}

lv_obj_t* auraLabel(lv_obj_t* parent, const lv_font_t* font, AuraInk ink, const char* txt, int w) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    lv_obj_add_style(l, inkStyle(ink), LV_PART_MAIN);
    lv_label_set_text(l, txt ? txt : "");
    if (w > 0) {
        // Width AND height AND long mode together: LONG_DOT needs a bounded
        // height to clip against, otherwise the label wraps and grows (#151).
        lv_obj_set_width(l, SX(w));
        lv_obj_set_height(l, lv_font_get_line_height(font));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    }
    return l;
}

lv_obj_t* auraIcon(lv_obj_t* parent, const lv_font_t* font, AuraInk ink, const char* glyph) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    lv_obj_add_style(l, inkStyle(ink), LV_PART_MAIN);
    lv_label_set_text(l, glyph);
    return l;
}

lv_obj_t* auraTap(lv_obj_t* parent, int x, int y, int w, int h, AuraFill fill, int radius,
                  lv_event_cb_t cb, void* user) {
    lv_obj_t* b = auraBox(parent, x, y, w, h, fill, radius);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    // Pressed: a ghost or surface button rises one step; an accent one dims.
    lv_obj_add_style(b, fill == AU_FILL_ACCENT ? &aura_st_pressed_accent : &aura_st_pressed,
                     (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    return b;
}

lv_obj_t* auraIconBtn(lv_obj_t* parent, int x, int y, int size, AuraFill fill,
                      const lv_font_t* icon_font, AuraInk ink, const char* glyph,
                      lv_event_cb_t cb, void* user) {
    lv_obj_t* b = auraTap(parent, x, y, size, size, fill, 999, cb, user);
    // Square in PANEL px too: SX and SY differ on the 7", and a disc must stay round.
    lv_obj_set_size(b, SMIN(size), SMIN(size));
    lv_obj_t* g = auraIcon(b, icon_font, ink, glyph);
    lv_obj_center(g);
    return b;
}

lv_obj_t* auraSlider(lv_obj_t* parent, int x, int y, int w, int h, int knob, AuraFill ind) {
    lv_obj_t* s = lv_slider_create(parent);
    lv_obj_remove_style_all(s);
    lv_obj_set_pos(s, SX(x), SY(y));
    lv_obj_set_size(s, SX(w), SMIN(h));
    lv_obj_add_style(s, &aura_st_raised, LV_PART_MAIN);
    lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_style_t* st = fillStyle(ind);
    lv_obj_add_style(s, st ? st : &aura_st_accent, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    if (knob > 0) {
        // The knob is the warm white in every palette; it sits on top of both fills.
        lv_obj_set_style_bg_color(s, lv_color_hex(AURA_HEX_WHITE), LV_PART_KNOB);
        lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
        lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_KNOB);
        int pad = (SMIN(knob) - SMIN(h)) / 2;
        lv_obj_set_style_pad_all(s, pad > 0 ? pad : 0, LV_PART_KNOB);
    }
    // A thin track is a small target; extend the hit area well past it so a
    // finger that lands a few px off still grabs it.
    lv_obj_set_ext_click_area(s, SMIN(16));
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    return s;
}

// ── progress inside a pill ───────────────────────────────────────────────────
// The fill is the pill's child marked by this tag in its user data, kept at
// index 0 so the pill's icon and label draw over it. Floating and outside the
// layout, so the pill's flex row does not see it; the parent's padding is
// subtracted because LVGL adds it to every child's position, floating or not.
static const char s_prog_tag = 0;

static lv_obj_t* pillFill(lv_obj_t* pill) {
    const uint32_t n = lv_obj_get_child_count(pill);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t* c = lv_obj_get_child(pill, (int32_t)i);
        if (lv_obj_get_user_data(c) == (void*)&s_prog_tag) return c;
    }
    return nullptr;
}

void auraPillProgress(lv_obj_t* pill, int pct) {
    if (!pill) return;
    lv_obj_t* f = pillFill(pill);
    if (pct < 0) {
        if (f) lv_obj_delete(f);
        return;
    }
    if (pct > 100) pct = 100;
#if AURA_DEV_NAV
    // Bench check: one line per 10% step, so the bar's progress shows in the log.
    static int s_last_dec = -1;
    if (!f) s_last_dec = -1;
    if (pct / 10 != s_last_dec) { s_last_dec = pct / 10; Serial.printf("[BUSY] %d%%\n", pct); }
#endif
    if (!f) {
        const bool on_accent = lv_color_eq(lv_obj_get_style_bg_color(pill, LV_PART_MAIN),
                                           lv_color_hex(aura_pal.accent));
        f = auraBox(pill, -1, -1, -1, -1, on_accent ? AU_FILL_BG : AU_FILL_ACCENT, 999);
        lv_obj_set_style_bg_opa(f, on_accent ? LV_OPA_30 : LV_OPA_40, LV_PART_MAIN);
        lv_obj_add_flag(f, (lv_obj_flag_t)(LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_FLOATING));
        lv_obj_set_user_data(f, (void*)&s_prog_tag);
        lv_obj_move_to_index(f, 0);
        const int32_t bw = lv_obj_get_style_border_width(pill, LV_PART_MAIN);
        lv_obj_set_pos(f, -lv_obj_get_style_pad_left(pill, LV_PART_MAIN) - bw,
                       -lv_obj_get_style_pad_top(pill, LV_PART_MAIN) - bw);
    }
    const int32_t w = lv_obj_get_width(pill), h = lv_obj_get_height(pill);
    // Never narrower than it is tall, so the rounded ends stay a capsule.
    const int32_t fw = h + (w > h ? (w - h) * pct / 100 : 0);
    if (lv_obj_get_width(f) != fw || lv_obj_get_height(f) != h) lv_obj_set_size(f, fw, h);
}

static lv_obj_t* s_busy_pill = nullptr;

static void busyPillHook(int pct) {
    if (s_busy_pill && lv_obj_is_valid(s_busy_pill)) auraPillProgress(s_busy_pill, pct);
}

void auraBusyPill(lv_obj_t* pill) {
    if (s_busy_pill && s_busy_pill != pill && lv_obj_is_valid(s_busy_pill)) auraPillProgress(s_busy_pill, -1);
    s_busy_pill = pill;
    if (pill) {
        lv_obj_update_layout(pill);
        auraPillProgress(pill, 0);
        ui_busy_progress = busyPillHook;
    } else {
        ui_busy_progress = nullptr;
    }
}

lv_obj_t* auraSwitch(lv_obj_t* parent, int x, int y) {
    lv_obj_t* sw = lv_switch_create(parent);
    lv_obj_remove_style_all(sw);
    lv_obj_set_pos(sw, SX(x), SY(y));
    lv_obj_set_size(sw, SMIN(56), SMIN(32));
    lv_obj_add_style(sw, &aura_st_raised, LV_PART_MAIN);
    lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_add_style(sw, &aura_st_accent, (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    // Knob: text2 when off, the ground colour when on (it sits on the accent).
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sw, -SMIN(4), LV_PART_KNOB);
    lv_obj_add_style(sw, &aura_st_fill_text2, LV_PART_KNOB);
    lv_obj_add_style(sw, &aura_st_bg, (lv_style_selector_t)LV_PART_KNOB | LV_STATE_CHECKED);
    lv_obj_set_ext_click_area(sw, SMIN(10));
    return sw;
}

lv_obj_t* auraHair(lv_obj_t* parent, int x, int y, int w) {
    lv_obj_t* o = auraBox(parent, x, y, w, -1, AU_FILL_LINE, 0);
    lv_obj_set_height(o, 1);
    return o;
}

lv_obj_t* auraScrollCol(lv_obj_t* parent, int x, int y, int w, int h, int gap) {
    lv_obj_t* c = auraBox(parent, x, y, w, h, AU_FILL_NONE, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(c, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_ACTIVE);
    // A thin, line-coloured bar while scrolling - the design's own scrollbar.
    lv_obj_set_style_width(c, SMIN(3), LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(c, 2, LV_PART_SCROLLBAR);
    lv_obj_add_style(c, &aura_st_line_fill, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(c, 0, LV_PART_SCROLLBAR);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(c, SY(gap), LV_PART_MAIN);
    return c;
}

// ── segmented control ───────────────────────────────────────────────────────
// A raised pill holding N equal tap targets; the selected one is accent-filled
// with on-accent text. Built from boxes rather than lv_buttonmatrix so each
// segment takes the shared role styles and repaints with the cover.
typedef struct { int sel; int n; } SegState;

static void segPaint(lv_obj_t* seg) {
    SegState* st = (SegState*)lv_obj_get_user_data(seg);
    for (int i = 0; i < st->n; i++) {
        lv_obj_t* b = lv_obj_get_child(seg, i);
        lv_obj_t* l = lv_obj_get_child(b, 0);
        bool on = (i == st->sel);
        auraSetFill(b, on ? AU_FILL_ACCENT : AU_FILL_NONE);
        auraSetInk(l, on ? AU_ON_ACCENT : AU_TEXT2);
    }
}

static void segClick(lv_event_t* e) {
    lv_obj_t* b = (lv_obj_t*)lv_event_get_current_target(e);
    lv_obj_t* seg = lv_obj_get_parent(b);
    SegState* st = (SegState*)lv_obj_get_user_data(seg);
    int idx = (int)lv_obj_get_index(b);
    if (idx == st->sel) return;
    st->sel = idx;
    segPaint(seg);
    lv_obj_send_event(seg, LV_EVENT_VALUE_CHANGED, NULL);
}

static void segDelete(lv_event_t* e) {
    lv_obj_t* seg = (lv_obj_t*)lv_event_get_current_target(e);
    lv_free(lv_obj_get_user_data(seg));
    lv_obj_set_user_data(seg, NULL);
}

lv_obj_t* auraSeg(lv_obj_t* parent, int x, int y, int w, int h, const char* opts, int sel) {
    lv_obj_t* seg = auraBox(parent, x, y, w, h, AU_FILL_RAISED, 999);
    lv_obj_set_style_pad_all(seg, SMIN(4), LV_PART_MAIN);
    lv_obj_set_style_pad_column(seg, SMIN(2), LV_PART_MAIN);
    lv_obj_set_flex_flow(seg, LV_FLEX_FLOW_ROW);
    SegState* st = (SegState*)lv_malloc(sizeof(SegState));
    st->sel = sel;
    st->n = 0;
    lv_obj_set_user_data(seg, st);
    lv_obj_add_event_cb(seg, segDelete, LV_EVENT_DELETE, NULL);

    char buf[96];
    const char* p = opts;
    while (p && *p) {
        const char* nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof(buf)) n = sizeof(buf) - 1;
        memcpy(buf, p, n);
        buf[n] = 0;
        lv_obj_t* b = auraTap(seg, -1, -1, -1, -1, AU_FILL_NONE, 999, segClick, NULL);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_height(b, lv_pct(100));
        lv_obj_t* l = auraLabel(b, &font_text_14, AU_TEXT2, buf, 0);
        lv_obj_center(l);
        st->n++;
        p = nl ? nl + 1 : nullptr;
    }
    segPaint(seg);
    return seg;
}

int auraSegGet(lv_obj_t* seg) {
    SegState* st = (SegState*)lv_obj_get_user_data(seg);
    return st ? st->sel : 0;
}

void auraSegSet(lv_obj_t* seg, int sel) {
    SegState* st = (SegState*)lv_obj_get_user_data(seg);
    if (!st || sel == st->sel || sel < 0 || sel >= st->n) return;
    st->sel = sel;
    segPaint(seg);
}
