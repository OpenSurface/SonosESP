/**
 * Clock-face kit. See clock_kit.h, include/clock_face.h and the comments here.
 *
 * Threading: everything runs on the LVGL thread (face build/update from the
 * clock tick, the key handlers from LVGL events). The only cross-task data are
 * the SonosDevice fields, copied under deviceMutex, and the weather globals,
 * which clockBgTask writes lock-free by design (a torn read is cosmetic).
 *
 * Ported from the old aura_face_kit.cpp (removed with the faces it served):
 * the UTF-8 safe copy, the now-playing snapshot, the optimistic play key, the
 * cover view of art_dsc and the inert walk.
 */
#include <Arduino.h>
#include <math.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "clock_kit.h"
#include "i18n.h"
#include "ui_common.h"
#include "ui_fonts.h"
#include "clock_screen.h"
#include "config.h"

#define CK_OPTIMISTIC_MS 2500       // how long a tapped play/pause outranks the last poll

// ── 3.1 palette ─────────────────────────────────────────────────────────────
enum { K_TEXT = 0, K_FILL, K_LINE, K_ARC, K_BORDER, K_COUNT };

static lv_style_t s_st[K_COUNT][CK_ROLE_COUNT];
static lv_style_t s_st_screen;      // scr_clock ground
static lv_style_t s_st_pressed;     // keys: pressed feedback
static uint32_t   s_rgb[CK_ROLE_COUNT];
static uint8_t    s_opa[CK_ROLE_COUNT];
static bool       s_inited = false;
static uint8_t    s_theme = CK_THEME_DAY;
static uint8_t    s_mode = CK_MODE_DAY;

static uint32_t groundHex(uint8_t theme) {
    return theme == CK_THEME_AMBER ? CK_HEX_AMB_GROUND : CK_HEX_GROUND;
}
static uint32_t inkHex(uint8_t theme) {
    return theme == CK_THEME_AMBER ? CK_HEX_AMB_INK : CK_HEX_INK;
}

static void roleColour(uint8_t th, uint8_t m, uint32_t acc, bool playing, int r, uint32_t* rgb, uint8_t* opa) {
    *opa = LV_OPA_COVER;
    if (m == CK_MODE_NIGHT) {
        *rgb = CK_HEX_NIGHT_INK;
        switch (r) {
            case CK_INK2: case CK_INK3: case CK_TRACK: case CK_TICK: *opa = CK_OPA(60); break;
            case CK_LINE:                                         *opa = CK_OPA(40); break;
            case CK_SURFACE: case CK_ON_ACCENT:                   *rgb = CK_HEX_NIGHT_GROUND; break;
            default: break;   // INK, ACCENT, PLAYFILL, SIGNAL: the one night ink
        }
        return;
    }
    const bool amb = (th == CK_THEME_AMBER);
    const bool photo = (m == CK_MODE_PHOTO);
    const uint32_t ink  = amb ? CK_HEX_AMB_INK : CK_HEX_INK;
    const uint32_t ink2 = amb ? CK_HEX_AMB_INK2 : CK_HEX_INK2;
    const uint32_t ink3 = amb ? CK_HEX_AMB_INK3 : CK_HEX_INK3;
    const uint32_t line = amb ? CK_HEX_AMB_LINE : CK_HEX_LINE;
    const uint32_t surf = amb ? CK_HEX_AMB_SURFACE : CK_HEX_SURFACE;
    const uint32_t gnd  = groundHex(th);
    if (amb) acc = ink;    // the Amber face's accent is fixed to its ink
    switch (r) {
        case CK_INK:
            *rgb = (photo && !amb) ? CK_HEX_WHITE : ink;
            break;
        case CK_INK2:
        case CK_INK3:
            // Over a photo the tertiary tier is not used: it becomes secondary.
            // The Amber face keeps one ink over a photo (its design notes).
            if (photo) {
                if (amb) *rgb = ink;
                else { *rgb = CK_HEX_WHITE; *opa = CK_OPA(80); }
            } else {
                *rgb = (r == CK_INK2) ? ink2 : ink3;
            }
            break;
        case CK_LINE:
            if (photo) { *rgb = CK_HEX_WHITE; *opa = CK_OPA(24); }
            else       *rgb = line;
            break;
        case CK_TRACK:
            if (photo) { *rgb = CK_HEX_WHITE; *opa = CK_OPA(24); }
            else       { *rgb = ink; *opa = CK_OPA(16); }
            break;
        case CK_TICK:
            if (photo) { *rgb = amb ? ink : CK_HEX_WHITE; *opa = CK_OPA(56); }
            else       { *rgb = ink; *opa = CK_OPA(32); }
            break;
        case CK_SURFACE:
            if (photo) { *rgb = gnd; *opa = CK_OPA(72); }
            else       *rgb = surf;
            break;
        case CK_ACCENT:
            *rgb = acc;
            break;
        case CK_PLAYFILL:
            if (playing) *rgb = acc;
            else roleColour(th, m, acc, playing, CK_INK2, rgb, opa);
            break;
        case CK_ON_ACCENT:
            *rgb = gnd;
            break;
        case CK_SIGNAL:
        default:
            *rgb = CK_HEX_SIGNAL;
            break;
    }
}

static void writeRole(int r, uint32_t rgb, uint8_t opa, bool report) {
    const lv_color_t c = lv_color_hex(rgb);
    lv_style_set_text_color(&s_st[K_TEXT][r], c);
    lv_style_set_text_opa(&s_st[K_TEXT][r], opa);
    lv_style_set_bg_color(&s_st[K_FILL][r], c);
    lv_style_set_bg_opa(&s_st[K_FILL][r], opa);
    lv_style_set_line_color(&s_st[K_LINE][r], c);
    lv_style_set_line_opa(&s_st[K_LINE][r], opa);
    lv_style_set_arc_color(&s_st[K_ARC][r], c);
    lv_style_set_arc_opa(&s_st[K_ARC][r], opa);
    lv_style_set_border_color(&s_st[K_BORDER][r], c);
    lv_style_set_border_opa(&s_st[K_BORDER][r], opa);
    s_rgb[r] = rgb;
    s_opa[r] = opa;
    if (report) {
        for (int k = 0; k < K_COUNT; k++) lv_obj_report_style_change(&s_st[k][r]);
    }
}

void ckInit(void) {
    if (s_inited) return;
    s_inited = true;
    auraInit();   // aura_st_plain and the icon fonts; idempotent
    for (int k = 0; k < K_COUNT; k++)
        for (int r = 0; r < CK_ROLE_COUNT; r++) lv_style_init(&s_st[k][r]);
    for (int r = 0; r < CK_ROLE_COUNT; r++) {
        uint32_t rgb;
        uint8_t opa;
        roleColour(CK_THEME_DAY, CK_MODE_DAY, CK_HEX_INK, false, r, &rgb, &opa);
        writeRole(r, rgb, opa, false);
    }
    lv_style_init(&s_st_screen);
    lv_style_set_bg_color(&s_st_screen, lv_color_hex(CK_HEX_GROUND));
    lv_style_set_bg_opa(&s_st_screen, LV_OPA_COVER);
    lv_style_init(&s_st_pressed);
    lv_style_set_opa(&s_st_pressed, LV_OPA_60);
}

