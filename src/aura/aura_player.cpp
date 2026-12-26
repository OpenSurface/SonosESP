/**
 * Aura player - scr_main for the Aura theme (design boards Player, PlayerClock,
 * PlayerC2-C5, PlayerLyrics, PlayerRadio, PlayerTV, PlayerLineIn, PlayerIdle,
 * PlayerAll, NoSpeakers, WifiLost; geometry from design2/screens/_player.py).
 *
 * ── Grid (800x480 design space, through SX/SY/SMIN) ─────────────────────────
 *   cover      16,16   420 square, radius 16, 1 px line ring above the art
 *   caption    16,436  420 x 44: Next-up, or the clock; tap = queue
 *   column     x 460..784 (324): room pill / library / gear, title block,
 *              progress, transport, volume, the four utility toggles
 *
 * ── Who owns what ───────────────────────────────────────────────────────────
 * updateUI() and the radio / line-in / TV handlers write into the player
 * globals directly. Some of those writes would break this look for good:
 * updateUI() stamps MDI glyphs, lv_font_mdi_40 and LOCAL text colours into the
 * child labels of btn_play / btn_shuffle / btn_repeat / btn_mute, and a local
 * colour beats the shared palette styles, so those widgets would stop following
 * the cover. So every button global is a parked SINK (hidden, off-canvas, child
 * 0 a label as the contract demands), and the visible transport and toggles are
 * this file's own objects, painted by auraPlayerSync() from the device.
 *
 * The globals that ARE shown - lbl_title/artist/album, lbl_time(_remaining),
 * slider_progress, slider_vol, lbl_device_name, img_album, art_placeholder and
 * the line-in / TV heroes - only ever receive text, values and HIDDEN flags from
 * shared code, never colours (themeUsesArtAccent() is false for THEME_BG_AURA,
 * which keeps color_anim_cb out).
 *
 * auraPlayerSync() re-asserts the whole layout for the current mode on every
 * call, because the mode handlers hide, unhide and restyle the shared globals
 * behind its back. It compares before every write, so a call that changes
 * nothing touches no widget.
 */
#include "ui_common.h"
#include "i18n.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "lyrics.h"
#include "battery.h"
#include "sleep_timer.h"
#include "clock_screen.h"
#include "aura.h"
#include "aura_ui.h"
#include <esp_task_wdt.h>   // the first-run search runs straight after a 45 s join
#include <string.h>

// ── Grid ────────────────────────────────────────────────────────────────────
#define AP_CX        460          // right column
#define AP_CW        324
#define AP_CR        784          // its right edge
#define AP_ART_X     16
#define AP_ART_Y     16
#define AP_ART_R     16
#define AP_CAP_X     16
#define AP_CAP_Y     436
#define AP_CAP_W     420
#define AP_CAP_H     44
#define AP_TOP_Y     16
#define AP_TOP_H     48
#define AP_PILL_W    212
#define AP_LIB_X     680          // AP_CX + 220
#define AP_GEAR_X    736          // AP_CX + 276
#define AP_TITLE_Y   86           // 32 px title in a 40 box
#define AP_TITLE_LH  40
#define AP_TITLE2_Y  92           // the 24 px step, bottom-aligned in that box
#define AP_TITLE2_LH 34
#define AP_ARTIST_Y  132
#define AP_ARTIST_LH 26
#define AP_ALBUM_Y   162
#define AP_ALBUM_LH  20
#define AP_PROG_Y    208
#define AP_TIME_Y    224
#define AP_TIME_LH   18
#define AP_TIME_W    100
#define AP_REM_X     684          // AP_CR - AP_TIME_W
#define AP_LIVE_Y    222
#define AP_LIVE_W    120
#define AP_LIVE_H    20
#define AP_SRC_X     604          // AP_CR - 180
#define AP_SRC_Y     223
#define AP_SRC_W     180
#define AP_PLAY_X    578          // centre 622 - 44
#define AP_PLAY_Y    258
#define AP_PLAY_D    88
#define AP_PREV_X    484          // 578 - 30 - 64
#define AP_NEXT_X    696          // 622 + 44 + 30
#define AP_SKIP_Y    270
#define AP_SKIP_D    64
// The volume row sits on the progress row's grid: the speaker glyph's ink
// starts at AP_CX like the title and the track, the track is the progress
// track's 6px with its 14px knob, centred in the column (504..736, centre 620),
// and the number ends flush at AP_CX + AP_CW. Row centre y 388 for all three.
#define AP_VOL_Y     366
#define AP_MUTE_X    449          // 44px tap; the 22px glyph's ink lands at 460
#define AP_MUTE_D    44
#define AP_VSL_X     504
#define AP_VSL_Y     385
#define AP_VSL_W     232
#define AP_VSL_H     6            // = the progress track
#define AP_VSL_KNOB  14
#define AP_VNUM_X    740
#define AP_VNUM_Y    375
#define AP_VNUM_W    44
#define AP_VNUM_LH   26
#define AP_IDLE1_Y   214
#define AP_IDLE2_Y   282
#define AP_IDLE_H    56
// Pinned favourites take the two idle pills' place when there are any: two to
// a row ((AP_CW - 8) / 2), a lone last one across the row. Three rows end at
// 348, clear of the volume row at 366.
#define AP_PIN_Y     200
#define AP_PIN_W     158
#define AP_PIN_H     44
#define AP_PIN_GAP   8
#define AP_NOTICE_MS 4000         // a pin's result line, in place of "Pick something to start"
#define AP_UTIL_Y    436
#define AP_UTIL_W    48
#define AP_UTIL_H    44
#define AP_UTIL_STEP 92           // (AP_CW - 48) / 3
#define AP_PARK_X    900
#define AP_PARK_Y    600

// NoSpeakers board
#define NS_DISC_X    356
#define NS_DISC_Y    84
#define NS_DISC_D    88
#define NS_HEAD_Y    196
#define NS_HEAD_LH   30
#define NS_SUB_Y     236
#define NS_SUB_LH    20
#define NS_BTN_Y     292
#define NS_BTN_W     180
#define NS_BTN_H     52
#define NS_SCAN_X    212
#define NS_WIFI_X    408
#define NS_NET_Y     388
#define NS_NET_H     24
// First run: between the Wi-Fi join and the speaker search that follows it by
// itself, so the search goes out on a link that has had a moment to settle.
#define NS_FIRSTRUN_SETTLE_MS 1000

// The Wi-Fi-lost banner: mix(warn, ground, 0.84) is the warn tone at 16 %
// over the ground, which keeps it right for every cover.
#define AP_WARN_FILL_OPA 41
// The paused room dot is text3 = mix(white, ground, 0.46). There is no text3
// FILL role, and text is the same white in every palette, so 54 % white over
// the pill gives that tone without freezing a palette colour.
#define AP_DIM_DOT_OPA   138

enum ApMode : uint8_t { AP_NODEV, AP_MUSIC, AP_IDLE, AP_RADIO, AP_LINEIN, AP_TV };

// ── Objects this file owns (all children of s_scr; nulled on its delete) ────
static lv_obj_t* s_scr = nullptr;
static lv_timer_t* s_timer = nullptr;


static lv_obj_t* s_pill = nullptr, *s_pill_dot = nullptr;
static lv_obj_t* s_btn_lib = nullptr, *s_btn_gear = nullptr;
static lv_obj_t* s_banner = nullptr, *s_banner_ic = nullptr, *s_banner_txt = nullptr;

static lv_obj_t* s_live = nullptr, *s_live_rule = nullptr, *s_live_src = nullptr;
static lv_obj_t* s_prev = nullptr, *s_play = nullptr, *s_next = nullptr;
static lv_obj_t* s_idle_lib = nullptr, *s_idle_fav = nullptr;
static lv_obj_t* s_pins = nullptr;            // pinned favourites' tiles (idle only)
static uint32_t  s_pins_gen = 0xFFFFFFFFu;    // auraPinsGen() the tiles were built for
static const char* s_notice = nullptr;        // a pin's result, shown until AP_NOTICE_MS
static uint32_t  s_notice_ms = 0;
static lv_obj_t* s_mute = nullptr, *s_vol_num = nullptr;

enum { TG_SHUFFLE = 0, TG_REPEAT, TG_LYRICS, TG_TIMER, TG_COUNT };
static lv_obj_t* s_tg[TG_COUNT];
static lv_obj_t* s_tg_dot[TG_COUNT];
static lv_obj_t* s_tg_min = nullptr;          // minutes left beside the timer glyph

// Caption: one flex row; each mode shows its own subset.
static lv_obj_t* s_cap = nullptr;
static lv_obj_t* s_cap_head = nullptr, *s_cap_title = nullptr, *s_cap_artist = nullptr;
static lv_obj_t* s_clk_time = nullptr, *s_clk_ampm = nullptr, *s_clk_date = nullptr;
static lv_obj_t* s_cap_bat_ic = nullptr, *s_cap_bat_txt = nullptr;
static lv_obj_t* s_wx_ic = nullptr, *s_wx_temp = nullptr;
static lv_obj_t* s_cap_icon = nullptr;

