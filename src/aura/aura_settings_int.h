/**
 * Aura settings - the frame the six section files share (private).
 *
 * Geometry is the design's (_settings.py / _settings2.py), in 800x480 design px:
 *   rail      x 0..216     back + "Settings", six sections, mini transport at y 416
 *   content   x 232..784   title at y 22, the card list from y 68 to the bottom edge
 * Cards are the surface role, radius 16; rows are divided by a hairline inset 20.
 *
 * Every section is its own LVGL screen (rail + page), and so is every sub-page,
 * so the per-screen load hooks the data layer relies on keep working (map_gaps
 * G9): scr_ota stays a real screen that the toast and the boot OTA can load.
 *
 * All of it runs on the LVGL thread. Dialogs are children of the active screen
 * and are closed whenever that screen unloads, so nothing outlives its parent.
 */
#ifndef AURA_SETTINGS_INT_H
#define AURA_SETTINGS_INT_H

#include <Arduino.h>
#include "aura.h"
#include "aura_ui.h"
#include "ui_fonts.h"

#define AS_X0     232    // content left edge
#define AS_CW     552    // card width
#define AS_PAD    20     // row inset inside a card
#define AS_LIST_Y 68     // top of the scrolling list
#define AS_GAP    16     // between cards

// ── tones that are not palette roles (aura.h: ok / warn / bad) ──────────────
typedef enum { AS_TONE_TEXT = 0, AS_TONE_TEXT2, AS_TONE_TEXT3, AS_TONE_ACCENT,
               AS_TONE_OK, AS_TONE_WARN, AS_TONE_BAD } AsTone;
void asSetTone(lv_obj_t* lbl, AsTone tone);
// The outer box of an asEdgedBox field: accent edge, or the bad tone on failure.
void asSetEdgeBad(lv_obj_t* outer, bool bad);

// ── screens ─────────────────────────────────────────────────────────────────
// A settings screen: ground, rail (with `active` lit) and the title. Registers
// the shared hooks (dialog close on unload, the rail's transport refresh).
lv_obj_t* asScreen(AuraSection active, const char* title, bool back_chevron,
                   lv_event_cb_t back_cb);
// The scrolling card list for a screen built by asScreen (x 232, y 68).
lv_obj_t* asList(lv_obj_t* scr);
// The six section screens, as built by the section files.
void      asRegisterSection(AuraSection s, lv_obj_t* scr);
lv_obj_t* asSectionScreen(AuraSection s);
// Loads a screen without animation (each screen owns its rail; see ui_sidebar).
void      asLoad(lv_obj_t* scr);

// ── cards and rows ──────────────────────────────────────────────────────────
lv_obj_t* asCard(lv_obj_t* list);
// A bare row of height h (design px) with the hairline above it when it is not
// the card's first row. Children are positioned in card coordinates.
lv_obj_t* asRow(lv_obj_t* card, int h);
// Label (+ optional description) at the left of a row, `reserve` design px kept
// free at the right for the control. Returns the description label (or NULL);
// `*label_out` gets the title label when non-NULL.
lv_obj_t* asRowText(lv_obj_t* row, int h, const char* label, const char* desc, int reserve,
                    lv_obj_t** label_out);

lv_obj_t* asToggle(lv_obj_t* card, const char* label, const char* desc, bool on,
                   lv_event_cb_t cb, lv_obj_t** desc_out);
// Slider row (88). `*readout` is the accent value at the right. Callers wire
// VALUE_CHANGED (readout + live preview only) and asOnSliderEnd (persist).
lv_obj_t* asSlider(lv_obj_t* card, const char* label, int min, int max, int value,
                   lv_obj_t** readout);
// RELEASED and PRESS_LOST: the drag is over (aura brief rule 5).
void      asOnSliderEnd(lv_obj_t* slider, lv_event_cb_t cb, void* user);
lv_obj_t* asSegRow(lv_obj_t* card, const char* label, const char* opts, int sel,
                   lv_event_cb_t cb);