void ckPalApply(CkTheme theme, CkMode mode, uint32_t accent, bool playing) {
    ckInit();
    s_theme = theme;
    s_mode = mode;
    for (int r = 0; r < CK_ROLE_COUNT; r++) {
        uint32_t rgb;
        uint8_t opa;
        roleColour(theme, mode, accent, playing, r, &rgb, &opa);
        if (rgb != s_rgb[r] || opa != s_opa[r]) writeRole(r, rgb, opa, true);
    }
}

void ckPalReset(CkTheme theme) {
    ckInit();
    lv_style_set_bg_color(&s_st_screen, lv_color_hex(groundHex(theme)));
    lv_obj_report_style_change(&s_st_screen);
    ckPalApply(theme, CK_MODE_DAY, inkHex(theme), false);
}

uint32_t ckRoleHex(CkRole r) { return (r >= 0 && r < CK_ROLE_COUNT) ? s_rgb[r] : CK_HEX_INK; }
uint8_t  ckRoleOpa(CkRole r) { return (r >= 0 && r < CK_ROLE_COUNT) ? s_opa[r] : LV_OPA_COVER; }
CkMode   ckPalMode(void)     { return (CkMode)s_mode; }

static void setRole(lv_obj_t* o, int kind, CkRole r, lv_style_selector_t sel) {
    if (!o || r < 0 || r >= CK_ROLE_COUNT) return;
    ckInit();
    for (int i = 0; i < CK_ROLE_COUNT; i++) lv_obj_remove_style(o, &s_st[kind][i], sel);
    lv_obj_add_style(o, &s_st[kind][r], sel);
}

void ckText(lv_obj_t* o, CkRole r)  { setRole(o, K_TEXT, r, LV_PART_MAIN); }
void ckFill(lv_obj_t* o, CkRole r)  { setRole(o, K_FILL, r, LV_PART_MAIN); }
void ckLineR(lv_obj_t* o, CkRole r) { setRole(o, K_LINE, r, LV_PART_MAIN); }
void ckArcR(lv_obj_t* o, CkRole r, lv_part_t part) { setRole(o, K_ARC, r, part); }
void ckBorder(lv_obj_t* o, CkRole r, int width) {
    setRole(o, K_BORDER, r, LV_PART_MAIN);
    int32_t bw = SMIN(width);
    if (bw < 1) bw = 1;
    lv_obj_set_style_border_width(o, bw, LV_PART_MAIN);
}

// ── colour maths ────────────────────────────────────────────────────────────
static void toHsl(uint32_t c, float* h, float* s, float* l) {
    const float r = ((c >> 16) & 0xFF) / 255.0f, g = ((c >> 8) & 0xFF) / 255.0f, b = (c & 0xFF) / 255.0f;
    const float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
    *l = (mx + mn) / 2.0f;
    if (mx == mn) { *h = 0; *s = 0; return; }
    const float d = mx - mn;
    *s = (*l > 0.5f) ? d / (2.0f - mx - mn) : d / (mx + mn);
    if (mx == r)      *h = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) *h = (b - r) / d + 2.0f;
    else              *h = (r - g) / d + 4.0f;
    *h /= 6.0f;
}

static float hue2rgb(float p, float q, float t) {
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0f / 6) return p + (q - p) * 6 * t;
    if (t < 1.0f / 2) return q;
    if (t < 2.0f / 3) return p + (q - p) * (2.0f / 3 - t) * 6;
    return p;
}

static uint32_t fromHsl(float h, float s, float l) {
    float r, g, b;
    if (s <= 0) { r = g = b = l; }
    else {
        const float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
        const float p = 2 * l - q;
        r = hue2rgb(p, q, h + 1.0f / 3);
        g = hue2rgb(p, q, h);
        b = hue2rgb(p, q, h - 1.0f / 3);
    }
    const uint32_t R = (uint32_t)lroundf(r * 255), G = (uint32_t)lroundf(g * 255), B = (uint32_t)lroundf(b * 255);
    return (R << 16) | (G << 8) | B;
}

static float lum(uint32_t c) {
    float ch[3] = { ((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f, (c & 0xFF) / 255.0f };
    for (float& v : ch) v = (v <= 0.03928f) ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    return 0.2126f * ch[0] + 0.7152f * ch[1] + 0.0722f * ch[2];
}

static float contrast(uint32_t a, uint32_t b) {
    const float la = lum(a), lb = lum(b);
    return (fmaxf(la, lb) + 0.05f) / (fminf(la, lb) + 0.05f);
}

uint32_t ckAccentFrom(uint32_t cover_rgb) {
    float h, s, l;
    toHsl(cover_rgb & 0xFFFFFF, &h, &s, &l);
    if (s < 0.14f) return CK_HEX_INK;
    if (s > 0.70f) s = 0.70f;
    uint32_t c = fromHsl(h, s, l);
    while (contrast(c, CK_HEX_GROUND) < 4.5f && l < 0.85f) {
        l += 0.02f;
        if (l > 0.85f) l = 0.85f;
        c = fromHsl(h, s, l);
    }
    return c;
}

uint32_t ckMix(uint32_t a, uint32_t b, uint8_t pct_b) {
    if (pct_b > 100) pct_b = 100;
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        const int ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
        const int v = ca + ((cb - ca) * pct_b + (cb >= ca ? 50 : -50)) / 100;
        out |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << sh;
    }
    return out;
}

// ── 3.2 root ────────────────────────────────────────────────────────────────
static uint8_t  s_ground = CK_GROUND_DAY;
static uint32_t s_tint = 0;

static void groundApply(lv_obj_t* root) {
    if (!root) return;
    if (s_ground == CK_GROUND_PHOTO) {
        lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, LV_PART_MAIN);
        return;
    }
    const uint32_t rgb = (s_ground == CK_GROUND_NIGHT) ? CK_HEX_NIGHT_GROUND : (s_tint ? s_tint : groundHex(s_theme));
    lv_obj_set_style_bg_color(root, lv_color_hex(rgb), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, LV_PART_MAIN);
}

lv_obj_t* ckRootCreate(lv_obj_t* scr, CkTheme theme) {
    ckInit();
    s_theme = theme;
    s_ground = CK_GROUND_DAY;
    s_tint = 0;
    lv_obj_t* r = lv_obj_create(scr);
    lv_obj_remove_style_all(r);
    lv_obj_add_style(r, &aura_st_plain, LV_PART_MAIN);
    lv_obj_set_pos(r, 0, 0);
    lv_obj_set_size(r, SX(UI_DESIGN_W), SY(UI_DESIGN_H));
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    groundApply(r);
    return r;
}

void ckRootMode(lv_obj_t* root, CkGround g) {
    if (s_ground == g) return;
    s_ground = g;
    groundApply(root);
}

void ckRootTint(lv_obj_t* root, uint32_t rgb) {
    if (s_tint == rgb) return;
    s_tint = rgb;
    if (s_ground == CK_GROUND_DAY) groundApply(root);
}

void ckScreenStyle(lv_obj_t* scr_clock) {
    ckInit();
    lv_obj_add_style(scr_clock, &s_st_screen, LV_PART_MAIN);
}

void ckInert(lv_obj_t* root) {
    if (!root) return;
    if (!lv_obj_has_flag(root, LV_OBJ_FLAG_USER_1)) lv_obj_remove_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    const uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; i++) ckInert(lv_obj_get_child(root, i));
}

