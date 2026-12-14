/**
 * Screensaver clock-face registry.
 *
 * Mirrors the player theme registry in ui_theme.h: a face is ONE row in
 * CLOCK_FACES[] in clock_face.cpp. Adding one is a single entry — the settings
 * dropdown, NVS clamping and the render path all iterate the registry, so
 * nothing else needs editing.
 *
 * Faces: Aura, Duo, Dial, Quiet (src/aura/aura_face*.cpp) and Amber
 * (ui_clock_amber.cpp, for the Amber player theme).
 *
 * CONTRACT FOR A FACE (every row must supply all four functions):
 *   - build: idempotent (return if already built); one full-bleed root on
 *     `parent`, created HIDDEN; an LV_EVENT_DELETE handler that nulls every
 *     cached pointer; ends by clearing CLICKABLE on everything except deliberate
 *     controls, so a tap anywhere reaches scr_clock and leaves the clock.
 *   - tick: once a second while the clock is up, only after NTP has synced.
 *   - root: the root, so applyClockStyle() can show it and hide the others.
 *   - backdrop: the ground, opaque or a scrim over the photo. Also called on
 *     every clock entry, so a face may treat it as "a session starts".
 */
#ifndef CLOCK_FACE_H
#define CLOCK_FACE_H

#include <stdint.h>
#include <time.h>
#include "lvgl.h"

// Builds the face into `parent` (scr_clock). Called on every face change and
// at boot; must return at once when the face already exists.
typedef void (*ClockFaceBuildFn)(lv_obj_t* parent);

// Per-second update, from clock_tick_cb, on the LVGL thread.
typedef void (*ClockFaceTickFn)(const struct tm* now);

// Paints the face's ground. `over_photo` is true when the photo backdrop is
// enabled AND this face opted into it, in which case the root has to become
// translucent or the photo is invisible behind it.
typedef void (*ClockFaceBackdropFn)(lv_obj_t* root, bool over_photo);

// Returns the face's root container. applyClockStyle() shows/hides by walking
// scr_clock's children, so it only needs to know which child belongs to the
// active face.
typedef lv_obj_t* (*ClockFaceRootFn)(void);

typedef struct {
    const char*      name;        // label in the settings face list
    const char*      desc;        // one-line description under the name
    bool             photo_bg;    // true = takes the Bing daily-wallpaper backdrop;
                                  // false suppresses the photo fetch entirely
    ClockFaceBuildFn build;
    ClockFaceTickFn  tick;
    ClockFaceRootFn  root;
    ClockFaceBackdropFn backdrop;
} ClockFaceDef;

extern const ClockFaceDef CLOCK_FACES[];
extern const uint8_t      CLOCK_FACE_COUNT;

const ClockFaceDef* clockFaceCurrent(void);

// Newline-separated option list for lv_dropdown, built from the registry so a
// new face appears in Settings automatically. Valid until the next call.
const char* clockFaceOptions(void);

// Clamps clock_style into range. Call after loading it from NVS — the saved
// index may name a face that no longer exists after a downgrade.
void clockFaceClampStyle(void);

// True when the current face wants the downloaded photo backdrop. Gates the
// background image fetch in clockBgTask().
bool clockFaceUsesPhotoBg(void);

// Root of the active face (NULL only before it is built).
lv_obj_t* clockFaceActiveRoot(void);

// One-time rewrite of persisted face indices after the list changed.
void clockFaceMigrate(void);

#endif // CLOCK_FACE_H
