/**
 * Clock-face kit: the parts every face draws with (internal to src/aura).
 *
 * Geometry arguments are DESIGN px on the 800x480 artboard; the kit applies SX
 * (x, widths), SY (y, heights) and SMIN (radii, squares, circles, strokes and
 * everything measured in numeral space). Never pass LV_SIZE_CONTENT through a
 * kit geometry argument. LVGL thread only.
 *
 * Colour: every kit object takes its colour from a ROLE (CkRole), never a
 * literal. The framework repaints the role styles when the mode (day / photo /
 * night), the cover accent or the play state changes, so a face never recolours
 * anything itself. The face API and its rules are in include/clock_face.h.
 */
#ifndef CLOCK_KIT_H
#define CLOCK_KIT_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "lvgl.h"
#include "aura.h"
#include "aura_ui.h"
#include "clock_face.h"
#include "clock_fonts.h"

// ── 3.1 Palette (hex as macros: ui_lint only flags literal lv_color_hex(0x...)) ─
#define CK_HEX_GROUND       0x0C0D10
#define CK_HEX_SURFACE      0x16181D
#define CK_HEX_LINE         0x2A2E36
#define CK_HEX_INK          0xF4F1EA
#define CK_HEX_INK2         0xA9ADB8
#define CK_HEX_INK3         0x7C818D
#define CK_HEX_AMB_GROUND   0x120D08
#define CK_HEX_AMB_SURFACE  0x1C150D
#define CK_HEX_AMB_LINE     0x33261A
#define CK_HEX_AMB_INK      0xF2B25C
#define CK_HEX_AMB_INK2     0xB08A58
#define CK_HEX_AMB_INK3     0x9C7B50
#define CK_HEX_SIGNAL       0xE8623A   // tuner needle
#define CK_HEX_NIGHT_GROUND 0x040303   // night ink = AURA_HEX_NIGHT 0x8E4332
#define CK_HEX_NIGHT_INK    AURA_HEX_NIGHT
#define CK_HEX_WHITE        0xFFFFFF
#define CK_HEX_BLACK        0x000000
#define CK_OPA(p) ((lv_opa_t)(((p) * 255 + 50) / 100))   // percent -> lv_opa_t

typedef enum {
    CK_INK = 0,     // time, titles, current temp          photo: white          night: night ink
    CK_INK2,        // date, artist, condition              photo: white 80%      night: night ink 60%
    CK_INK3,        // 12 px labels, hour marks             photo: = CK_INK2      night: night ink 60%
    CK_LINE,        // 1-2 px dividers, ring tracks         photo: white 24%      night: night ink 40%
    CK_TRACK,       // progress track (ink 16%)             photo: white 24%      night: night ink 60%
    CK_TICK,        // non-text marks ink 32%               photo: white 56%      night: night ink 60%
    CK_SURFACE,     // plates, cover placeholder            photo: ground 72%     night: night ground
    CK_ACCENT,      // the cover accent (signature)         photo: same           night: night ink
    CK_PLAYFILL,    // accent while playing, INK2 paused    photo: same           night: night ink
    CK_ON_ACCENT,   // glyph on an accent fill (= ground)   photo: ground         night: ground
    CK_SIGNAL,      // tuner needle                         photo: same           night: night ink
    CK_ROLE_COUNT
} CkRole;
typedef enum { CK_MODE_DAY = 0, CK_MODE_PHOTO, CK_MODE_NIGHT } CkMode;

