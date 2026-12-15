/**
 * Aura palette: one dominant colour -> every role colour, and the shared styles
 * that carry them to the widgets. See include/aura.h for the idea and the rules.
 *
 * The maths is a straight port of the design generator's Palette class (the one
 * every Aura mock-up was rendered with), so the panel shows the colours that
 * were reviewed, not an approximation of them.
 */
#include "aura.h"
#include "aura_ui.h"
#include <Preferences.h>
#include <math.h>
#include <string.h>

AuraPal aura_pal;

lv_style_t aura_st_bg, aura_st_surface, aura_st_raised, aura_st_line_fill, aura_st_accent;
lv_style_t aura_st_fill_text2;
lv_style_t aura_st_text, aura_st_text2, aura_st_text3, aura_st_text_accent;
lv_style_t aura_st_text_on_accent, aura_st_text_line;
lv_style_t aura_st_border, aura_st_pressed, aura_st_pressed_accent, aura_st_plain;

static bool     s_inited = false;
static uint32_t s_source = AURA_HEX_NEUTRAL;

// ── colour maths ────────────────────────────────────────────────────────────
static void rgbToHsl(uint32_t c, float* h, float* s, float* l) {
    float r = ((c >> 16) & 0xFF) / 255.0f, g = ((c >> 8) & 0xFF) / 255.0f, b = (c & 0xFF) / 255.0f;
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
    *l = (mx + mn) / 2.0f;
    if (mx - mn < 1e-6f) { *h = 0; *s = 0; return; }
    float d = mx - mn;
    *s = (*l > 0.5f) ? d / (2.0f - mx - mn) : d / (mx + mn);
    float hh;
    if (mx == r)      hh = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) hh = (b - r) / d + 2.0f;
    else              hh = (r - g) / d + 4.0f;
    *h = hh / 6.0f;
}

static float hue2rgb(float p, float q, float t) {
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0f / 6) return p + (q - p) * 6 * t;
    if (t < 0.5f)     return q;
    if (t < 2.0f / 3) return p + (q - p) * (2.0f / 3 - t) * 6;
    return p;
}

static uint32_t hsl(float h, float s, float l) {
    float r, g, b;
    if (s <= 0) { r = g = b = l; }
    else {
        float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
        float p = 2 * l - q;
        r = hue2rgb(p, q, h + 1.0f / 3);
        g = hue2rgb(p, q, h);
        b = hue2rgb(p, q, h - 1.0f / 3);
    }
    uint32_t R = (uint32_t)lroundf(fminf(fmaxf(r, 0), 1) * 255);
    uint32_t G = (uint32_t)lroundf(fminf(fmaxf(g, 0), 1) * 255);
    uint32_t B = (uint32_t)lroundf(fminf(fmaxf(b, 0), 1) * 255);
    return (R << 16) | (G << 8) | B;
}

// a moved t of the way towards b, per channel.
static uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int sh = 16; sh >= 0; sh -= 8) {
        float ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
        uint32_t c = (uint32_t)lroundf(ca + (cb - ca) * t);
        out |= (c > 255 ? 255 : c) << sh;
    }
    return out;
}

void auraPalFrom(uint32_t dom, AuraPal* p) {
    float h, s, l;
    rgbToHsl(dom & 0xFFFFFF, &h, &s, &l);
    // The art task hands over a cover colour that is already darkened. Scaling
    // RGB keeps hue and (below L 0.5) HSL saturation, so both survive; only a
    // near-black sample is too dark to carry a hue, and it counts as grey.
    bool grey = (s < 0.14f) || (l < 0.03f);
    if (grey) { h = 0.61f; s = 0.10f; }
    float sat = fminf(s, 0.55f);
    p->bg      = hsl(h, sat * 0.85f, 0.075f);
    p->surface = hsl(h, sat * 0.70f, 0.125f);
    p->raised  = hsl(h, sat * 0.62f, 0.175f);
    p->line    = hsl(h, sat * 0.50f, 0.235f);
    p->accent  = grey ? 0xE9E5DD : hsl(h, fmaxf(0.55f, fminf(s * 1.15f, 0.90f)), 0.72f);
    p->on_accent = p->bg;
    p->text  = AURA_HEX_WHITE;
    p->text2 = mix(AURA_HEX_WHITE, p->bg, 0.28f);
    p->text3 = mix(AURA_HEX_WHITE, p->bg, 0.46f);
}

