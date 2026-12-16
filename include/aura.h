/**
 * Aura - the SonosESP theme that takes ONE colour from the album cover and
 * derives the whole screen from it.
 *
 * ── The idea ────────────────────────────────────────────────────────────────
 * `dominant_color` (the art task's sample of the cover) goes through fixed-
 * lightness HSL arithmetic to give a deep tinted ground, two surface steps, a
 * hairline and a light accent. Text is one warm white mixed towards the ground
 * for its secondary and tertiary tiers. Grey covers (saturation < 0.14) fall
 * back to a cool slate with a cream accent, so a black-and-white sleeve does not
 * produce a muddy brown screen. Flat fills only.
 *
 * Worst contrasts (checked in the design generator): text3 on surface 4.5:1,
 * accent on ground 7.2:1.
 *
 * ── How the repaint works ───────────────────────────────────────────────────
 * Every Aura widget takes its colours from the SHARED lv_style_t objects below
 * (one per role), never from a literal. When the cover changes, auraPalApply()
 * rewrites those styles and calls lv_obj_report_style_change() once per style,
 * so LVGL refreshes every widget that uses them - the player, the drawers, the
 * clock faces and Settings all move together, and nothing has to keep a list of
 * its widgets. auraPalAnimateTo() runs that across ~360 ms so the colour
 * cross-fades instead of jumping.
 *
 * ── Rules for Aura code (tools/ui_lint.py checks the palette part) ──────────
 *   - Text: Montserrat 500 at design sizes 12/14/16/20/24/32/48 (font_text_N).
 *   - Icons: font_aura_16/24/32/40 with AU_IC_* glyphs (aura_icons.h).
 *   - Clock numerals: lv_font_num_<weight>_<size> (src/aura/clock_fonts.h)
 *     (Montserrat, 0-9 and ':').
 *   - No gradients, shadows, blur, blend modes, transforms. Opacity scrims only.
 *   - Geometry is authored in 800x480 design space and wrapped in SX/SY/SMIN.
 */
#ifndef AURA_H
#define AURA_H

#include <stdint.h>
#include "lvgl.h"
#include "ui_scale.h"
#include "aura_icons.h"

#ifdef __cplusplus
extern "C" {
#endif
// Icon faces, design sizes (ui_fonts.cpp maps them per panel). Each falls back
// to the text font of the same design size, so "AU_IC_X Word" renders in one label.
extern lv_font_t font_aura_16;
extern lv_font_t font_aura_24;
extern lv_font_t font_aura_32;
extern lv_font_t font_aura_40;
#ifdef __cplusplus
}
#endif

// ── Palette ─────────────────────────────────────────────────────────────────
typedef struct {
    uint32_t bg;         // the ground
    uint32_t surface;    // pills, cards, idle buttons, drawers
    uint32_t raised;     // pressed / selected surface, slider track
    uint32_t line;       // hairlines, borders, disabled glyphs
    uint32_t accent;     // the one action colour
    uint32_t on_accent;  // glyphs and text on an accent fill (= bg)
    uint32_t text;       // warm white, the only text white
    uint32_t text2;      // secondary
    uint32_t text3;      // tertiary / captions
} AuraPal;

#define AURA_HEX_WHITE   0xF6F3EE
#define AURA_HEX_OK      0x7FD6A0   // "connected", "this speaker is live"
#define AURA_HEX_WARN    0xF0B45A   // "worth reporting", weak signal
#define AURA_HEX_BAD     0xF0806E   // failures
#define AURA_HEX_NEUTRAL 0x5B6270   // the dominant colour used when nothing plays
#define AURA_HEX_NIGHT   0x8E4332   // night-mode clock ink: a dim red on black
#define AURA_HEX_SCRIM   0x000000   // drawer / dialog scrim, drawn at AURA_SCRIM_OPA
#define AURA_SCRIM_OPA   168        // 66 %

// The cover colour the palette is built from (aura_cover.cpp). Written by the
// art task with dominant_color, under art_mutex; read on the LVGL thread.
// Bumped on the LVGL thread each time the player's cover changes (new art, or
// none): a second view of art_dsc (the clock faces) re-binds when it moves.
extern uint32_t aura_art_gen;
extern volatile uint32_t aura_cover_rgb;
// The strongest hue on a decoded RGB565 cover (size x size). Pure arithmetic,
// safe on the art task. Returns a near-grey average for colourless covers.
uint32_t auraCoverColour(const uint16_t* px, int size);

// The palette in force right now (after any running cross-fade step).
extern AuraPal aura_pal;

// Pure maths: the palette for one dominant colour. No LVGL calls.
void auraPalFrom(uint32_t dominant_rgb, AuraPal* out);

// Builds the shared styles from the neutral palette. Call once, after lv_init()
// and before any Aura widget is created. Idempotent.
void auraInit(void);

// Rewrites every shared style for `p` and tells LVGL. Immediate.
void auraPalApply(const AuraPal* p);

// Cross-fades from the palette on screen to the one for `dominant_rgb`.
// A second call mid-fade restarts from wherever the fade had reached.
void auraPalAnimateTo(uint32_t dominant_rgb);

// The dominant colour the palette was last asked for (for screens built later).
uint32_t auraPalSource(void);