void ckInit(void);                                         // idempotent, called by ckRootCreate
void ckPalReset(CkTheme theme);                            // session start: day colours of `theme`
// Rewrites only the role styles whose colour changed, and reports them to LVGL.
void ckPalApply(CkTheme theme, CkMode mode, uint32_t accent, bool playing);
// Role setters: each removes any previous kit role of the same kind first.
void ckText (lv_obj_t* o, CkRole r);   // label/glyph colour
void ckFill (lv_obj_t* o, CkRole r);   // bg colour + opa
void ckLineR(lv_obj_t* o, CkRole r);   // lv_line colour
void ckArcR (lv_obj_t* o, CkRole r, lv_part_t part);   // LV_PART_MAIN (track) or LV_PART_INDICATOR
void ckBorder(lv_obj_t* o, CkRole r, int width);       // width in design px (SMIN)
// HSL: s < 0.14 -> CK_HEX_INK; s capped at 0.70; L raised in 0.02 steps until the
// contrast against CK_HEX_GROUND is >= 4.5 (L capped at 0.85). Pure maths.
uint32_t ckAccentFrom(uint32_t cover_rgb);
uint32_t ckMix(uint32_t a, uint32_t b, uint8_t pct_b);     // a*(100-p)% + b*p%
uint32_t ckRoleHex(CkRole r);                              // current colour of a role
uint8_t  ckRoleOpa(CkRole r);                              // current opacity of a role (0-255)
CkMode   ckPalMode(void);                                  // the mode last applied

// ── 3.2 Root, ground, inert, show ────────────────────────────────────────────
lv_obj_t* ckRootCreate(lv_obj_t* scr, CkTheme theme);   // full-bleed, no padding/scroll, HIDDEN
typedef enum { CK_GROUND_DAY, CK_GROUND_PHOTO, CK_GROUND_NIGHT } CkGround;
void ckRootMode(lv_obj_t* root, CkGround g);            // day: theme ground; photo: transparent; night: #040303
void ckRootTint(lv_obj_t* root, uint32_t rgb);          // day ground override (Aura's tinted ground); 0 = theme ground
void ckScreenStyle(lv_obj_t* scr_clock);                // the scr_clock ground style (colour set by ckPalReset)
void ckInert(lv_obj_t* root);                           // clears CLICKABLE/SCROLLABLE except LV_OBJ_FLAG_USER_1 objects
lv_obj_t* ckBox(lv_obj_t* parent, int x, int y, int w, int h);   // plain container, OVERFLOW_VISIBLE
void ckShow(lv_obj_t* o, bool show);                    // only on a real change
void ckSetText(lv_obj_t* l, const char* s);             // only on a real change
typedef enum { CK_TL, CK_TC, CK_TR, CK_ML, CK_MC, CK_MR, CK_BL, CK_BC, CK_BR } CkAnchor;
// Puts the anchor point of o's box at design (x, y). Updates o's layout first, so
// a content-sized label or flex row is measured at its current text.
void ckPlace(lv_obj_t* o, int x, int y, CkAnchor a);

// ── 3.3 Text (Montserrat 500 via font_text_N) ────────────────────────────────
typedef enum { CK_T12, CK_T14, CK_T16, CK_T18, CK_T20, CK_T24, CK_T32, CK_T48 } CkTextSize;
const lv_font_t* ckFont(CkTextSize s);  // CK_T18 -> font_text_20 (the firmware has no 18 px face)
int ckLineH(CkTextSize s);              // SYSTEM line heights 16/20/24/24/28/32/40/56 (design px)
// One-line label. y = top of the SYSTEM line box (the label is centred in it).
// w > 0: fixed width, LONG_DOT, height = font line height, `al` aligns inside it.
// w == 0: content-sized at x (place it with ckPlace for other anchors).
lv_obj_t* ckText(lv_obj_t* parent, CkTextSize s, CkRole r, int x, int y, int w, lv_text_align_t al);
// ASCII-only text (dates, caps labels, temperatures, times; '°' is in the
// built-in set). On the 7" the font_text_N table collapses 12/14 to 16 and
// 24/32 to 32, which flattens the faces' type steps; these labels can use the
// raw built-ins instead (12 -> 14, 24 -> 28). Anything a user or a service
// names (titles, artists, rooms) keeps ckText/ckFont for its Latin-Ext fallback.
const lv_font_t* ckFontAscii(CkTextSize s);
lv_obj_t* ckTextA(lv_obj_t* parent, CkTextSize s, CkRole r, int x, int y, int w, lv_text_align_t al);
void ckCaps(lv_obj_t* l);                    // 12 px label tracking (0.14 em)
void ckSetCaps(lv_obj_t* l, const char* s);  // uppercases ASCII and Latin-1, then ckSetText
int  ckTextW(const char* s, CkTextSize sz, bool caps);   // design px width (for rows that must fit)
// Icon glyph (AU_IC_*). size 16|24|32|40 -> font_aura_N (20 -> 24).
lv_obj_t* ckIcon(lv_obj_t* parent, int size, CkRole r, const char* glyph);