lv_obj_t* ckBox(lv_obj_t* parent, int x, int y, int w, int h) {
    ckInit();
    lv_obj_t* o = auraBox(parent, x, y, w > 0 ? w : LV_SIZE_CONTENT, h > 0 ? h : LV_SIZE_CONTENT, AU_FILL_NONE, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return o;
}

void ckShow(lv_obj_t* o, bool show) {
    if (!o) return;
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) != show) return;
    if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else      lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void ckSetText(lv_obj_t* l, const char* s) {
    if (!l || !s) return;
    const char* cur = lv_label_get_text(l);
    if (cur && strcmp(cur, s) == 0) return;
    lv_label_set_text(l, s);
}

// Real-px position of the anchor-relative top-left for a w x h box.
static void anchorPos(int x, int y, CkAnchor a, int32_t w, int32_t h, int32_t* ox, int32_t* oy) {
    const int ax = (int)a % 3, ay = (int)a / 3;
    int32_t px = SX(x), py = SY(y);
    if (ax == 1) px -= w / 2;
    else if (ax == 2) px -= w;
    if (ay == 1) py -= h / 2;
    else if (ay == 2) py -= h;
    *ox = px;
    *oy = py;
}

void ckPlace(lv_obj_t* o, int x, int y, CkAnchor a) {
    if (!o) return;
    lv_obj_update_layout(o);
    int32_t px, py;
    anchorPos(x, y, a, lv_obj_get_width(o), lv_obj_get_height(o), &px, &py);
    lv_obj_set_pos(o, px, py);
}

// ── 3.3 text ────────────────────────────────────────────────────────────────
const lv_font_t* ckFont(CkTextSize s) {
    switch (s) {
        case CK_T12: return &font_text_12;
        case CK_T14: return &font_text_14;
        case CK_T16: return &font_text_16;
        case CK_T18:                              // no 18 px face in the firmware
        case CK_T20: return &font_text_20;
        case CK_T24: return &font_text_24;
        case CK_T32: return &font_text_32;
        case CK_T48: return &font_text_48;
        default:     return &font_text_16;
    }
}

int ckLineH(CkTextSize s) {
    static const int16_t LH[] = { 16, 20, 24, 24, 28, 32, 40, 56 };
    return (s >= 0 && s <= CK_T48) ? LH[s] : 24;
}

const lv_font_t* ckFontAscii(CkTextSize s) {
#if defined(SCREEN_SIZE) && SCREEN_SIZE == 7
    // Translated words carry accents ("søndag", "février") and the two bare
    // faces below have none: 12 takes the 16 px face, 24 the 24 px one.
    if (i18nLang() != 0) return s == CK_T24 ? &font_text_20 : ckFont(s);
    switch (s) {
        case CK_T12: return &lv_font_montserrat_14;   // font_text_12 is 16 here, as is 14
        case CK_T24: return &lv_font_montserrat_28;   // font_text_24 is 32 here, as is 32
        default:     break;
    }
#endif
    return ckFont(s);
}

static lv_obj_t* textLabel(lv_obj_t* parent, const lv_font_t* f, CkTextSize s, CkRole r, int x, int y, int w,
                           lv_text_align_t al);

lv_obj_t* ckText(lv_obj_t* parent, CkTextSize s, CkRole r, int x, int y, int w, lv_text_align_t al) {
    return textLabel(parent, ckFont(s), s, r, x, y, w, al);
}

lv_obj_t* ckTextA(lv_obj_t* parent, CkTextSize s, CkRole r, int x, int y, int w, lv_text_align_t al) {
    return textLabel(parent, ckFontAscii(s), s, r, x, y, w, al);
}

static lv_obj_t* textLabel(lv_obj_t* parent, const lv_font_t* f, CkTextSize s, CkRole r, int x, int y, int w,
                           lv_text_align_t al) {
    ckInit();
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, LV_PART_MAIN);
    ckText(l, r);
    lv_label_set_text(l, "");
    const int32_t lh = lv_font_get_line_height(f);
    const int32_t box = SY(ckLineH(s));
    if (w > 0) {
        // Width AND height AND long mode together: LONG_DOT needs a bounded
        // height to clip against, otherwise the label wraps and grows (#151).
        lv_obj_set_size(l, SX(w), lh);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(l, al, LV_PART_MAIN);
    }
    const int32_t ty = SY(y) + (box - lh) / 2;
    lv_obj_set_pos(l, SX(x), ty);
    return l;
}

void ckCaps(lv_obj_t* l) {
    if (l) lv_obj_set_style_text_letter_space(l, SMIN(2), LV_PART_MAIN);
}

void ckSetCaps(lv_obj_t* l, const char* s) {
    char buf[128];
    strlcpy(buf, s ? s : "", sizeof(buf));
    i18nUpper(buf);
    ckSetText(l, buf);
}

int ckTextW(const char* s, CkTextSize sz, bool caps) {
    if (!s || !s[0]) return 0;
    lv_point_t p;
    lv_text_get_size(&p, s, ckFont(sz), caps ? SMIN(2) : 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return (int)((p.x * UI_DESIGN_W + DISPLAY_WIDTH - 1) / DISPLAY_WIDTH);
}

lv_obj_t* ckIcon(lv_obj_t* parent, int size, CkRole r, const char* glyph) {
    ckInit();
    const lv_font_t* f = size <= 16 ? &font_aura_16 : size <= 24 ? &font_aura_24 : size <= 32 ? &font_aura_32
                                                                                                 : &font_aura_40;
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, LV_PART_MAIN);
    ckText(l, r);
    lv_label_set_text(l, glyph ? glyph : "");
    return l;
}

void ckFmtTemp(int t, char* out, size_t n) { snprintf(out, n, "%d\xC2\xB0", t); }