// ── Shared styles: one per role. Add them, never copy their colours. ────────
// Grounds and fills (bg_color + bg_opa cover):
extern lv_style_t aura_st_bg;        // screen ground
extern lv_style_t aura_st_surface;   // pill, card, drawer, idle button
extern lv_style_t aura_st_raised;    // selected row, slider track, pressed
extern lv_style_t aura_st_line_fill; // hairline rectangles (bg = line colour)
extern lv_style_t aura_st_accent;    // accent fill (play disc, selected segment, switch on)
extern lv_style_t aura_st_fill_text2; // text2 as a FILL (volume level, switch knob when off)
// Text colours (text_color only):
extern lv_style_t aura_st_text;
extern lv_style_t aura_st_text2;
extern lv_style_t aura_st_text3;
extern lv_style_t aura_st_text_accent;
extern lv_style_t aura_st_text_on_accent;
extern lv_style_t aura_st_text_line;   // disabled glyph
// Borders (border_color = line, width 1):
extern lv_style_t aura_st_border;
// Pressed feedback for any tappable: raises the surface one step.
extern lv_style_t aura_st_pressed;
// Pressed feedback for an accent-filled control (lightens via opa).
extern lv_style_t aura_st_pressed_accent;
// Clean base for every container: no border, no padding, no scrollbar, no radius.
extern lv_style_t aura_st_plain;

// ── Primitives (src/aura/aura_kit.cpp) ──────────────────────────────────────
// Every Aura widget is made with these, so the zero-padding / no-scroll / role
// wiring is done once. Coordinates are DESIGN px: the helpers apply SX/SY.
typedef enum {
    AU_TEXT = 0, AU_TEXT2, AU_TEXT3, AU_ACCENT, AU_ON_ACCENT, AU_LINE
} AuraInk;
typedef enum {
    AU_FILL_NONE = 0, AU_FILL_BG, AU_FILL_SURFACE, AU_FILL_RAISED, AU_FILL_LINE, AU_FILL_ACCENT,
    AU_FILL_TEXT2
} AuraFill;

// Plain box at design x,y,w,h (any of them may be LV_SIZE_CONTENT / -1 = leave).
lv_obj_t* auraBox(lv_obj_t* parent, int x, int y, int w, int h, AuraFill fill, int radius);
// Same, but a full-screen ground (used as the root of every Aura screen).
lv_obj_t* auraScreen(void);
// Label in the role colour. `w` > 0 = fixed width with ellipsis on one line
// (height is set from the font so LV_LABEL_LONG_DOT can clip; see ambOneLine).
lv_obj_t* auraLabel(lv_obj_t* parent, const lv_font_t* font, AuraInk ink, const char* txt, int w);
// Switch the ink of an existing Aura label/glyph (removes the previous role).
void auraSetInk(lv_obj_t* obj, AuraInk ink);
// Switch the fill of an existing Aura box/button.
void auraSetFill(lv_obj_t* obj, AuraFill fill);
// Icon glyph label (font_aura_N) centred in nothing - just the glyph.
lv_obj_t* auraIcon(lv_obj_t* parent, const lv_font_t* font, AuraInk ink, const char* glyph);
// Tappable: a box with pressed feedback and a click callback. Children are added
// by the caller (glyph, text). `fill` NONE = ghost button (pressed shows raised).
lv_obj_t* auraTap(lv_obj_t* parent, int x, int y, int w, int h, AuraFill fill, int radius,
                  lv_event_cb_t cb, void* user);
// Round icon button: disc of `size` with a centred glyph. Returns the button;
// the glyph label is its first child.
lv_obj_t* auraIconBtn(lv_obj_t* parent, int x, int y, int size, AuraFill fill,
                      const lv_font_t* icon_font, AuraInk ink, const char* glyph,
                      lv_event_cb_t cb, void* user);
// Slider in Aura colours: track raised, indicator `ind` fill, white knob of
// `knob` px (0 = no knob, a bar). h is the track thickness.
lv_obj_t* auraSlider(lv_obj_t* parent, int x, int y, int w, int h, int knob, AuraFill ind);
// Progress shown inside a pill-shaped button: a capsule grows from its left
// edge, behind its label (accent on a plain pill, darker on an accent one).
// pct 0..100; pct < 0 removes it. The pill must already have its size.
void auraPillProgress(lv_obj_t* pill, int pct);
// Route ui_busy_progress (ui_common.h) into `pill` for one blocking job:
// call with the pill before the job, with nullptr after it. Starts at 0.
void auraBusyPill(lv_obj_t* pill);
// Switch 56x32.
lv_obj_t* auraSwitch(lv_obj_t* parent, int x, int y);
// Hairline (1 px, line colour), horizontal.
lv_obj_t* auraHair(lv_obj_t* parent, int x, int y, int w);
// Vertical scrolling page area (no scrollbar drawn by LVGL; Aura draws its own
// thin one via auraScrollbar). Flex column, gap in design px.
lv_obj_t* auraScrollCol(lv_obj_t* parent, int x, int y, int w, int h, int gap);

// Segmented control: equal segments in a raised pill, the selected one accent.
// `opts` is "\n"-separated. Fires LV_EVENT_VALUE_CHANGED on the returned object;
// read with auraSegGet().
lv_obj_t* auraSeg(lv_obj_t* parent, int x, int y, int w, int h, const char* opts, int sel);
int       auraSegGet(lv_obj_t* seg);
void      auraSegSet(lv_obj_t* seg, int sel);

#endif // AURA_H