// Formatting (all LVGL-thread, never block):
void ckFmtTemp(int t, char* out, size_t n);     // "7°"
void ckFmtHM(int min_of_day, char* out, size_t n); // "07:46" / "7:46 AM" (clock_12h)
void ckFmtDur(int secs, char* out, size_t n);   // "2:14" / "1:02:03"
void ckDateLong(const struct tm* t, char* out, size_t n);   // "Tuesday 16 December"
void ckDateShort(const struct tm* t, char* out, size_t n);  // "Tue 16 Dec"
const char* ckWeekdayShort(const struct tm* t);             // "Tue"
void ckWeekday(const struct tm* t, char* out, size_t n);    // "Tuesday"
void ckDayMonth(const struct tm* t, char* out, size_t n);   // "16 December"
const char* ckWxGlyph(int wmo, int hour);       // auraWxGlyph(wmo, auraIsNightHour(hour))
const char* ckWxCond(int wmo);                  // "Partly cloudy"
int  ckHHMM(const char* hhmm);                  // "07:46" -> 466, -1 when unparsable

// ── 3.4 Numeral time (fixed digit cells, ink-based placement) ────────────────
typedef enum { CK_TIME_RUN = 0, CK_TIME_STACK } CkTimeLayout;
typedef struct {
    const lv_font_t* hh_font;   // CK_N...
    const lv_font_t* mm_font;   // colon + minutes (== hh_font for a one-style face)
    uint8_t layout;             // RUN "hh:mm" on one line, STACK hh over mm (no colon)
    int16_t hh_cell;            // design px; 0 = natural width
    uint8_t hh_align;           // LV_TEXT_ALIGN_LEFT/RIGHT inside hh_cell
    int16_t colon_cell;         // design px, glyph ink centred; 0 = natural
    int16_t colon_raise;        // design px the colon is lifted (aura 18, hairline 19)
    int16_t mm_cell;            // pair box (left-aligned); 0 = natural
    int16_t digit_cell;         // > 0: each minute digit ink-centred in its own cell (aura 132); overrides mm_cell
    int16_t stack_gap;          // STACK: ink gap hh -> mm (design px)
    bool    ampm_slot;          // 12 h: AM/PM CK_T24 INK2, 12 right of the minutes' ink, on the numeral baseline
    bool    ampm_cell;          // AM/PM 12 right of the minutes' CELL end (digit_cell / mm_cell) instead of
                                // their ink, so it does not move with the digits. Needs a cell; else = ink
} CkTimeSpec;
typedef struct {
    lv_obj_t* box;              // container; (0,0) = group's left edge, ink top of the digits. OVERFLOW_VISIBLE
    lv_obj_t* hh; lv_obj_t* colon; lv_obj_t* mm; lv_obj_t* md[2]; lv_obj_t* ampm;
    CkTimeSpec spec;
    char t_hh[4], t_mm[4], t_ap[4];
    int16_t ink_w, ink_h;       // design px of the current group (incl. AM/PM slot when shown)
    int16_t px_w, px_h;         // the same in real px
    int16_t pl_x, pl_y;         // last ckTimePlace (design px)
    uint8_t pl_a;
    bool placed;
    bool ready;
    bool off;                   // hidden by the face (ckTimeShow false)
} CkTime;
void ckTimeBuild(CkTime* t, lv_obj_t* parent, const CkTimeSpec* s, CkRole hh, CkRole colon, CkRole mm);
// True when any label text changed. Hidden until the first call. When the group
// was placed before, a size change re-applies that placement by itself.
bool ckTimeSet(CkTime* t, const struct tm* now);
void ckTimePlace(CkTime* t, int x, int y, CkAnchor a);  // anchors the group box at design (x,y)
void ckTimeInk(const CkTime* t, int* w, int* h);        // design px
void ckTimeRole(CkTime* t, CkRole hh, CkRole colon, CkRole mm);
void ckTimeShow(CkTime* t, bool show);                  // hide/show the whole group (stays hidden before ckTimeSet)
// Low level, also for single numeral labels: the INK box of `s` in `f`, real px,
// relative to the label's top-left (top/h are those of '0', so they do not move
// with the digits).
void ckNumInk(const lv_font_t* f, const char* s, int* ofs_x, int* w, int* top, int* h);