void ckFmtHM(int min_of_day, char* out, size_t n) {
    if (min_of_day < 0) { snprintf(out, n, "--:--"); return; }
    const int h = (min_of_day / 60) % 24, m = min_of_day % 60;
    if (clock_12h) snprintf(out, n, "%d:%02d %s", (h % 12) ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
    else           snprintf(out, n, "%02d:%02d", h, m);
}

void ckFmtDur(int secs, char* out, size_t n) {
    if (secs < 0) secs = 0;
    if (secs >= 3600) snprintf(out, n, "%d:%02d:%02d", secs / 3600, (secs / 60) % 60, secs % 60);
    else              snprintf(out, n, "%d:%02d", secs / 60, secs % 60);
}

static const char* const CK_DAYS[] = { TR_N("Sunday"), TR_N("Monday"), TR_N("Tuesday"), TR_N("Wednesday"), TR_N("Thursday"), TR_N("Friday"),
                                       TR_N("Saturday") };
static const char* const CK_MONTHS[] = { TR_N("January"), TR_N("February"), TR_N("March"), TR_N("April"), TR_N("May"), TR_N("June"), TR_N("July"),
                                         TR_N("August"), TR_N("September"), TR_N("October"), TR_N("November"), TR_N("December") };
static const char* const CK_DAYS3[] = { TR_N("Sun"), TR_N("Mon"), TR_N("Tue"), TR_N("Wed"), TR_N("Thu"), TR_N("Fri"), TR_N("Sat") };
static const char* const CK_MONTHS3[] = { TR_N("Jan"), TR_N("Feb"), TR_N("Mar"), TR_N("Apr"), TR_N("May"), TR_N("Jun"),
                                          TR_N("Jul"), TR_N("Aug"), TR_N("Sep"), TR_N("Oct"), TR_N("Nov"), TR_N("Dec") };

void ckDateLong(const struct tm* t, char* out, size_t n) { auraDateText(t, out, n); }

void ckDateShort(const struct tm* t, char* out, size_t n) {
    const int wd = (t->tm_wday >= 0 && t->tm_wday < 7) ? t->tm_wday : 0;
    const int mo = (t->tm_mon >= 0 && t->tm_mon < 12) ? t->tm_mon : 0;
    snprintf(out, n, tr("%s %d %s"), tr(CK_DAYS3[wd]), t->tm_mday, tr(CK_MONTHS3[mo]));
}

void ckWeekday(const struct tm* t, char* out, size_t n) {
    snprintf(out, n, "%s", tr(CK_DAYS[(t->tm_wday >= 0 && t->tm_wday < 7) ? t->tm_wday : 0]));
}

const char* ckWeekdayShort(const struct tm* t) {
    return tr(CK_DAYS3[(t->tm_wday >= 0 && t->tm_wday < 7) ? t->tm_wday : 0]);
}

void ckDayMonth(const struct tm* t, char* out, size_t n) {
    snprintf(out, n, tr("%d %s"), t->tm_mday,
             tr(CK_MONTHS[(t->tm_mon >= 0 && t->tm_mon < 12) ? t->tm_mon : 0]));
}

const char* ckWxGlyph(int wmo, int hour) { return auraWxGlyph(wmo, auraIsNightHour(hour)); }
const char* ckWxCond(int wmo) { return auraWxCondition(wmo); }

int ckHHMM(const char* s) {
    int h, m;
    if (!s || sscanf(s, "%d:%d", &h, &m) != 2) return -1;
    if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
    return h * 60 + m;
}

// ── 3.4 numeral time ────────────────────────────────────────────────────────
// Horizontal ink of `s` (real px, relative to the pen start) and its advance.
static void inkH(const lv_font_t* f, const char* s, int* ofs, int* w, int* adv) {
    int pen = 0, mn = INT_MAX, mx = INT_MIN;
    for (size_t i = 0; s && s[i]; i++) {
        lv_font_glyph_dsc_t g;
        if (!lv_font_get_glyph_dsc(f, &g, (uint8_t)s[i], (uint8_t)s[i + 1])) continue;
        if (g.box_w) {
            if (pen + g.ofs_x < mn) mn = pen + g.ofs_x;
            if (pen + g.ofs_x + g.box_w > mx) mx = pen + g.ofs_x + g.box_w;
        }
        pen += g.adv_w;
    }
    if (mn == INT_MAX) { mn = 0; mx = 0; }
    if (ofs) *ofs = mn;
    if (w) *w = mx - mn;
    if (adv) *adv = pen;
}

// Rise of the reference glyph's ink top above the baseline, and its descent
// (ofs_y, usually <= 0). Real px.
static void inkV(const lv_font_t* f, uint32_t ref, int* rise, int* ofs_y) {
    lv_font_glyph_dsc_t g;
    if (lv_font_get_glyph_dsc(f, &g, ref, 0)) {
        *rise = g.ofs_y + g.box_h;
        *ofs_y = g.ofs_y;
    } else {
        *rise = f->line_height - f->base_line;
        *ofs_y = 0;
    }
}

// Label top for a given baseline y.
static int32_t topFor(const lv_font_t* f, int32_t base) {
    return base - (f->line_height - f->base_line);
}

void ckNumInk(const lv_font_t* f, const char* s, int* ofs_x, int* w, int* top, int* h) {
    int o = 0, ww = 0, rise = 0, oy = 0;
    inkH(f, s, &o, &ww, nullptr);
    inkV(f, '0', &rise, &oy);
    if (ofs_x) *ofs_x = o;
    if (w) *w = ww;
    if (top) *top = (f->line_height - f->base_line) - rise;
    if (h) *h = rise - oy;
}

static lv_obj_t* numLabel(lv_obj_t* parent, const lv_font_t* f, CkRole r, const char* txt) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, LV_PART_MAIN);
    ckText(l, r);
    lv_label_set_text(l, txt);
    return l;
}

