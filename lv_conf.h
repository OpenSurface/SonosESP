/**
 * LVGL 9.6 configuration for ESP32-P4
 *
 * Only settings LVGL 9.6 actually reads belong here. About thirty v8-era macros
 * (LV_MEM_CUSTOM*, LV_TICK_CUSTOM*, LV_IMG_CACHE_DEF_SIZE, LV_USE_BTN, ...) sat in
 * this file for months doing nothing and were removed on 2026-12-13; verified
 * by comparing firmware section sizes before and after. Note the cache/layer
 * ones were NOT renamed to their 9.x spellings: that would switch real
 * caches on, which is a behaviour change, not a tidy-up.
 * 800x480 MIPI-DSI Display - Performance Optimized
 * Hardware: 360MHz RISC-V dual-core, 32MB PSRAM (OPI), 16MB Flash
 */

#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/**********************
 * COLOR SETTINGS
 *********************/
// RGB565 (2 bytes/pixel). Stated as the format rather than the depth: LVGL 9.6
// deprecated LV_COLOR_DEPTH and warns on every translation unit that still uses
// it. This is not a change of value — lv_conf_internal.h derives exactly
// LV_COLOR_FORMAT_RGB565 from depth 16, so saying it directly is the same
// setting with the warning removed. Verified byte-identical firmware.
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565
#define LV_COLOR_16_SWAP 0                      // No swap for RGB parallel

/**********************
 * MEMORY SETTINGS (ESP32-P4 with 32MB PSRAM)
 *********************/
#define LV_MEM_SIZE (512U * 1024U)              // 512KB for LVGL heap (leverage 32MB PSRAM)
#define LV_MEM_ADR 0                            // Let LVGL allocate
#define LV_MEM_POOL_INCLUDE <stdlib.h>
#define LV_MEM_POOL_ALLOC malloc

/**********************
 * DISPLAY SETTINGS
 *********************/
#define LV_DPI_DEF 130                         // DPI for 4.3" display

/**********************
 * RENDERING PERFORMANCE
 *********************/
#define LV_DEF_REFR_PERIOD 16                  // 60 FPS (16ms refresh)
#define LV_USE_PERF_MONITOR 0                  // Disable for production

/* Rendering optimization (ESP32-P4: 32MB PSRAM, 360MHz) */
#define LV_GRADIENT_MAX_STOPS 8

/**********************
 * GPU ACCELERATION
 *********************/
#define LV_USE_DRAW_SW 1
#define LV_DRAW_SW_SHADOW_CACHE_SIZE 0         // Disable shadow cache
#define LV_DRAW_SW_COMPLEX 1

/* Disable ARM-specific acceleration (ESP32-P4 is RISC-V, not ARM) */
#define LV_USE_DRAW_SW_ASM LV_DRAW_SW_ASM_NONE
#define LV_USE_NATIVE_HELIUM_ASM 0

/**********************
 * LOGGING
 *********************/
#define LV_USE_LOG 1
#if LV_USE_LOG
    #define LV_LOG_LEVEL LV_LOG_LEVEL_WARN     // Only warnings and errors
    #define LV_LOG_PRINTF 1
#endif

/**********************
 * FEATURE USAGE
 *********************/

/* Enable features we need */
#define LV_USE_OS LV_OS_NONE
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CUSTOM  // PSRAM allocator — see src/lv_malloc_psram.cpp
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

/**********************
 * WIDGETS
 *********************/
#define LV_USE_ANIMIMG 0  /* unused */
#define LV_USE_ARC 1
#define LV_USE_BAR 1
#define LV_USE_CANVAS 0
#define LV_USE_CHECKBOX 0  /* unused (was linked: 5 syms) */
#define LV_USE_DROPDOWN 1
#define LV_USE_LABEL 1
#define LV_USE_LINE 1
#define LV_USE_LIST 1
#define LV_USE_MENU 0
#define LV_USE_MSGBOX 0  /* unused (was linked: 7 syms) */
#define LV_USE_ROLLER 0  /* unused (was linked: 7 syms) - dropdown needs LABEL, not ROLLER */
#define LV_USE_SLIDER 1
#define LV_USE_SPAN 0
#define LV_USE_SPINBOX 0
#define LV_USE_SPINNER 1
#define LV_USE_SWITCH 1
#define LV_USE_TABLE 0
#define LV_USE_TABVIEW 0
#define LV_USE_TEXTAREA 1
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0
#define LV_USE_SCALE 0
#define LV_USE_CHART 0
#define LV_USE_CALENDAR 0
#define LV_USE_KEYBOARD 1
/* 9.x widgets whose default is ON; we use neither. */
#define LV_USE_IMAGEBUTTON 0
#define LV_USE_ARCLABEL 0
#define LV_USE_LED 0