uint32_t auraPalSource(void) { return s_source; }

// ── styles ──────────────────────────────────────────────────────────────────
static inline lv_color_t C(uint32_t hex) { return lv_color_hex(hex); }

static void fillStyle(lv_style_t* st, uint32_t col) {
    lv_style_set_bg_color(st, C(col));
    lv_style_set_bg_opa(st, LV_OPA_COVER);
}

static void writeStyles(const AuraPal* p) {
    fillStyle(&aura_st_bg, p->bg);
    fillStyle(&aura_st_surface, p->surface);
    fillStyle(&aura_st_raised, p->raised);
    fillStyle(&aura_st_line_fill, p->line);
    fillStyle(&aura_st_accent, p->accent);
    fillStyle(&aura_st_fill_text2, p->text2);
    lv_style_set_text_color(&aura_st_text, C(p->text));
    lv_style_set_text_color(&aura_st_text2, C(p->text2));
    lv_style_set_text_color(&aura_st_text3, C(p->text3));
    lv_style_set_text_color(&aura_st_text_accent, C(p->accent));
    lv_style_set_text_color(&aura_st_text_on_accent, C(p->on_accent));
    lv_style_set_text_color(&aura_st_text_line, C(p->line));
    lv_style_set_border_color(&aura_st_border, C(p->line));
    fillStyle(&aura_st_pressed, p->raised);
}

void auraInit(void) {
    if (s_inited) return;
    s_inited = true;
    lv_style_t* all[] = { &aura_st_bg, &aura_st_surface, &aura_st_raised, &aura_st_line_fill,
                          &aura_st_accent, &aura_st_fill_text2, &aura_st_text, &aura_st_text2, &aura_st_text3,
                          &aura_st_text_accent, &aura_st_text_on_accent, &aura_st_text_line,
                          &aura_st_border, &aura_st_pressed, &aura_st_pressed_accent, &aura_st_plain };
    for (lv_style_t* st : all) lv_style_init(st);

    lv_style_set_border_width(&aura_st_border, 1);
    lv_style_set_border_opa(&aura_st_border, LV_OPA_COVER);
    lv_style_set_opa(&aura_st_pressed_accent, LV_OPA_80);

    lv_style_set_border_width(&aura_st_plain, 0);
    lv_style_set_pad_all(&aura_st_plain, 0);
    lv_style_set_pad_gap(&aura_st_plain, 0);
    lv_style_set_radius(&aura_st_plain, 0);
    lv_style_set_bg_opa(&aura_st_plain, LV_OPA_TRANSP);
    lv_style_set_outline_width(&aura_st_plain, 0);
    lv_style_set_shadow_width(&aura_st_plain, 0);

    auraPalFrom(AURA_HEX_NEUTRAL, &aura_pal);
    writeStyles(&aura_pal);
}

void auraPalApply(const AuraPal* p) {
    if (!s_inited) auraInit();
    aura_pal = *p;
    writeStyles(p);
    // Only COLOURS change here: every style keeps the same set of properties,
    // so nothing about any object's size, layout or text moves. LVGL reads a
    // style's values at draw time (LV_OBJ_STYLE_CACHE caches only WHICH
    // properties are set, not their values), so a repaint is all it takes.
    //
    // This used lv_obj_report_style_change() on all 14 styles, which walks every
    // object on EVERY screen - all of Settings, the Library, the clock faces -
    // and refreshes each one that uses the style with LV_STYLE_PROP_ANY: layout
    // marked dirty, every label re-measuring and re-wrapping its text. Per fade
    // step, ~25 times in 360 ms, right as the new cover fades in: the slow,
    // stuttering track change. A screen that is not showing repaints in full
    // when it loads, with whatever the styles hold by then.
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_obj_invalidate(lv_layer_sys());
}

