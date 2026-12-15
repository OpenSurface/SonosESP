/**
 * "Amber" clock face: the warm one.
 *
 * Hours over minutes, flush left, with a seconds hairline beneath and the
 * minutes in gold. A weather column runs down the right: conditions, a 2x2
 * detail grid, what is playing (cover, title, artist and gold transport keys)
 * and a six-hour rail along the bottom. The room and play state, or a running
 * sleep timer, sit under the seconds.
 *
 * It began as a redraw of the old Monolith face (removed with the Aura
 * redesign), in the Amber palette (amber.h). Its ground is flat warm black,
 * and a scrim over the photo (amberFaceBackdrop). The seconds hairline is the
 * only per-second repaint. The now-playing parts and the weather glyphs come
 * from the Aura face kit (aura_face_kit.h), re-inked in Amber colours, so the
 * cover, keys and forecast behave exactly as on the other faces.
 *
 * ── Adapting 800x480 ───────────────────────────────────────────────────────
 * NOC_FONT_MD's ink is 128 in design space; AF_LINE_H keeps an "ink plus a
 * gap" spacing so the two digit rows never touch. Everything else is placed
 * absolutely in design space and scaled by SX/SY, as the rest of the project is.
 */

#include "ui_common.h"
#include "config.h"
#include "clock_screen.h"
#include "clock_face.h"
#include "ui_fonts.h"
#include "ui_icons.h"
#include "nocturne.h"
#include "amber.h"
#include "amber_icons.h"
#include "amber_battery_icons.h"   // AMB_ST_SLEEP
#include "ui_theme.h"              // amberSleepStopTime()
#include "../aura/aura_face_kit.h"
#include <string.h>
#include <ctype.h>

const char* wmoCondition(int code);            // ui_clock_screen.cpp

// ── Sky glyphs for the Amber PLAYER ─────────────────────────────────────────
// The Amber player's shelf clock (#199) draws its weather out of the
// lv_font_amber_wx_* face, which carries exactly three skies, so fog, sleet,
// snow and thunder collapse onto rain there. Declared in amber.h. This face
// uses the fuller Aura set instead (auraWxGlyph: moon, fog, snow, storm).
const char* amberSky(int wmo) {
    if (wmo <= 1)  return AMB_WX_SUN;     // 0 clear, 1 mainly clear
    if (wmo <= 48) return AMB_WX_CLOUD;   // 2-3 cloud, 45/48 fog
    return AMB_WX_RAIN;                   // 51+ drizzle, rain, snow, storm
}

// ── Grid, 800x480 design space ──────────────────────────────────────────────
#define AF_PAD_L      40
#define AF_DATE_Y     74
#define AF_STACK_Y    104
#define AF_LINE_H     (NOC_INK_MD + 8)          // 136 - ink plus a gap
#define AF_SEC_Y      386
#define AF_SEC_W      230
#define AF_STATE_Y    410                       // room / play state / sleep timer
#define AF_STATE_W    290

#define AF_COL_X      344                       // the vertical divider
#define AF_R          378                       // right column content origin
#define AF_R_RIGHT    760
#define AF_RW         (AF_R_RIGHT - AF_R)       // 382
#define AF_HEAD_Y     34
#define AF_WX_Y       60
#define AF_GRID_Y     152
#define AF_GRID_PITCH 52
#define AF_NP_RULE    264                       // hairline above what is playing
#define AF_NP_Y       276
#define AF_NP_H       100
#define AF_COVER      100                       // cover square, design px
#define AF_NP_TX      (AF_COVER + 16)           // text and keys start here
#define AF_RAIL_RULE  388
#define AF_RAIL_Y     398
// The cell is a fixed-height flex column holding hour + icon + temperature.
// The rail sits at AF_RAIL_Y 398 in a 480 design space, so 78 still leaves
// 4px below it on both panels.
#define AF_RAIL_H     78

