#ifndef UI_FONTS_H
#define UI_FONTS_H

#include "lvgl.h"

// ---------------------------------------------------------------------------
// Text fonts with Latin-1 / Latin Extended-A fallback
// ---------------------------------------------------------------------------
// LVGL's built-in Montserrat fonts only carry ASCII (0x20-0x7E) plus a sparse
// set of symbols — verified in the generated cmaps:
//     .range_start = 32,  .range_length = 95
//     .range_start = 176, .range_length = 63475   (sparse: degree, bullet, LV_SYMBOL_*)
// Everything else rendered as a tofu box, which is why decodeHTML() used to
// transliterate accents away (Beyoncé -> Beyonce, Björk -> Bjork).
//
// Rather than regenerate the built-ins — which would mean rebuilding the
// LV_SYMBOL_* glyphs the numeric keyboard depends on — each font below is a
// copy of the built-in with `.fallback` pointing at a supplement font holding
// only accented Latin (coverage below). LVGL resolves fallbacks recursively at
// glyph lookup, so ASCII and symbols still come from the original and only
// accented characters come from the supplement. Purely additive: nothing that rendered before can
// stop rendering.
//
// Supplement coverage (src/fonts/lv_font_latinext_*.c, made by
// tools/gen_latinext_fonts.py):
//     U+00A0-U+00FF  Latin-1, all but U+00AD (soft hyphen: not in Montserrat)
//     U+0100-U+017F  Latin Extended-A, complete
//     U+0218-U+021B  S/s and T/t with comma below (Romanian)
// Up to and including v2.6.1 the files held Latin-1 plus only U+0102, U+0131,
// U+0152 and U+0153, so Polish, Czech, Hungarian, Turkish and Romanian letters
// (l-stroke, r-caron, o-double-acute, s-cedilla...) drew tofu boxes.
//
// Covers Western, Central and Northern European text and Turkish. Vietnamese
// and the rest of Latin Extended-B, Cyrillic, Greek, CJK and RTL scripts are
// still out of range (RTL would also need LV_USE_BIDI).
//
// ── The number in the name is a DESIGN SIZE, not a pixel size ──────────────
// These follow the same convention as SX()/SY(): the layout is authored against
// 800x480, and each name resolves to whatever face suits the active panel.
// font_text_14 is Montserrat 14 on the 4" and Montserrat 16 on the 7". Call
// sites just ask for the design size and never branch on SCREEN_SIZE.
// The mapping table lives in uiFontsInit() (ui_fonts.cpp).
// ---------------------------------------------------------------------------

// C linkage: LV_FONT_DEFAULT points at font_text_16, so LVGL re-declares it from
// lv_font.h (inside LVGL's extern "C" block). Both declarations must agree or any
// translation unit including both fails to compile.
#ifdef __cplusplus
extern "C" {
#endif

extern lv_font_t font_text_12;
extern lv_font_t font_text_14;
extern lv_font_t font_text_16;
extern lv_font_t font_text_20;
extern lv_font_t font_text_24;
extern lv_font_t font_text_32;
extern lv_font_t font_text_48;

// Amber icon faces — the design canvas's own SVG icons, rasterised into LVGL
// fonts (see scripts/gen_amber_icons.js and include/amber_icons.h).
//
// Same DESIGN-SIZE convention as font_text_*: font_icon_24 means "the icon face
// for design size 24", which resolves to a larger face on the 7".
//
// Each carries a text fallback, so a label may mix a glyph and ASCII in one
// string — AMB_IC_REFRESH " Scan" renders the icon from the Amber face and the
// word from Montserrat. Without it the ASCII would be tofu: unlike the MDI
// fonts, the icon faces hold icons ONLY.
extern lv_font_t font_icon_16;
extern lv_font_t font_icon_24;
extern lv_font_t font_icon_32;
extern lv_font_t font_icon_40;
// The battery glyphs (issue #165) at design size 16: lv_font_amber_batt_16 on
// the 4", _24 on the 7", exactly as font_icon_16 resolves.
extern lv_font_t font_batt_16;

// Sky glyphs for the Amber player's shelf clock. No fallback: they are never mixed
// with text.
extern lv_font_t font_icon_wx_32;
extern lv_font_t font_icon_wx_64;

#ifdef __cplusplus
}
#endif

// Must be called once at boot BEFORE any screen is built, and before lv_init().
void uiFontsInit(void);

#endif // UI_FONTS_H
