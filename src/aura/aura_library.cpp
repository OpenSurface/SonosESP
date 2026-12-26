/**
 * Aura Library - what the panel can play. Replaces the legacy Sources and
 * Browse screens with ONE screen that swaps its body: the home grid of source
 * tiles, a browse list, a loading line or an empty state. The header and the
 * now-playing bar never move, so the screen itself is never rebuilt and
 * lv_display_t::act_scr cannot go NULL across a blocking Browse.
 *
 * ── What is reproduced from the legacy screens, and why it must stay ───────
 *   - The source list is whatever the speaker reports from Browse("0"), mapped
 *     through the same id table (FV: -> FV:2, R: -> R:0). Line-In is synthetic
 *     and shown only when the speaker has the input.
 *   - The tap decision tree (play a Sonos playlist / a favourite container /
 *     a URI, or descend) is the legacy one, line for line (ui_settings_screens.cpp,
 *     deleted in 2.5.0; see git history):
 *     every branch encodes a speaker quirk (#125, the %3A favourites, the
 *     playContainer/playURI escaping asymmetry).
 *   - Browse and play stay synchronous on the LVGL thread, as they always have:
 *     a status goes on screen and lv_refr_now() paints it first.
 *   - Pages of 50 with "Load more"; each row owns its DIDL in PSRAM, freed by
 *     the row's own LV_EVENT_DELETE.
 *
 * ── What is different ──────────────────────────────────────────────────────
 *   - The tiles carry fixed descriptions, not live counts: a count would cost a
 *     Browse per source on every open.
 *   - The root list is remembered per speaker, so only the first open after a
 *     boot or a room change costs a Browse("0").
 *   - No Queue tile. The legacy Q:0 row played a single track and left queue
 *     mode; the queue has its own drawer on the player now.
 *   - A failed play stays here and says so, instead of landing on a player that
 *     shows nothing new.
 *   - A row that plays something queueable carries Add to queue (and Play next
 *     while the queue is playing, shuffle off) as small buttons of its own. The
 *     row's tap is untouched: it still replaces the queue and plays.
 */
#include "ui_common.h"
#include "i18n.h"
#include "ui_fonts.h"
#include "aura.h"
#include "aura_ui.h"
#include <esp_task_wdt.h>   // auraPinPlay(): a lookup and a play chain in one tap

// ── Geometry, 800x480 design px ─────────────────────────────────────────────
#define LIB_TILE_W      240
#define LIB_TILE_H      136
#define LIB_TILE_PITCH_X 264
#define LIB_TILE_PITCH_Y 152
#define LIB_BODY_Y      76         // list rows start here; the tile grid at 80
#define LIB_BODY_H      300        // ends at 376, 8 px above the bar
#define LIB_ROW_W       760
#define LIB_ROW_H       56
#define LIB_ROW_GAP     4
#define LIB_TEXT_W      620        // row text column: 760 - 64 lead - 76 trailing
#define LIB_TEXT_W_PIN  556        // a Favorites row: 64 less, for the pin star
#define LIB_PIN_TILE_W  240        // pinned tiles over the home grid: a third of a row...
#define LIB_PIN_TILE_H  56         // ...as tall as a list row
#define LIB_PIN_PITCH_Y 72         // 16 px apart, like the source tiles
#define LIB_ACT_W       44         // a Play next / Add to queue button (the Rooms add button's size)
#define LIB_ACT_D       36         // its outlined disc
#define LIB_ACT_PITCH   48         // each button takes this much off the text column
#define LIB_ACT_RIGHT   76         // the first one's right edge, in from the row's: 12 + 40 disc + 24 clear
#define LIB_ACT_CLEAR   16         // that clearance beyond the first 8, also taken off the text column
#define LIB_PIN_RIGHT   76         // the pin star's right edge on a row with no queue buttons
#define LIB_PIN_CLEAR   12         // on a row that has them: this far left of the last one
#define LIB_BAR_X       16
#define LIB_BAR_Y       384
#define LIB_BAR_W       768
#define LIB_BAR_H       80
#define LIB_BAR_TEXT_X  88         // inside the bar: 8 + 64 cover + 16
#define LIB_BAR_TEXT_W  528        // 768 - 88 - 16 - 56 - 8 - 56 - 16

// ── Data limits ─────────────────────────────────────────────────────────────
// Rows are fetched a page at a time. Every row owns ~2.2 KB of PSRAM, so 50 is
// ~110 KB and the user only pays for the pages they ask for.
#define LIB_PAGE        50
// Sonos trees are shallow in practice; past the cap the trail stops growing and
// Back surfaces one level higher than expected, which beats a dead tap.
#define LIB_STACK_MAX   8
#define LIB_TILES_MAX   12
#define LIB_TILE_LINEIN (-2)       // user_data marker for the synthetic tile
// Pinned favourites: id and name only. What one plays (~2 KB of DIDL) is
// looked up on the speaker at tap time; NVS is 20 KB in all.
#define LIB_PINS_MAX     6
#define LIB_PIN_ID_LEN   64        // "FV:2/12"
#define LIB_PIN_NAME_LEN 96
#define LIB_PIN_PAGES    4         // a lookup reads at most 4 pages of 50 favourites
// AddURIToQueue is not idempotent: a second tap on the same row's button this
// soon after the first one finished is taken as a bounce, not a request.
#define LIB_ACT_REPEAT_MS 1500

// Display metadata for the containers Sonos returns at the root, in the order
// the tiles are laid out. The device's own titles are unusable (it calls the
// music library "Attributes"). Anything NOT here still gets a tile, with the
// device's title, so a container Sonos adds later appears without a firmware
// change. The FV:2 / R:0 remaps come from the legacy SOURCE_META table
// (ui_settings_screens.cpp, deleted in 2.5.0): FV: holds a single FV:2 child,
// and R: is empty at its own root while R:0 holds both stations and shows
// (podcasts).
//
// Q: is left out on purpose. Its rows took the playURI branch, which plays one
// track and drops out of queue mode; Aura's Queue drawer plays the queue
// properly, from the player.
typedef struct {
    const char* rootID;
    const char* browseID;
    const char* label;
    const char* glyph;
    const char* blurb;     // fixed: a live count would cost a Browse per source
    const char* empty;     // the empty-state line for this source
} LibSource;

static const LibSource LIB_SOURCES[] = {
    {"FV:", "FV:2", TR_N("Favorites"),       AU_IC_HEART,  TR_N("Saved stations and playlists"),
     TR_N("Save favorites in the Sonos app to see them here.")},
    {"SQ:", "SQ:",  TR_N("Sonos Playlists"), AU_IC_QUEUE,  TR_N("Playlists saved in Sonos"),
     TR_N("Save a playlist in the Sonos app to see it here.")},
    {"R:",  "R:0",  TR_N("Internet Radio"),  AU_IC_RADIO,  TR_N("Stations and shows"),
     TR_N("No saved stations or shows yet.")},
    {"A:",  "A:",   TR_N("Music Library"),   AU_IC_DISC,   TR_N("Artists, albums, tracks"),
     TR_N("No music library is set up on this system.")},
    {"S:",  "S:",   TR_N("Music Shares"),    AU_IC_FOLDER, TR_N("Shared network folders"),
     TR_N("Nothing is shared on this network yet.")},
};
static const int LIB_SOURCE_COUNT = sizeof(LIB_SOURCES) / sizeof(LIB_SOURCES[0]);

// One tile from Browse("0"). Plain storage, not heap: the tiles carry only an
// index in user_data, so nothing has to be freed when the grid is rebuilt.
typedef struct {
    char browseID[64];
    char label[48];
    int8_t src;            // index into LIB_SOURCES, or -1 for an unknown container
} LibTile;

static LibTile  lib_tiles[LIB_TILES_MAX];
static int      lib_tile_n     = 0;
static bool     lib_tiles_ok   = false;   // lib_tiles holds a good answer for...
static uint32_t lib_tiles_ip   = 0;       // ...this speaker

// A browse row's own copy of its DIDL, for the tap. Same layout and the same
// 2047-char cap as the legacy ItemData: a favourite whose r:resMD runs past it
// loses metadata, a pre-existing limit.
typedef struct {
    char id[128];
    char itemXML[2048];
    bool isContainer;
    uint8_t queueKind;     // LIB_Q_*: what its Play next / Add to queue buttons queue
} LibItem;

// What a row's Play next / Add to queue would send, by the play call its tap
// makes. NONE: no buttons (it opens, or it is a live stream).
enum { LIB_Q_NONE = 0, LIB_Q_PLAYLIST, LIB_Q_CONTAINER, LIB_Q_TRACK };
enum { LIB_ACT_END = 0, LIB_ACT_NEXT = 1 };   // a button's user_data

// ── Screen state ────────────────────────────────────────────────────────────
static lv_obj_t* lib_scr        = nullptr;
static lv_obj_t* hdr_crumb      = nullptr;
static lv_obj_t* hdr_title      = nullptr;
static lv_obj_t* hdr_right      = nullptr;
static lv_obj_t* lib_body       = nullptr;   // whatever fills 76..376 right now
static lv_obj_t* lib_more       = nullptr;   // "Load more", when the last page was full
static lv_obj_t* lib_more_lbl   = nullptr;
static lv_obj_t* lib_more_count = nullptr;

static bool   lib_home   = true;             // home grid, or inside a source
static String lib_root;                      // browse id of the source we entered
static String lib_cur_id, lib_cur_title;
static String lib_stk_id[LIB_STACK_MAX], lib_stk_title[LIB_STACK_MAX];
static int    lib_depth  = 0;
static int    lib_offset = 0;                // next StartingIndex for "Load more"
static char   lib_room[64] = "";             // header text, snapshot on open
static bool   lib_want_fav = false;          // the next arrival opens Favorites, not home