static lv_obj_t* af_root = nullptr;
static lv_obj_t* af_date = nullptr;
static lv_obj_t* af_hh   = nullptr;
static lv_obj_t* af_ampm = nullptr;
static lv_obj_t* af_mm   = nullptr;
static lv_obj_t* af_sec  = nullptr;   // seconds hairline fill
static lv_obj_t* af_city = nullptr;
static lv_obj_t* af_cond = nullptr;
static lv_obj_t* af_icon = nullptr;
static lv_obj_t* af_temp = nullptr;
static lv_obj_t* af_feel = nullptr;
static lv_obj_t* af_val[4] = {};
static lv_obj_t* af_rail_hr[6]   = {};
static lv_obj_t* af_rail_icon[6] = {};
static lv_obj_t* af_rail_tmp[6]  = {};
static lv_obj_t* af_now_icon  = nullptr;
static lv_obj_t* af_now_state = nullptr;
static lv_obj_t* af_np        = nullptr;   // the now-playing block, right column
static lv_obj_t* af_np_title  = nullptr;
static lv_obj_t* af_np_artist = nullptr;
static lv_obj_t* af_key[3]    = {};
static int8_t    af_key_on[3] = { -1, -1, -1 };   // last inked state, -1 = never
static AfCover   af_cover     = {};

// Everything is a descendant of af_root, so LVGL frees it all with the root.
// The cached pointers must be cleared too: the build guard keys off af_root, so
// a stale non-null root would suppress the rebuild and hand out dangling children.
static void af_root_deleted(lv_event_t*) {
    af_root = nullptr;
    af_date = af_hh = af_ampm = af_mm = af_sec = nullptr;
    af_city = af_cond = af_icon = af_temp = af_feel = nullptr;
    af_now_icon = af_now_state = nullptr;
    af_np = af_np_title = af_np_artist = nullptr;
    memset(af_key, 0, sizeof(af_key));
    memset(af_key_on, -1, sizeof(af_key_on));
    memset(&af_cover, 0, sizeof(af_cover));
    memset(af_val, 0, sizeof(af_val));
    memset(af_rail_hr, 0, sizeof(af_rail_hr));
    memset(af_rail_icon, 0, sizeof(af_rail_icon));
    memset(af_rail_tmp, 0, sizeof(af_rail_tmp));
}

// The face's own ground. Flat warm when there is no photo; a dark scrim when
// there is, so the image reads through while the white/gold type stays legible
// on top of a bright shot. Called by applyClockStyle() on every style change and
// clock entry, so toggling Photo Background takes effect without a rebuild.
void amberFaceBackdrop(lv_obj_t* root, bool over_photo) {
    if (!root) return;
    lv_obj_set_style_bg_color(root, AMB_BG, 0);
    lv_obj_set_style_bg_grad_dir(root, LV_GRAD_DIR_NONE, 0);
    // 60% is the same weight the Nocturne faces use over a photo, and was picked
    // there to survive a bright image without crushing it to black.
    lv_obj_set_style_bg_opa(root, over_photo ? 152 : LV_OPA_COVER, 0);
    // A new visit: re-bind the cover even if the art generation did not move.
    if (root == af_root) af_cover.bound_gen = 0;
}

// The kit's keys are Aura ink; these re-ink them gold, and only when their
// enabled state flips, so the per-second sync does not repaint them.
static void ambKeyInk(int i, bool on) {
    if (!af_key[i] || af_key_on[i] == (int8_t)on) return;
    af_key_on[i] = (int8_t)on;
    lv_obj_t* g = lv_obj_get_child(af_key[i], 0);
    if (i == AF_PLAY) {
        lv_obj_set_style_bg_color(af_key[i], on ? AMB_ACCENT : AMB_RAISED, 0);
        lv_obj_set_style_text_color(g, on ? AMB_ON_ACCENT : AMB_TEXT3, 0);
    } else {
        lv_obj_set_style_text_color(g, on ? AMB_TEXT : AMB_FAINT, 0);
    }
}

// Uppercases ASCII in place; multibyte UTF-8 is left as it is.
static void upperAscii(char* s) {
    for (; *s; s++) if ((unsigned char)*s < 0x80) *s = (char)toupper((unsigned char)*s);
}