lv_obj_t* asPick(lv_obj_t* card, const char* label, const char* desc, const char* opts,
                 int sel, int seg_w, lv_event_cb_t cb);
// Tappable row with the value and a chevron at the right. Returns the value
// label; `*row_out` / `*desc_out` get the row and its description label.
lv_obj_t* asChoice(lv_obj_t* card, const char* label, const char* desc, const char* value,
                   lv_event_cb_t cb, void* user, lv_obj_t** row_out, lv_obj_t** desc_out);
lv_obj_t* asInfo(lv_obj_t* card, const char* label, const char* value);
// Label + a raised (or accent) pill at the right. Returns the pill.
lv_obj_t* asAction(lv_obj_t* card, const char* label, const char* desc, const char* btn,
                   bool primary, lv_event_cb_t cb, lv_obj_t** desc_out);

// Pill button: raised (or accent) capsule with an optional glyph and a label,
// both centred. Its LAST child is the text label.
lv_obj_t* asPill(lv_obj_t* parent, int x, int y, int w, int h, const char* label,
                 bool primary, const char* glyph, const lv_font_t* font,
                 lv_event_cb_t cb, void* user);
lv_obj_t* asPillLabel(lv_obj_t* pill);
// Greys a pill out while a blocking job runs (LV_STATE_DISABLED + text3 label).
void      asPillBusy(lv_obj_t* pill, bool busy);

// Two-layer box: an outer fill showing as a `edge`-px border round an inner
// fill. Role-styled borders without a per-colour border style. Returns inner.
lv_obj_t* asEdgedBox(lv_obj_t* parent, int x, int y, int w, int h, int radius, int edge,
                     AuraFill outer, AuraFill inner, lv_obj_t** outer_out);

// ── dialogs (children of the active screen; one at a time) ──────────────────
typedef void (*AsOptText)(int i, char* buf, size_t n);
typedef void (*AsOptPicked)(int i, void* user);
// A list to pick one value from (time zone, city, night hours, photo region).
void asOptionDialog(const char* title, const char* sub, int count, int sel,
                    AsOptText text, AsOptPicked picked, void* user);
// Title, body, Cancel and a primary action.
void asConfirmDialog(const char* title, const char* body, const char* action,
                     lv_event_cb_t on_action);
// The coordinate number pad. `done` gets the typed text (accepted chars only).
typedef void (*AsTextDone)(const char* text, void* user);
void asNumberPad(const char* title, const char* sub, const char* initial,
                 AsTextDone done, void* user);
void asDialogClose(void);
bool asDialogOpen(void);

// ── the full-screen text entry (Wi-Fi password, location name) ──────────────
// Built once; asTextEntryOpen loads it. `back` runs when the arrow is tapped.
void asTextEntryBuild(void);
void asTextEntryOpen(const char* caption, const char* title, const char* action,
                     const char* initial, int max_len, const char* helper,
                     AsTextDone done, void* user, lv_event_cb_t back);
const char* asTextEntryText(void);
void asTextEntryClear(void);
// The line under the field: glyph may be NULL. tone AS_TONE_BAD also turns the
// field's edge to the bad tone.
void asTextEntryHelper(const char* glyph, const char* text, AsTone tone);
lv_obj_t* asTextEntryAction(void);
lv_obj_t* asTextEntryScreen(void);

// ── section builders (one file each) ────────────────────────────────────────
void asBuildAppearance(void);
void asBuildScreen(void);
void asBuildClock(void);
void asBuildSpeakers(void);
void asBuildNetwork(void);
void asBuildSystem(void);

// Small shared helpers.
void asPos(lv_obj_t* o, int x, int y);
bool asWakeGrace(void);   // true inside the grace window after a night wake (G10)

#endif // AURA_SETTINGS_INT_H
