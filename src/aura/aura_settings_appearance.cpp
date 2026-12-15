/**
 * Aura settings - Appearance: player theme, palette source, synced lyrics and
 * the clock on the player. Design: screens/SettingsMore.py appearance().
 *
 * The theme tiles come from the THEMES[] registry (ui_theme.h), so a theme
 * added there appears here; the three known names get the design's previews,
 * anything else a neutral one with the registry's own description.
 */
#include "aura_settings_int.h"
#include "ui_common.h"
#include "ui_theme.h"
#include "lyrics.h"
#include "config.h"
#include <string.h>

// Preview-only colours: miniatures of the other themes, which do not follow the
// Aura palette. Never used for Aura chrome.
#define PREV_HEX_IMM_BG     0x2E2A3B   // Immersive: the cover's colour, darkened
#define PREV_HEX_IMM_ART    0x9D97B8   // ...and lightened for the art square
#define PREV_HEX_WHITE      0xFFFFFF
#define PREV_HEX_AMB_BG     0x17120C
#define PREV_HEX_AMB_ART    0xC8553D
#define PREV_HEX_AMB_TEXT   0xF3E9D8
#define PREV_HEX_AMB_ACCENT 0xE9A23B
#define PREV_HEX_AMB_GROOVE 0x3A2E20

#define TILE_W     160
#define TILE_H     144
#define TILE_STEP  176
#define FRAME_H    96
#define MAX_TILES  6

typedef struct {
    lv_obj_t* outer;   // the frame's edge
    lv_obj_t* inner;   // the preview
    lv_obj_t* check;
} ThemeTile;

static ThemeTile  s_tiles[MAX_TILES];
static uint8_t    s_tile_count = 0;
static lv_obj_t*  s_sw_lyrics = nullptr;
static lv_obj_t*  s_clock_card_row = nullptr;   // the "Clock on the player" row
static lv_obj_t*  s_sw_clock = nullptr;
static lv_obj_t*  s_clock_desc = nullptr;
static bool       s_interlocking = false;

static bool themeIs(uint8_t i, const char* name) { return i < THEME_COUNT && strcmp(THEMES[i].name, name) == 0; }

// ── previews (design prev_aura / prev_immersive / prev_amber) ───────────────
static lv_obj_t* bar(lv_obj_t* p, int x, int y, int w, int h, AuraFill fill) {
    return auraBox(p, x, y, w, h, fill, h / 2 > 0 ? h / 2 : 1);
}

static lv_obj_t* hexBox(lv_obj_t* p, int x, int y, int w, int h, uint32_t hex, int radius, lv_opa_t opa) {
    lv_obj_t* b = auraBox(p, x, y, w, h, AU_FILL_NONE, radius);
    lv_obj_set_style_bg_color(b, lv_color_hex(hex), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, opa, LV_PART_MAIN);
    return b;
}

static void previewAura(lv_obj_t* f) {
    auraSetFill(f, AU_FILL_BG);
    // The cover square takes the live accent: the theme's whole point is that
    // its colour comes from whatever is playing.
    lv_obj_t* cover = auraBox(f, 10, 10, 60, 60, AU_FILL_ACCENT, 4);
    lv_obj_set_style_bg_opa(cover, LV_OPA_60, LV_PART_MAIN);
    bar(f, 10, 78, 44, 4, AU_FILL_LINE);
    bar(f, 82, 14, 62, 6, AU_FILL_TEXT2);
    bar(f, 82, 27, 40, 4, AU_FILL_ACCENT);
    bar(f, 82, 44, 66, 3, AU_FILL_RAISED);
    bar(f, 82, 44, 28, 3, AU_FILL_ACCENT);
    lv_obj_t* disc = auraBox(f, 104, 58, 22, 22, AU_FILL_ACCENT, 999);
    lv_obj_set_size(disc, SMIN(22), SMIN(22));
}

static void previewImmersive(lv_obj_t* f) {
    hexBox(f, 0, 0, TILE_W, FRAME_H, PREV_HEX_IMM_BG, 0, LV_OPA_COVER);
    hexBox(f, 14, 24, 48, 48, PREV_HEX_IMM_ART, 0, LV_OPA_COVER);
    hexBox(f, 74, 28, 70, 6, PREV_HEX_WHITE, 3, LV_OPA_COVER);
    hexBox(f, 74, 41, 46, 4, PREV_HEX_WHITE, 2, LV_OPA_60);
    hexBox(f, 74, 58, 70, 3, PREV_HEX_WHITE, 1, LV_OPA_30);
    hexBox(f, 74, 58, 30, 3, PREV_HEX_WHITE, 1, LV_OPA_COVER);
}