/**********************
 * THEMES
 *********************/
#define LV_USE_THEME_DEFAULT 1
#if LV_USE_THEME_DEFAULT
    /* 0: light mode, 1: dark mode.
     *
     * This was never set, so it defaulted to 0 and LVGL painted every widget
     * from a LIGHT palette. The UI is dark, so each screen repainted those
     * defaults one part at a time — and any part nobody remembered stayed
     * light. That is exactly how the dropdown selection ended up white on a
     * dark list, and how three settings screens shipped a light scrollbar.
     *
     * Setting it to 1 makes dark the starting point instead of the exception.
     * It changes nothing that is already styled explicitly (an explicit style
     * always wins over the theme); it only affects parts we never touched —
     * message boxes, the on-screen keyboard, roller options, textarea cursors
     * and placeholders — which is precisely the set that was wrong. */
    #define LV_THEME_DEFAULT_DARK 1
    #define LV_THEME_DEFAULT_GROW 1
    #define LV_THEME_DEFAULT_TRANSITION_TIME 80
#endif
#define LV_USE_THEME_SIMPLE 0  /* unused - THEME_DEFAULT stays, it styles new displays */
#define LV_USE_THEME_MONO 0

/**********************
 * LAYOUTS
 *********************/
#define LV_USE_FLEX 1
#define LV_USE_GRID 0  /* unused - layout is all FLEX (29 uses) */

/**********************
 * FONT SETTINGS
 *********************/
/* Font support - optimized set */
#define LV_FONT_MONTSERRAT_8  0
#define LV_FONT_MONTSERRAT_10 0
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_22 0
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_26 0
#define LV_FONT_MONTSERRAT_28 1  /* 7" clock faces only (ckFontAscii, ASCII labels): no Latin-Ext supplement */
#define LV_FONT_MONTSERRAT_30 0
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_34 0
#define LV_FONT_MONTSERRAT_36 0
#define LV_FONT_MONTSERRAT_38 0
#define LV_FONT_MONTSERRAT_40 0
#define LV_FONT_MONTSERRAT_42 0
#define LV_FONT_MONTSERRAT_44 0
#define LV_FONT_MONTSERRAT_46 0
#define LV_FONT_MONTSERRAT_48 1

/* Default font for any text that is never given one explicitly — dropdown list
 * items, roller options, message boxes and the on-screen keyboard, none of which
 * expose a style hook we reach today.
 *
 * This must NOT be the raw built-in: lv_font_montserrat_16 is ASCII-only, so that
 * text still dropped accented characters (Beyoncé, Sigur Rós) even after the
 * fallback work. font_text_16 is a RAM copy of the same built-in with the
 * Latin-Ext supplement attached — visually identical, but it can render accents.
 *
 * Declared via LV_FONT_CUSTOM_DECLARE rather than inline here: lv_conf.h is read
 * before LVGL defines lv_font_t, so a declaration at this point cannot compile.
 * LVGL re-expands this hook at the end of lv_font.h, where the type exists.
 * uiFontsInit() populates the struct before lv_init() runs. */
#define LV_FONT_CUSTOM_DECLARE extern lv_font_t font_text_16;
#define LV_FONT_DEFAULT &font_text_16

/* RLE-compressed glyph bitmaps. Only the clock-face numeral fonts
 * (src/fonts/lv_font_num_*.c, tools/gen_clock_fonts.py) are generated
 * compressed: they are large flat shapes, redrawn on the minute, so the
 * per-glyph decompression costs nothing visible and saves flash. */
