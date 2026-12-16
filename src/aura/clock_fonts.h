/**
 * Clock-face numeral fonts: Montserrat, digits and ':' only (tools/gen_clock_fonts.py).
 *
 * Faces name the DESIGN size (CK_N700_152 = weight 700 at 152 px on the 800x480
 * artboard), never a pixel size. Bitmap fonts do not scale with SX/SY, so the
 * 7" links the 1.25x file (the SMIN/SY factor); every generated file is gated on
 * SCREEN_SIZE, so only the panel's set is compiled in.
 *
 * Nothing but 0-9 and ':' may go into a label using these: no space, no '-'.
 */
#ifndef CLOCK_FONTS_H
#define CLOCK_FONTS_H

#include "lvgl.h"

#if defined(SCREEN_SIZE) && SCREEN_SIZE == 7
    LV_FONT_DECLARE(lv_font_num_800_250);
    LV_FONT_DECLARE(lv_font_num_300_250);
    LV_FONT_DECLARE(lv_font_num_700_190);
    LV_FONT_DECLARE(lv_font_num_700_350);
    LV_FONT_DECLARE(lv_font_num_300_275);
    LV_FONT_DECLARE(lv_font_num_600_200);
    LV_FONT_DECLARE(lv_font_num_600_320);
    LV_FONT_DECLARE(lv_font_num_500_160);
    LV_FONT_DECLARE(lv_font_num_500_190);
    #define CK_N800_200 (&lv_font_num_800_250)   // Aura hours
    #define CK_N300_200 (&lv_font_num_300_250)   // Aura colon + minutes
    #define CK_N700_152 (&lv_font_num_700_190)   // Sleeve
    #define CK_N700_280 (&lv_font_num_700_350)   // Sleeve solo
    #define CK_N300_220 (&lv_font_num_300_275)   // Hairline
    #define CK_N600_160 (&lv_font_num_600_200)   // Tuner
    #define CK_N600_256 (&lv_font_num_600_320)   // Tuner solo
    #define CK_N500_128 (&lv_font_num_500_160)   // Almanac
    #define CK_N500_152 (&lv_font_num_500_190)   // Almanac solo
#else
    LV_FONT_DECLARE(lv_font_num_800_200);
    LV_FONT_DECLARE(lv_font_num_300_200);
    LV_FONT_DECLARE(lv_font_num_700_152);
    LV_FONT_DECLARE(lv_font_num_700_280);
    LV_FONT_DECLARE(lv_font_num_300_220);
    LV_FONT_DECLARE(lv_font_num_600_160);
    LV_FONT_DECLARE(lv_font_num_600_256);
    LV_FONT_DECLARE(lv_font_num_500_128);
    LV_FONT_DECLARE(lv_font_num_500_152);
    #define CK_N800_200 (&lv_font_num_800_200)
    #define CK_N300_200 (&lv_font_num_300_200)
    #define CK_N700_152 (&lv_font_num_700_152)
    #define CK_N700_280 (&lv_font_num_700_280)
    #define CK_N300_220 (&lv_font_num_300_220)
    #define CK_N600_160 (&lv_font_num_600_160)
    #define CK_N600_256 (&lv_font_num_600_256)
    #define CK_N500_128 (&lv_font_num_500_128)
    #define CK_N500_152 (&lv_font_num_500_152)
#endif

#endif // CLOCK_FONTS_H