// NoSpeakers layer
static lv_obj_t* s_empty = nullptr, *s_empty_sub = nullptr, *s_empty_scan_txt = nullptr;
static lv_obj_t* s_empty_net = nullptr;
static lv_obj_t* s_empty_ic = nullptr, *s_empty_head = nullptr;
static lv_obj_t* s_empty_scan = nullptr, *s_empty_scan_ic = nullptr;
// What the layer says. Without Wi-Fi there are no speakers to find, so it names
// that instead and its main button leads to the Wi-Fi list: never set up (a new
// panel), or set up and down. -1 = as built, which is NS_SAY_SPEAKERS.
enum { NS_SAY_SPEAKERS = 0, NS_SAY_WIFI_NEW, NS_SAY_WIFI_DOWN };
static int8_t s_empty_say = -1;

// ── Last-applied state, so a sync that changes nothing writes nothing ───────
static int8_t   s_mode = -1;
static int8_t   s_offline = -1;
static int8_t   s_wifi_down = -1;
static int8_t   s_art_shown = -1;
static int8_t   s_ink[16];                    // per repainted glyph, see inkSlot
static char     s_repeat[8] = "NONE";
static String   s_title_measured;
static int8_t   s_title_big = -1;
static int      s_cap_kind = -1;
static String   s_cap_key;
static int      s_clk_key = -1;
static int      s_wx_key = -1;
static int      s_bat_key = -2;
static int      s_tick = 0;

// File-local styles for colours that are NOT palette roles.
static lv_style_t s_st_warn_fill, s_st_warn_text, s_st_bad_text, s_st_dim_dot;
static bool s_styles_ready = false;

// Last ink / fill applied to each repainted object, so a role is only swapped
// (remove + add style = a refresh) when it actually changes.
enum { INK_PLAY = 0, INK_PREV, INK_NEXT, INK_TG0, INK_TG1, INK_TG2, INK_TG3, FILL_PLAY, FILL_PILL_DOT };

// ── Small helpers ───────────────────────────────────────────────────────────
// Shows or hides only on a real change: LVGL invalidates on every add/remove.
static void vis(lv_obj_t* o, bool show) {
    if (o && lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == show) lv_obj_set_hidden(o, !show);
}

static void setText(lv_obj_t* l, const char* s) {
    if (l && strcmp(lv_label_get_text(l), s ? s : "") != 0) lv_label_set_text(l, s ? s : "");
}

static void clickable(lv_obj_t* o, bool on) {
    if (o && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) != on) lv_obj_set_clickable(o, on);
}

static void ink(lv_obj_t* o, int slot, AuraInk k) {
    if (!o || s_ink[slot] == (int8_t)k) return;
    s_ink[slot] = (int8_t)k;
    auraSetInk(o, k);
}

static void longMode(lv_obj_t* l, lv_label_long_mode_t m) {
    if (l && lv_label_get_long_mode(l) != m) lv_label_set_long_mode(l, m);
}