// ── Now-playing bar ─────────────────────────────────────────────────────────
static lv_obj_t*   bar_cover      = nullptr;
static lv_obj_t*   bar_note       = nullptr;
static lv_obj_t*   bar_art        = nullptr;
static lv_obj_t*   bar_title      = nullptr;
static lv_obj_t*   bar_artist     = nullptr;
static lv_obj_t*   bar_track      = nullptr;
static lv_obj_t*   bar_fill       = nullptr;
static lv_obj_t*   bar_play       = nullptr;
static lv_obj_t*   bar_next       = nullptr;
static lv_timer_t* bar_timer      = nullptr;
static int         bar_state      = -1;      // -1 unpainted, 0 nothing playing, 1 playing
static String      bar_art_key;              // art_buffer_url the cover was bound for
static int32_t     bar_fill_px    = -1;

static void libEnterHome(bool may_fetch);
static void listOpen(const String& id, const String& title);

// ============================================================================
// Small helpers
// ============================================================================

// The tap that lights a screen dark for the night must not also start music or
// replace the queue (G10). Same window and the same one-shot consumption as the
// clock screen.
static bool wakeSwallow(void) {
    if (night_wake_ms && millis() - night_wake_ms < NIGHT_WAKE_GRACE_MS) {
        night_wake_ms = 0;
        return true;
    }
    return false;
}

// Paint what is on screen now, before a call that blocks the LVGL thread.
static void paintNow(void) {
    lv_refr_now(NULL);
}

static void setText(lv_obj_t* l, const char* s) {
    if (!l) return;
    // Equal text still relayouts and invalidates; the bar timer would redraw
    // its labels twice a second for nothing.
    const char* cur = lv_label_get_text(l);
    if (cur && strcmp(cur, s) == 0) return;
    lv_label_set_text(l, s);
}

// A disc of `size` design px that stays round on the 7" (SX != SY there).
static lv_obj_t* disc(lv_obj_t* parent, int x, int y, int size, AuraFill fill) {
    lv_obj_t* d = auraBox(parent, x, y, -1, -1, fill, 999);
    lv_obj_set_size(d, SMIN(size), SMIN(size));
    return d;
}

// Room name, plus " + N" when it leads a group: "Living Room + 1".
static void snapshotRoom(void) {
    lib_room[0] = 0;
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) return;
    String room;
    if (sonos.getDeviceMutex() &&
        xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(150)) == pdTRUE) {
        room = d->roomName;
        xSemaphoreGive(sonos.getDeviceMutex());
    } else {
        room = d->ip.toString();   // the polling task is mid-write; the IP is POD
    }
    // Outside the hold: groupCoordinatorFor() takes deviceMutex itself.
    SonosDevice* co = sonos.groupCoordinatorFor(d);
    int members = co ? co->groupMemberCount : 1;
    if (members > 1) snprintf(lib_room, sizeof(lib_room), "%s + %d", room.c_str(), members - 1);
    else             snprintf(lib_room, sizeof(lib_room), "%s", room.c_str());
}

// ============================================================================
// Header
// ============================================================================
static void hdrSet(const char* crumb, const char* title, const char* right) {
    const bool has_crumb = crumb && *crumb;
    lv_obj_set_hidden(hdr_crumb, !has_crumb);
    if (has_crumb) setText(hdr_crumb, crumb);
    setText(hdr_title, title);
    lv_obj_set_y(hdr_title, SY(has_crumb ? 32 : 25));
    setText(hdr_right, right ? right : "");
    // The title may run under the right-hand slot only when that slot is empty.
    lv_obj_set_width(hdr_title, SX(right && *right ? 396 : 700));
}

static void hdrRight(const char* s) {
    setText(hdr_right, s);
    lv_obj_set_width(hdr_title, SX(*s ? 396 : 700));
}

static String crumbText(void) {
    String s = tr("Library");
    for (int i = 0; i < lib_depth; i++) {
        s += " · ";
        s += lib_stk_title[i];
    }
    return s;
}

// ============================================================================
// Body
// ============================================================================
static void bodyDeleted(lv_event_t* e) {
    lv_obj_t* b = (lv_obj_t*)lv_event_get_target(e);
    if (b == lib_body) lib_body = nullptr;
    if (lib_more && lv_obj_get_parent(lib_more) == b) {
        lib_more = lib_more_lbl = lib_more_count = nullptr;
    }
}

// Retire the current body. Hidden now, deleted on the next timer pass: it very
// often contains the object whose CLICKED handler is running this.
// The screen is never deleted, so the queued delete cannot outlive its parent.
static void bodyRetire(void) {
    if (!lib_body) return;
    lv_obj_t* b = lib_body;
    lib_body = nullptr;
    lib_more = lib_more_lbl = lib_more_count = nullptr;
    lv_obj_set_hidden(b, true);
    lv_obj_delete_async(b);
}

static lv_obj_t* bodyPlain(void) {
    lv_obj_t* b = auraBox(lib_scr, 0, LIB_BODY_Y, 800, LIB_BODY_H, AU_FILL_NONE, 0);
    lv_obj_add_event_cb(b, bodyDeleted, LV_EVENT_DELETE, NULL);
    lib_body = b;
    return b;
}

