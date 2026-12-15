/**
 * What is left of the "Nocturne" face helpers: the clock font tier and the
 * inert helper the Amber face (ui_clock_amber.cpp) still uses. The Nocturne
 * faces themselves (Orbit, Monolith, Horizon) were removed with the Aura
 * redesign; the Aura faces carry their own equivalents (src/aura/aura_face_kit.h).
 */
#ifndef NOCTURNE_H
#define NOCTURNE_H

#include "lvgl.h"
#include "ui_scale.h"

// The mid clock tier. Bitmap fonts do not scale with SX()/SY() (issue #89), so
// each panel links its own.
#if defined(SCREEN_SIZE) && SCREEN_SIZE == 7
    LV_FONT_DECLARE(lv_font_clock_215);
    #define NOC_FONT_MD  lv_font_clock_215
#else
    LV_FONT_DECLARE(lv_font_clock_175);
    #define NOC_FONT_MD  lv_font_clock_175
#endif

// Ink height in DESIGN space (800x480) — SY() converts it to real pixels. It is
// the 4" font's ink and must NOT be per-panel: the 7" font was chosen so that
// SY(128) lands on its real ink (160 vs 157). Defining the 7" ink here instead
// would make SY() scale it a second time — the same trap as issue #89.
#define NOC_INK_MD   128

// Clears LV_OBJ_FLAG_CLICKABLE across `root` and every descendant.
// createClockScreen() makes scr_clock clickable with a handler that calls
// exitClockScreen(); lv_obj_create() is clickable by DEFAULT, so a face root and
// its children would swallow the tap and the screensaver could never be
// dismissed. Recursive on purpose: naming widgets is what caused the
// overlapping-face bug.
void nocMakeInert(lv_obj_t* root);

#endif // NOCTURNE_H