void buildAmberFace(lv_obj_t* parent) {
    if (af_root) return;

    // Specified flat: full bleed, at the origin, created hidden for
    // applyClockStyle() to reveal.
    af_root = lv_obj_create(parent);
    lv_obj_set_size(af_root, SX(800), SY(480));
    lv_obj_set_pos(af_root, 0, 0);
    amberFaceBackdrop(af_root, false);   // applyClockStyle() re-applies with the real state
    lv_obj_set_style_border_width(af_root, 0, 0);
    lv_obj_set_style_pad_all(af_root, 0, 0);
    lv_obj_set_style_radius(af_root, 0, 0);
    lv_obj_set_scrollable(af_root, false);
    lv_obj_set_hidden(af_root, true);
    lv_obj_add_event_cb(af_root, af_root_deleted, LV_EVENT_DELETE, nullptr);

    // ── Left column: date, stacked clock, seconds ───────────────────────────
    af_date = ambCaption(af_root, AMB_TEXT3, "", 4);
    lv_obj_set_pos(af_date, SX(AF_PAD_L), SY(AF_DATE_Y));

    af_hh = ambLabel(af_root, &NOC_FONT_MD, AMB_TEXT, "--");
    lv_obj_set_style_text_letter_space(af_hh, -5, 0);
    lv_obj_set_pos(af_hh, SX(AF_PAD_L - 6), SY(AF_STACK_Y));

    // AM / PM, gold, tucked against the top of the hour. 12-hour only;
    // amberFaceTick() moves it whenever the hour's width changes.
    af_ampm = ambCaption(af_root, AMB_ACCENT, "", 2);
    lv_obj_set_style_text_font(af_ampm, &font_text_16, 0);

    af_mm = ambLabel(af_root, &NOC_FONT_MD, AMB_ACCENT, "--");
    lv_obj_set_style_text_letter_space(af_mm, -5, 0);
    lv_obj_set_pos(af_mm, SX(AF_PAD_L - 6), SY(AF_STACK_Y + AF_LINE_H));

    // Seconds. The canvas groove is 0x221F1B, one green step from AMB_LINE -
    // a difference RGB565 cannot represent - so the token stands in for it.
    lv_obj_t* sec_groove = ambRoundRect(af_root, AF_SEC_W, 3, 2, AMB_LINE);
    lv_obj_set_pos(sec_groove, SX(AF_PAD_L), SY(AF_SEC_Y));
    af_sec = ambRoundRect(af_root, AF_SEC_W, 3, 2, AMB_TEXT3);
    lv_obj_set_pos(af_sec, SX(AF_PAD_L), SY(AF_SEC_Y));
    lv_obj_set_width(af_sec, 0);

    // ── Room and play state, under the seconds ──────────────────────────────
    af_now_icon = ambLabel(af_root, &font_icon_16, AMB_TEXT3, "");
    lv_obj_set_pos(af_now_icon, SX(AF_PAD_L), SY(AF_STATE_Y - 1));

    af_now_state = ambCaption(af_root, AMB_TEXT3, "", 3);
    lv_obj_set_pos(af_now_state, SX(AF_PAD_L + 18), SY(AF_STATE_Y));
    // One line, ending in "..." at the column's edge. A long room name could
    // outrun it, and the sleep timer's "UNTIL 10:15 PM" makes it likelier.
    // DOT needs a bounded height as well as the width.
    lv_obj_set_size(af_now_state, SX(AF_STATE_W - 18), lv_font_get_line_height(&font_text_12));
    lv_label_set_long_mode(af_now_state, LV_LABEL_LONG_DOT);
    lv_label_set_recolor(af_now_state, true);   // the timer's stop time is drawn in gold

    // ── Divider ─────────────────────────────────────────────────────────────
    lv_obj_t* div = ambRect(af_root, 1, 480, AMB_LINE_SOFT);
    lv_obj_set_pos(div, SX(AF_COL_X), 0);

    // ── Right column header: city / condition ───────────────────────────────
    af_city = ambCaption(af_root, AMB_TEXT3, "", 4);
    lv_obj_set_width(af_city, SX(AF_RW / 2));
    lv_label_set_long_mode(af_city, LV_LABEL_LONG_DOT);
    lv_obj_set_height(af_city, lv_font_get_line_height(&font_text_12));
    lv_obj_set_pos(af_city, SX(AF_R), SY(AF_HEAD_Y));

    af_cond = ambCaption(af_root, AMB_TEXT3, "", 4);
    lv_obj_set_width(af_cond, SX(AF_RW / 2));
    lv_obj_set_style_text_align(af_cond, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(af_cond, SX(AF_R + AF_RW / 2), SY(AF_HEAD_Y));

    // ── Current conditions ──────────────────────────────────────────────────
    // A flex row: "feels like" has to sit after a temperature whose width
    // changes with the value, so the row measures rather than guesses.
    lv_obj_t* wx = lv_obj_create(af_root);
    lv_obj_remove_style_all(wx);
    lv_obj_set_size(wx, SX(AF_RW), SY(76));
    lv_obj_set_pos(wx, SX(AF_R), SY(AF_WX_Y));
    lv_obj_set_flex_flow(wx, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(wx, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(wx, SX(16), 0);
    lv_obj_set_scrollable(wx, false);

    af_icon = ambLabel(wx, &font_aura_40, AMB_TEXT2, "");
    lv_obj_set_style_pad_bottom(af_icon, SY(8), 0);
    af_temp = ambLabel(wx, &font_text_48, AMB_TEXT, "--°");
    af_feel = ambLabel(wx, &font_text_14, AMB_TEXT3, "");
    lv_obj_set_style_pad_bottom(af_feel, SY(10), 0);

    // ── 2x2 detail grid ─────────────────────────────────────────────────────
    static const char* kLabels[4] = { "HUMIDITY", "WIND", "UV INDEX", "SUN" };
    for (int i = 0; i < 4; i++) {
        const int cx = AF_R + (i % 2) * (AF_RW / 2);
        const int cy = AF_GRID_Y + (i / 2) * AF_GRID_PITCH;
        lv_obj_t* k = ambCaption(af_root, AMB_TEXT3, kLabels[i], 3);
        lv_obj_set_pos(k, SX(cx), SY(cy));
        af_val[i] = ambLabel(af_root, &font_text_20, AMB_TEXT, "--");
        lv_obj_set_pos(af_val[i], SX(cx), SY(cy + 18));
    }

    // ── What is playing ─────────────────────────────────────────────────────
    lv_obj_t* np_rule = ambRect(af_root, AF_RW, 1, AMB_LINE_SOFT);
    lv_obj_set_pos(np_rule, SX(AF_R), SY(AF_NP_RULE));

    af_np = lv_obj_create(af_root);
    lv_obj_remove_style_all(af_np);
    lv_obj_set_size(af_np, SX(AF_RW), SY(AF_NP_H));
    lv_obj_set_pos(af_np, SX(AF_R), SY(AF_NP_Y));
    lv_obj_set_scrollable(af_np, false);
    lv_obj_set_hidden(af_np, true);

    afCoverBuild(&af_cover, af_np, 0, 0, AF_COVER, &font_aura_40);
    lv_obj_set_style_bg_color(af_cover.box, AMB_RAISED, 0);
    lv_obj_set_style_text_color(af_cover.note, AMB_FAINT, 0);

    af_np_title = ambOneLine(af_np, &font_text_20, AMB_TEXT, "", AF_RW - AF_NP_TX);
    lv_obj_set_pos(af_np_title, SX(AF_NP_TX), SY(0));
    af_np_artist = ambOneLine(af_np, &font_text_14, AMB_ACCENT, "", AF_RW - AF_NP_TX);
    lv_obj_set_pos(af_np_artist, SX(AF_NP_TX), SY(28));

    // Ghost prev / next either side of a gold play disc. The 44px keys are
    // inset 8px so their glyphs, not their hit areas, line up with the text.
    af_key[AF_PREV] = afKey(af_np, AF_PREV, AF_NP_TX - 8, 54, 44);
    af_key[AF_PLAY] = afKey(af_np, AF_PLAY, AF_NP_TX + 44, 52, 48);
    af_key[AF_NEXT] = afKey(af_np, AF_NEXT, AF_NP_TX + 100, 54, 44);
    for (int i = 0; i < 3; i++) ambKeyInk(i, true);

    // ── Six-hour rail ───────────────────────────────────────────────────────
    lv_obj_t* rule = ambRect(af_root, AF_RW, 1, AMB_LINE_SOFT);
    lv_obj_set_pos(rule, SX(AF_R), SY(AF_RAIL_RULE));

    lv_obj_t* rail = lv_obj_create(af_root);
    lv_obj_remove_style_all(rail);
    lv_obj_set_size(rail, SX(AF_RW), SY(AF_RAIL_H));
    lv_obj_set_pos(rail, SX(AF_R), SY(AF_RAIL_Y));
    lv_obj_set_flex_flow(rail, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rail, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(rail, false);

    for (int i = 0; i < 6; i++) {
        lv_obj_t* cell = lv_obj_create(rail);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, SX(AF_RW / 6), SY(AF_RAIL_H));
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(cell, SY(5), 0);
        lv_obj_set_scrollable(cell, false);

        af_rail_hr[i]   = ambCaption(cell, AMB_TEXT3, "--", 2);
        af_rail_icon[i] = ambLabel(cell, &font_aura_24, AMB_TEXT2, "");
        af_rail_tmp[i]  = ambLabel(cell, &font_text_14, AMB_TEXT, "--");
    }

    // Taps must reach scr_clock so exitClockScreen() can fire; only the
    // transport keys stay clickable.
    afInert(af_root);
}

lv_obj_t* amberFaceRoot(void) { return af_root; }

// What is playing: the right-column block and the state line under the seconds.
static void amberNowSync(void) {
    const AfNow* np = afNowRead();

    afShow(af_np, np->track);
    if (np->track) {
        afSet(af_np_title, np->title);
        afSet(af_np_artist, np->artist);
        afCoverSync(&af_cover, np);
        for (int i = 0; i < 3; i++) {
            afKeySync(af_key[i], (AfKey)i, np);
            ambKeyInk(i, lv_obj_has_flag(af_key[i], LV_OBJ_FLAG_CLICKABLE));
        }
    }

    if (!np->track) {
        afSet(af_now_icon, "");
        afSet(af_now_state, "");
        return;
    }

    char room[48];
    snprintf(room, sizeof(room), "%s", np->room[0] ? np->room : "SONOS");
    // Uppercase, and no '#': in a recolour label that opens a colour tag.
    for (char* c = room; *c; c++) if (*c == '#') *c = ' ';
    upperAscii(room);

    // A running sleep timer takes the play-state slot (issue #173): "UNTIL
    // 22:15 · KIDS ROOM", with its glyph and time in gold. It replaces a line
    // rather than adding one, on the screen that is up all night.
    char until[16];
    const int left = sonos.sleepTimerRemaining();
    const bool timer = left > 0 && amberSleepStopTime(until, sizeof(until), left);

    char state[96];
    if (timer) snprintf(state, sizeof(state), "#%06X UNTIL %s# · %s",
                        (unsigned)AMB_HEX_ACCENT, until, room);
    else       snprintf(state, sizeof(state), "%s · %s",
                        np->playing ? "PLAYING" : "PAUSED", room);

    const lv_font_t* ico_font = timer ? &font_batt_16 : &font_icon_16;
    if (lv_obj_get_style_text_font(af_now_icon, LV_PART_MAIN) != ico_font)
        lv_obj_set_style_text_font(af_now_icon, ico_font, 0);
    lv_obj_set_style_text_color(af_now_icon, timer ? AMB_ACCENT : AMB_TEXT3, 0);
    afSet(af_now_icon, timer ? AMB_ST_SLEEP : np->playing ? AMB_IC_PLAY : AMB_IC_PAUSE);
    afSet(af_now_state, state);
}

void amberFaceTick(const struct tm* now) {
    if (!af_root || !now) return;

    char buf[64];
    // 12-hour: "3", not "03", with a gold AM/PM against the top of the hour.
    // 24-hour keeps its two digits.
    if (clock_12h) {
        const int h12 = (now->tm_hour % 12) ? now->tm_hour % 12 : 12;
        snprintf(buf, sizeof(buf), "%d", h12);
    } else {
        strftime(buf, sizeof(buf), "%H", now);
    }
    const char* ampm = clock_12h ? (now->tm_hour < 12 ? "AM" : "PM") : "";
    const char* cur_hh = lv_label_get_text(af_hh);
    const char* cur_ap = lv_label_get_text(af_ampm);
    if (strcmp(cur_hh, buf) != 0 || strcmp(cur_ap, ampm) != 0) {
        lv_label_set_text(af_hh, buf);
        lv_label_set_text(af_ampm, ampm);
        lv_obj_align_to(af_ampm, af_hh, LV_ALIGN_OUT_RIGHT_TOP, SX(6), SY(10));
    }
    strftime(buf, sizeof(buf), "%M", now);
    afSet(af_mm, buf);

    // "FRIDAY 05 SEPTEMBER" - the canvas sets this uppercase and tracked.
    strftime(buf, sizeof(buf), "%A %d %B", now);
    upperAscii(buf);
    afSet(af_date, buf);

    // Seconds hairline. 0..59 mapped across the full width, so it reads as
    // filling over the minute rather than snapping back one step early.
    const int32_t sec_w = SX(AF_SEC_W) * (now->tm_sec + 1) / 60;
    lv_obj_set_width(af_sec, sec_w);

    amberNowSync();

    // ── Weather ─────────────────────────────────────────────────────────────
    snprintf(buf, sizeof(buf), "%s", clock_wx_city_name);
    upperAscii(buf);
    afSet(af_city, buf);
    if (!auraWeatherValid()) return;

    snprintf(buf, sizeof(buf), "%s", wmoCondition(clock_wx_wmo));
    upperAscii(buf);
    afSet(af_cond, buf);

    afSet(af_icon, auraWxGlyph(clock_wx_wmo, auraIsNightHour(now->tm_hour)));
    snprintf(buf, sizeof(buf), "%d°", clock_wx_temp);
    afSet(af_temp, buf);
    snprintf(buf, sizeof(buf), "feels %d°", clock_wx_apparent);
    afSet(af_feel, buf);

    snprintf(buf, sizeof(buf), "%d%%", clock_wx_humidity);
    afSet(af_val[0], buf);
    snprintf(buf, sizeof(buf), "%d km/h", clock_wx_wind);
    afSet(af_val[1], buf);
    snprintf(buf, sizeof(buf), "%d", clock_wx_uv);
    afSet(af_val[2], buf);
    snprintf(buf, sizeof(buf), "%s - %s", clock_wx_sunrise, clock_wx_sunset);
    afSet(af_val[3], buf);

    for (int i = 0; i < 6; i++) {
        // .hour is the forecast location's own hour (Open-Meteo timezone=auto).
        const int h = clock_wx_hourly[i].hour;
        if (clock_12h) snprintf(buf, sizeof(buf), "%d %s", (h % 12) ? h % 12 : 12, h < 12 ? "AM" : "PM");
        else           snprintf(buf, sizeof(buf), "%02d:00", h);
        afSet(af_rail_hr[i], buf);
        afSet(af_rail_icon[i], auraWxGlyph(clock_wx_hourly[i].wmo, auraIsNightHour(h)));
        snprintf(buf, sizeof(buf), "%d°", clock_wx_hourly[i].temp);
        afSet(af_rail_tmp[i], buf);
    }
}