static int32_t textW(const char* s, const lv_font_t* f, int32_t letter) {
    lv_point_t p;
    lv_text_get_size(&p, s, f, letter, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

// Top of a label whose design line box is `lh` tall at design y: the glyphs
// sit centred in the box in CSS, and LVGL's line height is the font's own, so
// centring the label in the scaled box puts the baseline where the mock-up has it.
static int32_t rowY(int y, int lh, const lv_font_t* f) {
    return SY(y) + (SY(lh) - lv_font_get_line_height(f)) / 2;
}

static void park(lv_obj_t* o) {
    lv_obj_set_pos(o, SX(AP_PARK_X), SY(AP_PARK_Y));
    lv_obj_set_hidden(o, true);
}

// A tap that lit a dark screen at night must not also skip or pause (G10).
// Same window and same consume-once rule as the clock screen.
static bool wakeTap(void) {
    if (night_wake_ms && millis() - night_wake_ms < NIGHT_WAKE_GRACE_MS) {
        night_wake_ms = 0;
        return true;
    }
    return false;
}

static void initStyles(void) {
    if (s_styles_ready) return;
    s_styles_ready = true;
    lv_style_init(&s_st_warn_fill);
    lv_style_set_bg_color(&s_st_warn_fill, lv_color_hex(AURA_HEX_WARN));
    lv_style_set_bg_opa(&s_st_warn_fill, AP_WARN_FILL_OPA);
    lv_style_init(&s_st_warn_text);
    lv_style_set_text_color(&s_st_warn_text, lv_color_hex(AURA_HEX_WARN));
    lv_style_init(&s_st_bad_text);
    lv_style_set_text_color(&s_st_bad_text, lv_color_hex(AURA_HEX_BAD));
    lv_style_init(&s_st_dim_dot);
    lv_style_set_bg_color(&s_st_dim_dot, lv_color_hex(AURA_HEX_WHITE));
    lv_style_set_bg_opa(&s_st_dim_dot, AP_DIM_DOT_OPA);
}

// A label whose ink is a fixed (non-palette) tone instead of a role.
static void fixedInk(lv_obj_t* l, lv_style_t* st) {
    lv_obj_remove_style(l, &aura_st_text, LV_PART_MAIN);
    lv_obj_add_style(l, st, LV_PART_MAIN);
}

// A hidden, parked button global. Child 0 is the label updateUI() writes into.
static lv_obj_t* sink(lv_obj_t* parent, const char* glyph, const lv_font_t* font) {
    lv_obj_t* b = auraBox(parent, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, glyph);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    park(b);
    return b;
}

// ── Event callbacks ─────────────────────────────────────────────────────────
static void onPlay(lv_event_t* e)    { if (!wakeTap()) ev_play(e); }
static void onPrev(lv_event_t* e)    { if (!wakeTap()) ev_prev(e); }
static void onNext(lv_event_t* e)    { if (!wakeTap()) ev_next(e); }
static void onMute(lv_event_t* e)    { if (!wakeTap()) ev_mute(e); }
static void onShuffle(lv_event_t* e) { if (!wakeTap()) ev_shuffle(e); }

// Cycles from the repeat mode the last sync copied under deviceMutex, rather
// than reading the device String lock-free as ev_repeat() does.
static void onRepeat(lv_event_t*) {
    if (wakeTap()) return;
    const char* to = !strcmp(s_repeat, "NONE") ? "ALL" : !strcmp(s_repeat, "ALL") ? "ONE" : "NONE";
    sonos.setRepeat(to);
}

// One switch for lyrics: the same lyrics_enabled the Settings "Synced lyrics"
// row writes. On = fetched and shown over the cover whenever a song has them.
static void onLyrics(lv_event_t*) {
    lyrics_enabled = !lyrics_enabled;
    wifiPrefs.putBool(NVS_KEY_LYRICS, lyrics_enabled);
    setLyricsVisible(lyrics_enabled && lyrics_ready);
    // Disabled lyrics are never fetched, so the current track has none yet:
    // forget the key and updateUI() fetches on its next pass (as clock exit does).
    if (lyrics_enabled && !lyrics_ready && !lyrics_fetching) lyrics_last_track = "";
    auraPlayerSync();
}

static void onTimer(lv_event_t*)    { auraShowSleep(); }
static void onRooms(lv_event_t*)    { auraShowRooms(); }
static void onLibrary(lv_event_t*)  { auraOpenLibrary(); }
static void onFavorites(lv_event_t*) { auraOpenFavorites(); }
static void onSettings(lv_event_t*) { auraOpenSettings(AURA_SET_APPEARANCE); }
static void onWifiSettings(lv_event_t*) { auraOpenSettings(AURA_SET_NETWORK); }

static void onBanner(lv_event_t*) {
    if (s_wifi_down == 1) auraOpenSettings(AURA_SET_NETWORK);
    else                  auraShowRooms();
}

// Caption: the Next row and its queue icon open the queue, or the library for
// radio ("open stations"). With the clock in the caption only the icon is a
// control: tapping the time must not open anything. TV / line-in: neither.
static void onCaption(lv_event_t*) {
    if (s_mode == AP_RADIO) auraOpenLibrary();
    else                        auraShowQueue();
}

// The Search again pill on the NoSpeakers layer. discoverDevices() blocks for
// ~17 s and must run on the LVGL thread (it renders its own progress), so the
// status is painted and flushed first, exactly as the Speakers screen does.
static void onScan(lv_event_t* e) {
    // Without Wi-Fi the pill reads "Set up Wi-Fi" / "Choose Wi-Fi" (see
    // emptyFollowWifi) and does what it says: the Wi-Fi list, not a search
    // that could only refuse.
    if (s_empty_say > NS_SAY_SPEAKERS) {
        auraOpenWifiSetup();
        return;
    }
    // The deferred cache load is a few seconds at most; if it finds the
    // speaker this layer goes away on its own.
    if (sonos.isDiscovering() || sonosDeferredLoadBusy()) return;
    if (WiFi.status() != WL_CONNECTED) {
        setText(s_empty_sub, tr("Wi-Fi is not connected. Check Wi-Fi settings first."));
        return;
    }
    setText(s_empty_scan_txt, tr("Searching..."));
    setText(s_empty_sub, tr("Looking for Sonos speakers. This takes about 20 seconds."));
    auraBusyPill((lv_obj_t*)lv_event_get_current_target(e));
    lv_refr_now(NULL);
    const int n = sonos.discoverDevices();
    auraBusyPill(nullptr);
    setText(s_empty_scan_txt, tr("Search again"));
    if (n > 0) {
        setText(s_empty_sub, tr("The panel and your Sonos must be on the same network."));
        auraShowRooms();
    } else {
        setText(s_empty_sub, tr("Still nothing. The panel and your Sonos must be on the same network."));
    }
}

// First run: the Wi-Fi join this layer's "Set up Wi-Fi" led to has just
// succeeded (aura_settings_network.cpp). Comes back to the layer and makes its
// Search again tap for the owner, so the Rooms list is the next thing they see.
// One search, never repeated by itself. It blocks the LVGL thread as onScan()
// does, straight after the join that blocked it, so what is happening is
// painted and flushed first.
//
// False, with nothing touched, when a search is not what this panel needs: a
// speaker is chosen, or one is cached (main.cpp loads that by itself once
// Wi-Fi is up, and writes the device table while it does), or a load or a
// search is already running.
bool auraPlayerFirstRunSearch(void) {
    if (!auraPlayerBuilt() || sonos.getCurrentDevice()) return false;
    if (WiFi.status() != WL_CONNECTED || SonosController::hasCachedDevice()) return false;
    if (sonos.isDiscovering() || sonosDeferredLoadBusy()) return false;

    lv_screen_load(s_scr);
    auraPlayerSync();   // no speaker: the layer is up, and has seen Wi-Fi arrive
    setText(s_empty_head, tr("Wi-Fi connected"));
    setText(s_empty_scan_txt, tr("Searching..."));
    setText(s_empty_sub, tr("Looking for Sonos speakers. This takes about 20 seconds."));
    auraBusyPill(s_empty_scan);
    lv_refr_now(NULL);
    // Alone on the link: with no speaker there is no polling, art or lyrics,
    // and the update check, the stats ping and the cached-speaker retry are
    // all started from this thread, which is busy here.
    Serial.println("[SCAN] First run: Wi-Fi joined - searching for speakers");
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(NS_FIRSTRUN_SETTLE_MS));
    const int n = sonos.discoverDevices();
    auraBusyPill(nullptr);
    Serial.printf("[SCAN] First run: %d speaker(s) found\n", n);
    // Found or not, the layer is the ordinary NoSpeakers one again.
    setText(s_empty_head, tr("No speakers found"));
    setText(s_empty_scan_txt, tr("Search again"));
    setText(s_empty_sub, tr("The panel and your Sonos must be on the same network."));
    // The join and the search were a minute without a touch: the result must
    // not arrive on a screen that dims the moment it is drawn.
    resetScreenTimeout();
    if (n > 0) auraShowRooms();
    return true;
}

// Sliders: ev_progress / ev_vol_slider clear their drag flags only on RELEASED.
// A press that is lost, or a slider deleted mid-drag (G6), never sends that, and
// the flag would freeze the bar against every later update.
static void onSliderLost(lv_event_t* e) {
    const lv_event_code_t c = lv_event_get_code(e);
    if (c != LV_EVENT_PRESS_LOST && c != LV_EVENT_DELETE) return;
    lv_obj_t* t = (lv_obj_t*)lv_event_get_current_target(e);
    if (t == slider_progress) dragging_prog = false;
    if (t == slider_vol)      dragging_vol  = false;
}

// The readout follows the slider, including updateUI()'s synthetic
// VALUE_CHANGED for remote changes (G11). No command is sent from here.
static void onVolValue(lv_event_t* e) {
    lv_obj_t* sl = (lv_obj_t*)lv_event_get_current_target(e);
    if (!s_vol_num) return;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", (int)lv_slider_get_value(sl));
    setText(s_vol_num, buf);
}

static void onScreenLoad(lv_event_t*) { auraPlayerSync(); }

static void onScreenDelete(lv_event_t* e) {
    // themeSet() builds the next player before it deletes this one, so only
    // tear down if these statics still describe the dying screen.
    if ((lv_obj_t*)lv_event_get_current_target(e) != s_scr) return;
    if (s_timer) { lv_timer_delete(s_timer); s_timer = nullptr; }
    s_scr = nullptr;
    s_pill = s_pill_dot = s_btn_lib = s_btn_gear = nullptr;
    s_banner = s_banner_ic = s_banner_txt = nullptr;
    s_live = s_live_rule = s_live_src = nullptr;
    s_prev = s_play = s_next = s_idle_lib = s_idle_fav = s_mute = s_vol_num = nullptr;
    s_pins = nullptr;
    for (int i = 0; i < TG_COUNT; i++) { s_tg[i] = nullptr; s_tg_dot[i] = nullptr; }
    s_tg_min = nullptr;
    s_cap = s_cap_head = s_cap_title = s_cap_artist = nullptr;
    s_clk_time = s_clk_ampm = s_clk_date = nullptr;
    s_cap_bat_ic = s_cap_bat_txt = s_wx_ic = s_wx_temp = s_cap_icon = nullptr;
    s_empty = s_empty_sub = s_empty_scan_txt = s_empty_net = nullptr;
    s_empty_ic = s_empty_head = s_empty_scan = s_empty_scan_ic = nullptr;
}

// ── Track labels ────────────────────────────────────────────────────────────
// The title steps 32 -> 24 px when it does not fit the column, and scrolls if it
// still does not. Re-measured only when its text changes.
static void layoutTitle(bool force) {
    if (!lbl_title) return;
    const char* t = lv_label_get_text(lbl_title);
    if (force || s_title_measured != t) {
        s_title_measured = t;
        const bool big = textW(t, &font_text_32, 0) <= SX(AP_CW);
        if (force || s_title_big != (int8_t)big) {
            s_title_big = big;
            const lv_font_t* f = big ? &font_text_32 : &font_text_24;
            lv_obj_set_style_text_font(lbl_title, f, LV_PART_MAIN);
            lv_obj_set_size(lbl_title, SX(AP_CW), lv_font_get_line_height(f));
            const int32_t y = big ? rowY(AP_TITLE_Y, AP_TITLE_LH, f) : rowY(AP_TITLE2_Y, AP_TITLE2_LH, f);
            lv_obj_set_pos(lbl_title, SX(AP_CX), y);
        }
    }
    longMode(lbl_title, s_title_big == 1 ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_SCROLL_CIRCULAR);
}

void auraRestoreTrackLabels(void) {
    if (!auraPlayerBuilt()) return;
    layoutTitle(true);
    if (lbl_artist) {
        lv_obj_set_pos(lbl_artist, SX(AP_CX), rowY(AP_ARTIST_Y, AP_ARTIST_LH, &font_text_20));
        lv_obj_set_size(lbl_artist, SX(AP_CW), lv_font_get_line_height(&font_text_20));
        // A radio programme name is the one artist line worth reading in full.
        longMode(lbl_artist, s_mode == AP_RADIO ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    }
    if (lbl_album) {
        lv_obj_set_pos(lbl_album, SX(AP_CX), rowY(AP_ALBUM_Y, AP_ALBUM_LH, &font_text_16));
        lv_obj_set_size(lbl_album, SX(AP_CW), lv_font_get_line_height(&font_text_16));
        longMode(lbl_album, LV_LABEL_LONG_DOT);
    }
}

// ── Builders for each part ──────────────────────────────────────────────────
static void buildArt(void) {
    // The cover box. Transparent: shared code writes bg_color into panel_art
    // (disconnect, colour anim), which only shows if the panel has an opacity.
    panel_art = auraBox(s_scr, AP_ART_X, AP_ART_Y, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(panel_art, ART_PX, ART_PX);

    // Surface ground under everything: it is what shows behind the TV and
    // line-in heroes, which hide the placeholder.
    lv_obj_t* ground = auraBox(panel_art, -1, -1, -1, -1, AU_FILL_SURFACE, AP_ART_R);
    lv_obj_set_size(ground, ART_PX, ART_PX);
    lv_obj_set_pos(ground, 0, 0);

    // Placeholder BEFORE the image, so after a line-in / TV exit (which unhides
    // both) the cover draws over the note instead of the note over the cover.
    art_placeholder = auraIcon(panel_art, &font_aura_40, AU_TEXT3, AU_IC_MUSIC);
    lv_obj_center(art_placeholder);

    // Unscaled at ART_PX, so the radius clip works (registry row ART_SIZE,
    // centred; themeApplyArtGeometry re-applies exactly this on each cover).
    img_album = lv_image_create(panel_art);
    lv_obj_set_size(img_album, ART_PX, ART_PX);
    lv_obj_center(img_album);
    lv_obj_set_style_radius(img_album, SMIN(AP_ART_R), LV_PART_MAIN);
    lv_obj_set_style_clip_corner(img_album, true, LV_PART_MAIN);
    lv_obj_set_hidden(img_album, true);

    // Line-in / TV heroes: glyph over a spaced caption, centred as one block
    // (40 + 16 + 18 px tall). The handlers pulse the glyph's text_opa.
    struct { lv_obj_t** icon; lv_obj_t** sub; const char* glyph; const char* note; } heroes[] = {
        { &lbl_linein_icon, &lbl_linein_subtitle, AU_IC_LINEIN, tr("LINE-IN") },
        { &lbl_tv_icon,     &lbl_tv_subtitle,     AU_IC_TV,     "TV" },
    };
    for (auto& h : heroes) {
        *h.icon = auraIcon(panel_art, &font_aura_40, AU_TEXT3, h.glyph);
        lv_obj_align(*h.icon, LV_ALIGN_CENTER, 0, -SMIN(17));
        lv_obj_set_hidden(*h.icon, true);
        *h.sub = auraLabel(panel_art, &font_text_14, AU_TEXT3, h.note, 0);
        lv_obj_set_style_text_letter_space(*h.sub, 2, LV_PART_MAIN);
        lv_obj_align(*h.sub, LV_ALIGN_CENTER, 0, SMIN(28));
        lv_obj_set_hidden(*h.sub, true);
    }

    // The lyrics reel (aura_lyrics.cpp): over the cover, under the ring.
    auraLyricsBuild(panel_art);

    // The hairline ring sits above the art and the scrim, so a dark cover
    // keeps its edge against the dark ground.
    lv_obj_t* ring = auraBox(panel_art, -1, -1, -1, -1, AU_FILL_NONE, AP_ART_R);
    lv_obj_set_size(ring, ART_PX, ART_PX);
    lv_obj_set_pos(ring, 0, 0);
    lv_obj_add_style(ring, &aura_st_border, LV_PART_MAIN);
}

static lv_obj_t* captionLabel(const lv_font_t* f, AuraInk k) {
    lv_obj_t* l = auraLabel(s_cap, f, k, "", 0);
    lv_obj_set_height(l, lv_font_get_line_height(f));
    return l;
}

static void buildCaption(void) {
    s_cap = auraTap(panel_right, AP_CAP_X, AP_CAP_Y, AP_CAP_W, AP_CAP_H, AU_FILL_NONE, 12, onCaption, nullptr);
    lv_obj_set_flex_flow(s_cap, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_cap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(s_cap, SX(6), LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_cap, SX(6), LV_PART_MAIN);

    // "NEXT  Ember Season  · Marrow & Pine"
    s_cap_head = captionLabel(&font_text_12, AU_TEXT3);
    lv_obj_set_style_text_letter_space(s_cap_head, 2, LV_PART_MAIN);
    lv_obj_set_style_margin_right(s_cap_head, SX(4), LV_PART_MAIN);
    s_cap_title  = captionLabel(&font_text_14, AU_TEXT2);
    s_cap_artist = captionLabel(&font_text_14, AU_TEXT3);
    // Widths come from fitNext(); DOT clips against this one-line height.
    lv_obj_set_height(s_cap_title, lv_font_get_line_height(&font_text_14));
    lv_obj_set_height(s_cap_artist, lv_font_get_line_height(&font_text_14));
    lv_label_set_long_mode(s_cap_title, LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(s_cap_artist, LV_LABEL_LONG_DOT);

    // "18:24  Sunday 13 December"
    s_clk_time = captionLabel(&font_text_20, AU_TEXT);
    s_clk_ampm = captionLabel(&font_text_14, AU_TEXT3);
    lv_obj_set_style_margin_left(s_clk_ampm, -SX(6), LV_PART_MAIN);
    s_clk_date = captionLabel(&font_text_14, AU_TEXT3);

    lv_obj_t* spacer = auraBox(s_cap, -1, -1, -1, -1, AU_FILL_NONE, 0);
    lv_obj_set_size(spacer, 1, 1);
    lv_obj_set_flex_grow(spacer, 1);

    // Battery (only for a speaker that has one), then the weather, then the
    // queue / radio glyph.
    s_cap_bat_ic  = auraIcon(s_cap, &font_aura_24, AU_TEXT3, AU_IC_BATTERY);
    s_cap_bat_txt = captionLabel(&font_text_14, AU_TEXT3);
    lv_obj_set_style_margin_right(s_cap_bat_txt, SX(10), LV_PART_MAIN);
    s_wx_ic   = auraIcon(s_cap, &font_aura_24, AU_TEXT2, AU_IC_CLOUD);
    s_wx_temp = captionLabel(&font_text_16, AU_TEXT2);
    s_cap_icon = auraIcon(s_cap, &font_aura_24, AU_TEXT2, AU_IC_QUEUE);
    lv_obj_add_flag(s_cap_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(s_cap_icon, SMIN(12));
    lv_obj_add_event_cb(s_cap_icon, onCaption, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* all[] = { s_cap_head, s_cap_title, s_cap_artist, s_clk_time, s_clk_ampm, s_clk_date,
                        s_cap_bat_ic, s_cap_bat_txt, s_wx_ic, s_wx_temp };
    for (lv_obj_t* o : all) lv_obj_set_hidden(o, true);
}

static void buildTopRow(void) {
    // Room pill: dot, name, chevron.
    s_pill = auraTap(panel_right, AP_CX, AP_TOP_Y, AP_PILL_W, AP_TOP_H, AU_FILL_SURFACE, 999, onRooms, nullptr);
    lv_obj_set_flex_flow(s_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_pill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(s_pill, SX(18), LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_pill, SX(14), LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_pill, SX(10), LV_PART_MAIN);
    s_pill_dot = auraBox(s_pill, -1, -1, -1, -1, AU_FILL_NONE, 999);
    lv_obj_set_size(s_pill_dot, SMIN(8), SMIN(8));
    lv_obj_add_style(s_pill_dot, &s_st_dim_dot, LV_PART_MAIN);
    lbl_device_name = auraLabel(s_pill, &font_text_16, AU_TEXT, "", 0);
    lv_obj_set_flex_grow(lbl_device_name, 1);
    lv_obj_set_height(lbl_device_name, lv_font_get_line_height(&font_text_16));
    lv_label_set_long_mode(lbl_device_name, LV_LABEL_LONG_DOT);
    auraIcon(s_pill, &font_aura_16, AU_TEXT3, AU_IC_CHEV_D);

    s_btn_lib  = auraIconBtn(panel_right, AP_LIB_X, AP_TOP_Y, AP_TOP_H, AU_FILL_SURFACE, &font_aura_24,
                             AU_TEXT2, AU_IC_LIBRARY, onLibrary, nullptr);
    s_btn_gear = auraIconBtn(panel_right, AP_GEAR_X, AP_TOP_Y, AP_TOP_H, AU_FILL_SURFACE, &font_aura_24,
                             AU_TEXT2, AU_IC_GEAR, onSettings, nullptr);
    // The gear sits in the corner, where GT911 reports land a little outside
    // the glyph (#203); the extra area off-screen costs nothing.
    lv_obj_set_ext_click_area(s_btn_gear, SMIN(8));

    // Wi-Fi lost / speaker not answering: replaces the whole row.
    s_banner = auraTap(panel_right, AP_CX, AP_TOP_Y, AP_CW, AP_TOP_H, AU_FILL_NONE, 999, onBanner, nullptr);
    lv_obj_add_style(s_banner, &s_st_warn_fill, LV_PART_MAIN);
    lv_obj_set_flex_flow(s_banner, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_banner, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(s_banner, SX(16), LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_banner, SX(10), LV_PART_MAIN);
    s_banner_ic = auraIcon(s_banner, &font_aura_24, AU_TEXT, AU_IC_WIFI_OFF);
    fixedInk(s_banner_ic, &s_st_warn_text);
    s_banner_txt = auraLabel(s_banner, &font_text_16, AU_TEXT, tr("Wi-Fi lost. Reconnecting..."), 0);
    fixedInk(s_banner_txt, &s_st_warn_text);
    lv_obj_set_hidden(s_banner, true);
}

static void buildTrack(void) {
    lbl_title  = auraLabel(panel_right, &font_text_32, AU_TEXT, "", AP_CW);
    lbl_artist = auraLabel(panel_right, &font_text_20, AU_ACCENT, "", AP_CW);
    lbl_album  = auraLabel(panel_right, &font_text_16, AU_TEXT3, "", AP_CW);
    // One definition of the geometry: themeRestoreTrackLabels() lands here too.
    s_title_measured = "\x01";
    auraRestoreTrackLabels();
}

static void buildProgress(void) {
    slider_progress = auraSlider(panel_right, AP_CX, AP_PROG_Y, AP_CW, 6, 14, AU_FILL_ACCENT);
    lv_slider_set_range(slider_progress, 0, PROGRESS_SLIDER_MAX);   // NOT the kit's 0..100 (G5)
    lv_obj_add_event_cb(slider_progress, ev_progress, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(slider_progress, onSliderLost, LV_EVENT_ALL, nullptr);

    // CLIP, not DOT: a clock value that ellipsises reads as a glitch.
    lbl_time = auraLabel(panel_right, &font_text_14, AU_TEXT2, "0:00", AP_TIME_W);
    lv_label_set_long_mode(lbl_time, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(lbl_time, SX(AP_CX), rowY(AP_TIME_Y, AP_TIME_LH, &font_text_14));
    lbl_time_remaining = auraLabel(panel_right, &font_text_14, AU_TEXT3, "-0:00", AP_TIME_W);
    lv_label_set_long_mode(lbl_time_remaining, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(lbl_time_remaining, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_pos(lbl_time_remaining, SX(AP_REM_X), rowY(AP_TIME_Y, AP_TIME_LH, &font_text_14));

    // Streams have no length: a LIVE marker in the bar's place.
    s_live_rule = auraHair(panel_right, AP_CX, AP_PROG_Y, AP_CW);
    s_live = auraBox(panel_right, AP_CX, AP_LIVE_Y, AP_LIVE_W, AP_LIVE_H, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(s_live, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_live, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_live, SX(8), LV_PART_MAIN);
    lv_obj_t* dot = auraBox(s_live, -1, -1, -1, -1, AU_FILL_ACCENT, 999);
    lv_obj_set_size(dot, SMIN(8), SMIN(8));
    lv_obj_t* live = auraLabel(s_live, &font_text_14, AU_ACCENT, "LIVE", 0);
    lv_obj_set_style_text_letter_space(live, 2, LV_PART_MAIN);
    s_live_src = auraLabel(panel_right, &font_text_14, AU_TEXT3, "", AP_SRC_W);
    lv_obj_set_style_text_align(s_live_src, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_pos(s_live_src, SX(AP_SRC_X), rowY(AP_SRC_Y, AP_TIME_LH, &font_text_14));
    lv_obj_set_hidden(s_live_rule, true);
    lv_obj_set_hidden(s_live, true);
    lv_obj_set_hidden(s_live_src, true);
}

static lv_obj_t* idlePill(int y, AuraFill fill, const char* glyph, AuraInk gk, const char* txt, AuraInk tk,
                          lv_event_cb_t cb) {
    lv_obj_t* b = auraTap(panel_right, AP_CX, y, AP_CW, AP_IDLE_H, fill, 999, cb, nullptr);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b, SX(12), LV_PART_MAIN);
    auraIcon(b, &font_aura_24, gk, glyph);
    auraLabel(b, &font_text_16, tk, txt, 0);
    lv_obj_set_hidden(b, true);
    return b;
}

static void buildTransport(void) {
    s_prev = auraIconBtn(panel_right, AP_PREV_X, AP_SKIP_Y, AP_SKIP_D, AU_FILL_NONE, &font_aura_40, AU_TEXT,
                         AU_IC_PREV, onPrev, nullptr);
    s_play = auraIconBtn(panel_right, AP_PLAY_X, AP_PLAY_Y, AP_PLAY_D, AU_FILL_ACCENT, &font_aura_40,
                         AU_ON_ACCENT, AU_IC_PLAY, onPlay, nullptr);
    s_next = auraIconBtn(panel_right, AP_NEXT_X, AP_SKIP_Y, AP_SKIP_D, AU_FILL_NONE, &font_aura_40, AU_TEXT,
                         AU_IC_NEXT, onNext, nullptr);

    // Nothing playing: one clear way forward instead of a dead transport.
    s_idle_lib = idlePill(AP_IDLE1_Y, AU_FILL_ACCENT, AU_IC_LIBRARY, AU_ON_ACCENT, tr("Open library"), AU_ON_ACCENT,
                          onLibrary);
    s_idle_fav = idlePill(AP_IDLE2_Y, AU_FILL_SURFACE, AU_IC_STAR, AU_TEXT2, tr("Favorites"), AU_TEXT, onFavorites);

    // Pinned favourites: an empty holder here, tiles built by syncPins().
    // Not clickable itself, so a tap between tiles reaches nothing.
    s_pins = auraBox(panel_right, AP_CX, AP_PIN_Y, AP_CW, 3 * AP_PIN_H + 2 * AP_PIN_GAP, AU_FILL_NONE, 0);
    lv_obj_set_hidden(s_pins, true);
}

// A pinned tile. The lookup and the play block this thread for a few seconds,
// as a Library tap does, so the tile and the line above it say so first.
static void onPin(lv_event_t* e) {
    if (wakeTap()) return;
    // A pin was removed since these tiles were built (auraPinPlay() unpins one
    // that is gone): the indexes are stale until the next sync rebuilds them.
    if (s_pins_gen != auraPinsGen()) return;
    lv_obj_t* t = (lv_obj_t*)lv_event_get_current_target(e);
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    auraSetFill(t, AU_FILL_RAISED);
    auraSetInk(lv_obj_get_child(t, 0), AU_ACCENT);
    s_notice = tr("Starting playback");
    s_notice_ms = millis();
    setText(lbl_album, s_notice);
    vis(lbl_album, true);
    lv_refr_now(NULL);

    const char* msg = auraPinPlay(i);

    if (lv_obj_is_valid(t)) {
        auraSetFill(t, AU_FILL_SURFACE);
        auraSetInk(lv_obj_get_child(t, 0), AU_TEXT);
    }
    // Started: "Starting playback" stays until the track shows. The next
    // sync writes the line; nothing is rebuilt under this handler.
    if (msg) s_notice = msg;
    s_notice_ms = millis();
    setText(lbl_album, s_notice);
}

// Rebuilds the tiles when the pinned list changed. True when there are any.
// Everything comes from memory: no request.
static bool syncPins(void) {
    const uint32_t gen = auraPinsGen();
    if (gen != s_pins_gen) {
        s_pins_gen = gen;
        lv_obj_clean(s_pins);
        const int n = auraPinCount();
        for (int i = 0; i < n; i++) {
            const int w = (i == n - 1 && (n % 2)) ? AP_CW : AP_PIN_W;
            const int x = (i % 2) * (AP_PIN_W + AP_PIN_GAP);
            const int y = (i / 2) * (AP_PIN_H + AP_PIN_GAP);
            lv_obj_t* t = auraTap(s_pins, x, y, w, AP_PIN_H, AU_FILL_SURFACE, 999, onPin, (void*)(intptr_t)i);
            lv_obj_t* l = auraLabel(t, &font_text_16, AU_TEXT, auraPinName(i), w - 28);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
            lv_obj_center(l);
        }
    }
    return auraPinCount() > 0;
}

// The idle player's third line: a pin's result for a few seconds, else the prompt.
static const char* idleLine(void) {
    if (s_notice && millis() - s_notice_ms < AP_NOTICE_MS) return s_notice;
    s_notice = nullptr;
    return tr("Pick something to start");
}

static void buildVolume(void) {
    s_mute = auraIconBtn(panel_right, AP_MUTE_X, AP_VOL_Y, AP_MUTE_D, AU_FILL_NONE, &font_aura_24, AU_TEXT2,
                         AU_IC_VOL, onMute, nullptr);
    slider_vol = auraSlider(panel_right, AP_VSL_X, AP_VSL_Y, AP_VSL_W, AP_VSL_H, AP_VSL_KNOB, AU_FILL_TEXT2);
    lv_slider_set_range(slider_vol, 0, 100);
    lv_obj_set_style_anim_duration(slider_vol, VOL_GLIDE_MS, LV_PART_MAIN);   // remote changes glide
    lv_obj_add_event_cb(slider_vol, ev_vol_slider, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(slider_vol, onSliderLost, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(slider_vol, onVolValue, LV_EVENT_VALUE_CHANGED, nullptr);

    s_vol_num = auraLabel(panel_right, &font_text_20, AU_TEXT, "", AP_VNUM_W);
    lv_label_set_long_mode(s_vol_num, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_vol_num, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_pos(s_vol_num, SX(AP_VNUM_X), rowY(AP_VNUM_Y, AP_VNUM_LH, &font_text_20));
    SonosDevice* d = sonos.getCurrentDevice();
    if (d) lv_slider_set_value(slider_vol, d->volume, LV_ANIM_OFF);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", (int)lv_slider_get_value(slider_vol));
    lv_label_set_text(s_vol_num, buf);
}

static void buildUtility(void) {
    static const char* const glyphs[TG_COUNT] = { AU_IC_SHUFFLE, AU_IC_REPEAT, AU_IC_LYRICS, AU_IC_TIMER };
    static const lv_event_cb_t cbs[TG_COUNT] = { onShuffle, onRepeat, onLyrics, onTimer };
    for (int i = 0; i < TG_COUNT; i++) {
        // Every toggle is the same 48 x 44 cell with its glyph centred, so the
        // pressed square sits exactly round the icon (the timer included).
        const int x = AP_CX + i * AP_UTIL_STEP;
        s_tg[i] = auraTap(panel_right, x, AP_UTIL_Y, AP_UTIL_W, AP_UTIL_H, AU_FILL_NONE, 12, cbs[i], nullptr);
        lv_obj_center(auraIcon(s_tg[i], &font_aura_24, AU_TEXT2, glyphs[i]));
        // The "on" dot under the glyph: 4 px at 22,37 of the 48 x 44 cell.
        s_tg_dot[i] = auraBox(s_tg[i], -1, -1, -1, -1, AU_FILL_ACCENT, 999);
        lv_obj_set_size(s_tg_dot[i], SMIN(4), SMIN(4));
        lv_obj_align(s_tg_dot[i], LV_ALIGN_TOP_MID, 0, SY(37));
        lv_obj_set_hidden(s_tg_dot[i], true);
    }
    // Minutes left, in accent, just left of the timer cell. A sibling, not a
    // child: it is a readout, and must not widen the pressed area.
    s_tg_min = auraLabel(panel_right, &font_text_14, AU_ACCENT, "", 0);
    lv_obj_align_to(s_tg_min, s_tg[TG_TIMER], LV_ALIGN_OUT_LEFT_MID, SX(2), 0);
    lv_obj_set_hidden(s_tg_min, true);
}

static void buildSinks(void) {
    // Created for the contract, never shown (see the header). Parked off-canvas
    // as well as hidden: the mode handlers UNHIDE them on every exit.
    btn_play    = sink(panel_right, MDI_PLAY, &lv_font_mdi_40);   // ui_playing starts false
    btn_prev    = sink(panel_right, "", &font_icon_24);
    btn_next    = sink(panel_right, "", &font_icon_24);
    btn_shuffle = sink(panel_right, MDI_SHUFFLE, &font_icon_24);
    btn_repeat  = sink(panel_right, MDI_REPEAT, &font_icon_24);
    btn_mute    = sink(panel_right, MDI_VOLUME_HIGH, &font_icon_24);  // mdi_24/32 carry VOLUME_OFF (G4)
    btn_queue   = sink(panel_right, "", &font_icon_24);
    img_next_album = lv_image_create(panel_right);
    park(img_next_album);
    lbl_next_header = lv_label_create(panel_right);
    lv_label_set_text(lbl_next_header, tr("NEXT"));
    park(lbl_next_header);
    lbl_next_title = lv_label_create(panel_right);
    lv_label_set_text(lbl_next_title, "");
    park(lbl_next_title);
    lbl_next_artist = lv_label_create(panel_right);
    lv_label_set_text(lbl_next_artist, "");
    park(lbl_next_artist);
}

static void buildEmpty(void) {
    // NoSpeakers: nothing selected (first boot, or the speaker vanished in a
    // scan). Covers the whole player and swallows taps under it.
    s_empty = auraBox(s_scr, 0, 0, 800, 480, AU_FILL_BG, 0);
    lv_obj_add_flag(s_empty, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* gear = auraIconBtn(s_empty, AP_GEAR_X, AP_TOP_Y, AP_TOP_H, AU_FILL_SURFACE, &font_aura_24,
                                 AU_TEXT2, AU_IC_GEAR, onSettings, nullptr);
    lv_obj_set_ext_click_area(gear, SMIN(8));

    lv_obj_t* disc = auraBox(s_empty, -1, -1, -1, -1, AU_FILL_SURFACE, 999);
    lv_obj_set_size(disc, SMIN(NS_DISC_D), SMIN(NS_DISC_D));
    lv_obj_set_pos(disc, SX(NS_DISC_X), SY(NS_DISC_Y));
    s_empty_ic = auraIcon(disc, &font_aura_40, AU_TEXT3, AU_IC_SPEAKER);
    lv_obj_center(s_empty_ic);

    lv_obj_t* head = auraLabel(s_empty, &font_text_24, AU_TEXT, tr("No speakers found"), 800);
    lv_obj_set_style_text_align(head, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(head, 0, rowY(NS_HEAD_Y, NS_HEAD_LH, &font_text_24));
    s_empty_head = head;
    s_empty_sub = auraLabel(s_empty, &font_text_16, AU_TEXT2,
                            tr("The panel and your Sonos must be on the same network."), 800);
    lv_obj_set_style_text_align(s_empty_sub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(s_empty_sub, 0, rowY(NS_SUB_Y, NS_SUB_LH, &font_text_16));

    lv_obj_t* scan = auraTap(s_empty, NS_SCAN_X, NS_BTN_Y, NS_BTN_W, NS_BTN_H, AU_FILL_ACCENT, 999, onScan, nullptr);
    lv_obj_set_flex_flow(scan, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(scan, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(scan, SX(8), LV_PART_MAIN);
    s_empty_scan = scan;
    s_empty_scan_ic = auraIcon(scan, &font_aura_24, AU_ON_ACCENT, AU_IC_REFRESH);
    s_empty_scan_txt = auraLabel(scan, &font_text_16, AU_ON_ACCENT, tr("Search again"), 0);

    lv_obj_t* wifi = auraTap(s_empty, NS_WIFI_X, NS_BTN_Y, NS_BTN_W, NS_BTN_H, AU_FILL_RAISED, 999,
                             onWifiSettings, nullptr);
    lv_obj_center(auraLabel(wifi, &font_text_16, AU_TEXT, tr("Wi-Fi settings"), 0));

    lv_obj_t* net = auraBox(s_empty, 0, NS_NET_Y, 800, NS_NET_H, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(net, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(net, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(net, SX(8), LV_PART_MAIN);
    auraIcon(net, &font_aura_24, AU_TEXT3, AU_IC_WIFI);
    s_empty_net = auraLabel(net, &font_text_14, AU_TEXT3, "", 0);

    lv_obj_set_hidden(s_empty, true);
}

// ── Caption ─────────────────────────────────────────────────────────────────
// Battery of the selected speaker, beside whichever caption is up. Hidden for a
// speaker without one (battery.h). Low and current = the bad tone.
static void syncBattery(SonosDevice* d) {
    const battery::View v = batteryViewFor(d);
    const bool warn = battery::warn(v);
    const int key = !v.present ? -1 : ((v.stale || v.level < 0) ? 1000 : v.level) * 2 + (warn ? 1 : 0);
    if (key == s_bat_key) return;
    s_bat_key = key;
    vis(s_cap_bat_ic, v.present);
    vis(s_cap_bat_txt, v.present);
    if (!v.present) return;
    char num[8];
    if (v.stale || v.level < 0) snprintf(num, sizeof(num), "--");
    else                        snprintf(num, sizeof(num), "%d%%", v.level);
    setText(s_cap_bat_txt, num);
    lv_obj_t* both[] = { s_cap_bat_ic, s_cap_bat_txt };
    for (lv_obj_t* o : both) {
        lv_obj_remove_style(o, &s_st_bad_text, LV_PART_MAIN);
        if (warn) lv_obj_add_style(o, &s_st_bad_text, LV_PART_MAIN);
    }
}

// The Next caption's title and "· artist" share what the row leaves, shrinking
// like the board's CSS (flex-shrink 1 and 2, weighted by width): LVGL flex has
// no shrink, so the widths are worked out here.
static void fitNext(void) {
    const lv_font_t* f = &font_text_14;
    const int32_t gap = SX(6);
    int32_t used = SX(12);                                    // pad left + right
    int n = 0;
    lv_obj_t* fixed[] = { s_cap_head, s_cap_bat_ic, s_cap_bat_txt, s_cap_icon };
    for (lv_obj_t* o : fixed) {
        if (!o || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
        used += textW(lv_label_get_text(o), lv_obj_get_style_text_font(o, LV_PART_MAIN),
                      lv_obj_get_style_text_letter_space(o, LV_PART_MAIN));
        n++;
    }
    used += SX(4);                                            // after the head
    if (!lv_obj_has_flag(s_cap_bat_txt, LV_OBJ_FLAG_HIDDEN)) used += SX(10);
    const bool art = !lv_obj_has_flag(s_cap_artist, LV_OBJ_FLAG_HIDDEN);
    n += 2 + (art ? 1 : 0);                                   // title, spacer, artist
    used += gap * (n - 1);
    const int32_t avail = SX(AP_CAP_W) - used;
    int32_t tw = textW(lv_label_get_text(s_cap_title), f, 0) + 1;
    int32_t aw = art ? textW(lv_label_get_text(s_cap_artist), f, 0) + 1 : 0;
    if (tw + aw > avail && avail > 0) {
        const int32_t over = tw + aw - avail;
        const int32_t wt = tw + 2 * aw;
        const int32_t cut_t = wt ? (int32_t)((int64_t)over * tw / wt) : over;
        tw -= cut_t;
        aw -= over - cut_t;
    }
    lv_obj_set_width(s_cap_title, tw > 0 ? tw : 1);
    if (art) lv_obj_set_width(s_cap_artist, aw > 0 ? aw : 1);
}

struct Snap {
    String track, artist, album, room, repeat, station, next_title, next_artist;
    bool has_next;
};

// The track after this one, from the queue window - the same search as
// updateNextTrackUI(). Called with deviceMutex held.
static void findNext(SonosDevice* d, Snap& s) {
    s.has_next = false;
    if (d->queueSize <= 0 || d->currentTrackNumber <= 0) return;
    int idx = -1;
    for (int i = 0; i < d->queueSize; i++)
        if (d->queue[i].trackNumber == d->currentTrackNumber + 1) { idx = i; break; }
    if (idx < 0 && (d->repeatMode == "ALL" || d->repeatMode == "ONE"))
        for (int i = 0; i < d->queueSize; i++)
            if (d->queue[i].trackNumber == 1) { idx = i; break; }
    if (idx >= 0 && d->queue[idx].title.length() > 0) {
        s.next_title  = d->queue[idx].title;
        s.next_artist = d->queue[idx].artist;
        s.has_next = true;
    }
}

static void syncCaption(SonosDevice* d, int mode, const Snap& s) {
    struct tm t;
    const bool have_time = aura_player_clock && auraNow(&t);
    const int kind = have_time ? 100 : mode;

    if (kind != s_cap_kind) {
        s_cap_kind = kind;
        s_cap_key = "\x01";
        s_clk_key = -1;
        s_wx_key = -1;
        const bool clk = (kind == 100);
        vis(s_cap_head, !clk);
        vis(s_cap_title, !clk);
        vis(s_cap_artist, false);
        vis(s_clk_time, clk);
        vis(s_clk_ampm, false);
        vis(s_clk_date, clk);
        vis(s_wx_ic, false);
        vis(s_wx_temp, false);
        lv_obj_set_style_pad_column(s_cap, SX(clk ? 10 : 6), LV_PART_MAIN);
        const bool src = (kind == AP_TV || kind == AP_LINEIN);
        vis(s_cap_icon, !src);
        setText(s_cap_icon, kind == AP_RADIO ? AU_IC_RADIO : AU_IC_QUEUE);
        clickable(s_cap, !src && !clk);
        clickable(s_cap_icon, !src);
    }

    if (kind == 100) {
        // The clock caption keeps the queue icon (the only way to the queue
        // while the time is up); it follows the source like the Next row does.
        const bool msrc = (mode == AP_TV || mode == AP_LINEIN);
        vis(s_cap_icon, !msrc);
        clickable(s_cap_icon, !msrc);
        setText(s_cap_icon, mode == AP_RADIO ? AU_IC_RADIO : AU_IC_QUEUE);
        // Repaint on the minute (and on a 12/24 h switch), not every tick.
        const int key = (t.tm_yday * 1440 + t.tm_hour * 60 + t.tm_min) * 2 + (clock_12h ? 1 : 0);
        if (key != s_clk_key) {
            s_clk_key = key;
            char hhmm[8], ampm[4], date[40];
            auraTimeText(&t, hhmm, sizeof(hhmm), ampm, sizeof(ampm));
            auraDateText(&t, date, sizeof(date));
            setText(s_clk_time, hhmm);
            setText(s_clk_ampm, ampm);
            vis(s_clk_ampm, ampm[0] != 0);
            setText(s_clk_date, date);
            // Keeps a forecast coming without the screensaver; rate limited
            // inside, LVGL thread only. Once a minute from here.
            clockRequestWeatherRefresh();
        }
        const bool wx = auraWeatherValid();
        const bool night = auraIsNightHour(t.tm_hour);
        const int wkey = wx ? ((clock_wx_wmo * 2 + (night ? 1 : 0)) * 1000 + (clock_wx_temp + 300)) : -1;
        if (wkey != s_wx_key) {
            s_wx_key = wkey;
            vis(s_wx_ic, wx);
            vis(s_wx_temp, wx);
            if (wx) {
                setText(s_wx_ic, auraWxGlyph(clock_wx_wmo, night));
                char tbuf[12];
                snprintf(tbuf, sizeof(tbuf), "%d°", clock_wx_temp);
                setText(s_wx_temp, tbuf);
            }
        }
        syncBattery(d);
        return;
    }

    // Text captions. Built into one key so the widths are refitted only when
    // something in the row actually changed.
    const char* head = tr("NEXT");
    String title, artist;
    switch (mode) {
        case AP_RADIO:  head = "RADIO";  title = s.station.length() ? s.station : String(lv_label_get_text(lbl_title)); break;
        case AP_TV:     head = tr("SOURCE"); title = tr("TV Audio"); break;
        case AP_LINEIN: head = tr("SOURCE"); title = tr("Line In"); break;
        case AP_IDLE:   head = tr("QUEUE");  title = tr("Empty"); break;
        default:
            if (s.has_next) { title = s.next_title; artist = s.next_artist; }
            else            { head = tr("QUEUE"); title = tr("Nothing up next"); }
            break;
    }
    const int bat_before = s_bat_key;
    syncBattery(d);
    String key = String(head) + "\x02" + title + "\x02" + artist;
    if (key == s_cap_key && bat_before == s_bat_key) return;
    s_cap_key = key;
    setText(s_cap_head, head);
    setText(s_cap_title, title.c_str());
    vis(s_cap_artist, artist.length() > 0);
    if (artist.length()) setText(s_cap_artist, (String("· ") + artist).c_str());
    fitNext();
}

// ── Sync ────────────────────────────────────────────────────────────────────
bool auraPlayerBuilt(void) {
    return s_scr != nullptr && scr_main == s_scr;
}

// The NoSpeakers layer follows Wi-Fi. `appeared` = it has just come up; false =
// one more sync while it shows, which costs the cached link state and a compare
// and writes only when Wi-Fi came or went. With Wi-Fi up it says what it always
// has; without, it names that and the main pill leads to the Wi-Fi list
// (onScan).
static void emptyFollowWifi(bool appeared) {
    const bool up = (WiFi.status() == WL_CONNECTED);
    int say = NS_SAY_SPEAKERS;
    if (!up) {
        // Saved or not is an NVS read, so once per change rather than per
        // sync: a network is only ever saved while Wi-Fi is up, so it cannot
        // flip under a layer that already says Wi-Fi is down.
        if (!appeared && s_empty_say > NS_SAY_SPEAKERS) say = s_empty_say;
        else say = wifiPrefs.getString(NVS_KEY_SSID, "").length() ? NS_SAY_WIFI_DOWN : NS_SAY_WIFI_NEW;
    }
    const int was = s_empty_say;
    if (say == was && !appeared) return;
    s_empty_say = (int8_t)say;

    // Which network the panel is on, read once per appearance and when Wi-Fi
    // comes or goes (WiFi.SSID() is not free).
    if (up) {
        String line = WiFi.SSID() + " · " + WiFi.localIP().toString();
        setText(s_empty_net, line.c_str());
    } else {
        setText(s_empty_net, tr("Wi-Fi not connected"));
    }

    if (say == was) return;
    // Wi-Fi up on a layer that never said otherwise: it reads as built, and
    // the line under the heading keeps whatever the last search left there.
    if (say == NS_SAY_SPEAKERS && was < 0) return;
    const bool wifi = (say != NS_SAY_SPEAKERS);
    setText(s_empty_ic, wifi ? AU_IC_WIFI_OFF : AU_IC_SPEAKER);
    setText(s_empty_scan_ic, wifi ? AU_IC_WIFI : AU_IC_REFRESH);
    if (say == NS_SAY_WIFI_NEW) {
        setText(s_empty_head, tr("Wi-Fi is not set up"));
        setText(s_empty_sub, tr("Connect the panel to the same Wi-Fi as your Sonos speakers."));
        setText(s_empty_scan_txt, tr("Set up Wi-Fi"));
    } else if (say == NS_SAY_WIFI_DOWN) {
        setText(s_empty_head, tr("Wi-Fi is not connected"));
        setText(s_empty_sub, tr("Trying to reconnect. If your network changed, choose it again."));
        setText(s_empty_scan_txt, tr("Choose Wi-Fi"));
    } else {
        setText(s_empty_head, tr("No speakers found"));
        setText(s_empty_sub, tr("The panel and your Sonos must be on the same network."));
        setText(s_empty_scan_txt, tr("Search again"));
    }
}

static void showEmpty(bool show) {
    if (show == !lv_obj_has_flag(s_empty, LV_OBJ_FLAG_HIDDEN)) {
        if (show) emptyFollowWifi(false);   // already up: only Wi-Fi coming or going changes it
        return;
    }
    vis(s_empty, show);
    if (!show) return;
    emptyFollowWifi(true);
}

static void paintToggle(int i, AuraInk k, bool dot, bool tap) {
    ink(lv_obj_get_child(s_tg[i], 0), INK_TG0 + i, k);
    vis(s_tg_dot[i], dot);
    clickable(s_tg[i], tap);
}

void auraPlayerSync(void) {
    if (!auraPlayerBuilt()) return;
    SonosDevice* d = sonos.getCurrentDevice();
    // Before sonos.begin() there is no device and no mutex (G7).
    if (!d || !sonos.getDeviceMutex()) {
        showEmpty(true);
        if (s_art_shown != 0) { s_art_shown = 0; auraOnCoverColour(AURA_HEX_NEUTRAL); }
        s_mode = AP_NODEV;
        return;
    }
    showEmpty(false);

    // Strings only under deviceMutex, copied out, LVGL afterwards (rule 6).
    Snap s;
    if (!xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(30))) return;   // retried next call
    s.track   = d->displayTrack;   // shown only; empty exactly when currentTrack is
    s.artist  = d->currentArtist;
    s.album   = d->currentAlbum;
    s.room    = d->roomName;
    s.repeat  = d->repeatMode;
    s.station = d->radioStationName;
    findNext(d, s);
    xSemaphoreGive(sonos.getDeviceMutex());

    const bool wifi_down = (WiFi.status() != WL_CONNECTED);
    const bool offline = wifi_down || !d->connected;
    const int mode = d->isLineIn ? AP_LINEIN : d->isTvAudio ? AP_TV : d->isRadioStation ? AP_RADIO
                   : s.track.length() == 0 ? AP_IDLE : AP_MUSIC;
    snprintf(s_repeat, sizeof(s_repeat), "%s", s.repeat.length() ? s.repeat.c_str() : "NONE");

    // ── Layout for the mode (only when it changes) ──────────────────────────
    const bool mode_changed = (mode != s_mode || (int8_t)offline != s_offline || (int8_t)wifi_down != s_wifi_down);
    s_mode = mode;
    s_offline = offline;
    s_wifi_down = wifi_down;
    if (mode_changed) {
        vis(s_pill, !offline);
        vis(s_btn_lib, !offline);
        vis(s_btn_gear, !offline);
        vis(s_banner, offline);
        setText(s_banner_ic, wifi_down ? AU_IC_WIFI_OFF : AU_IC_SPEAKER);
        setText(s_banner_txt, wifi_down ? tr("Wi-Fi lost. Reconnecting...") : tr("Speaker not answering. Retrying..."));
        auraRestoreTrackLabels();
    }

    const bool music  = (mode == AP_MUSIC);
    const bool stream = (mode == AP_RADIO || mode == AP_TV || mode == AP_LINEIN);
    const bool idle   = (mode == AP_IDLE);

    // Shared globals the handlers hide and unhide: re-asserted every call.
    vis(slider_progress, music);
    vis(lbl_time, music);
    vis(lbl_time_remaining, music);
    vis(s_live_rule, stream);
    vis(s_live, stream);
    vis(s_live_src, stream);
    setText(s_live_src, mode == AP_RADIO ? tr("Internet radio") : tr("No track information"));

    // Transport: live for music and radio (radio cannot skip), dimmed disc for
    // TV / line-in / offline, replaced by the two pills when nothing plays.
    const bool idle_pills = idle && !offline;
    // Pinned favourites take the pills' place when there are any. Looked at
    // only while idle; read from memory, no request.
    const bool pins = idle_pills && syncPins();
    vis(s_idle_lib, idle_pills && !pins);
    vis(s_idle_fav, idle_pills && !pins);
    vis(s_pins, pins);
    vis(s_prev, !idle_pills);
    vis(s_play, !idle_pills);
    vis(s_next, !idle_pills);
    const bool play_ok = !offline && (music || mode == AP_RADIO);
    const bool skip_ok = !offline && music;
    if (s_ink[FILL_PLAY] != (int8_t)play_ok) {               // the disc fill follows play_ok
        s_ink[FILL_PLAY] = (int8_t)play_ok;
        auraSetFill(s_play, play_ok ? AU_FILL_ACCENT : AU_FILL_SURFACE);
    }
    lv_obj_t* play_g = lv_obj_get_child(s_play, 0);
    ink(play_g, INK_PLAY, play_ok ? AU_ON_ACCENT : AU_LINE);
    setText(play_g, (play_ok && d->isPlaying) ? AU_IC_PAUSE : AU_IC_PLAY);
    ink(lv_obj_get_child(s_prev, 0), INK_PREV, skip_ok ? AU_TEXT : AU_LINE);
    ink(lv_obj_get_child(s_next, 0), INK_NEXT, skip_ok ? AU_TEXT : AU_LINE);
    clickable(s_play, play_ok);
    clickable(s_prev, skip_ok);
    clickable(s_next, skip_ok);

    // ── Track text ──────────────────────────────────────────────────────────
    // The radio handler owns title/artist on a station (it filters stream junk);
    // everything else is written here, after updateUI(), so the board's copy wins.
    switch (mode) {
        case AP_MUSIC:
            setText(lbl_title, s.track.c_str());
            setText(lbl_artist, s.artist.c_str());
            setText(lbl_album, s.album.c_str());
            break;
        case AP_IDLE:
            setText(lbl_title, offline ? tr("Not connected") : tr("Nothing playing"));
            setText(lbl_artist, s.room.c_str());
            setText(lbl_album, offline ? "" : idleLine());
            break;
        case AP_TV:
            setText(lbl_title, tr("TV Audio"));
            setText(lbl_artist, s.room.c_str());
            setText(lbl_album, tr("Playing from the TV input"));
            break;
        case AP_LINEIN:
            setText(lbl_title, tr("Line In"));
            setText(lbl_artist, s.room.c_str());
            setText(lbl_album, tr("Playing from the Line-In input"));
            break;
        default:   // radio
            setText(lbl_album, s.album.c_str());
            break;
    }
    vis(lbl_title, true);
    vis(lbl_artist, true);
    vis(lbl_album, lv_label_get_text(lbl_album)[0] != 0);
    layoutTitle(false);
    longMode(lbl_artist, mode == AP_RADIO ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    longMode(lbl_album, LV_LABEL_LONG_DOT);

    // ── Room pill ───────────────────────────────────────────────────────────
    char room[96];
    if (d->groupMemberCount > 1) snprintf(room, sizeof(room), "%s + %d", s.room.c_str(), d->groupMemberCount - 1);
    else                         snprintf(room, sizeof(room), "%s", s.room.c_str());
    setText(lbl_device_name, room);
    const bool live = d->isPlaying && !offline && !idle;
    if (s_ink[FILL_PILL_DOT] != (int8_t)live) {
        s_ink[FILL_PILL_DOT] = (int8_t)live;
        auraSetFill(s_pill_dot, live ? AU_FILL_ACCENT : AU_FILL_NONE);
        if (live) lv_obj_remove_style(s_pill_dot, &s_st_dim_dot, LV_PART_MAIN);
        else      lv_obj_add_style(s_pill_dot, &s_st_dim_dot, LV_PART_MAIN);
    }

    // ── Volume ──────────────────────────────────────────────────────────────
    lv_obj_t* mute_g = lv_obj_get_child(s_mute, 0);
    setText(mute_g, d->isMuted ? AU_IC_MUTE : AU_IC_VOL);

    // ── Utility toggles ─────────────────────────────────────────────────────
    const bool modes_ok = !offline && music;
    if (!modes_ok) {
        paintToggle(TG_SHUFFLE, AU_LINE, false, false);
        paintToggle(TG_REPEAT, AU_LINE, false, false);
        paintToggle(TG_LYRICS, AU_LINE, false, false);
        setText(lv_obj_get_child(s_tg[TG_REPEAT], 0), AU_IC_REPEAT);
    } else {
        paintToggle(TG_SHUFFLE, d->shuffleMode ? AU_ACCENT : AU_TEXT2, d->shuffleMode, true);
        const bool rep_on = strcmp(s_repeat, "NONE") != 0;
        paintToggle(TG_REPEAT, rep_on ? AU_ACCENT : AU_TEXT2, rep_on, true);
        setText(lv_obj_get_child(s_tg[TG_REPEAT], 0), !strcmp(s_repeat, "ONE") ? AU_IC_REPEAT1 : AU_IC_REPEAT);
        // Dot = the overlay is on; glyph = what THIS track has: accent with
        // synced lyrics, text2 while fetching, line when it has none.
        const bool have = lyrics_enabled && lyrics_ready && lyric_count > 0;
        AuraInk k = AU_TEXT2;
        if (lyrics_enabled) k = have ? AU_ACCENT : (lyrics_fetching ? AU_TEXT2 : AU_LINE);
        paintToggle(TG_LYRICS, k, lyrics_enabled, true);
    }
    auraLyricsAllow(lyrics_enabled && modes_ok);

    // Sleep timer: minutes left in accent beside the glyph while one runs.
    const int left = sonos.sleepTimerRemaining();
    const bool armed = left > 0;
    paintToggle(TG_TIMER, armed ? AU_ACCENT : AU_TEXT2, false, true);
    vis(s_tg_min, armed);
    if (armed) {
        char mins[8];
        snprintf(mins, sizeof(mins), "%d", sleep_timer::minutesLeft(left));
        setText(s_tg_min, mins);
        lv_obj_align_to(s_tg_min, s_tg[TG_TIMER], LV_ALIGN_OUT_LEFT_MID, SX(2), 0);
    }

    // ── Caption ─────────────────────────────────────────────────────────────
    syncCaption(d, mode, s);

    // ── Palette: neutral whenever no cover is on screen ─────────────────────
    // The art task publishes a colour only with a new cover; nothing says "the
    // cover went away", so the transition is detected here (G3).
    const bool art = !lv_obj_has_flag(img_album, LV_OBJ_FLAG_HIDDEN) &&
                     lv_image_get_src(img_album) != nullptr && art_dsc.data != nullptr;
    if ((int8_t)art != s_art_shown) {
        s_art_shown = art;
        auraOnCoverColour(art ? (uint32_t)aura_cover_rgb : (uint32_t)AURA_HEX_NEUTRAL);
    }
}

// The full sync once a second (the lyrics reel keeps its own 40 ms clock in
// aura_lyrics.cpp). Only while this player is the active screen, which
// also keeps it quiet during setup()'s bootPump (G7: no device, no mutex yet).
static void tickCb(lv_timer_t*) {
    if (!auraPlayerBuilt() || lv_screen_active() != s_scr) return;
    if (++s_tick >= 5) {
        s_tick = 0;
        auraPlayerSync();
    }
}

// ── Builder ─────────────────────────────────────────────────────────────────
void buildAuraPlayer(void) {
    auraInit();
    initStyles();

    s_mode = -1;
    s_offline = -1;
    s_wifi_down = -1;
    s_art_shown = -1;
    memset(s_ink, -1, sizeof(s_ink));
    s_title_big = -1;
    s_title_measured = "";
    s_cap_kind = -1;
    s_cap_key = "";
    s_clk_key = -1;
    s_wx_key = -1;
    s_bat_key = -2;
    s_tick = 0;
    s_empty_say = -1;
    s_pins_gen = 0xFFFFFFFFu;
    s_notice = nullptr;

    s_scr = auraScreen();
    scr_main = s_scr;
    lv_obj_add_event_cb(s_scr, onScreenDelete, LV_EVENT_DELETE, nullptr);
    lv_obj_add_event_cb(s_scr, onScreenLoad, LV_EVENT_SCREEN_LOAD_START, nullptr);
    // Swipe on the cover to skip. Gated on this file's own transport, not the
    // parked btn_prev / btn_next sinks, which the mode handlers unhide.
    static CoverSwipeButtons swipe = { &s_prev, &s_next };
    coverSwipeAttach(s_scr, &swipe);

    // Created for the contract (shared code hides/unhides it); never given a
    // source: nothing generates a blurred backdrop any more.
    img_blur_bg = lv_image_create(s_scr);
    park(img_blur_bg);

    buildArt();

    // Full-screen transparent layer for everything outside the cover. Not
    // clickable itself, so taps fall through to its children only.
    panel_right = auraBox(s_scr, 0, 0, 800, 480, AU_FILL_NONE, 0);

    buildCaption();
    buildTopRow();
    buildTrack();
    buildProgress();
    buildTransport();
    buildVolume();
    buildUtility();
    buildSinks();
    buildEmpty();

    s_timer = lv_timer_create(tickCb, 200, nullptr);
}