// ── 3.5 Weather line ─────────────────────────────────────────────────────────
typedef struct {
    int8_t icon;            // 16 | 24 | 32 (font_aura_N) ; 0 = none
    CkTextSize temp, cond;  // e.g. CK_T16 / CK_T16
    CkRole temp_role, cond_role;
    int16_t gap;            // design px between items
    int16_t cond_max;       // design px, ellipsis; 0 = natural; < 0 = no condition text
    uint8_t hilo;           // 0 none, 1 "H 9°  L 3°" CK_T14 INK2, 2 CK_T12 caps INK3
    bool right;             // row aligned to its right edge (ckWxPlace anchor default)
} CkWxSpec;
typedef struct {
    lv_obj_t* row; lv_obj_t* icon; lv_obj_t* temp; lv_obj_t* cond; lv_obj_t* hl;
    CkWxSpec s;
    int16_t pl_x, pl_y; uint8_t pl_a; bool placed;
} CkWx;
void ckWxBuild(CkWx* w, lv_obj_t* parent, const CkWxSpec* s);  // flex row, items centred on one line, hidden
// Values; hidden unless c->weather. Call on WEATHER / MODE / MINUTE (day-night glyph).
// Re-applies the last ckWxPlace when the row's width changed.
void ckWxSet(CkWx* w, const ClockCtx* c);
void ckWxPlace(CkWx* w, int x, int y, CkAnchor a);
// Raw accessors for faces that lay weather out themselves:
bool ckWxHour(int i, int* hour, int* wmo, int* temp);           // i 0..5, false when no data
bool ckWxNow(int* wmo, int* temp, int* feels, int* hum, int* wind);  // false when no data

// ── 3.6 Transport ────────────────────────────────────────────────────────────
typedef enum { CK_KEY_PREV = 0, CK_KEY_PLAY, CK_KEY_NEXT } CkKey;
typedef enum { CK_PLAY_PRIMARY = 0,   // 56 circle, CK_PLAYFILL fill, 24 glyph CK_ON_ACCENT
               CK_PLAY_COMPACT } CkPlayStyle;   // 44 circle, 2 px border CK_TICK, 16 glyph CK_INK
// prev/next: 24 glyph CK_INK2 centred in a 44x44 hit box. x,y = hit-box top-left
// (design px). The play hit box is its circle (56 or 44).
lv_obj_t* ckKey(lv_obj_t* parent, CkKey k, CkPlayStyle st, int x, int y);
void ckKeySync(lv_obj_t* btn, CkKey k, const ClockNow* np);   // glyph play/pause + enabled (only on change)
int  ckKeySize(CkKey k, CkPlayStyle st);                      // hit box, design px (44 or 56)