void ckTimeBuild(CkTime* t, lv_obj_t* parent, const CkTimeSpec* s, CkRole hh, CkRole colon, CkRole mm) {
    ckInit();
    memset(t, 0, sizeof(*t));
    t->spec = *s;
    if (!t->spec.mm_font) t->spec.mm_font = t->spec.hh_font;
    t->box = ckBox(parent, 0, 0, 1, 1);
    t->hh = numLabel(t->box, t->spec.hh_font, hh, "");
    if (t->spec.layout == CK_TIME_RUN) t->colon = numLabel(t->box, t->spec.mm_font, colon, ":");
    if (t->spec.layout == CK_TIME_RUN && t->spec.digit_cell > 0) {
        t->md[0] = numLabel(t->box, t->spec.mm_font, mm, "");
        t->md[1] = numLabel(t->box, t->spec.mm_font, mm, "");
    } else {
        t->mm = numLabel(t->box, t->spec.mm_font, mm, "");
    }
    if (t->spec.ampm_slot) {
        t->ampm = lv_label_create(t->box);
        lv_obj_set_style_text_font(t->ampm, ckFontAscii(CK_T24), LV_PART_MAIN);
        ckText(t->ampm, CK_INK2);
        lv_label_set_text(t->ampm, "");
        lv_obj_add_flag(t->ampm, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(t->box, LV_OBJ_FLAG_HIDDEN);
}

static void timePlaceNow(CkTime* t) {
    int32_t px, py;
    anchorPos(t->pl_x, t->pl_y, (CkAnchor)t->pl_a, t->px_w, t->px_h, &px, &py);
    lv_obj_set_pos(t->box, px, py);
}

static void timeLayout(CkTime* t) {
    const CkTimeSpec* s = &t->spec;
    const lv_font_t* fh = s->hh_font;
    const lv_font_t* fm = s->mm_font;
    int rise_h, oy_h, rise_m, oy_m;
    inkV(fh, '0', &rise_h, &oy_h);
    inkV(fm, '0', &rise_m, &oy_m);
    const bool ap = t->ampm && t->t_ap[0];
    int hh_ofs, hh_w, hh_adv, mm_ofs, mm_w, mm_adv;
    inkH(fh, t->t_hh, &hh_ofs, &hh_w, &hh_adv);
    inkH(fm, t->t_mm, &mm_ofs, &mm_w, &mm_adv);
    int ap_ofs = 0, ap_w = 0, ap_adv = 0, rise_a = 0, oy_a = 0;
    if (ap) {
        inkH(ckFontAscii(CK_T24), t->t_ap, &ap_ofs, &ap_w, &ap_adv);
        inkV(ckFontAscii(CK_T24), 'M', &rise_a, &oy_a);
        // A face may track the label out (letter space): the ink grows by it per gap.
        const int32_t ls = lv_obj_get_style_text_letter_space(t->ampm, LV_PART_MAIN);
        const int n = (int)strlen(t->t_ap);
        if (ls > 0 && n > 1) ap_w += ls * (n - 1);
    }
    int32_t left, right, bottom;
    int32_t hx, mx = 0, md_x[2] = { 0, 0 }, cx = 0, ax = 0;
    int32_t base_h, base_m;
    if (s->layout == CK_TIME_STACK) {
        base_h = rise_h;                                    // hh ink top at y 0
        const int32_t top_m = base_h - oy_h + SMIN(s->stack_gap);
        base_m = top_m + rise_m;
        bottom = base_m - oy_m;
        const int32_t cell_h = s->hh_cell > 0 ? SMIN(s->hh_cell) : 0;
        const int32_t cell_m = s->mm_cell > 0 ? SMIN(s->mm_cell) : cell_h;
        const bool rt = (s->hh_align == LV_TEXT_ALIGN_RIGHT);
        hx = (cell_h && rt) ? cell_h - hh_adv : 0;
        mx = (cell_m && rt) ? cell_m - mm_adv : 0;
        if (cell_h || cell_m) {
            left = 0;
            right = cell_h > cell_m ? cell_h : cell_m;
        } else {
            left = (hx + hh_ofs < mx + mm_ofs) ? hx + hh_ofs : mx + mm_ofs;
            right = (hx + hh_ofs + hh_w > mx + mm_ofs + mm_w) ? hx + hh_ofs + hh_w : mx + mm_ofs + mm_w;
        }
        if (ap) {
            const bool cell = s->ampm_cell && (cell_h || cell_m);
            ax = (cell ? right : mx + mm_ofs + mm_w) + SMIN(12) - ap_ofs;
            if (ax + ap_ofs + ap_w > right) right = ax + ap_ofs + ap_w;
        }
    } else {
        // One baseline for both fonts, with the taller '0' ink top at y 0.
        base_h = base_m = rise_h > rise_m ? rise_h : rise_m;
        bottom = base_h - (oy_h < oy_m ? oy_h : oy_m);
        int32_t cur;
        if (s->hh_cell > 0) {
            const int32_t cw = SMIN(s->hh_cell);
            hx = (s->hh_align == LV_TEXT_ALIGN_RIGHT) ? cw - hh_adv : 0;
            cur = cw;
            left = 0;
        } else {
            hx = 0;
            cur = hh_adv;
            left = hh_ofs;
        }
        int c_ofs, c_w, c_adv;
        inkH(fm, ":", &c_ofs, &c_w, &c_adv);
        if (s->colon_cell > 0) {
            const int32_t cw = SMIN(s->colon_cell);
            cx = cur + (cw - c_w) / 2 - c_ofs;
            cur += cw;
        } else {
            cx = cur;
            cur += c_adv;
        }
        int32_t ink_r;   // right edge of the minutes' ink
        if (s->digit_cell > 0) {
            const int32_t cw = SMIN(s->digit_cell);
            ink_r = cur;
            for (int d = 0; d < 2; d++) {
                const char one[2] = { t->t_mm[d], 0 };
                int o, w;
                inkH(fm, one, &o, &w, nullptr);
                md_x[d] = cur + (cw - w) / 2 - o;
                ink_r = md_x[d] + o + w;
                cur += cw;
            }
            right = cur;
        } else {
            mx = cur;
            ink_r = mx + mm_ofs + mm_w;
            right = (s->mm_cell > 0) ? cur + SMIN(s->mm_cell) : ink_r;
        }
        if (ap) {
            const bool cell = s->ampm_cell && (s->digit_cell > 0 || s->mm_cell > 0);
            ax = (cell ? right : ink_r) + SMIN(12) - ap_ofs;
            if (ax + ap_ofs + ap_w > right) right = ax + ap_ofs + ap_w;
        }
    }
    // Shift so the box's (0,0) is the group's left edge and the digits' ink top.
    lv_obj_set_pos(t->hh, hx - left, topFor(fh, base_h));
    if (t->colon) lv_obj_set_pos(t->colon, cx - left, topFor(fm, base_m) - SMIN(s->colon_raise));
    if (t->mm) lv_obj_set_pos(t->mm, mx - left, topFor(fm, base_m));
    for (int d = 0; d < 2; d++) {
        if (t->md[d]) lv_obj_set_pos(t->md[d], md_x[d] - left, topFor(fm, base_m));
    }
    if (t->ampm) {
        if (ap) lv_obj_set_pos(t->ampm, ax - left, topFor(ckFontAscii(CK_T24), base_m));
        ckShow(t->ampm, ap);
    }
    t->px_w = (int16_t)(right - left);
    t->px_h = (int16_t)bottom;
    t->ink_w = (int16_t)((t->px_w * UI_DESIGN_W + DISPLAY_WIDTH / 2) / DISPLAY_WIDTH);
    t->ink_h = (int16_t)((t->px_h * UI_DESIGN_H + DISPLAY_HEIGHT / 2) / DISPLAY_HEIGHT);
    lv_obj_set_size(t->box, t->px_w, t->px_h);
}

bool ckTimeSet(CkTime* t, const struct tm* now) {
    if (!t->box || !now) return false;
    char hh[4], mm[4];
    auraTimeParts(now, hh, sizeof(hh), mm, sizeof(mm));
    const char* ap = (t->spec.ampm_slot && clock_12h) ? (now->tm_hour < 12 ? "AM" : "PM") : "";
    const bool ch_h = strcmp(hh, t->t_hh) != 0, ch_m = strcmp(mm, t->t_mm) != 0, ch_a = strcmp(ap, t->t_ap) != 0;
    const bool changed = ch_h || ch_m || ch_a || !t->ready;
    if (changed) {
        strlcpy(t->t_hh, hh, sizeof(t->t_hh));
        strlcpy(t->t_mm, mm, sizeof(t->t_mm));
        strlcpy(t->t_ap, ap, sizeof(t->t_ap));
        ckSetText(t->hh, t->t_hh);
        if (t->mm) ckSetText(t->mm, t->t_mm);
        for (int d = 0; d < 2; d++) {
            if (!t->md[d]) continue;
            const char one[2] = { t->t_mm[d], 0 };
            ckSetText(t->md[d], one);
        }
        if (t->ampm) ckSetText(t->ampm, t->t_ap);
        const int16_t ow = t->px_w, oh = t->px_h;
        timeLayout(t);
        if (t->placed && (ow != t->px_w || oh != t->px_h || !t->ready)) timePlaceNow(t);
    }
    t->ready = true;
    ckShow(t->box, !t->off);
    return changed;
}

void ckTimePlace(CkTime* t, int x, int y, CkAnchor a) {
    t->pl_x = (int16_t)x;
    t->pl_y = (int16_t)y;
    t->pl_a = (uint8_t)a;
    t->placed = true;
    if (t->box) timePlaceNow(t);
}

void ckTimeInk(const CkTime* t, int* w, int* h) {
    if (w) *w = t->ink_w;
    if (h) *h = t->ink_h;
}

void ckTimeRole(CkTime* t, CkRole hh, CkRole colon, CkRole mm) {
    ckText(t->hh, hh);
    if (t->colon) ckText(t->colon, colon);
    if (t->mm) ckText(t->mm, mm);
    for (int d = 0; d < 2; d++) {
        if (t->md[d]) ckText(t->md[d], mm);
    }
}

void ckTimeShow(CkTime* t, bool show) {
    t->off = !show;
    ckShow(t->box, show && t->ready);
}

// ── 3.5 weather ─────────────────────────────────────────────────────────────
static lv_obj_t* rowLabel(lv_obj_t* parent, CkTextSize s, CkRole r) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, ckFontAscii(s), LV_PART_MAIN);   // temperature, condition, hi/lo
    ckText(l, r);
    lv_label_set_text(l, "");
    return l;
}

