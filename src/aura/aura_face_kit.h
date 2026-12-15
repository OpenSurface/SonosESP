/**
 * Aura clock faces - the parts the four faces share (internal to src/aura).
 *
 * Every face is one full-bleed root on scr_clock holding two layers: `day`
 * (the face itself) and a night layer that replaces it inside night hours. The
 * root is inert - a tap anywhere reaches scr_clock and leaves the clock - except
 * for the transport buttons, which are made clickable again on purpose.
 *
 * Geometry is DESIGN px (800x480) from design2/screens/_clock.py, ClockFaces.py
 * and Clock.py, passed through SX/SY/SMIN. Text boxes are placed by their
 * centre: the mock-up centres each line in a CSS line box, and centring the LVGL
 * line box on the same point lands the glyphs within a pixel of it.
 */
#ifndef AURA_FACE_KIT_H
#define AURA_FACE_KIT_H

#include <time.h>
#include "aura.h"
#include "aura_ui.h"

// ── Clock digits ────────────────────────────────────────────────────────────
// Montserrat 700, 0-9 and ':' only - no space, no '-', so nothing else may go
// into these labels. Bitmap fonts do not scale with SX/SY, so the 7" links the
// tier one step up: 300/215/175 are 1.25x the 4" sizes, the same factor as SY,
// so the design-space ink positions below hold on both panels.
#if defined(SCREEN_SIZE) && SCREEN_SIZE == 7
    LV_FONT_DECLARE(lv_font_clock_300);
    LV_FONT_DECLARE(lv_font_clock_215);
    LV_FONT_DECLARE(lv_font_clock_175);
    #define AF_FONT_240 (&lv_font_clock_300)
    #define AF_FONT_175 (&lv_font_clock_215)
    #define AF_FONT_140 (&lv_font_clock_175)
#else
    LV_FONT_DECLARE(lv_font_clock_240);
    LV_FONT_DECLARE(lv_font_clock_175);
    LV_FONT_DECLARE(lv_font_clock_140);
    #define AF_FONT_240 (&lv_font_clock_240)
    #define AF_FONT_175 (&lv_font_clock_175)
    #define AF_FONT_140 (&lv_font_clock_140)
#endif

// The mock-up's digit line box is font-size tall and the ink starts this far
// down it (_clock.py INK). The LVGL label's top IS the ink top (the generated
// fonts' line height is the ink height), except the 140 face whose '0' sits
// one row lower - hence 19, not 20.
#define AF_INK_240 35
#define AF_INK_175 25
#define AF_INK_140 19

typedef enum { AF_LEFT = 0, AF_CENTRE } AfAlign;

typedef struct {
    lv_obj_t* hh;
    lv_obj_t* colon;
    lv_obj_t* mm;
    lv_obj_t* suf;          // "AM"/"PM", font_text_32, on the digits' baseline
    const lv_font_t* font;
    int16_t x, w, top;      // design: line box x and width, label top
    uint8_t align;
    bool ready;             // has had a real time (hidden until then)
    bool off;               // hidden by the face (another layout is showing)
    char t_hh[4], t_mm[4], t_suf[4];
} AfDigits;

// `size` is 240, 175 or 140; line_y is the top of the mock-up's line box.
void afDigitsBuild(AfDigits* d, lv_obj_t* parent, int size, int x, int line_y, int w, AfAlign al,
                   AuraInk digits, AuraInk colon);
// Hidden until the first call (the tick does not run before NTP has synced).
void afDigitsSet(AfDigits* d, const struct tm* t);
void afDigitsShow(AfDigits* d, bool show);

// ── Text ────────────────────────────────────────────────────────────────────
// Label centred vertically in the design box (x, y, w, h). w > 0 = fixed width,
// one line, ellipsis.
lv_obj_t* afText(lv_obj_t* parent, const lv_font_t* f, AuraInk ink, const char* txt,
                 int x, int y, int w, int h, lv_text_align_t al);
// Sets the text only when it changed (no invalidation otherwise).
void afSet(lv_obj_t* l, const char* s);
void afShow(lv_obj_t* o, bool show);
// A content-sized label in a flex row, capped at `max_w` design px with an
// ellipsis - the row then still centres on what is actually shown.
void afFit(lv_obj_t* l, const char* s, int max_w);
// Flex row at the design box, children centred on its middle line.
lv_obj_t* afRow(lv_obj_t* parent, int x, int y, int w, int h, int gap, lv_flex_align_t main);