// ── cross-fade ──────────────────────────────────────────────────────────────
// ~360 ms. Every step repaints the whole screen (every widget's colour moves),
// so the fade is kept short: long enough to read as a cross-fade, short enough
// that the partial-render panel is not redrawing for long.
static AuraPal  s_from, s_to;
static lv_anim_t s_anim;
static bool     s_anim_running = false;

static uint32_t lerpHex(uint32_t a, uint32_t b, int32_t v) {
    return mix(a, b, v / 256.0f);
}

static void fadeStep(void* var, int32_t v) {
    (void)var;
    AuraPal p;
    p.bg        = lerpHex(s_from.bg, s_to.bg, v);
    p.surface   = lerpHex(s_from.surface, s_to.surface, v);
    p.raised    = lerpHex(s_from.raised, s_to.raised, v);
    p.line      = lerpHex(s_from.line, s_to.line, v);
    p.accent    = lerpHex(s_from.accent, s_to.accent, v);
    p.on_accent = lerpHex(s_from.on_accent, s_to.on_accent, v);
    p.text      = s_to.text;
    p.text2     = lerpHex(s_from.text2, s_to.text2, v);
    p.text3     = lerpHex(s_from.text3, s_to.text3, v);
    auraPalApply(&p);
}

static void fadeDone(lv_anim_t* a) {
    (void)a;
    s_anim_running = false;
    auraPalApply(&s_to);   // land exactly, whatever rounding the steps did
}

void auraPalAnimateTo(uint32_t dom) {
    if (!s_inited) auraInit();
    s_source = dom & 0xFFFFFF;
    AuraPal target;
    auraPalFrom(s_source, &target);
    if (memcmp(&target, &aura_pal, sizeof(target)) == 0) return;
    if (s_anim_running) lv_anim_delete(&s_anim, fadeStep);
    s_from = aura_pal;
    s_to = target;
    lv_anim_init(&s_anim);
    lv_anim_set_var(&s_anim, &s_anim);
    lv_anim_set_exec_cb(&s_anim, fadeStep);
    lv_anim_set_values(&s_anim, 0, 256);
    lv_anim_set_duration(&s_anim, 360);
    lv_anim_set_completed_cb(&s_anim, fadeDone);
    s_anim_running = true;
    lv_anim_start(&s_anim);
}

// ── cover hook + preferences ────────────────────────────────────────────────
extern Preferences wifiPrefs;
bool aura_colour_from_cover = true;
bool aura_player_clock = true;
bool aura_home_clock = false;

void auraPrefsLoad(void) {
    aura_colour_from_cover = wifiPrefs.getBool("au_cover", true);
    aura_player_clock      = wifiPrefs.getBool("au_pclock", true);
    aura_home_clock        = wifiPrefs.getBool("au_home", false);
}

static uint32_t s_last_cover = AURA_HEX_NEUTRAL;

void auraOnCoverColour(uint32_t rgb) {
    s_last_cover = rgb & 0xFFFFFF;
    auraPalAnimateTo(aura_colour_from_cover ? s_last_cover : AURA_HEX_NEUTRAL);
}

void auraSetColourFromCover(bool on) {
    if (on == aura_colour_from_cover) return;
    aura_colour_from_cover = on;
    wifiPrefs.putBool("au_cover", on);
    auraPalAnimateTo(on ? s_last_cover : AURA_HEX_NEUTRAL);
}

void auraSetHomeClock(bool on) {
    if (on == aura_home_clock) return;
    aura_home_clock = on;
    wifiPrefs.putBool("au_home", on);
}

void auraSetPlayerClock(bool on) {
    if (on == aura_player_clock) return;
    aura_player_clock = on;
    wifiPrefs.putBool("au_pclock", on);
    auraPlayerSync();
}