static void previewAmber(lv_obj_t* f) {
    hexBox(f, 0, 0, TILE_W, FRAME_H, PREV_HEX_AMB_BG, 0, LV_OPA_COVER);
    hexBox(f, 12, 12, 52, 52, PREV_HEX_AMB_ART, 0, LV_OPA_COVER);
    hexBox(f, 76, 16, 66, 6, PREV_HEX_AMB_TEXT, 3, LV_OPA_COVER);
    hexBox(f, 76, 29, 42, 4, PREV_HEX_AMB_ACCENT, 2, LV_OPA_COVER);
    hexBox(f, 12, 76, 136, 3, PREV_HEX_AMB_GROOVE, 1, LV_OPA_COVER);
    hexBox(f, 12, 76, 58, 3, PREV_HEX_AMB_ACCENT, 1, LV_OPA_COVER);
    lv_obj_t* d = hexBox(f, 98, 44, 22, 22, PREV_HEX_AMB_ACCENT, 999, LV_OPA_COVER);
    lv_obj_set_size(d, SMIN(22), SMIN(22));
}

static void previewGeneric(lv_obj_t* f) {
    auraSetFill(f, AU_FILL_SURFACE);
    auraBox(f, 12, 12, 52, 52, AU_FILL_RAISED, 4);
    bar(f, 76, 16, 66, 6, AU_FILL_TEXT2);
    bar(f, 76, 29, 42, 4, AU_FILL_LINE);
}

static const char* themeCaption(uint8_t i) {
    if (themeIs(i, "Aura")) return "Colour from the cover";
    if (themeIs(i, "Immersive")) return "The cover fills the room";
    if (themeIs(i, "Amber")) return "Warm and flat";
    return THEMES[i].desc;
}

// The frame's edge is the outer fill showing round the preview: 2 px accent
// when selected, 1 px line otherwise (panel px, like a border).
static void tileSelect(ThemeTile& t, bool on) {
    const int edge = on ? 2 : 1;
    auraSetFill(t.outer, on ? AU_FILL_ACCENT : AU_FILL_LINE);
    lv_obj_set_pos(t.inner, edge, edge);
    lv_obj_set_size(t.inner, SX(TILE_W) - 2 * edge, SY(FRAME_H) - 2 * edge);
    lv_obj_set_style_radius(t.inner, SMIN(12) - edge, LV_PART_MAIN);
    lv_obj_set_hidden(t.check, !on);
}

// ── the clock-on-the-player row follows the theme ───────────────────────────
static void clockRowRefresh(void) {
    if (!s_clock_card_row) return;
    const bool aura = themeIs(active_theme, "Aura");
    const bool amber = themeIs(active_theme, "Amber");
    lv_obj_set_hidden(s_clock_card_row, !(aura || amber));
    if (aura) {
        lv_obj_set_state(s_sw_clock, LV_STATE_CHECKED, aura_player_clock);
        lv_label_set_text(s_clock_desc, "Shows the time under the cover instead of Next-up");
    } else if (amber) {
        lv_obj_set_state(s_sw_clock, LV_STATE_CHECKED, amber_shelf_clock);
        lv_label_set_text(s_clock_desc, "Takes the shelf under the artwork, instead of lyrics");
    }
}

// ── handlers ────────────────────────────────────────────────────────────────
static void tileClick(lv_event_t* e) {
    const uint8_t i = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    if (i == active_theme) return;
    // Rebuilds scr_main. Safe: this runs on the LVGL thread with a settings
    // screen active, never the player being deleted (themeSet checks too).
    themeSet(i);
    for (uint8_t k = 0; k < s_tile_count; k++) tileSelect(s_tiles[k], k == active_theme);
    clockRowRefresh();
}

static void homeChanged(lv_event_t* e) {
    auraSetHomeClock(auraSegGet((lv_obj_t*)lv_event_get_current_target(e)) == 1);
}

static void colourChanged(lv_event_t* e) {
    auraSetColourFromCover(auraSegGet((lv_obj_t*)lv_event_get_current_target(e)) == 0);
}

// Legacy General > "Show synced lyrics", side effects verbatim.
static void lyricsChanged(lv_event_t* e) {
    if (s_interlocking) return;
    lyrics_enabled = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_LYRICS, lyrics_enabled);
    setLyricsVisible(lyrics_enabled && lyrics_ready);
    if (lyrics_enabled && amber_shelf_clock) {
        s_interlocking = true;
        amber_shelf_clock = false;
        wifiPrefs.putBool(NVS_KEY_SHELF_CLOCK, false);
        if (themeIs(active_theme, "Amber")) lv_obj_remove_state(s_sw_clock, LV_STATE_CHECKED);
        s_interlocking = false;
    }
}