// ── 3.7 Progress, arcs, lines ────────────────────────────────────────────────
typedef enum { CK_BAR_H = 0, CK_BAR_V_UP } CkBarDir;
typedef struct { lv_obj_t* track; lv_obj_t* fill; int16_t len; int32_t px; uint8_t dir; } CkBar;
// H: x,y,w = SX/SY, thickness h = SY. V_UP: thickness w = SX, length h = SY, fills from the bottom.
void ckBarBuild(CkBar* b, lv_obj_t* parent, int x, int y, int w, int h, CkBarDir d, CkRole track, CkRole fill);
void ckBarSet(CkBar* b, int32_t num, int32_t den);   // writes only when the fill pixel length changed
void ckBarLen(CkBar* b, int len);                     // resize the length on layout (design px)
// Thin lv_arc: no knob, not clickable. (cx,cy) SX/SY; r = CENTRE-LINE radius and
// w = stroke, both SMIN. Angles in LVGL degrees (0 = 3 o'clock, clockwise).
lv_obj_t* ckArc(lv_obj_t* parent, int cx, int cy, int r, int w, CkRole track, CkRole ind, bool rounded);
void ckArcSpan(lv_obj_t* a, int bg_start, int bg_end, int ind_start, int ind_end);  // only on change
void ckArcMove(lv_obj_t* a, int cx, int cy, int r, int w);   // re-centre / resize on layout
// lv_line (LVGL keeps the POINTER: points live in a face-owned STATIC array).
lv_obj_t* ckLine(lv_obj_t* parent, CkRole r, int w, bool round);
// Sets the points, given in REAL px relative to the line's parent. Rewrites them
// in place relative to their bounding box and moves the object there, so a
// redraw invalidates only the line's own rectangle (a hand, a needle), not a
// box from the parent's corner. Call again after changing the array.
void ckLineSet(lv_obj_t* l, lv_point_precise_t* pts, int n);
void ckPolar(int cx, int cy, int r, float deg, lv_point_precise_t* out);  // REAL px, cx/cy SX/SY, r SMIN

// ── 3.8 Cover and photo scrims ───────────────────────────────────────────────
typedef struct { lv_obj_t* box; lv_obj_t* img; lv_obj_t* ph; uint32_t bound; int16_t size; } CkCover;
// Square cover (SMIN(size)), CK_SURFACE box, radius (design px, SMIN; clip_corner),
// placeholder = 32 speaker glyph CK_INK3. art_dsc scaled from ART_PX.
void ckCoverBuild(CkCover* c, lv_obj_t* parent, int x, int y, int size, int radius);
bool ckCoverSync(CkCover* c, const ClockNow* np);   // rebinds only when art_gen changed; true on change
void ckCoverMove(CkCover* c, int x, int y, int size, int radius);
// Scrims (black unless rgb given): plain objects, usually children of the face's photo group.
lv_obj_t* ckScrimRect(lv_obj_t* parent, int x, int y, int w, int h, uint8_t opa_pct, uint32_t rgb);
lv_obj_t* ckScrimV(lv_obj_t* parent, int y0, int y1, uint8_t opa0_pct, uint8_t opa1_pct, uint32_t rgb);  // full width
lv_obj_t* ckScrimH(lv_obj_t* parent, int x0, int x1, uint8_t opa0_pct, uint8_t opa1_pct, uint32_t rgb);  // full height
void ckScrimTint(lv_obj_t* scrim, uint32_t rgb);    // recolour a scrim (e.g. per cover)

// ── 3.9 Now playing ──────────────────────────────────────────────────────────
// Snapshot of the selected speaker (30 ms deviceMutex try; the previous text is
// kept when the lock is busy). The framework calls it; faces read ctx->np.
const ClockNow* ckNowRead(void);
void ckSessionStart(void);                 // framework: a clock visit starts (forces a cover re-bind)
void ckNowDemo(const ClockNow* demo);      // dev: substitute a fixed snapshot (NULL = real)

#endif // CLOCK_KIT_H