// ── Weather ─────────────────────────────────────────────────────────────────
typedef struct { lv_obj_t* row; lv_obj_t* icon; lv_obj_t* temp; lv_obj_t* cond; } AfWxNow;
// One line: glyph, temperature, condition (_clock.py weather_now).
void afWxNowBuild(AfWxNow* w, lv_obj_t* parent, int x, int y, int width, bool right);
void afWxNowSet(AfWxNow* w, const struct tm* now);   // hidden while there is no forecast

typedef struct {
    lv_obj_t* box;
    lv_obj_t* hr[6];
    lv_obj_t* ic[6];
    lv_obj_t* tmp[6];
} AfForecast;
// Six slots across `width`: inline (hour, glyph, temperature on one 32 px line)
// or stacked columns 76 px tall (forecast_inline / forecast_cols).
void afForecastBuild(AfForecast* f, lv_obj_t* parent, int x, int y, int width, bool cols);
void afForecastSet(AfForecast* f);                   // hidden while there is no forecast

// "07:46", or "7:46 AM" in 12-hour mode, from the forecast's "HH:MM".
void afSunText(const char* hhmm, char* out, size_t n);

// ── Now playing ─────────────────────────────────────────────────────────────
typedef struct {
    bool     dev;            // a speaker is selected
    bool     track;          // something is loaded (a title)
    bool     playing;
    int      pos, dur;       // seconds; dur 0 = a live stream, no progress
    uint32_t gen;            // bumps whenever any text below changed
    char     title[160];
    char     artist[128];
    char     album[128];
    char     room[48];
} AfNow;
// Snapshot of the selected speaker. The Strings are copied under deviceMutex
// (30 ms); when the poller holds it the previous text is kept, not blanked.
const AfNow* afNowRead(void);

// "1:18" / "1:02:03".
void afFmtTime(int secs, char* out, size_t n);

// ── Cover ───────────────────────────────────────────────────────────────────
// A second view of art_dsc, scaled from ART_PX. The art task runs through the
// clock, so the view re-binds whenever a new cover lands (aura_art_gen) and is
// shown under the player's own rule: only while img_album holds this track's.
typedef struct {
    lv_obj_t* box;           // raised square, the placeholder ground
    lv_obj_t* img;
    lv_obj_t* note;          // music glyph shown instead of a cover
    uint32_t  bound_gen;     // session the image was last bound in
} AfCover;
void afCoverBuild(AfCover* c, lv_obj_t* parent, int x, int y, int size, const lv_font_t* note_font);
void afCoverSync(AfCover* c, const AfNow* np);

// ── Progress bar (flat track + fill) ────────────────────────────────────────
typedef struct { lv_obj_t* track; lv_obj_t* fill; int16_t w; int32_t fw; } AfBar;
void afBarBuild(AfBar* b, lv_obj_t* parent, int x, int y, int w, int h);
void afBarSet(AfBar* b, const AfNow* np);
void afBarWidth(AfBar* b, int w);

// ── Transport ───────────────────────────────────────────────────────────────
typedef enum { AF_PREV = 0, AF_PLAY, AF_NEXT } AfKey;
// Ghost button (prev/next, 32 px glyph) or the accent play disc. The face is
// made inert afterwards; afInert() leaves these clickable.
lv_obj_t* afKey(lv_obj_t* parent, AfKey k, int x, int y, int size);
// Reflects the play state and whether there is anything to control. A disabled
// key is not clickable, so a tap on it still leaves the clock.
void afKeySync(lv_obj_t* btn, AfKey k, const AfNow* np);

// ── Face root, backdrop, night ──────────────────────────────────────────────
// Full-bleed root (created hidden, ground = aura_st_bg) and its day layer.
lv_obj_t* afRoot(lv_obj_t* parent, lv_obj_t** day);
// Opaque ground, or a flat 36 % black scrim over the photo. Also starts a new
// clock session (applyClockStyle() runs this on every clock entry).
void afBackdrop(lv_obj_t* root, bool over_photo);
// Clears CLICKABLE/SCROLLABLE under `root`, except on the transport keys.
void afInert(lv_obj_t* root);

typedef struct { lv_obj_t* layer; AfDigits dg; lv_obj_t* cap; } AfNight;
// ClockNight: black, dim red digits and a "Night mode until 07:00" line.
void afNightBuild(AfNight* n, lv_obj_t* root);
// Swaps the day layer for the night one inside night hours. True when night.
bool afNightSync(AfNight* n, lv_obj_t* day, const struct tm* t);

#endif // AURA_FACE_KIT_H