static void clockChanged(lv_event_t* e) {
    if (s_interlocking) return;
    const bool on = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    if (themeIs(active_theme, "Aura")) {
        auraSetPlayerClock(on);
        return;
    }
    // Amber: legacy General > "Show a clock on the player", verbatim.
    amber_shelf_clock = on;
    wifiPrefs.putBool(NVS_KEY_SHELF_CLOCK, amber_shelf_clock);
    if (amber_shelf_clock && lyrics_enabled) {
        s_interlocking = true;
        lyrics_enabled = false;
        wifiPrefs.putBool(NVS_KEY_LYRICS, false);
        setLyricsVisible(false);   // tears the overlay down and stops the fetch
        lv_obj_remove_state(s_sw_lyrics, LV_STATE_CHECKED);
        s_interlocking = false;
    }
}

// Another screen may have changed these (the player's LRC chip toggles lyrics).
static void appearanceLoadStart(lv_event_t*) {
    lv_obj_set_state(s_sw_lyrics, LV_STATE_CHECKED, lyrics_enabled);
    for (uint8_t k = 0; k < s_tile_count; k++) tileSelect(s_tiles[k], k == active_theme);
    clockRowRefresh();
}

// ── build ───────────────────────────────────────────────────────────────────
static void buildThemes(lv_obj_t* list) {
    lv_obj_t* card = asCard(list);
    const uint8_t n = THEME_COUNT < MAX_TILES ? THEME_COUNT : MAX_TILES;
    const int rows = (n + 2) / 3;
    lv_obj_t* area = asRow(card, rows * TILE_H + (rows - 1) * 16 + 32);
    s_tile_count = n;
    for (uint8_t i = 0; i < n; i++) {
        const int x = AS_PAD + (i % 3) * TILE_STEP, y = 16 + (i / 3) * (TILE_H + 16);
        lv_obj_t* tile = auraTap(area, x, y, TILE_W, TILE_H, AU_FILL_NONE, 12, tileClick, (void*)(intptr_t)i);
        // Pressed feedback on the frame, not a raised slab behind the caption.
        lv_obj_remove_style(tile, &aura_st_pressed, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_style_opa(tile, LV_OPA_80, (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED);
        ThemeTile& t = s_tiles[i];
        t.inner = asEdgedBox(tile, 0, 0, TILE_W, FRAME_H, 12, 1, AU_FILL_LINE, AU_FILL_BG, &t.outer);
        lv_obj_set_style_clip_corner(t.inner, true, LV_PART_MAIN);
        if (themeIs(i, "Aura")) previewAura(t.inner);
        else if (themeIs(i, "Immersive")) previewImmersive(t.inner);
        else if (themeIs(i, "Amber")) previewAmber(t.inner);
        else previewGeneric(t.inner);

        lv_obj_t* name = auraBox(tile, 2, 104, 156, 20, AU_FILL_NONE, 0);
        lv_obj_set_flex_flow(name, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(name, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(name, SX(6), LV_PART_MAIN);
        auraLabel(name, &font_text_16, AU_TEXT, THEMES[i].name, 0);
        t.check = auraIcon(name, &font_aura_16, AU_ACCENT, AU_IC_CHECK);
        lv_obj_t* cap = auraLabel(tile, &font_text_12, AU_TEXT3, themeCaption(i), 156);
        asPos(cap, 2, 126);
        tileSelect(t, i == active_theme);
    }
}

void asBuildAppearance(void) {
    lv_obj_t* scr = asScreen(AURA_SET_APPEARANCE, "Appearance", false, nullptr);
    lv_obj_t* list = asList(scr);

    buildThemes(list);

    // Home screen: the player, or the clock with the player in it (the face
    // chosen in Clock > Face). Under the segments, what Clock means.
    lv_obj_t* home = asCard(list);
    asSegRow(home, "Home screen", "Player\nClock with player", aura_home_clock ? 1 : 0, homeChanged);
    lv_obj_t* hint = asRow(home, 44);
    lv_obj_t* hl = auraLabel(hint, &font_text_14, AU_TEXT3,
                             "Clock: tap it for the player; it comes back 15 s after your last touch", AS_CW - 2 * AS_PAD);
    asPos(hl, AS_PAD, 4);

    lv_obj_t* colour = asCard(list);
    asSegRow(colour, "Colour", "From the cover\nOne fixed colour", aura_colour_from_cover ? 0 : 1, colourChanged);

    lv_obj_t* card = asCard(list);
    s_sw_lyrics = asToggle(card, "Synced lyrics", "Line by line over the cover, when a song has them",
                           lyrics_enabled, lyricsChanged, nullptr);
    s_sw_clock = asToggle(card, "Clock on the player", "Shows the time under the cover instead of Next-up",
                          aura_player_clock, clockChanged, &s_clock_desc);
    s_clock_card_row = lv_obj_get_parent(s_sw_clock);
    clockRowRefresh();

    lv_obj_add_event_cb(scr, appearanceLoadStart, LV_EVENT_SCREEN_LOAD_START, nullptr);
    asRegisterSection(AURA_SET_APPEARANCE, scr);
}