void ckWxBuild(CkWx* w, lv_obj_t* parent, const CkWxSpec* s) {
    ckInit();
    memset(w, 0, sizeof(*w));
    w->s = *s;
    w->row = auraBox(parent, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(w->row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w->row, s->right ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(w->row, SX(s->gap), LV_PART_MAIN);
    if (s->icon) w->icon = ckIcon(w->row, s->icon, CK_INK2, AU_IC_CLOUD);
    w->temp = rowLabel(w->row, s->temp, s->temp_role);
    if (s->cond_max >= 0) w->cond = rowLabel(w->row, s->cond, s->cond_role);
    if (s->hilo == 1) w->hl = rowLabel(w->row, CK_T14, CK_INK2);
    else if (s->hilo == 2) { w->hl = rowLabel(w->row, CK_T12, CK_INK3); ckCaps(w->hl); }
    lv_obj_add_flag(w->row, LV_OBJ_FLAG_HIDDEN);
}

// Content-sized up to max_w design px, then an ellipsis.
static bool fitText(lv_obj_t* l, const char* s, int max_w) {
    const char* cur = lv_label_get_text(l);
    if (cur && strcmp(cur, s) == 0) return false;
    if (max_w > 0) {
        const lv_font_t* f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
        lv_point_t sz;
        lv_text_get_size(&sz, s, f, lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), 0, LV_COORD_MAX,
                         LV_TEXT_FLAG_NONE);
        int32_t lw = sz.x + 1;                     // +1: exactly the text width can wrap on rounding
        if (lw > SX(max_w)) lw = SX(max_w);
        lv_obj_set_size(l, lw, lv_font_get_line_height(f));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    }
    lv_label_set_text(l, s);
    return true;
}

void ckWxSet(CkWx* w, const ClockCtx* c) {
    if (!w->row) return;
    if (!c || !c->weather) { ckShow(w->row, false); return; }
    char buf[32];
    bool ch = false;
    const int hour = (c->now) ? c->now->tm_hour : 12;
    if (w->icon) {
        const char* g = ckWxGlyph(clock_wx_wmo, hour);
        const char* cur = lv_label_get_text(w->icon);
        if (!cur || strcmp(cur, g)) { lv_label_set_text(w->icon, g); ch = true; }
    }
    ckFmtTemp(clock_wx_temp, buf, sizeof(buf));
    ch |= fitText(w->temp, buf, 0);
    if (w->cond) ch |= fitText(w->cond, ckWxCond(clock_wx_wmo), w->s.cond_max);
    if (w->hl) {
        if (c->hilo) {
            snprintf(buf, sizeof(buf), "H %d\xC2\xB0  L %d\xC2\xB0", c->hi, c->lo);
            ch |= fitText(w->hl, buf, 0);
        }
        if (lv_obj_has_flag(w->hl, LV_OBJ_FLAG_HIDDEN) == c->hilo) ch = true;
        ckShow(w->hl, c->hilo);
    }
    const bool was_hidden = lv_obj_has_flag(w->row, LV_OBJ_FLAG_HIDDEN);
    ckShow(w->row, true);
    if (w->placed && (ch || was_hidden)) ckPlace(w->row, w->pl_x, w->pl_y, (CkAnchor)w->pl_a);
}

void ckWxPlace(CkWx* w, int x, int y, CkAnchor a) {
    w->pl_x = (int16_t)x;
    w->pl_y = (int16_t)y;
    w->pl_a = (uint8_t)a;
    w->placed = true;
    if (w->row) ckPlace(w->row, x, y, a);
}

bool ckWxHour(int i, int* hour, int* wmo, int* temp) {
    if (!auraWeatherValid() || i < 0 || i > 5) return false;
    if (hour) *hour = clock_wx_hourly[i].hour;
    if (wmo) *wmo = clock_wx_hourly[i].wmo;
    if (temp) *temp = clock_wx_hourly[i].temp;
    return true;
}

bool ckWxNow(int* wmo, int* temp, int* feels, int* hum, int* wind) {
    if (!auraWeatherValid()) return false;
    if (wmo) *wmo = clock_wx_wmo;
    if (temp) *temp = clock_wx_temp;
    if (feels) *feels = clock_wx_apparent;
    if (hum) *hum = clock_wx_humidity;
    if (wind) *wind = clock_wx_wind;
    return true;
}

// ── 3.9 now playing ─────────────────────────────────────────────────────────
static ClockNow        s_np;
static const ClockNow* s_demo = nullptr;
static ClockNow        s_demo_out;
static uint32_t        s_opt_until = 0;     // a tapped play/pause, until the poll agrees
static bool            s_opt_playing = false;
static uint32_t        s_sess = 1;

void ckSessionStart(void) { s_sess++; }
void ckNowDemo(const ClockNow* demo) { s_demo = demo; }

// Copies at most n-1 bytes without leaving half a UTF-8 sequence at the end
// (a cut multi-byte character would draw as a box). True when dst changed.
static bool copyText(char* dst, size_t n, const String& s) {
    char tmp[160];
    const size_t cap = n < sizeof(tmp) ? n : sizeof(tmp);
    size_t len = s.length();
    if (len >= cap) {
        len = cap - 1;
        size_t k = len;
        while (k > 0 && ((uint8_t)s[k] & 0xC0) == 0x80) k--;   // back to the lead byte
        len = k;
    }
    memcpy(tmp, s.c_str(), len);
    tmp[len] = 0;
    if (strcmp(tmp, dst) == 0) return false;
    memcpy(dst, tmp, len + 1);
    return true;
}

static bool optimistic(void) {
    return s_opt_until && (int32_t)(s_opt_until - millis()) > 0;
}

// The player's own rule: img_album is visible only while it holds the current
// track's cover.
static bool coverOnScreen(bool track) {
    return art_dsc.data != nullptr && img_album && !lv_obj_is_hidden(img_album) && track;
}

const ClockNow* ckNowRead(void) {
    if (s_demo) {
        s_demo_out = *s_demo;
        s_demo_out.art = coverOnScreen(s_demo_out.track);
        s_demo_out.art_gen = (s_sess << 16) ^ aura_art_gen;
        if (optimistic()) s_demo_out.playing = s_opt_playing;
        s_demo_out.timed = s_demo_out.track && s_demo_out.dur > 0;
        return &s_demo_out;
    }
    SonosDevice* d = sonos.getCurrentDevice();
    SemaphoreHandle_t m = sonos.getDeviceMutex();
    if (!d || !m) {
        if (s_np.dev || s_np.title[0]) s_np.gen++;
        memset(&s_np, 0, offsetof(ClockNow, gen));
        s_np.title[0] = s_np.artist[0] = s_np.album[0] = s_np.room[0] = 0;
        return &s_np;
    }
    s_np.dev = true;
    if (xSemaphoreTake(m, pdMS_TO_TICKS(30)) == pdTRUE) {
        String t = d->displayTrack, a = d->currentArtist, al = d->currentAlbum, r = d->roomName;
        xSemaphoreGive(m);
        bool ch = copyText(s_np.title, sizeof(s_np.title), t);
        ch |= copyText(s_np.artist, sizeof(s_np.artist), a);
        ch |= copyText(s_np.album, sizeof(s_np.album), al);
        ch |= copyText(s_np.room, sizeof(s_np.room), r);
        if (ch) s_np.gen++;
    }
    // Lock busy: the text above stays as it was; scalars are single-word reads.
    s_np.track = s_np.title[0] != 0;
    const bool polled = d->isPlaying;
    if (optimistic() && polled != s_opt_playing) s_np.playing = s_opt_playing;
    else { s_np.playing = polled; s_opt_until = 0; }

    int dur = d->durationSeconds, pos = d->relTimeSeconds;
    const uint32_t read_ms = d->posReadMs;
    // Between polls the position runs on from the last reading, so a bar keeps
    // moving through the gaps the SDIO defence puts between polls.
    if (polled && read_ms) pos += (int)((millis() - read_ms) / 1000);
    if (dur < 0) dur = 0;
    if (pos < 0) pos = 0;
    if (dur > 0 && pos > dur) pos = dur;
    s_np.dur = dur;
    s_np.pos = pos;
    s_np.timed = s_np.track && dur > 0;
    s_np.art = coverOnScreen(s_np.track);
    s_np.art_gen = (s_sess << 16) ^ aura_art_gen;
    const int sl = sonos.sleepTimerRemaining();
    s_np.sleep_left = sl > 0 ? sl : 0;
    return &s_np;
}

// ── 3.6 transport ───────────────────────────────────────────────────────────
// The tap that wakes a dark bedside screen must not also skip or pause: the
// same grace scr_clock's own handler gives it (issue #172). Consumed here, so
// the next tap works normally.
static bool tapAllowed(void) {
    if (night_wake_ms && millis() - night_wake_ms < NIGHT_WAKE_GRACE_MS) {
        night_wake_ms = 0;
        return false;
    }
    return sonos.getCurrentDevice() != nullptr;
}

static void keyClicked(lv_event_t* e) {
    if (!tapAllowed()) return;
    SonosDevice* d = sonos.getCurrentDevice();
    const CkKey k = (CkKey)(intptr_t)lv_event_get_user_data(e);
    if (k == CK_KEY_PREV) { sonos.previous(); return; }
    if (k == CK_KEY_NEXT) { sonos.next(); return; }
    // Queued, non-blocking. The glyph flips now and holds until the next poll
    // agrees, so the button answers the tap instead of a second later.
    const bool playing = optimistic() ? s_opt_playing : (s_demo ? s_demo_out.playing : d->isPlaying);
    if (playing) sonos.pause();
    else         sonos.play();
    s_opt_playing = !playing;
    s_opt_until = millis() + CK_OPTIMISTIC_MS;
    if (!s_opt_until) s_opt_until = 1;
    lv_obj_t* btn = (lv_obj_t*)lv_event_get_current_target(e);
    ckSetText(lv_obj_get_child(btn, 0), s_opt_playing ? AU_IC_PAUSE : AU_IC_PLAY);
}

int ckKeySize(CkKey k, CkPlayStyle st) {
    return (k == CK_KEY_PLAY && st == CK_PLAY_PRIMARY) ? 56 : 44;
}

lv_obj_t* ckKey(lv_obj_t* parent, CkKey k, CkPlayStyle st, int x, int y) {
    ckInit();
    const int d = ckKeySize(k, st);
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_add_style(b, &aura_st_plain, LV_PART_MAIN);
    lv_obj_set_size(b, SMIN(d), SMIN(d));
    lv_obj_set_pos(b, SX(x), SY(y));
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_USER_1);   // ckInert() leaves it clickable
    lv_obj_add_style(b, &s_st_pressed, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_t* g;
    if (k == CK_KEY_PLAY) {
        if (st == CK_PLAY_PRIMARY) {
            ckFill(b, CK_PLAYFILL);
            g = ckIcon(b, 24, CK_ON_ACCENT, AU_IC_PLAY);
        } else {
            ckBorder(b, CK_TICK, 2);
            g = ckIcon(b, 16, CK_INK, AU_IC_PLAY);
        }
    } else {
        g = ckIcon(b, 24, CK_INK2, k == CK_KEY_PREV ? AU_IC_PREV : AU_IC_NEXT);
    }
    lv_obj_center(g);
    lv_obj_add_event_cb(b, keyClicked, LV_EVENT_CLICKED, (void*)(intptr_t)k);
    return b;
}

void ckKeySync(lv_obj_t* btn, CkKey k, const ClockNow* np) {
    if (!btn || !np) return;
    if (k == CK_KEY_PLAY) ckSetText(lv_obj_get_child(btn, 0), np->playing ? AU_IC_PAUSE : AU_IC_PLAY);
    const bool on = np->dev && np->track;
    // CLICKABLE doubles as the "enabled" state, so the look is only changed on a
    // change, never re-applied every second.
    if (lv_obj_has_flag(btn, LV_OBJ_FLAG_CLICKABLE) == on) return;
    if (on) lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    else    lv_obj_remove_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(btn, on ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
}

// ── 3.7 progress, arcs, lines ───────────────────────────────────────────────
static int32_t barLenPx(const CkBar* b) {
    return b->dir == CK_BAR_H ? SX(b->len) : SY(b->len);
}

void ckBarBuild(CkBar* b, lv_obj_t* parent, int x, int y, int w, int h, CkBarDir d, CkRole track, CkRole fill) {
    ckInit();
    memset(b, 0, sizeof(*b));
    b->dir = (uint8_t)d;
    b->len = (int16_t)(d == CK_BAR_H ? w : h);
    b->px = -1;
    b->track = auraBox(parent, x, y, w, h, AU_FILL_NONE, 999);
    ckFill(b->track, track);
    b->fill = auraBox(b->track, 0, 0, w, h, AU_FILL_NONE, 999);
    ckFill(b->fill, fill);
    lv_obj_add_flag(b->fill, LV_OBJ_FLAG_HIDDEN);
}

void ckBarSet(CkBar* b, int32_t num, int32_t den) {
    if (!b->track) return;
    const int32_t len = barLenPx(b);
    int32_t px = 0;
    if (den > 0 && num > 0) px = (int32_t)((int64_t)len * (num > den ? den : num) / den);
    if (px == b->px) return;
    b->px = px;
    if (px <= 0) { ckShow(b->fill, false); return; }
    if (b->dir == CK_BAR_H) {
        lv_obj_set_width(b->fill, px);
    } else {
        lv_obj_set_height(b->fill, px);
        lv_obj_set_y(b->fill, len - px);
    }
    ckShow(b->fill, true);
}

void ckBarLen(CkBar* b, int len) {
    if (!b->track || b->len == len) return;
    b->len = (int16_t)len;
    b->px = -1;
    if (b->dir == CK_BAR_H) lv_obj_set_width(b->track, SX(len));
    else                    lv_obj_set_height(b->track, SY(len));
}

void ckArcMove(lv_obj_t* a, int cx, int cy, int r, int w) {
    if (!a) return;
    int32_t ww = SMIN(w);
    if (ww < 1) ww = 1;
    const int32_t half = SMIN(r) + ww / 2;
    lv_obj_set_size(a, 2 * half, 2 * half);
    lv_obj_set_pos(a, SX(cx) - half, SY(cy) - half);
    lv_obj_set_style_arc_width(a, ww, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, ww, LV_PART_INDICATOR);
}

lv_obj_t* ckArc(lv_obj_t* parent, int cx, int cy, int r, int w, CkRole track, CkRole ind, bool rounded) {
    ckInit();
    lv_obj_t* a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    ckArcMove(a, cx, cy, r, w);
    ckArcR(a, track, LV_PART_MAIN);
    ckArcR(a, ind, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, rounded, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(a, rounded, LV_PART_INDICATOR);
    lv_arc_set_rotation(a, 0);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_angles(a, 0, 0);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_SCROLLABLE);
    return a;
}

static int normDeg(int v) {
    while (v < 0) v += 360;
    while (v > 360) v -= 360;
    return v;
}

void ckArcSpan(lv_obj_t* a, int bg_start, int bg_end, int ind_start, int ind_end) {
    if (!a) return;
    bg_start = normDeg(bg_start); bg_end = normDeg(bg_end);
    ind_start = normDeg(ind_start); ind_end = normDeg(ind_end);
    if ((int)lv_arc_get_bg_angle_start(a) != bg_start || (int)lv_arc_get_bg_angle_end(a) != bg_end)
        lv_arc_set_bg_angles(a, bg_start, bg_end);
    if ((int)lv_arc_get_angle_start(a) != ind_start || (int)lv_arc_get_angle_end(a) != ind_end)
        lv_arc_set_angles(a, ind_start, ind_end);
}

lv_obj_t* ckLine(lv_obj_t* parent, CkRole r, int w, bool round) {
    ckInit();
    lv_obj_t* l = lv_line_create(parent);
    lv_obj_remove_style_all(l);
    lv_obj_set_size(l, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_pos(l, 0, 0);
    int32_t lw = SMIN(w);
    if (lw < 1) lw = 1;
    lv_obj_set_style_line_width(l, lw, LV_PART_MAIN);
    lv_obj_set_style_line_rounded(l, round, LV_PART_MAIN);
    ckLineR(l, r);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

void ckLineSet(lv_obj_t* l, lv_point_precise_t* pts, int n) {
    if (!l || !pts || n <= 0) return;
    lv_value_precise_t mx = pts[0].x, my = pts[0].y;
    for (int i = 1; i < n; i++) {
        if (pts[i].x < mx) mx = pts[i].x;
        if (pts[i].y < my) my = pts[i].y;
    }
    for (int i = 0; i < n; i++) {
        pts[i].x -= mx;
        pts[i].y -= my;
    }
    lv_obj_set_pos(l, (int32_t)mx, (int32_t)my);
    lv_line_set_points(l, pts, (uint32_t)n);
}

void ckPolar(int cx, int cy, int r, float deg, lv_point_precise_t* out) {
    const float rad = deg * 3.14159265f / 180.0f;
    const float rr = (float)SMIN(r);
    out->x = (lv_value_precise_t)lroundf(SX(cx) + rr * cosf(rad));
    out->y = (lv_value_precise_t)lroundf(SY(cy) + rr * sinf(rad));
}

// ── 3.8 cover and scrims ────────────────────────────────────────────────────
static void coverSize(CkCover* c, int size, int radius) {
    lv_obj_set_size(c->box, SMIN(size), SMIN(size));
    lv_obj_set_style_radius(c->box, radius > 0 ? SMIN(radius) : 0, LV_PART_MAIN);
    lv_obj_set_style_clip_corner(c->box, radius > 0, LV_PART_MAIN);
    lv_image_set_scale(c->img, (uint32_t)((LV_SCALE_NONE * SMIN(size)) / ART_PX));
    lv_obj_set_size(c->img, SMIN(size), SMIN(size));
    lv_obj_center(c->img);
    lv_obj_center(c->ph);
    c->size = (int16_t)size;
}

void ckCoverBuild(CkCover* c, lv_obj_t* parent, int x, int y, int size, int radius) {
    ckInit();
    memset(c, 0, sizeof(*c));
    c->box = auraBox(parent, x, y, -1, -1, AU_FILL_NONE, 0);
    ckFill(c->box, CK_SURFACE);
    c->ph = ckIcon(c->box, 32, CK_INK3, AU_IC_SPEAKER);
    // No src yet: art_dsc is all zeroes until the first cover is decoded, and
    // binding it then makes LVGL cache an unusable descriptor.
    c->img = lv_image_create(c->box);
    lv_obj_add_flag(c->img, LV_OBJ_FLAG_HIDDEN);
    coverSize(c, size, radius);
}

bool ckCoverSync(CkCover* c, const ClockNow* np) {
    if (!c->img || !np) return false;
    const bool show = np->art;
    bool ch = false;
    if (show && c->bound != np->art_gen) {
        // displayCompletedArt() rewrites art_dsc in place and only re-points
        // img_album; re-binding is what makes this view notice new pixels.
        lv_image_set_src(c->img, &art_dsc);
        lv_obj_invalidate(c->img);
        c->bound = np->art_gen;
        ch = true;
    }
    if (lv_obj_has_flag(c->img, LV_OBJ_FLAG_HIDDEN) == show) ch = true;
    ckShow(c->img, show);
    ckShow(c->ph, !show);
    return ch;
}

void ckCoverMove(CkCover* c, int x, int y, int size, int radius) {
    if (!c->box) return;
    lv_obj_set_pos(c->box, SX(x), SY(y));
    coverSize(c, size, radius);
}

static lv_obj_t* scrimBox(lv_obj_t* parent, int x, int y, int w, int h, uint32_t rgb) {
    ckInit();
    lv_obj_t* o = auraBox(parent, x, y, w, h, AU_FILL_NONE, 0);
    // Edge-exact size: SX(x + w) - SX(x), not SX(w), so two scrims that meet in
    // design px also meet on the 7" (a rounded width can leave a 1 px bright seam).
    lv_obj_set_size(o, SX(x + w) - SX(x), SY(y + h) - SY(y));
    lv_obj_set_style_bg_color(o, lv_color_hex(rgb), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(rgb), LV_PART_MAIN);
    return o;
}

lv_obj_t* ckScrimRect(lv_obj_t* parent, int x, int y, int w, int h, uint8_t opa_pct, uint32_t rgb) {
    lv_obj_t* o = scrimBox(parent, x, y, w, h, rgb);
    lv_obj_set_style_bg_opa(o, CK_OPA(opa_pct), LV_PART_MAIN);
    return o;
}

static lv_obj_t* scrimGrad(lv_obj_t* o, lv_grad_dir_t dir, uint8_t o0, uint8_t o1) {
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(o, dir, LV_PART_MAIN);
    lv_obj_set_style_bg_main_opa(o, CK_OPA(o0), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_opa(o, CK_OPA(o1), LV_PART_MAIN);
    return o;
}

lv_obj_t* ckScrimV(lv_obj_t* parent, int y0, int y1, uint8_t opa0_pct, uint8_t opa1_pct, uint32_t rgb) {
    return scrimGrad(scrimBox(parent, 0, y0, UI_DESIGN_W, y1 - y0, rgb), LV_GRAD_DIR_VER, opa0_pct, opa1_pct);
}

lv_obj_t* ckScrimH(lv_obj_t* parent, int x0, int x1, uint8_t opa0_pct, uint8_t opa1_pct, uint32_t rgb) {
    return scrimGrad(scrimBox(parent, x0, 0, x1 - x0, UI_DESIGN_H, rgb), LV_GRAD_DIR_HOR, opa0_pct, opa1_pct);
}

void ckScrimTint(lv_obj_t* scrim, uint32_t rgb) {
    if (!scrim) return;
    lv_obj_set_style_bg_color(scrim, lv_color_hex(rgb), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(scrim, lv_color_hex(rgb), LV_PART_MAIN);
}