// Vertical scroller for the grid and the lists. The scrollbar is the design's:
// 3 px of line colour near the right edge, shown while the content overflows.
static void styleScroller(lv_obj_t* b) {
    lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(b, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(b, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(b, SMIN(3), LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(b, 2, LV_PART_SCROLLBAR);
    lv_obj_add_style(b, &aura_st_line_fill, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(b, SX(7), LV_PART_SCROLLBAR);
}

static void loadingShow(const char* what) {
    bodyRetire();
    lv_obj_t* b = bodyPlain();
    lv_obj_t* l = auraLabel(b, &font_text_16, AU_TEXT2, what, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, -SY(20));
}

static void emptyBack(lv_event_t* e);

// "No items found" and its relatives: a glyph in a disc, a line, a reason and a
// way out. One layout for every empty or failed level.
static void emptyShow(const char* glyph, const char* title, const char* why, const char* back) {
    bodyRetire();
    lv_obj_t* b = bodyPlain();
    lv_obj_t* col = auraBox(b, 200, 52, 400, LV_SIZE_CONTENT, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, SY(12), LV_PART_MAIN);

    lv_obj_t* d = disc(col, -1, -1, 72, AU_FILL_SURFACE);
    lv_obj_center(auraIcon(d, &font_aura_32, AU_TEXT3, glyph));

    auraLabel(col, &font_text_20, AU_TEXT, title, 0);
    lv_obj_t* w = auraLabel(col, &font_text_14, AU_TEXT3, why, 0);
    lv_obj_set_width(w, SX(400));
    lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    if (back) {
        lv_obj_t* btn = auraTap(col, -1, -1, 180, 44, AU_FILL_RAISED, 22, emptyBack, NULL);
        lv_obj_set_style_margin_top(btn, SY(8), LV_PART_MAIN);
        lv_obj_center(auraLabel(btn, &font_text_14, AU_TEXT, back, 0));
    }
}

// ============================================================================
// Playing
// ============================================================================

// Feedback before the blocking play chain (playPlaylist can take ~15 s while
// the queue fills): the row takes the "now playing" look and the header says so.
static void playStarting(lv_obj_t* row) {
    if (row) {
        auraSetFill(row, AU_FILL_SURFACE);
        lv_obj_t* text = lv_obj_get_child(row, 1);
        if (text) auraSetInk(lv_obj_get_child(text, 0), AU_ACCENT);
    }
    hdrRight(tr("Starting playback"));
    paintNow();
}

static void playFinished(bool ok) {
    if (ok) {
        if (scr_main) lv_screen_load(scr_main);
        return;
    }
    hdrRight(tr("Could not start playback"));
}

// ============================================================================
// Pinned favourites: storage
// ============================================================================
// Up to six favourites starred in the Favorites list, shown as text tiles on
// the Library home and the idle Aura player. Only each one's id and name are
// kept, in one NVS string written only when the list changes; what it plays
// is looked up on the speaker at tap time (auraPinPlay()). Loaded on first use,
// on the LVGL thread like every other NVS access here.
typedef struct {
    char id[LIB_PIN_ID_LEN];
    char name[LIB_PIN_NAME_LEN];
} LibPin;

static LibPin   lib_pins[LIB_PINS_MAX];
static int      lib_pin_n       = 0;
static bool     lib_pins_loaded = false;
static uint32_t lib_pins_gen    = 0;   // bumped when a pin is added or removed

// A favourite's name as a pin keeps it: the row's own title decode, with tabs
// and line breaks (the storage separators) made spaces, cut on a UTF-8
// boundary. The same function makes both sides of every name comparison.
static String pinNameOf(const String& xml) {
    String n = sonos.decodeHTML(sonos.extractXML(xml, "dc:title"));
    for (unsigned int i = 0; i < n.length(); i++) {
        const char c = n[i];
        if (c == '\t' || c == '\n' || c == '\r') n.setCharAt(i, ' ');
    }
    unsigned int cut = LIB_PIN_NAME_LEN - 1;
    if (n.length() > cut) {
        while (cut > 0 && ((uint8_t)n[cut] & 0xC0) == 0x80) cut--;
        n.remove(cut);
    }
    return n;
}

// NVS_KEY_FAV_PINS holds "id<TAB>name" lines. Absent = nothing pinned.
static void pinsLoad(void) {
    if (lib_pins_loaded) return;
    lib_pins_loaded = true;
    lib_pin_n = 0;
    if (!wifiPrefs.isKey(NVS_KEY_FAV_PINS)) return;
    String s = wifiPrefs.getString(NVS_KEY_FAV_PINS, "");
    const int len = (int)s.length();
    int pos = 0;
    while (pos < len && lib_pin_n < LIB_PINS_MAX) {
        int nl = s.indexOf('\n', pos);
        if (nl < 0) nl = len;
        const int tab = s.indexOf('\t', pos);
        if (tab > pos && tab + 1 < nl) {
            LibPin& p = lib_pins[lib_pin_n++];
            snprintf(p.id, sizeof(p.id), "%s", s.substring(pos, tab).c_str());
            snprintf(p.name, sizeof(p.name), "%s", s.substring(tab + 1, nl).c_str());
        }
        pos = nl + 1;
    }
    Serial.printf("[PINS] %d pinned\n", lib_pin_n);
}

static void pinsSave(void) {
    if (lib_pin_n == 0) {
        wifiPrefs.remove(NVS_KEY_FAV_PINS);
        return;
    }
    String s;
    for (int i = 0; i < lib_pin_n; i++) {
        if (i) s += '\n';
        s += lib_pins[i].id;
        s += '\t';
        s += lib_pins[i].name;
    }
    wifiPrefs.putString(NVS_KEY_FAV_PINS, s);
}

// The pin for this favourite: id and name both, else the name alone (Sonos
// renumbers favourites when the list is edited in its app). -1 = not pinned.
static int pinFind(const char* id, const String& name) {
    for (int i = 0; i < lib_pin_n; i++)
        if (!strcmp(lib_pins[i].id, id) && name == lib_pins[i].name) return i;
    for (int i = 0; i < lib_pin_n; i++)
        if (name == lib_pins[i].name) return i;
    return -1;
}

// The star on a Favorites row. Its parent is the row, which owns the LibItem.
static void pinClick(lv_event_t* e) {
    lv_obj_t* btn = (lv_obj_t*)lv_event_get_current_target(e);
    LibItem* data = (LibItem*)lv_obj_get_user_data(lv_obj_get_parent(btn));
    if (!data || wakeSwallow()) return;
    pinsLoad();
    const String name = pinNameOf(String(data->itemXML));
    if (!name.length()) return;
    const int at = pinFind(data->id, name);
    // Non-null user data: a row past what a tap's lookup reads, whose star
    // is there only to unpin (addRow()).
    const bool unpin_only = lv_event_get_user_data(e) != NULL;
    if (at < 0 && unpin_only) return;
    if (at >= 0) {
        for (int i = at; i < lib_pin_n - 1; i++) lib_pins[i] = lib_pins[i + 1];
        lib_pin_n--;
        Serial.printf("[PINS] Unpinned \"%s\"\n", name.c_str());
    } else {
        if (lib_pin_n >= LIB_PINS_MAX) {
            hdrRight(tr("Up to 6 pins. Unpin one first."));
            return;
        }
        LibPin& p = lib_pins[lib_pin_n++];
        snprintf(p.id, sizeof(p.id), "%s", data->id);
        snprintf(p.name, sizeof(p.name), "%s", name.c_str());
        Serial.printf("[PINS] Pinned \"%s\" (%s)\n", p.name, p.id);
    }
    lib_pins_gen++;
    pinsSave();
    auraSetInk(lv_obj_get_child(btn, 0), at >= 0 ? AU_TEXT3 : AU_ACCENT);
    if (unpin_only) lv_obj_set_hidden(btn, true);   // it cannot pin it again
}

// ============================================================================
// Browse list
// ============================================================================
static void rowDeleted(lv_event_t* e) {
    lv_obj_t* row = (lv_obj_t*)lv_event_get_target(e);
    void* p = lv_obj_get_user_data(row);
    if (p) {
        heap_caps_free(p);
        lv_obj_set_user_data(row, NULL);
    }
}

static const char* classGlyph(const String& cls, bool container) {
    if (cls.indexOf("musicAlbum") >= 0)        return AU_IC_DISC;
    if (cls.indexOf("playlistContainer") >= 0) return AU_IC_QUEUE;
    if (cls.indexOf("audioBroadcast") >= 0)    return AU_IC_RADIO;
    if (cls.indexOf("musicArtist") >= 0 ||
        cls.indexOf("person") >= 0)            return AU_IC_USER;
    if (cls.indexOf("musicTrack") >= 0)        return AU_IC_MUSIC;
    return container ? AU_IC_FOLDER : AU_IC_MUSIC;
}

static const char* classLabel(const String& cls, const String& id) {
    if (cls.indexOf("musicAlbum") >= 0)        return tr("Album");
    if (cls.indexOf("playlistContainer") >= 0) return id.startsWith("SQ:") ? tr("Sonos playlist") : tr("Playlist");
    if (cls.indexOf("audioBroadcast") >= 0)    return tr("Radio station");
    if (cls.indexOf("musicArtist") >= 0)       return tr("Artist");
    if (cls.indexOf("musicTrack") >= 0)        return tr("Track");
    if (cls.indexOf("genre") >= 0)             return tr("Genre");
    return "";
}

// Glyph and second line for a row. A favourite's own class is just
// "sonos-favorite"; what it points at is in its r:resMD, and its service
// ("Spotify Playlist", "TuneIn Station") is in r:description.
static const char* describe(const String& xml, const String& id, bool container, String& sub) {
    String cls     = sonos.extractXML(xml, "upnp:class");
    String creator = sonos.decodeHTML(sonos.extractXML(xml, "dc:creator"));
    String what    = sonos.decodeHTML(sonos.extractXML(xml, "r:description"));
    if (cls.indexOf("sonos-favorite") >= 0) {
        String md = sonos.extractXML(xml, "r:resMD");
        if (md.length()) {
            String inner = decodeHTMLEntities(md);
            cls = sonos.extractXML(inner, "upnp:class");
            if (!creator.length()) creator = sonos.decodeHTML(sonos.extractXML(inner, "dc:creator"));
        }
    }
    const char* glyph = classGlyph(cls, container);
    if (what.length()) {
        sub = what;
        return glyph;
    }
    sub = classLabel(cls, id);
    if (creator.length()) {
        if (sub.length()) sub += " · ";
        sub += creator;
    }
    return glyph;
}

// Whether a tap on this row opens it rather than plays it - the decision tree
// of rowClick() below, evaluated early so the row shows a chevron or a play disc.
static bool rowDescends(const String& xml, const String& id, bool container) {
    if (container) return !(id.startsWith("SQ:") && id.indexOf("/") < 0);
    if (sonos.extractXML(xml, "res").length()) return false;
    String md = sonos.extractXML(xml, "r:resMD");
    if (!md.length()) return false;
    return decodeHTMLEntities(md).indexOf("<upnp:class>object.container</upnp:class>") >= 0;
}

// The row's URI as rowClick() finds it: its own <res>, else the one inside a
// favourite's r:resMD. Empty when there is none.
static String rowURI(const String& xml) {
    String uri = decodeHTMLEntities(sonos.extractXML(xml, "res"));
    if (uri.length() == 0) {
        String md = sonos.extractXML(xml, "r:resMD");
        if (md.length()) uri = sonos.extractXML(decodeHTMLEntities(md), "res");
    }
    return uri;
}

// Whether the row gets Play next / Add to queue, and through which call. The
// branches are rowClick()'s, so each button queues exactly what a tap would
// play: a Sonos playlist, a container (favourite albums and playlists - the
// tap already loads those through AddURIToQueue), or a single track. Rows that
// open get none, and so does anything live: a station cannot be queued.
static uint8_t rowQueueKind(const String& xml, const String& id, bool container) {
    if (container) return (id.startsWith("SQ:") && id.indexOf("/") < 0) ? LIB_Q_PLAYLIST : LIB_Q_NONE;
    if (rowDescends(xml, id, container)) return LIB_Q_NONE;
    const String uri = rowURI(xml);
    if (uri.startsWith("x-rincon-cpcontainer:")) return LIB_Q_CONTAINER;
    if (uri.length() == 0) return LIB_Q_NONE;

    // A single item: only a track. A favourite's own class is "sonos-favorite";
    // what it points at is in its r:resMD (as describe() reads it).
    String cls = sonos.extractXML(xml, "upnp:class");
    if (cls.indexOf("sonos-favorite") >= 0) {
        String md = sonos.extractXML(xml, "r:resMD");
        cls = md.length() ? sonos.extractXML(decodeHTMLEntities(md), "upnp:class") : String();
    }
    if (cls.indexOf("musicTrack") < 0) return LIB_Q_NONE;
    // And never a live source, whatever the class claims: the radio schemes
    // isRadioURI() knows, line-in, TV, another speaker, Connect/AirPlay, and
    // aac:// (a live AAC stream as often as not).
    static const char* const LIVE[] = {
        "x-sonosapi-stream:", "x-rincon-mp3radio:", "x-sonosapi-radio:", "x-sonosapi-hls:",
        "hls-radio:", "x-rincon-stream:", "x-sonos-htastream:", "x-rincon:", "x-sonos-vli:", "aac:",
    };
    for (const char* p : LIVE)
        if (uri.startsWith(p)) return LIB_Q_NONE;
    return LIB_Q_TRACK;
}

// Why "Play next" cannot do what it says right now, or NULL when it can. It
// inserts after the current track of the QUEUE, so the queue has to be what
// is playing - not radio, TV, line-in or a Connect/AirPlay stream - and not be
// empty. In shuffle the next track played is not the next one in the queue.
// `uri` is the speaker's currentURI, read by the caller under deviceMutex; the
// scalars are read lock-free, as the player reads them.
static const char* playNextBlocked(const String& uri) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) return tr("No speaker selected");
    if (d->shuffleMode) return tr("Play next is off in shuffle");
    if (d->isRadioStation || d->isLineIn || d->isTvAudio ||
        d->currentTrackNumber <= 0 || d->totalTracks <= 0 || uri.length() == 0 ||
        uri.startsWith("x-sonos-vli:") || uri.startsWith("x-rincon:"))
        return tr("Play next needs the queue playing");
    return NULL;
}

static void descend(const String& id, const String& title) {
    if (lib_depth < LIB_STACK_MAX) {
        lib_stk_id[lib_depth]    = lib_cur_id;
        lib_stk_title[lib_depth] = lib_cur_title;
        lib_depth++;
    }
    listOpen(id, title);
}

// What itemTap() did. Rows ignore it; a pinned favourite reports it.
enum LibTap { LIB_TAP_OPENED = 0, LIB_TAP_STARTED, LIB_TAP_FAILED, LIB_TAP_NOTHING, LIB_TAP_SWALLOWED };

// The tap. A faithful copy of the legacy browse handler (browsePopulate in
// ui_settings_screens.cpp, deleted in 2.5.0): every branch is a speaker quirk.
// `row` is the row to light up, or nullptr for a pinned favourite (no row).
static LibTap itemTap(lv_obj_t* row, const String& itemXML, const String& id, bool isContainer) {
    // decodeHTMLEntities(), NOT sonos.decodeHTML(): a Sonos object id is
    // percent-encoded by design, and URL-decoding %3A -> ':' makes URI and
    // metadata name two different objects (HTTP 500 / UPnP 800 on every Apple
    // Music playlist). The full story is at the same line of the legacy handler.
    String uri = decodeHTMLEntities(sonos.extractXML(itemXML, "res"));

    if (isContainer) {
        if (id.startsWith("SQ:") && id.indexOf("/") < 0) {
            if (wakeSwallow()) return LIB_TAP_SWALLOWED;
            // Decoded: the title goes into the DIDL playPlaylist() builds, so a
            // raw &amp; here would be re-escaped into &amp;amp;.
            String title = sonos.decodeHTML(sonos.extractXML(itemXML, "dc:title"));
            Serial.printf("[LIBRARY] Playing playlist: %s (ID: %s)\n", title.c_str(), id.c_str());
            playStarting(row);
            const bool ok = sonos.playPlaylist(id.c_str(), title.c_str());
            playFinished(ok);
            return ok ? LIB_TAP_STARTED : LIB_TAP_FAILED;
        } else {
            descend(id, sonos.decodeHTML(sonos.extractXML(itemXML, "dc:title")));
        }
        return LIB_TAP_OPENED;
    }

    if (uri.length() == 0) {
        String resMD = sonos.extractXML(itemXML, "r:resMD");
        if (resMD.length() > 0) {
            // Entities only, for the same reason as the URI above.
            resMD = decodeHTMLEntities(resMD);
            if (resMD.indexOf("<upnp:class>object.container</upnp:class>") >= 0) {
                int idStart = resMD.indexOf("id=\"") + 4;
                int idEnd   = resMD.indexOf("\"", idStart);
                String containerID = resMD.substring(idStart, idEnd);
                Serial.printf("[LIBRARY] Shortcut to container: %s\n", containerID.c_str());
                descend(containerID, sonos.decodeHTML(sonos.extractXML(resMD, "dc:title")));
                return LIB_TAP_OPENED;
            }
            uri = sonos.extractXML(resMD, "res");
        }
    }

    if (uri.startsWith("x-rincon-cpcontainer:")) {
        if (wakeSwallow()) return LIB_TAP_SWALLOWED;
        // Favorites and service albums/playlists are containers. The metadata
        // MUST be r:resMD: its cdudn token names the service account that
        // resolves the container, and the outer <item> plays nothing. Passed
        // still escaped: playContainer() runs decodeHTMLEntities() on it.
        String meta = sonos.extractXML(itemXML, "r:resMD");
        if (meta.length() == 0) meta = itemXML;   // non-favourite containers
        Serial.printf("[LIBRARY] Playing container: %s\n", uri.c_str());
        playStarting(row);
        const bool ok = sonos.playContainer(uri.c_str(), meta.c_str());
        playFinished(ok);
        return ok ? LIB_TAP_STARTED : LIB_TAP_FAILED;
    } else if (uri.length() > 0) {
        if (wakeSwallow()) return LIB_TAP_SWALLOWED;
        // A favourited radio station needs r:resMD exactly as a playlist does
        // (#125). playURI() runs encodeXML(), so unlike playContainer() it
        // wants the DECODED form; the same string for both would double-escape.
        String resMD = sonos.extractXML(itemXML, "r:resMD");
        String meta  = resMD.length() ? decodeHTMLEntities(resMD) : itemXML;
        Serial.printf("[LIBRARY] Playing URI: %s%s\n", uri.c_str(),
                      resMD.length() ? "  (with favourite metadata)" : "");
        playStarting(row);
        const bool ok = sonos.playURI(uri.c_str(), meta.c_str());
        playFinished(ok);
        return ok ? LIB_TAP_STARTED : LIB_TAP_FAILED;
    } else {
        Serial.println("[LIBRARY] No URI found");
        hdrRight(tr("Nothing to play here"));
        return LIB_TAP_NOTHING;
    }
}

static void rowClick(lv_event_t* e) {
    lv_obj_t* row = (lv_obj_t*)lv_event_get_current_target(e);
    LibItem* data = (LibItem*)lv_obj_get_user_data(row);
    if (!data) return;
    // Copies: descending retires the body, and this row with it.
    String itemXML = String(data->itemXML);
    String id      = String(data->id);
    const bool isContainer = data->isContainer;
    itemTap(row, itemXML, id, isContainer);
}

// ============================================================================
// Pinned favourites: playing
// ============================================================================

// Finds a pin among the speaker's favourites as they are now. Pages of 50, as
// the list reads them, stopping at the first page that has it: by id and name,
// else by name alone (Sonos renumbers favourites when the list is edited in
// its app, so an id on its own can name a different favourite).
// 1 = found (xml, id, isContainer set), 0 = gone (read to the end of the list),
// -1 = the speaker did not answer, -2 = not in the LIB_PIN_PAGES pages it reads.
static int pinLookup(const LibPin& pin, String& xml_out, String& id_out, bool& cont_out) {
    int start = 0;
    for (int page = 0; page < LIB_PIN_PAGES; page++) {
        String didl = sonos.browseContent(LIB_SOURCES[0].browseID, start, LIB_PAGE);
        // This tap runs on the UI task, which the 30 s task watchdog watches.
        esp_task_wdt_reset();
        Serial.printf("[PINS] FV:2 start=%d DIDL length=%d\n", start, didl.length());
        // "" only when the speaker did not answer; an empty list is a document.
        if (didl.length() == 0) return -1;

        bool named = false;
        int searchPos = 0, n = 0;
        while (searchPos < (int)didl.length()) {
            // The walk addRows() makes: containers and items in document order.
            int containerPos = didl.indexOf("<container", searchPos);
            int itemPos      = didl.indexOf("<item", searchPos);
            if (containerPos < 0 && itemPos < 0) break;
            const bool isContainer = containerPos >= 0 && (itemPos < 0 || containerPos < itemPos);
            searchPos = isContainer ? containerPos : itemPos;
            int endPos = didl.indexOf(isContainer ? "</container>" : "</item>", searchPos);
            if (endPos < 0) break;
            const int endLen = isContainer ? 12 : 7;
            String itemXML = didl.substring(searchPos, endPos + endLen);
            searchPos = endPos + endLen;
            n++;

            if (pinNameOf(itemXML) != pin.name) continue;
            int idStart = itemXML.indexOf("id=\"") + 4;
            int idEnd   = itemXML.indexOf("\"", idStart);
            String id   = itemXML.substring(idStart, idEnd);
            if (id == pin.id) {
                xml_out = itemXML;
                id_out = id;
                cont_out = isContainer;
                return 1;
            }
            if (!named) {   // first by name; an exact match later on this page wins
                named = true;
                xml_out = itemXML;
                id_out = id;
                cont_out = isContainer;
            }
        }
        if (named) return 1;
        if (n < LIB_PAGE) return 0;   // the last page, and it is not there
        start += n;
    }
    return -2;   // stopped at the cap: further down, not known to be gone
}

const char* auraPinPlay(int i) {
    pinsLoad();
    if (i < 0 || i >= lib_pin_n) return tr("Try again");
    if (!sonos.getCurrentDevice()) return tr("No speaker selected");
    const LibPin pin = lib_pins[i];
    Serial.printf("[PINS] Starting \"%s\" (%s)\n", pin.name, pin.id);

    String xml, id;
    bool cont = false;
    const int found = pinLookup(pin, xml, id, cont);
    if (found == -1) return tr("The speaker did not answer");
    if (found == -2) {
        Serial.printf("[PINS] \"%s\" is past the first %d favourites; nothing started\n", pin.name,
                      LIB_PIN_PAGES * LIB_PAGE);
        return tr("Too far down your favorites");
    }
    if (found == 0) {
        // The whole list was read and it is not there: deleted or renamed in
        // the Sonos app. Unpin it, or its tile would hold a slot for good.
        Serial.printf("[PINS] \"%s\" is no longer a favourite; unpinned, nothing started\n", pin.name);
        for (int k = i; k < lib_pin_n - 1; k++) lib_pins[k] = lib_pins[k + 1];
        lib_pin_n--;
        lib_pins_gen++;
        pinsSave();
        return tr("No longer in your favorites. Unpinned.");
    }
    // Renumbered: keep the pin pointing at the same favourite. Saved only
    // when the id really changed.
    char fresh[LIB_PIN_ID_LEN];
    snprintf(fresh, sizeof(fresh), "%s", id.c_str());
    if (strcmp(fresh, pin.id) != 0) {
        Serial.printf("[PINS] \"%s\" moved: %s -> %s\n", pin.name, pin.id, fresh);
        snprintf(lib_pins[i].id, sizeof(lib_pins[i].id), "%s", fresh);
        pinsSave();
    }
    if (rowDescends(xml, id, cont)) return tr("Open this one from the Library");

    // The same caps as a row's own copy (LibItem), so itemTap() is handed
    // exactly what a tap on this favourite's row would hand it.
    if (xml.length() >= sizeof(LibItem::itemXML)) xml.remove(sizeof(LibItem::itemXML) - 1);
    if (id.length() >= sizeof(LibItem::id)) id.remove(sizeof(LibItem::id) - 1);
    switch (itemTap(nullptr, xml, id, cont)) {
        case LIB_TAP_STARTED: return nullptr;
        case LIB_TAP_NOTHING: return tr("Nothing to play here");
        case LIB_TAP_OPENED:  return tr("Open this one from the Library");
        default:              return tr("Could not start playback");
    }
}

int auraPinCount(void) {
    pinsLoad();
    return lib_pin_n;
}

const char* auraPinName(int i) {
    pinsLoad();
    return (i >= 0 && i < lib_pin_n) ? lib_pins[i].name : "";
}

uint32_t auraPinsGen(void) {
    pinsLoad();
    return lib_pins_gen;
}

// Play next / Add to queue. The same arguments rowClick() hands the play call,
// to the enqueue call beside it. Stays in the Library: someone lining up songs
// usually has more to add. Blocking, like a play, but one request.
static void actClick(lv_event_t* e) {
    lv_obj_t* btn = (lv_obj_t*)lv_event_get_current_target(e);
    lv_obj_t* row = lv_obj_get_parent(btn);
    LibItem* data = row ? (LibItem*)lv_obj_get_user_data(row) : nullptr;
    if (!data || data->queueKind == LIB_Q_NONE) return;
    const bool as_next = (int)(intptr_t)lv_event_get_user_data(e) == LIB_ACT_NEXT;

    static const LibItem* last_item = nullptr;
    static uint32_t       last_ms   = 0;
    if (data == last_item && millis() - last_ms < LIB_ACT_REPEAT_MS) return;
    if (!sonos.getCurrentDevice() || wakeSwallow()) return;

    // The button was drawn for the state when the page loaded; ask again.
    if (as_next) {
        String now_uri;
        SonosDevice* d = sonos.getCurrentDevice();
        if (sonos.getDeviceMutex() &&
            xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(150)) == pdTRUE) {
            now_uri = d->currentURI;
            xSemaphoreGive(sonos.getDeviceMutex());
        }
        const char* why = playNextBlocked(now_uri);
        if (why) {
            hdrRight(why);
            return;
        }
        // The cached state above cannot tell a single track set on the
        // transport (a Library track tap does that) from the queue playing.
        // One GetMediaInfo can; nothing is queued unless it says queue.
        if (!sonos.isQueueTransport()) {
            hdrRight(tr("Play next needs the queue playing"));
            return;
        }
    }

    // Copies: the row's data is PSRAM the row frees on delete.
    String itemXML = String(data->itemXML);
    String id      = String(data->id);
    const uint8_t kind = data->queueKind;

    hdrRight(tr("Adding to queue"));
    paintNow();

    int r = SonosController::ENQUEUE_FAILED;
    if (kind == LIB_Q_PLAYLIST) {
        // Decoded, as rowClick() passes it to playPlaylist().
        String title = sonos.decodeHTML(sonos.extractXML(itemXML, "dc:title"));
        Serial.printf("[LIBRARY] %s playlist: %s (ID: %s)\n", as_next ? "Play next" : "Add to queue",
                      title.c_str(), id.c_str());
        r = sonos.enqueuePlaylist(id.c_str(), title.c_str(), as_next);
    } else if (kind == LIB_Q_CONTAINER) {
        // r:resMD still escaped, else the item itself: playContainer()'s input.
        String uri  = rowURI(itemXML);
        String meta = sonos.extractXML(itemXML, "r:resMD");
        if (meta.length() == 0) meta = itemXML;
        Serial.printf("[LIBRARY] %s container: %s\n", as_next ? "Play next" : "Add to queue", uri.c_str());
        r = sonos.enqueueContainer(uri.c_str(), meta.c_str(), as_next);
    } else if (kind == LIB_Q_TRACK) {
        // r:resMD decoded, else the item itself: playURI()'s input.
        String uri   = rowURI(itemXML);
        String resMD = sonos.extractXML(itemXML, "r:resMD");
        String meta  = resMD.length() ? decodeHTMLEntities(resMD) : itemXML;
        Serial.printf("[LIBRARY] %s track: %s\n", as_next ? "Play next" : "Add to queue", uri.c_str());
        r = sonos.enqueueURI(uri.c_str(), meta.c_str(), as_next);
    }
    last_item = data;
    last_ms   = millis();

    if (r == SonosController::ENQUEUE_DONE)        hdrRight(as_next ? tr("Added to play next") : tr("Added to queue"));
    else if (r == SonosController::ENQUEUE_UNSURE) hdrRight(tr("Still adding, check the queue"));
    else                                           hdrRight(tr("Could not add to queue"));
}

// A Play next / Add to queue button: the Rooms screen's outlined add disc, in a
// column left of the play disc. A child of the row with its own CLICKED (LVGL
// does not bubble it), so a tap on the button never also plays the row, and a
// tap anywhere else on the row plays it exactly as before.
static void actAdd(lv_obj_t* row, int right, const char* glyph, int act) {
    lv_obj_t* t = auraTap(row, -1, -1, LIB_ACT_W, LIB_ACT_W, AU_FILL_NONE, 999, actClick, (void*)(intptr_t)act);
    lv_obj_align(t, LV_ALIGN_RIGHT_MID, -SX(right), 0);
    lv_obj_t* d = disc(t, -1, -1, LIB_ACT_D, AU_FILL_NONE);
    lv_obj_center(d);
    lv_obj_add_style(d, &aura_st_border, LV_PART_MAIN);
    lv_obj_set_style_border_width(d, 2, LV_PART_MAIN);
    lv_obj_center(auraIcon(d, &font_aura_16, AU_ACCENT, glyph));
}

// One 56 px row: type glyph in a raised square, title over a second line, and a
// play disc (a tap plays) or a chevron (a tap opens). `now` = what is playing.
// A row that can be queued also gets Add to queue, and Play next when
// `next_ok` (playNextBlocked() said yes for this page), left of the play disc.
static bool addRow(lv_obj_t* list, const String& xml, bool isContainer, const String& now_uri,
                   bool next_ok) {
    String title = sonos.decodeHTML(sonos.extractXML(xml, "dc:title"));
    int idStart = xml.indexOf("id=\"") + 4;
    int idEnd   = xml.indexOf("\"", idStart);
    String id   = xml.substring(idStart, idEnd);

    // PSRAM only. The legacy screen fell back to internal RAM, which at 2 KB a
    // row could take a whole page's worth from the pool SDIO DMA lives on.
    LibItem* data = (LibItem*)heap_caps_malloc(sizeof(LibItem), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) {
        Serial.println("[LIBRARY] PSRAM malloc failed");
        return false;
    }
    strncpy(data->id, id.c_str(), sizeof(data->id) - 1);
    data->id[sizeof(data->id) - 1] = '\0';
    strncpy(data->itemXML, xml.c_str(), sizeof(data->itemXML) - 1);
    data->itemXML[sizeof(data->itemXML) - 1] = '\0';
    data->isContainer = isContainer;

    String sub;
    const char* glyph  = describe(xml, id, isContainer, sub);
    const bool opens   = rowDescends(xml, id, isContainer);
    String uri         = decodeHTMLEntities(sonos.extractXML(xml, "res"));
    const bool now     = !isContainer && uri.length() && now_uri.length() && uri == now_uri;
    // A star to pin it: Favorites' own rows that play (not those that open),
    // within the pages a tap's lookup reads (pinLookup()). lib_offset is the
    // first index of the page being added. Further down, only a row already
    // pinned gets one, and only to unpin it.
    bool pinnable = !opens && lib_depth == 0 && lib_root == LIB_SOURCES[0].browseID;
    bool pinned   = false;
    if (pinnable) {
        pinsLoad();
        pinned = pinFind(data->id, pinNameOf(xml)) >= 0;
    }
    const bool past_cap = lib_offset >= LIB_PIN_PAGES * LIB_PAGE;
    if (past_cap && !pinned) pinnable = false;
    data->queueKind    = opens ? LIB_Q_NONE : rowQueueKind(xml, id, isContainer);
    const int acts     = data->queueKind == LIB_Q_NONE ? 0 : (next_ok ? 2 : 1);
    // Right to left: play disc, the queue buttons, then the star. A row with
    // only one of the two kinds keeps the place and text width it had alone.
    const int acts_w    = acts ? LIB_ACT_CLEAR + acts * LIB_ACT_PITCH : 0;
    const int pin_right = acts ? LIB_ACT_RIGHT + acts * LIB_ACT_PITCH + LIB_PIN_CLEAR : LIB_PIN_RIGHT;
    const int pin_w     = !pinnable ? 0 : (acts ? LIB_ACT_PITCH + LIB_PIN_CLEAR : LIB_TEXT_W - LIB_TEXT_W_PIN);
    const int text_w    = LIB_TEXT_W - acts_w - pin_w;

    lv_obj_t* row = auraTap(list, -1, -1, LIB_ROW_W, LIB_ROW_H, now ? AU_FILL_SURFACE : AU_FILL_NONE,
                            16, rowClick, NULL);
    lv_obj_set_user_data(row, data);
    lv_obj_add_event_cb(row, rowDeleted, LV_EVENT_DELETE, NULL);

    // Child 0: the glyph square. Child 1: the text column (playStarting() reads it).
    lv_obj_t* sq = auraBox(row, 8, -1, -1, -1, AU_FILL_RAISED, 12);
    lv_obj_set_size(sq, SMIN(40), SMIN(40));
    lv_obj_align(sq, LV_ALIGN_LEFT_MID, SX(8), 0);
    lv_obj_center(auraIcon(sq, &font_aura_24, now ? AU_ACCENT : AU_TEXT2, glyph));

    lv_obj_t* text = auraBox(row, -1, -1, text_w, LV_SIZE_CONTENT, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(text, LV_FLEX_FLOW_COLUMN);
    lv_obj_align(text, LV_ALIGN_LEFT_MID, SX(64), 0);
    auraLabel(text, &font_text_16, now ? AU_ACCENT : AU_TEXT, title.c_str(), text_w);
    if (sub.length()) auraLabel(text, &font_text_14, AU_TEXT3, sub.c_str(), text_w);

    if (opens) {
        lv_obj_t* chev = auraIcon(row, &font_aura_24, AU_TEXT3, AU_IC_CHEV_R);
        lv_obj_align(chev, LV_ALIGN_RIGHT_MID, -SX(16), 0);
    } else {
        lv_obj_t* d = disc(row, -1, -1, 40, AU_FILL_RAISED);
        lv_obj_align(d, LV_ALIGN_RIGHT_MID, -SX(12), 0);
        lv_obj_center(auraIcon(d, &font_aura_24, AU_ACCENT, AU_IC_PLAY));
    }
    // After the text column: playStarting() finds that as child 1.
    if (acts >= 1) actAdd(row, LIB_ACT_RIGHT, AU_IC_PLUS, LIB_ACT_END);
    if (acts >= 2) actAdd(row, LIB_ACT_RIGHT + LIB_ACT_PITCH, AU_IC_NEXT, LIB_ACT_NEXT);
    if (pinnable) {
        // Its own tap, so the row does not play. Accent when pinned, like the
        // player's toggles when on. 24 px clear of the disc on a row with no
        // queue buttons, so a tap that lands a little left of it still plays;
        // left of the queue buttons on a row that has them.
        lv_obj_t* pin = auraIconBtn(row, -1, -1, 40, AU_FILL_NONE, &font_aura_24, pinned ? AU_ACCENT : AU_TEXT3,
                                    AU_IC_STAR, pinClick, past_cap ? (void*)1 : NULL);
        lv_obj_align(pin, LV_ALIGN_RIGHT_MID, -SX(pin_right), 0);
    }
    return true;
}

// Appends one page of DIDL rows, containers and items in document order.
// Returns how many were added.
static int addRows(lv_obj_t* list, const String& didl) {
    // What the speaker is playing, to mark its row. One hold per page.
    String now_uri;
    SonosDevice* d = sonos.getCurrentDevice();
    if (d && sonos.getDeviceMutex() &&
        xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(150)) == pdTRUE) {
        now_uri = d->currentURI;
        xSemaphoreGive(sonos.getDeviceMutex());
    }
    // Play next is offered per page, from the same snapshot. Its tap asks again.
    const bool next_ok = d && playNextBlocked(now_uri) == NULL;

    int searchPos = 0, count = 0;
    while (searchPos < (int)didl.length()) {
        int containerPos = didl.indexOf("<container", searchPos);
        int itemPos      = didl.indexOf("<item", searchPos);
        if (containerPos < 0 && itemPos < 0) break;

        const bool isContainer = containerPos >= 0 && (itemPos < 0 || containerPos < itemPos);
        searchPos = isContainer ? containerPos : itemPos;
        int endPos = didl.indexOf(isContainer ? "</container>" : "</item>", searchPos);
        if (endPos < 0) break;
        const int endLen = isContainer ? 12 : 7;

        String itemXML = didl.substring(searchPos, endPos + endLen);
        searchPos = endPos + endLen;
        if (!addRow(list, itemXML, isContainer, now_uri, next_ok)) break;
        count++;
    }
    return count;
}

static void countShow(int shown, bool more) {
    char buf[32];
    if (more) {
        buf[0] = 0;   // the Load more row carries the count while there is more
    } else if (lib_depth == 0 && lib_root == "FV:2") {
        snprintf(buf, sizeof(buf), tr("%d saved"), shown);
    } else {
        snprintf(buf, sizeof(buf), shown == 1 ? tr("%d item") : tr("%d items"), shown);
    }
    hdrRight(buf);
}

static void moreClick(lv_event_t* e);

static void moreAdd(lv_obj_t* list, int shown) {
    lib_more = auraTap(list, -1, -1, LIB_ROW_W, 44, AU_FILL_SURFACE, 22, moreClick, NULL);
    lv_obj_set_style_margin_top(lib_more, SY(6), LV_PART_MAIN);
    lv_obj_set_flex_flow(lib_more, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(lib_more, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(lib_more, SX(10), LV_PART_MAIN);
    auraIcon(lib_more, &font_aura_24, AU_TEXT2, AU_IC_PLUS);
    lib_more_lbl   = auraLabel(lib_more, &font_text_14, AU_TEXT, tr("Load more"), 0);
    lib_more_count = auraLabel(lib_more, &font_text_14, AU_TEXT3, "", 0);
    lv_label_set_text_fmt(lib_more_count, tr("· %d shown"), shown);
}

static void moreClick(lv_event_t* e) {
    (void)e;
    if (!lib_body || !lib_more) return;
    lv_label_set_text(lib_more_lbl, tr("Loading"));
    lv_obj_set_hidden(lib_more_count, true);
    paintNow();

    String didl = sonos.browseContent(lib_cur_id.c_str(), lib_offset, LIB_PAGE);
    Serial.printf("[LIBRARY] ID=%s start=%d DIDL length=%d\n",
                  lib_cur_id.c_str(), lib_offset, didl.length());
    // An empty later page just means the end: the rows already shown are valid.
    int got = didl.length() ? addRows(lib_body, didl) : 0;
    lib_offset += got;

    if (got == LIB_PAGE) {
        // Rows were appended after the button; move it back to the end.
        lv_obj_move_to_index(lib_more, -1);
        lv_label_set_text(lib_more_lbl, tr("Load more"));
        lv_label_set_text_fmt(lib_more_count, tr("· %d shown"), lib_offset);
        lv_obj_set_hidden(lib_more_count, false);
    } else {
        // This handler is running on the button: hide it now, delete it later.
        lv_obj_t* m = lib_more;
        lib_more = lib_more_lbl = lib_more_count = nullptr;
        lv_obj_set_hidden(m, true);
        lv_obj_delete_async(m);
    }
    countShow(lib_offset, got == LIB_PAGE);
    Serial.printf("[LIBRARY] +%d rows, free heap: %d bytes\n", got, esp_get_free_heap_size());
}

static const char* emptyReason(void) {
    if (lib_depth == 0) {
        for (int i = 0; i < LIB_SOURCE_COUNT; i++)
            if (lib_root == LIB_SOURCES[i].browseID) return tr(LIB_SOURCES[i].empty);
    }
    return tr("This folder is empty.");
}

// Show container `id` from its first page. The trail (lib_depth / the stack)
// is the caller's business.
static void listOpen(const String& id, const String& title) {
    lib_home      = false;
    lib_cur_id    = id;
    lib_cur_title = title;
    lib_offset    = 0;

    String crumb = crumbText();
    hdrSet(crumb.c_str(), title.c_str(), "");
    loadingShow(tr("Loading"));
    paintNow();

    String didl = sonos.browseContent(id.c_str(), 0, LIB_PAGE);
    Serial.printf("[LIBRARY] ID=%s start=0 DIDL length=%d\n", id.c_str(), didl.length());

    const char* back = lib_depth == 0 ? tr("Back to Library") : tr("Back");
    if (didl.length() == 0) {
        // browseContent() returns "" only when the speaker did not answer; an
        // empty container is still a DIDL-Lite document.
        emptyShow(AU_IC_ALERT, tr("Could not load"), tr("The speaker did not answer. Try again in a moment."), back);
        return;
    }

    bodyRetire();
    lv_obj_t* list = auraScrollCol(lib_scr, 0, LIB_BODY_Y, 800, LIB_BODY_H, LIB_ROW_GAP);
    lv_obj_add_event_cb(list, bodyDeleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_style_pad_left(list, SX(16), LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(list, SY(8), LV_PART_MAIN);
    styleScroller(list);
    lib_body = list;

    int got = addRows(list, didl);
    lib_offset = got;
    if (got == 0) {
        emptyShow(AU_IC_FOLDER, tr("No items found"), emptyReason(), back);
        return;
    }
    // browseContent() does not return TotalMatches, so a full page is the
    // honest test for "more": at worst one Load more fetches nothing and goes.
    if (got == LIB_PAGE) moreAdd(list, got);
    countShow(got, got == LIB_PAGE);
    Serial.printf("[LIBRARY] +%d rows, free heap: %d bytes\n", got, esp_get_free_heap_size());
}

// Back: up one container, out to the home grid, or out to the player.
static void goBack(void) {
    if (lib_home) {
        if (scr_main) lv_screen_load(scr_main);
        return;
    }
    if (lib_depth > 0) {
        lib_depth--;
        listOpen(lib_stk_id[lib_depth], lib_stk_title[lib_depth]);
    } else {
        libEnterHome(true);
    }
}

static void emptyBack(lv_event_t* e) {
    (void)e;
    goBack();
}

// ============================================================================
// Home grid
// ============================================================================

// Browse("0") into lib_tiles, laid out in LIB_SOURCES order with unknown
// containers after. False when the speaker did not answer.
static bool tilesFetch(void) {
    lib_tile_n = 0;
    String didl = sonos.browseContent("0");
    Serial.printf("[LIBRARY] root DIDL length=%d\n", didl.length());
    if (didl.length() == 0) return false;

    static LibTile known[LIB_TILES_MAX];
    int8_t  known_rank[LIB_TILES_MAX];
    int known_n = 0;
    static LibTile other[LIB_TILES_MAX];
    int other_n = 0;

    int searchPos = 0;
    while (searchPos < (int)didl.length()) {
        int cPos = didl.indexOf("<container", searchPos);
        if (cPos < 0) break;
        int endPos = didl.indexOf("</container>", cPos);
        if (endPos < 0) break;
        String itemXML = didl.substring(cPos, endPos + 12);
        searchPos = endPos + 12;

        // A second decode: the DIDL arrives double-escaped, so "R&B" is still
        // "R&amp;B" after browseContent()'s pass.
        String title = sonos.decodeHTML(sonos.extractXML(itemXML, "dc:title"));
        int idStart = itemXML.indexOf("id=\"") + 4;
        int idEnd   = itemXML.indexOf("\"", idStart);
        String id   = itemXML.substring(idStart, idEnd);
        if (id.length() == 0) continue;
        if (id == "Q:") continue;   // see the note on LIB_SOURCES

        int src = -1;
        for (int i = 0; i < LIB_SOURCE_COUNT; i++) {
            if (id == LIB_SOURCES[i].rootID) { src = i; break; }
        }
        LibTile t;
        t.src = (int8_t)src;
        snprintf(t.browseID, sizeof(t.browseID), "%s", src >= 0 ? LIB_SOURCES[src].browseID : id.c_str());
        snprintf(t.label, sizeof(t.label), "%s", src >= 0 ? tr(LIB_SOURCES[src].label) : title.c_str());
        if (src >= 0 && known_n < LIB_TILES_MAX) {
            int at = known_n++;
            // Insertion sort by table order: the speaker lists them in its own.
            while (at > 0 && known_rank[at - 1] > src) {
                known[at] = known[at - 1];
                known_rank[at] = known_rank[at - 1];
                at--;
            }
            known[at] = t;
            known_rank[at] = (int8_t)src;
        } else if (src < 0 && other_n < LIB_TILES_MAX) {
            other[other_n++] = t;
        }
        Serial.printf("[LIBRARY] %s -> browse %s\n", t.label, t.browseID);
    }
    for (int i = 0; i < known_n && lib_tile_n < LIB_TILES_MAX; i++) lib_tiles[lib_tile_n++] = known[i];
    for (int i = 0; i < other_n && lib_tile_n < LIB_TILES_MAX; i++) lib_tiles[lib_tile_n++] = other[i];
    return true;
}

static void tileClick(lv_event_t* e) {
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);

    if (idx == LIB_TILE_LINEIN) {
        // Not in the browse tree at all ("AI:" returns nothing on S2): the
        // transport is pointed straight at x-rincon-stream:<rincon>.
        SonosDevice* d = sonos.getCurrentDevice();
        if (!d || wakeSwallow()) return;
        String rincon;
        if (sonos.getDeviceMutex() &&
            xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(150)) == pdTRUE) {
            rincon = d->rinconID;
            xSemaphoreGive(sonos.getDeviceMutex());
        }
        if (!rincon.length()) {
            hdrRight(tr("Speaker busy, try again"));
            return;
        }
        String uri = "x-rincon-stream:" + rincon;
        Serial.printf("[LIBRARY] Line-In -> %s\n", uri.c_str());
        hdrRight(tr("Starting playback"));
        paintNow();
        playFinished(sonos.playURI(uri.c_str(), ""));
        return;
    }

    if (idx < 0 || idx >= lib_tile_n) return;
    lib_depth = 0;
    lib_root  = lib_tiles[idx].browseID;
    listOpen(String(lib_tiles[idx].browseID), String(lib_tiles[idx].label));
}

static int lib_grid_y = 0;   // where the source tiles start: under the pins, 0 without

static void tileAdd(lv_obj_t* grid, int slot, const char* name, const char* glyph,
                    const char* blurb, int idx) {
    const int x = 16 + (slot % 3) * LIB_TILE_PITCH_X;
    const int y = lib_grid_y + (slot / 3) * LIB_TILE_PITCH_Y;
    lv_obj_t* t = auraTap(grid, x, y, LIB_TILE_W, LIB_TILE_H, AU_FILL_SURFACE, 20,
                          tileClick, (void*)(intptr_t)idx);
    lv_obj_t* d = disc(t, 16, 16, 48, AU_FILL_RAISED);
    lv_obj_center(auraIcon(d, &font_aura_24, AU_ACCENT, glyph));
    lv_obj_t* n = auraLabel(t, &font_text_20, AU_TEXT, name, 208);
    lv_obj_set_pos(n, SX(16), SY(76));
    lv_obj_t* b = auraLabel(t, &font_text_14, AU_TEXT3, blurb, 208);
    lv_obj_set_pos(b, SX(16), SY(104));
}

// A pinned tile: the list row's look (glyph square, then the name), and the
// row's "starting" look while its tap blocks.
static void pinTileLook(lv_obj_t* t, bool busy) {
    auraSetFill(t, busy ? AU_FILL_RAISED : AU_FILL_SURFACE);
    auraSetInk(lv_obj_get_child(t, 1), busy ? AU_ACCENT : AU_TEXT);
}

static void tilesShow(bool fetched_ok);

static void pinTileClick(lv_event_t* e) {
    lv_obj_t* t = (lv_obj_t*)lv_event_get_current_target(e);
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (wakeSwallow()) return;
    // Show it is working before the blocking lookup and play.
    pinTileLook(t, true);
    hdrRight(tr("Starting playback"));
    paintNow();
    const uint32_t gen = lib_pins_gen;
    const char* msg = auraPinPlay(idx);
    // A started play has left for the player; the body it retired is deleted
    // asynchronously, so the tile is still there to put back.
    if (lv_obj_is_valid(t)) pinTileLook(t, false);
    // Unpinned (gone from the speaker): redraw the home, so every tile's index
    // matches its pin again. The old body, this tile's, is deleted async.
    if (lib_pins_gen != gen && lib_home && lib_body) tilesShow(true);
    if (msg) hdrRight(msg);
}

// Pinned favourites over the source tiles, three to a row. Text only: no
// cover is fetched, so showing them costs nothing on the network. Returns the
// height they take, 0 when nothing is pinned.
static int pinTilesAdd(lv_obj_t* grid) {
    pinsLoad();
    for (int i = 0; i < lib_pin_n; i++) {
        const int x = 16 + (i % 3) * LIB_TILE_PITCH_X;
        const int y = (i / 3) * LIB_PIN_PITCH_Y;
        lv_obj_t* t = auraTap(grid, x, y, LIB_PIN_TILE_W, LIB_PIN_TILE_H, AU_FILL_SURFACE, 16,
                              pinTileClick, (void*)(intptr_t)i);
        // Child 0 the glyph square, child 1 the name (pinTileLook() reads it).
        lv_obj_t* sq = auraBox(t, 8, -1, -1, -1, AU_FILL_RAISED, 12);
        lv_obj_set_size(sq, SMIN(40), SMIN(40));
        lv_obj_align(sq, LV_ALIGN_LEFT_MID, SX(8), 0);
        lv_obj_center(auraIcon(sq, &font_aura_24, AU_ACCENT, AU_IC_STAR));
        lv_obj_t* n = auraLabel(t, &font_text_16, AU_TEXT, lib_pins[i].name, LIB_PIN_TILE_W - 64 - 12);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, SX(64), 0);
    }
    return lib_pin_n ? ((lib_pin_n + 2) / 3) * LIB_PIN_PITCH_Y : 0;
}

static void tilesShow(bool fetched_ok) {
    SonosDevice* d = sonos.getCurrentDevice();
    const bool linein = d && d->hasLineIn;
    if (lib_tile_n == 0 && !linein) {
        if (fetched_ok) emptyShow(AU_IC_FOLDER, tr("No sources found"), tr("This speaker offers nothing to browse."), NULL);
        else emptyShow(AU_IC_ALERT, tr("Could not load"), tr("The speaker did not answer. Try again in a moment."), NULL);
        return;
    }

    bodyRetire();
    lv_obj_t* grid = bodyPlain();
    // The grid starts 4 px lower than the lists; the body keeps one top edge.
    lv_obj_set_style_pad_top(grid, SY(4), LV_PART_MAIN);
    styleScroller(grid);

    lib_grid_y = pinTilesAdd(grid);
    int slot = 0;
    for (int i = 0; i < lib_tile_n; i++) {
        if (lib_tiles[i].src < 0) continue;
        const LibSource& s = LIB_SOURCES[lib_tiles[i].src];
        tileAdd(grid, slot++, tr(s.label), s.glyph, tr(s.blurb), i);
    }
    // Line-In sits after the known sources (the design's sixth tile) and before
    // anything unrecognised. Not cached: hasLineIn belongs to the speaker.
    if (linein) tileAdd(grid, slot++, tr("Line-In"), AU_IC_LINEIN, tr("Play what is plugged in"), LIB_TILE_LINEIN);
    for (int i = 0; i < lib_tile_n; i++) {
        if (lib_tiles[i].src >= 0) continue;
        tileAdd(grid, slot++, lib_tiles[i].label, AU_IC_FOLDER, tr("Browse this source"), i);
    }
}

static void libEnterHome(bool may_fetch) {
    lib_home  = true;
    lib_depth = 0;
    lib_root  = "";
    snapshotRoom();
    hdrSet(NULL, tr("Library"), lib_room);

    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) {
        emptyShow(AU_IC_SPEAKER, tr("No speaker selected"), tr("Choose a room on the player first."), NULL);
        return;
    }
    const uint32_t ip = (uint32_t)d->ip;
    if (lib_tiles_ok && lib_tiles_ip == ip) {
        tilesShow(true);
        return;
    }
    if (!may_fetch) return;

    loadingShow(tr("Loading"));
    paintNow();
    const bool ok = tilesFetch();
    // Remember only a real answer, so a timeout is retried on the next open.
    lib_tiles_ok = ok && lib_tile_n > 0;
    lib_tiles_ip = ip;
    tilesShow(ok);
}

// Straight into Favorites (the idle player's Favorites pill), with the same
// trail as tapping its tile: the crumb reads "Library" and Back goes home.
// One Browse of FV:2, the call the tile makes; Browse("0") is not needed to
// open it, so it waits for the first Back like any other first open.
static void libEnterFavorites(void) {
    if (!sonos.getCurrentDevice()) {
        libEnterHome(true);   // says "No speaker selected"
        return;
    }
    snapshotRoom();           // the bar's "nothing playing" line reads it
    lib_depth = 0;
    lib_root  = LIB_SOURCES[0].browseID;   // row 0 is Favorites
    listOpen(String(LIB_SOURCES[0].browseID), String(tr(LIB_SOURCES[0].label)));
}

// ============================================================================
// Now-playing bar
// ============================================================================

// The cover is a second view of the player's art (G15): art_dsc is rewritten in
// place, so the pointer never changes and LVGL cannot notice new pixels. Re-bind
// whenever art_buffer_url (set only where pixels are copied in) moves on, and
// follow the player's own decision to show art at all.
static void barArt(bool have) {
    const bool show = have && art_dsc.data != nullptr && img_album && !lv_obj_is_hidden(img_album);
    if (!show) {
        bar_art_key = "";
        lv_obj_set_hidden(bar_art, true);
        lv_obj_set_hidden(bar_note, false);
        return;
    }
    if (!art_mutex || xSemaphoreTake(art_mutex, 0) != pdTRUE) return;   // art task busy: next tick
    String key = art_buffer_url;
    xSemaphoreGive(art_mutex);
    if (key != bar_art_key || lv_obj_is_hidden(bar_art)) {
        bar_art_key = key;
        lv_image_set_src(bar_art, &art_dsc);
        lv_obj_invalidate(bar_art);
    }
    lv_obj_set_hidden(bar_art, false);
    lv_obj_set_hidden(bar_note, true);
}

static void barWrite(void) {
    if (!bar_title) return;
    // ui_title / ui_artist / ui_playing are updateUI()'s caches. They live on
    // this thread, so reading them needs no lock, and the bar says exactly what
    // the player would.
    const bool have = ui_title.length() > 0;
    const int state = have ? 1 : 0;
    if (state != bar_state) {
        bar_state = state;
        auraSetInk(bar_artist, have ? AU_ACCENT : AU_TEXT3);
        auraSetFill(bar_play, have ? AU_FILL_ACCENT : AU_FILL_RAISED);
        auraSetInk(lv_obj_get_child(bar_play, 0), have ? AU_ON_ACCENT : AU_TEXT3);
        auraSetInk(lv_obj_get_child(bar_next, 0), have ? AU_TEXT : AU_LINE);
    }
    if (have) {
        setText(bar_title, ui_title.c_str());
        setText(bar_artist, ui_artist.c_str());
    } else {
        setText(bar_title, tr("Nothing playing"));
        setText(bar_artist, lib_room[0] ? lib_room : tr("Pick something to play"));
    }
    setText(lv_obj_get_child(bar_play, 0), ui_playing ? AU_IC_PAUSE : AU_IC_PLAY);

    // Progress: the last reading plus the time since, while playing. Scalars,
    // read lock-free. Radio and line-in have no duration and no bar.
    SonosDevice* d = sonos.getCurrentDevice();
    const int dur = d ? d->durationSeconds : 0;
    if (!have || dur <= 0) {
        lv_obj_set_hidden(bar_track, true);
    } else {
        int64_t pos_ms = (int64_t)d->relTimeSeconds * 1000;
        const uint32_t read_ms = d->posReadMs;
        if (ui_playing && read_ms) pos_ms += (int64_t)(millis() - read_ms);
        const int64_t dur_ms = (int64_t)dur * 1000;
        if (pos_ms < 0) pos_ms = 0;
        if (pos_ms > dur_ms) pos_ms = dur_ms;
        const int32_t px = (int32_t)((int64_t)SX(LIB_BAR_TEXT_W) * pos_ms / dur_ms);
        if (px != bar_fill_px) {
            bar_fill_px = px;
            lv_obj_set_width(bar_fill, px);
        }
        lv_obj_set_hidden(bar_track, false);
    }
    barArt(have);
}

static void barTick(lv_timer_t* t) {
    (void)t;
    if (lv_screen_active() != lib_scr) return;
    barWrite();
}

static void barOpen(lv_event_t* e) {
    (void)e;
    if (scr_main) lv_screen_load(scr_main);
}

static void barPlay(lv_event_t* e) {
    // Queued commands: commandQueue exists once a device does (G7).
    if (!sonos.getCurrentDevice() || wakeSwallow()) return;
    ev_play(e);
}

static void barNext(lv_event_t* e) {
    if (!sonos.getCurrentDevice() || wakeSwallow()) return;
    ev_next(e);
}

static void barBuild(void) {
    lv_obj_t* bar = auraTap(lib_scr, LIB_BAR_X, LIB_BAR_Y, LIB_BAR_W, LIB_BAR_H, AU_FILL_SURFACE, 20,
                            barOpen, NULL);

    // Square cover: SMIN, so it stays square on the 7".
    bar_cover = auraBox(bar, 8, 8, -1, -1, AU_FILL_RAISED, 0);
    lv_obj_set_size(bar_cover, SMIN(64), SMIN(64));
    bar_note = auraIcon(bar_cover, &font_aura_24, AU_TEXT3, AU_IC_MUSIC);
    lv_obj_center(bar_note);
    // The decoded art is ART_PX square; scale it into the tile. No src yet:
    // art_dsc is all zeroes until the first cover, and binding it early made
    // LVGL cache an unusable descriptor (the sidebar dock learnt this).
    bar_art = lv_image_create(bar_cover);
    lv_obj_remove_flag(bar_art, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_scale(bar_art, (LV_SCALE_NONE * SMIN(64)) / ART_PX);
    lv_obj_set_size(bar_art, SMIN(64), SMIN(64));
    lv_obj_center(bar_art);
    lv_obj_set_hidden(bar_art, true);

    bar_title = auraLabel(bar, &font_text_20, AU_TEXT, "", LIB_BAR_TEXT_W);
    lv_obj_set_pos(bar_title, SX(LIB_BAR_TEXT_X), SY(13));
    bar_artist = auraLabel(bar, &font_text_16, AU_ACCENT, "", LIB_BAR_TEXT_W);
    lv_obj_set_pos(bar_artist, SX(LIB_BAR_TEXT_X), SY(43));

    bar_track = auraBox(bar, LIB_BAR_TEXT_X, LIB_BAR_H - 9, LIB_BAR_TEXT_W, 3, AU_FILL_RAISED, 999);
    bar_fill  = auraBox(bar_track, 0, 0, -1, -1, AU_FILL_ACCENT, 999);
    lv_obj_set_size(bar_fill, 0, lv_pct(100));
    lv_obj_set_hidden(bar_track, true);

    bar_next = auraIconBtn(bar, LIB_BAR_W - 16 - 56, 12, 56, AU_FILL_NONE, &font_aura_32, AU_TEXT,
                           AU_IC_NEXT, barNext, NULL);
    bar_play = auraIconBtn(bar, LIB_BAR_W - 16 - 56 - 8 - 56, 12, 56, AU_FILL_ACCENT, &font_aura_32,
                           AU_ON_ACCENT, AU_IC_PAUSE, barPlay, NULL);
}

// ============================================================================
// Screen lifecycle
// ============================================================================

// Every arrival starts at the home grid (auraOpenLibrary), or in Favorites
// when auraOpenFavorites() asked for it. The screen is
// already active here, so the whole of it is invalidated before the first paint - otherwise
// lv_refr_now() would redraw only what changed, over the player's pixels.
static void libLoaded(lv_event_t* e) {
    (void)e;
    bar_state = -1;
    bar_art_key = "";
    bar_fill_px = -1;
    lv_obj_invalidate(lib_scr);
    if (lib_want_fav) {
        lib_want_fav = false;
        libEnterFavorites();
    } else {
        libEnterHome(true);
    }
    barWrite();
    if (!bar_timer) bar_timer = lv_timer_create(barTick, 500, NULL);
}

// Leaving: stop the bar and give back the rows' PSRAM. The next arrival
// rebuilds from home anyway.
static void libUnloaded(lv_event_t* e) {
    (void)e;
    if (bar_timer) {
        lv_timer_delete(bar_timer);
        bar_timer = nullptr;
    }
    bodyRetire();
    lib_home = true;
}

static void libDeleted(lv_event_t* e) {
    (void)e;
    if (bar_timer) {
        lv_timer_delete(bar_timer);
        bar_timer = nullptr;
    }
    lib_scr = hdr_crumb = hdr_title = hdr_right = nullptr;
    lib_body = lib_more = lib_more_lbl = lib_more_count = nullptr;
    bar_cover = bar_note = bar_art = bar_title = bar_artist = nullptr;
    bar_track = bar_fill = bar_play = bar_next = nullptr;
}

static void backClick(lv_event_t* e) {
    (void)e;
    goBack();
}

void createAuraLibrary(void) {
    if (lib_scr) return;
    auraInit();

    lib_scr = auraScreen();

    auraIconBtn(lib_scr, 16, 16, 48, AU_FILL_SURFACE, &font_aura_24, AU_TEXT2, AU_IC_ARROW_L,
                backClick, NULL);
    hdr_crumb = auraLabel(lib_scr, &font_text_14, AU_TEXT3, "", 500);
    lv_obj_set_pos(hdr_crumb, SX(80), SY(14));
    hdr_title = auraLabel(lib_scr, &font_text_24, AU_TEXT, tr("Library"), 700);
    lv_obj_set_pos(hdr_title, SX(80), SY(25));
    hdr_right = auraLabel(lib_scr, &font_text_14, AU_TEXT3, "", 300);
    lv_obj_set_pos(hdr_right, SX(484), SY(30));
    lv_obj_set_style_text_align(hdr_right, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_hidden(hdr_crumb, true);

    barBuild();

    // Nothing is fetched here: this runs in setup(), before the speaker is
    // necessarily known. The first open does the one Browse("0").
    lv_obj_add_event_cb(lib_scr, libLoaded,   LV_EVENT_SCREEN_LOADED,   NULL);
    lv_obj_add_event_cb(lib_scr, libUnloaded, LV_EVENT_SCREEN_UNLOADED, NULL);
    lv_obj_add_event_cb(lib_scr, libDeleted,  LV_EVENT_DELETE,          NULL);
}

void auraOpenLibrary(void) {
    if (!lib_scr) return;
    if (lv_screen_active() == lib_scr) {
        libEnterHome(true);
        return;
    }
    lv_screen_load(lib_scr);
}

void auraOpenFavorites(void) {
    if (!lib_scr) return;
    if (lv_screen_active() == lib_scr) {
        libEnterFavorites();
        return;
    }
    lib_want_fav = true;
    lv_screen_load(lib_scr);
    // A load that did not happen must not leave the flag for the next one.
    lib_want_fav = false;
}