#define LV_USE_FONT_COMPRESSED 1

/* Enable symbol fonts */
#define LV_FONT_MONTSERRAT_28_COMPRESSED 0
#define LV_FONT_DEJAVU_16_PERSIAN_HEBREW 0
#define LV_FONT_UNSCII_8 0
#define LV_FONT_UNSCII_16 0

/**********************
 * TEXT SETTINGS
 *********************/
#define LV_TXT_ENC LV_TXT_ENC_UTF8
#define LV_TXT_BREAK_CHARS " ,.;:-_)]}"
#define LV_TXT_LINE_BREAK_LONG_LEN 0
#define LV_TXT_LINE_BREAK_LONG_PRE_MIN_LEN 3
#define LV_TXT_LINE_BREAK_LONG_POST_MIN_LEN 3
#define LV_TXT_COLOR_CMD "#"
#define LV_USE_BIDI 0
#define LV_USE_ARABIC_PERSIAN_CHARS 0

/* Tick: LVGL 9 has no LV_TICK_CUSTOM. The tick comes from lv_tick_set_cb() /
 * lv_tick_inc() in main.cpp - do not change how it is driven without reading
 * the note above lv_tick_set_cb() there. */

/**********************
 * ASSERT
 *********************/
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1
#define LV_USE_ASSERT_STYLE 0
#define LV_USE_ASSERT_MEM_INTEGRITY 0
#define LV_USE_ASSERT_OBJ 0

// No LV_ASSERT_HANDLER_INCLUDE: LVGL 9.6 deprecated it and warned on every
// translation unit. It named <stdint.h>, which the handler below does not need
// and which is already included everywhere, so dropping it changes nothing.
//
// NOTE, unchanged but worth knowing: while(1) means a failed LVGL assert is a
// silent freeze — no panic, no coredump, nothing for the reboot log to record,
// and the user sees a dead panel rather than a restart with a reason. abort()
// would route it through the panic handler instead. Left alone deliberately;
// that is a behaviour change and belongs in its own flash-tested release.
#define LV_ASSERT_HANDLER while(1);

/**********************
 * OTHERS
 *********************/

/* Memory attributes */
/* LVGL marks its software blend loops and a few helpers "fast mem". With
 * IRAM_ATTR that code is copied into internal RAM at boot instead of running
 * from flash: about 59 KB of the same internal pool the Wi-Fi link, TLS and
 * cover downloads allocate from (audit 2026-12-13, B1).
 *
 * Off since 2026-12-20: the code runs from flash. Measured on the bench 7"
 * (ESP32-P4 v1.x, FULL render mode, 614,400 px drawn every frame), same
 * firmware built both ways, DISPLAY_PERF_TRACE=1:
 *                              in IRAM    from flash
 *   .iram0.text                138,018 B   78,118 B     (-59,900 B)
 *   internal RAM free at boot  242 KB      300 KB
 *   DMA-capable RAM free       203 KB      262 KB
 *   boot screen, per frame     19.15 ms    19.35 ms     (+1.0%)
 *   Aura player, per frame     37.01 ms    37.24 ms     (+0.6%)
 *   Aura player + lyric line   72.1 ms     75.0 ms      (+4.0%)
 * The last pair is the same song but not the same lines, so read it as "a few
 * percent". Not measured on the 4", which draws far fewer pixels per frame
 * (partial render) with the same code.
 *
 * -DLVGL_DRAW_IN_IRAM=1 on the command line builds the old way, to repeat the
 * comparison. Nothing on the display's scan-out interrupt path is among these
 * functions; tools/check_isr_placement.py proves that for a given build. */
#ifndef LVGL_DRAW_IN_IRAM
#define LVGL_DRAW_IN_IRAM 0
#endif
#if LVGL_DRAW_IN_IRAM
#define LV_ATTRIBUTE_FAST_MEM IRAM_ATTR
#else
#define LV_ATTRIBUTE_FAST_MEM
#endif
#define LV_ATTRIBUTE_LARGE_CONST

/* Compiler prefix for large array declaration */
#define LV_ATTRIBUTE_LARGE_RAM_ARRAY

#endif /*LV_CONF_H*/
