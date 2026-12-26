/**
 * Aura drawers - Rooms, Queue and the Sleep timer.
 *
 * A drawer is a 348 px panel against the right edge, full height, over a 66 %
 * black scrim that closes it when tapped. The cover stays where it is under the
 * scrim, so the screen never loses its place (design2/screens/Overlays.py).
 *
 * ── Lifecycle ───────────────────────────────────────────────────────────────
 * Amber builds its overlays once per player and hides them. These are BUILT
 * when they open and DELETED when they close, on whatever screen is active -
 * the Aura player, Immersive's player or a clock face - so nothing in here can
 * outlive the screen it was drawn on:
 *   - the root (the scrim) is a child of lv_screen_active(), everything else
 *     is inside it, so one lv_obj_delete() takes the lot;
 *   - LV_EVENT_SCREEN_UNLOAD_START on that screen closes it (screensaver,
 *     Settings, a theme switch), and the root's delete handler takes that
 *     callback off the screen again;
 *   - the root's LV_EVENT_DELETE nulls every static below, whichever path
 *     deleted it. It checks the target is the CURRENT root, so a late delete
 *     of an old one cannot null a drawer opened after it.
 *
 * ── Data ────────────────────────────────────────────────────────────────────
 * Device Strings are copied under deviceMutex one row at a time, then LVGL is
 * touched from the copies (the v2.1.1 String-race rule). Group changes, the
 * topology read and discovery are blocking calls on this thread, made the way
 * Groups makes them: status text, lv_refr_now(), then the call. The queue is a
 * 10-track window the polling task fetches on request; this file only raises
 * queue_fetch_requested and redraws when UPDATE_QUEUE comes back through
 * auraDrawersNotify().
 */
#include "ui_common.h"
#include "i18n.h"
#include "ui_fonts.h"
#include "aura.h"
#include "aura_ui.h"
#include "sleep_timer.h"
#include "ui_battery.h"
#include <string.h>

// ── Geometry, 800x480 design px ─────────────────────────────────────────────
#define DR_X        452                     // the drawer's left edge
#define DR_W        348
#define DR_PAD      20
#define DR_IW       (DR_W - 2 * DR_PAD)     // 308: the inner width
#define DR_ROW_X    8                       // rows run almost edge to edge
#define DR_ROW_W    (DR_W - 2 * DR_ROW_X)   // 332
#define DR_BODY_Y   80
#define DR_RADIUS   24
// The panel is drawn this much wider than the screen allows, so its right-hand
// corners fall outside the scrim (which clips it) and only the left ones round.
#define DR_OVERHANG 48

#define DR_LOCK_MS          150    // one-shot list builds, as the legacy ui_devices_screen.cpp (deleted in 2.5.0)
#define DR_TICK_MS          1000
#define RM_VOL_HOLD_MS      3000   // after a release, until the poll has caught up
#define Q_CLEAR_ARM_MS      4000
#define Q_PLAY_DEBOUNCE_MS  1500   // as ev_queue_item
#define Q_PAGE_GIVEUP_MS    10000  // a page the polling task never fetched (DMA gate)

enum DrKind { DR_NONE = 0, DR_ROOMS, DR_QUEUE, DR_SLEEP };

// ── State. Every pointer is nulled by onRootDelete(). ───────────────────────
static DrKind      dr_kind    = DR_NONE;
static lv_obj_t*   dr_root    = nullptr;   // the scrim; everything else is inside it
static lv_obj_t*   dr_screen  = nullptr;   // the screen it was opened on
static lv_obj_t*   dr_panel   = nullptr;
static lv_obj_t*   dr_sub     = nullptr;   // the header's second line
static lv_obj_t*   dr_list    = nullptr;   // Rooms / Queue rows
static lv_timer_t* dr_timer   = nullptr;
static bool        dr_dirty   = false;     // a refresh was skipped under a finger

// Rooms
static lv_obj_t*   rm_vol_slider = nullptr;   // the selected room's (or group's) volume
static lv_obj_t*   rm_vol_lbl    = nullptr;
static lv_obj_t*   rm_scan_lbl   = nullptr;
static bool        rm_dragging   = false;
static uint32_t    rm_release_ms = 0;
static int         rm_coord_idx  = -1;        // coordinator of the selected room's group
// Where the Rooms list is drawn now: the drawer, or Settings > Speakers.
typedef struct {
    lv_obj_t* list;   // where the rows go
    lv_obj_t* sub;    // a status line the actions write to (may be null)
    int       w;      // the rows' width, design px
    bool      drawer; // the Rooms drawer (true) or Settings > Speakers
} RoomsHost;
static RoomsHost rm_host = { nullptr, nullptr, 0, false };
static bool      rm_dirty = false;               // a refresh was skipped under a finger
static int8_t    rm_members[MAX_SONOS_DEVICES];  // the selected group's other rooms
static int       rm_member_n = 0;
// Each room's own volume, under the group's - the drawer only, and only while
// the selected room is grouped. A row's slider stays greyed out and untouchable
// until its room's own level has been read (roomsOwnSync()); a room whose read
// failed keeps it that way, with "--" for the level.
typedef struct {
    lv_obj_t* row;
    lv_obj_t* slider;
    lv_obj_t* lbl;
    int       idx;    // devices[] index
} RoomOwnVol;
static RoomOwnVol rm_own[MAX_SONOS_DEVICES];
static int        rm_own_n = 0;
static uint32_t   rm_own_release_ms = 0;
static uint32_t   rm_own_sig = 0;        // the group whose rooms were last asked for; 0 none
static bool       rm_own_armed = false;  // roomsOpen() has made the first read

// Queue
enum { Q_SCROLL_KEEP = 0, Q_SCROLL_CURRENT, Q_SCROLL_TOP, Q_SCROLL_BOTTOM };
static lv_obj_t*   q_shuffle_ico = nullptr;
static lv_obj_t*   q_clear_ico   = nullptr;
static lv_obj_t*   q_clear_lbl   = nullptr;
static lv_obj_t*   q_page_lbl    = nullptr;   // the page row waiting for its window
static uint32_t    q_clear_armed_ms = 0;
static int         q_shuffle_shown  = -1;
static int         q_scroll_mode    = Q_SCROLL_KEEP;
static int         q_req_start      = -1;     // the window asked for, 0-based; -1 = none
static int         q_req_dir        = 0;      // 0 centred, -1 earlier, +1 later
static uint32_t    q_req_ms         = 0;
static uint32_t    q_last_play_ms   = 0;      // debounce only; survives a close on purpose

// Sleep
static const int   kSleepMin[5] = { 15, 30, 45, 60, 90 };
static lv_obj_t*   sl_pick  = nullptr;        // no timer: the presets
static lv_obj_t*   sl_armed = nullptr;        // a timer runs
static lv_obj_t*   sl_left  = nullptr;        // "28"
static lv_obj_t*   sl_at    = nullptr;        // "Music stops at 22:15"
static lv_obj_t*   sl_tiles[5] = { nullptr };
static int         sl_sel   = -2;             // the tile painted as current

// The scrim is the one colour here that is not a palette role.
static lv_style_t  st_scrim;
static bool        st_scrim_ready = false;

static void roomsFill(void);
static void queueFill(void);
static void sleepPaint(void);

// ── Small helpers ───────────────────────────────────────────────────────────
static void setText(lv_obj_t* l, const char* t) {
    if (l && strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

static void setHidden(lv_obj_t* o, bool hidden) {
    if (!o || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if (hidden) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// The tap that wakes a dark screen at night is delivered as a normal press
// (gap G10). Anything here that changes what the speakers do ignores it, the
// way the clock does, and consumes the stamp so the next tap works.
static bool justWoke(void) {
    const uint32_t w = night_wake_ms;
    if (w && millis() - w < NIGHT_WAKE_GRACE_MS) {
        night_wake_ms = 0;
        return true;
    }
    return false;
}

// True while a finger is down inside `area`. lv_indev_get_active_obj() is only
// set while LVGL is processing input, and these refreshes arrive from
// processUpdates() and the drawer's timer, so ask the pointer itself.
static bool fingerOn(lv_obj_t* area) {
    if (!area) return false;
    lv_area_t a;
    lv_obj_get_coords(area, &a);
    for (lv_indev_t* i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i)) {
        if (lv_indev_get_type(i) != LV_INDEV_TYPE_POINTER) continue;
        if (lv_indev_get_state(i) != LV_INDEV_STATE_PRESSED) continue;
        lv_point_t p;
        lv_indev_get_point(i, &p);
        if (p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2) return true;
    }
    return false;
}

// Device String -> fixed buffer, or the IP when the lock is busy. `degraded`
// stops later rows paying the wait again (ui_groups_screen.cpp).
static void deviceName(SonosDevice* d, char* out, size_t n, bool* degraded, uint32_t wait_ms) {
    SemaphoreHandle_t dm = sonos.getDeviceMutex();
    if (!*degraded && dm && xSemaphoreTake(dm, pdMS_TO_TICKS(wait_ms)) == pdTRUE) {
        strlcpy(out, d->roomName.c_str(), n);
        xSemaphoreGive(dm);
    } else {
        *degraded = true;
        strlcpy(out, d->ip.toString().c_str(), n);
    }
}

// A raised pill: optional glyph + label, centred.
static lv_obj_t* pill(lv_obj_t* parent, int x, int y, int w, int h, const char* glyph,
                      const lv_font_t* font, const char* txt, lv_event_cb_t cb,
                      lv_obj_t** ico_out, lv_obj_t** lbl_out) {
    lv_obj_t* b = auraTap(parent, x, y, w, h, AU_FILL_RAISED, h / 2, cb, nullptr);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b, SX(10), LV_PART_MAIN);
    lv_obj_t* ico = glyph ? auraIcon(b, &font_aura_24, AU_TEXT2, glyph) : nullptr;
    lv_obj_t* lbl = auraLabel(b, font, AU_TEXT, txt, 0);
    if (ico_out) *ico_out = ico;
    if (lbl_out) *lbl_out = lbl;
    return b;
}

// ── Shell: scrim, panel, header ─────────────────────────────────────────────
static void onScreenUnload(lv_event_t*) {
    auraCloseDrawer();
}

static void onRootDelete(lv_event_t* e) {
    if ((lv_obj_t*)lv_event_get_target(e) != dr_root) return;
    // Safe even when the screen itself is being deleted: LVGL empties a dying
    // screen's event list before it deletes the children, so this finds nothing.
    if (dr_screen) lv_obj_remove_event_cb(dr_screen, onScreenUnload);
    if (dr_timer) lv_timer_delete(dr_timer);
    dr_timer = nullptr;
    dr_kind = DR_NONE;
    dr_root = dr_screen = dr_panel = dr_sub = dr_list = nullptr;
    dr_dirty = false;
    if (rm_host.drawer) {
        rm_host = { nullptr, nullptr, 0, false };
        rm_vol_slider = rm_vol_lbl = rm_scan_lbl = nullptr;
        rm_dragging = false;
        rm_dirty = false;
        // Nothing is read for a drawer that is gone: drop what still waits.
        if (rm_own_armed && rm_own_sig) sonos.readRoomVolumes(0, false);
        rm_own_n = 0;
        rm_own_sig = 0;
        rm_own_armed = false;
    }
    q_shuffle_ico = q_clear_ico = q_clear_lbl = q_page_lbl = nullptr;
    q_clear_armed_ms = 0;
    q_shuffle_shown = -1;
    q_scroll_mode = Q_SCROLL_KEEP;
    q_req_start = -1;
    sl_pick = sl_armed = sl_left = sl_at = nullptr;
    for (lv_obj_t*& t : sl_tiles) t = nullptr;
    sl_sel = -2;
}

static void onScrimClick(lv_event_t* e) {
    if ((lv_obj_t*)lv_event_get_target(e) == dr_root) auraCloseDrawer();
}

static void onCloseBtn(lv_event_t*) {
    auraCloseDrawer();
}

static void onTick(lv_timer_t*);

static bool openShell(DrKind kind, const char* title) {
    auraCloseDrawer();
    lv_obj_t* scr = lv_screen_active();
    if (!scr) return false;

    if (!st_scrim_ready) {
        lv_style_init(&st_scrim);
        lv_style_set_bg_color(&st_scrim, lv_color_hex(AURA_HEX_SCRIM));
        lv_style_set_bg_opa(&st_scrim, AURA_SCRIM_OPA);
        st_scrim_ready = true;
    }

    dr_root = auraBox(scr, 0, 0, 800, 480, AU_FILL_NONE, 0);
    lv_obj_add_style(dr_root, &st_scrim, LV_PART_MAIN);
    lv_obj_add_flag(dr_root, LV_OBJ_FLAG_CLICKABLE);
    // A swipe inside the drawer must not reach the screen's own gestures.
    lv_obj_remove_flag(dr_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(dr_root, onScrimClick, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(dr_root, onRootDelete, LV_EVENT_DELETE, nullptr);
    dr_screen = scr;
    lv_obj_add_event_cb(scr, onScreenUnload, LV_EVENT_SCREEN_UNLOAD_START, nullptr);
    dr_kind = kind;

    dr_panel = auraBox(dr_root, DR_X, 0, DR_W + DR_OVERHANG, 480, AU_FILL_SURFACE, DR_RADIUS);
    // Clickable so a tap on the panel's empty space stops here and never
    // reaches the scrim underneath, which would close the drawer.
    lv_obj_add_flag(dr_panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(dr_panel, LV_OBJ_FLAG_GESTURE_BUBBLE);

    lv_obj_t* t = auraLabel(dr_panel, &font_text_20, AU_TEXT, title, 220);
    lv_obj_set_pos(t, SX(DR_PAD), SY(22));
    dr_sub = auraLabel(dr_panel, &font_text_14, AU_TEXT3, "", 240);
    lv_obj_set_pos(dr_sub, SX(DR_PAD), SY(50));
    auraIconBtn(dr_panel, DR_W - DR_PAD - 44, 20, 44, AU_FILL_RAISED, &font_aura_24, AU_TEXT2,
                AU_IC_X, onCloseBtn, nullptr);

    dr_timer = lv_timer_create(onTick, DR_TICK_MS, nullptr);
    lv_obj_move_foreground(dr_root);
    return true;
}

// The scrolling body. Clickable, so a drag that starts between rows (or on
// a row's non-interactive part) still scrolls it rather than landing on the panel.
static lv_obj_t* bodyList(int h, int gap) {
    lv_obj_t* l = auraScrollCol(dr_panel, DR_ROW_X, DR_BODY_Y, DR_ROW_W, h, gap);
    lv_obj_add_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    return l;
}

// ════════════════════════════════════════════════════════════════════════════
// Rooms
// ════════════════════════════════════════════════════════════════════════════
// Groups, the way the Sonos app shows them: each group a heading - its
// coordinator's name - with the rooms that follow it listed underneath on a
// tree line. The group this panel controls comes first, on its own card, with
// its volume, an Ungroup pill and a remove control on every member; each other
// group follows with its rooms, every heading and room carrying an add control
// that brings it into ours (a heading brings its whole group, as Groups did).
// Tapping a heading or a room makes it the one the player controls. Every row
// carries its battery when the speaker has one (#165).
//
// The same list is drawn in Settings > Speakers at that page's width; rm_host
// says where it is drawn now, and every fill and action draws there.
//
// Volume: only the selected group has a slider. updateVolume() polls only the
// selected device (the group volume while it is grouped), every other room's
// `volume` is the placeholder 50 from discovery, and SetDeviceVolume on a
// grouped room moves the whole group. A slider on any other row would show a
// level nobody measured and move rooms nobody touched, so those rows show what
// they are doing instead.
//
// Inside the selected group, the drawer also gives each room its own small
// slider under the group's. Those levels are read for the purpose - one
// GetVolume per room when the drawer opens, the group changes or the group
// slider is let go (readRoomVolumes()) - and set with setRoomVolume(), which
// moves that room alone. Not polled, and not in Settings > Speakers.
enum { RM_ACT_NONE = 0, RM_ACT_JOIN, RM_ACT_LEAVE, RM_ACT_UNGROUP };
#define RM_UD(idx, act) ((void*)(intptr_t)(((act) << 8) | ((idx) & 0xFF)))

#define RM_HEAD_H    64
#define RM_MEMBER_H  52
#define RM_VOL_H     44
#define RM_OWN_H     44     // a room's own volume: its name, the slider under it
#define RM_DISC      40     // the heading's glyph disc, at x 12
#define RM_GUIDE_X   31     // the tree line, under the disc's centre
#define RM_NAME_X    64
#define RM_MEMBER_X  56
#define RM_ACT_D     36     // the add / remove disc
#define RM_ACT_W     48     // its column, at the row's right edge
#define RM_UNGROUP_W 96


static void roomsStatus(const char* t) {
    if (rm_host.sub) setText(rm_host.sub, t);
}

static void onRoomGroup(lv_event_t* e) {
    const int ud  = (int)(intptr_t)lv_event_get_user_data(e);
    const int idx = ud & 0xFF;
    const int act = ud >> 8;
    if (act == RM_ACT_NONE || justWoke() || sonos.isDiscovering()) return;
    if (act == RM_ACT_JOIN && rm_coord_idx < 0) return;
    if (!sonos.getCurrentDevice()) return;

    char msg[80];
    if (act == RM_ACT_UNGROUP) {
        snprintf(msg, sizeof(msg), tr("Ungrouping..."));
    } else {
        SonosDevice* d = sonos.getDevice(idx);
        if (!d) return;
        char name[48];
        bool degraded = false;
        deviceName(d, name, sizeof(name), &degraded, DR_LOCK_MS);
        snprintf(msg, sizeof(msg), act == RM_ACT_JOIN ? tr("Adding %s...") : tr("Removing %s..."), name);
    }
    roomsStatus(msg);
    lv_refr_now(NULL);

    // Cascade, as Groups does: a room that leads its own group brings it along
    // rather than stranding its members behind a coordinator that has moved.
    if (act == RM_ACT_JOIN)       sonos.joinGroupCascade(idx, rm_coord_idx);
    else if (act == RM_ACT_LEAVE) sonos.leaveGroup(idx);
    else {
        // A copy: roomsFill() below rewrites rm_members.
        int8_t m[MAX_SONOS_DEVICES];
        const int n = rm_member_n;
        memcpy(m, rm_members, sizeof(m));
        for (int i = 0; i < n; i++) sonos.leaveGroup(m[i]);
    }
    vTaskDelay(pdMS_TO_TICKS(500));
    sonos.updateGroupInfo();
    if (rm_host.list) roomsFill();
}

static void onRoomSelect(lv_event_t* e) {
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (sonos.isDiscovering() || !sonos.getDevice(idx)) return;
    // The Speakers screen's sequence. selectDevice() asks for the sleep timer
    // again and caches the choice in NVS (legal here: this stack is internal);
    // the polling task picks the room up on its next cycle and updateUI()
    // repaints the player, the queue window following the new track number.
    sonos.selectDevice(idx);
    sonos.startTasks();
    if (rm_host.drawer) auraCloseDrawer();
    else if (rm_host.list) roomsFill();   // Settings: stay, with the new room on top
}

// The selected group's rooms (its coordinator and rm_members, as the last
// roomsFill() found them) as device-index bits. `sig` also covers their
// addresses, so a search that re-indexes the list counts as a change. Both 0
// when the selected room is on its own.
static uint32_t roomsOwnMask(uint32_t* sig) {
    *sig = 0;
    if (rm_coord_idx < 0 || rm_coord_idx >= MAX_SONOS_DEVICES || rm_member_n == 0) return 0;
    uint32_t mask = 1UL << rm_coord_idx;
    for (int i = 0; i < rm_member_n; i++)
        if (rm_members[i] >= 0) mask |= 1UL << rm_members[i];
    uint32_t h = mask;
    for (int i = 0; i < MAX_SONOS_DEVICES; i++) {
        if (!(mask & (1UL << i))) continue;
        SonosDevice* d = sonos.getDevice(i);
        if (d) h = h * 31u + (uint32_t)d->ip;
    }
    *sig = h ? h : 1;
    return mask;
}

// Ask for each room's own level, one GetVolume per room on the network task.
// `forget`: show nothing older than this request (the drawer just opened).
static void roomsOwnRead(bool forget) {
    uint32_t sig;
    const uint32_t mask = roomsOwnMask(&sig);
    const uint32_t was = rm_own_sig;
    rm_own_sig = sig;
    if (mask) {
        Serial.printf("[GVOL] Rooms drawer: group of %d - reading each room's own volume\n",
                      __builtin_popcount(mask));
        sonos.readRoomVolumes(mask, forget);
    } else if (was) {
        sonos.readRoomVolumes(0, false);   // no group any more: drop what still waits
    }
}

static void onRoomVol(lv_event_t* e) {
    const lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* s = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_PRESSED) {
        rm_dragging = true;
    } else if (code == LV_EVENT_VALUE_CHANGED) {
        // The readout only. A command per pixel of travel would flood the
        // 10-deep command queue.
        if (rm_vol_lbl) lv_label_set_text_fmt(rm_vol_lbl, "%d", (int)lv_slider_get_value(s));
    } else if (code == LV_EVENT_RELEASED) {
        rm_dragging = false;
        rm_release_ms = millis();
        // setVolume() is group-aware: a grouped room gets SetGroupVolume on
        // its coordinator, which is what this slider is labelled as.
        if (sonos.getCurrentDevice() && !justWoke()) {
            sonos.setVolume(lv_slider_get_value(s));
            // The group level moves every room's own level with it, so read
            // them again. Queued after the SetGroupVolume, so read after it.
            if (rm_own_n) roomsOwnRead(false);
        }
    } else if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_DELETE) {
        // A drag that ends any other way sends nothing; the tick puts the
        // slider back to the real level.
        rm_dragging = false;
    }
}

static void onRoomScan(lv_event_t* e) {
    // Not under the deferred cache load either: it writes devices[] too.
    if (justWoke() || sonos.isDiscovering() || sonosDeferredLoadBusy()) return;
    setText(rm_scan_lbl, tr("Searching..."));
    roomsStatus(tr("Searching for speakers..."));
    // Blocks for ~20 s and renders its own progress with lv_refr_now(); the
    // pill fills as it goes. It re-indexes devices[], so every row (each holds
    // an index) is rebuilt, the pill with them.
    auraBusyPill((lv_obj_t*)lv_event_get_current_target(e));
    lv_refr_now(NULL);
    const int found = sonos.discoverDevices();
    auraBusyPill(nullptr);
    if (!rm_host.list) return;
    rm_own_sig = 0;   // a search drops reads still waiting; ask again (drawer only)
    roomsFill();
    if (found < 0)       roomsStatus(tr("Search failed - check Wi-Fi"));
    else if (found == 0) roomsStatus(tr("No speakers found"));
}

// The add / remove disc at a row's right edge.
static void actDisc(lv_obj_t* row, int h, int idx, int act) {
    const int W = rm_host.w;
    lv_obj_t* t = auraTap(row, W - RM_ACT_W - 4, (h - 44) / 2, RM_ACT_W, 44, AU_FILL_NONE, 999, onRoomGroup,
                          RM_UD(idx, act));
    lv_obj_t* d = auraBox(t, -1, -1, -1, -1, act == RM_ACT_JOIN ? AU_FILL_NONE : AU_FILL_SURFACE, 999);
    lv_obj_set_size(d, SMIN(RM_ACT_D), SMIN(RM_ACT_D));
    lv_obj_center(d);
    if (act == RM_ACT_JOIN) {
        lv_obj_add_style(d, &aura_st_border, LV_PART_MAIN);
        lv_obj_set_style_border_width(d, 2, LV_PART_MAIN);
    }
    lv_obj_center(auraIcon(d, &font_aura_16, act == RM_ACT_JOIN ? AU_ACCENT : AU_TEXT2,
                           act == RM_ACT_JOIN ? AU_IC_PLUS : AU_IC_MINUS));
}

// The battery, right-aligned on the name's line, `right` design px in from the
// row's right edge (clear of whatever control sits there).
static void rowBattery(lv_obj_t* row, int idx, lv_obj_t* name, int y, int right) {
    lv_obj_t* bat = batteryBadgeCreate(row, idx, false, name);
    lv_obj_align(bat, LV_ALIGN_TOP_RIGHT, -SX(right), SY(y));
}

// A group's heading. `sel` = the group this panel controls.
static void roomHead(lv_obj_t* blk, int idx, bool sel, int members, bool playing, bool isCur,
                     const char* track, bool* degraded) {
    const int W = rm_host.w;
    SonosDevice* d = sonos.getDevice(idx);
    if (!d) return;
    char name[48], full[64];
    deviceName(d, name, sizeof(name), degraded, DR_LOCK_MS);
    if (members > 0) snprintf(full, sizeof(full), "%s + %d", name, members);
    else             strlcpy(full, name, sizeof(full));

    char status[128];
    bool accent = false;
    if (sel) {
        accent = playing;
        if (track[0]) snprintf(status, sizeof(status), "%s · %s", playing ? tr("Playing") : tr("Paused"), track);
        else          snprintf(status, sizeof(status), "%s", playing ? tr("Playing") : tr("Not playing"));
    } else if (members > 0) {
        snprintf(status, sizeof(status), tr("%d rooms together"), members + 1);
    } else {
        snprintf(status, sizeof(status), tr("On its own"));
    }

    lv_obj_t* row = auraBox(blk, -1, -1, W, RM_HEAD_H, AU_FILL_NONE, 0);
    const bool canAdd = !sel && rm_coord_idx >= 0;
    const bool canUngroup = sel && members > 0;
    const int  reserve = canUngroup ? RM_UNGROUP_W + 12 : RM_ACT_W + 8;

    // Not the selected heading: the name area selects that group.
    lv_obj_t* host = row;
    if (!sel) host = auraTap(row, 0, 0, W - RM_ACT_W - 8, RM_HEAD_H, AU_FILL_NONE, 16, onRoomSelect,
                             (void*)(intptr_t)idx);

    lv_obj_t* disc = auraBox(host, 12, 12, RM_DISC, RM_DISC, sel ? AU_FILL_SURFACE : AU_FILL_RAISED, 999);
    lv_obj_set_size(disc, SMIN(RM_DISC), SMIN(RM_DISC));
    lv_obj_center(auraIcon(disc, &font_aura_24, (sel && playing) ? AU_ACCENT : AU_TEXT2,
                           members > 0 ? AU_IC_GROUP : AU_IC_SPEAKER));

    lv_obj_t* n = auraLabel(host, &font_text_16, isCur ? AU_ACCENT : AU_TEXT, full, W - RM_NAME_X - reserve);
    lv_obj_set_pos(n, SX(RM_NAME_X), SY(12));
    lv_obj_t* s = auraLabel(host, &font_text_14, accent ? AU_ACCENT : AU_TEXT3, status, W - RM_NAME_X - reserve);
    lv_obj_set_pos(s, SX(RM_NAME_X), SY(34));
    rowBattery(row, idx, n, 13, reserve + 2);

    if (canAdd) actDisc(row, RM_HEAD_H, idx, RM_ACT_JOIN);
    if (canUngroup) {
        lv_obj_t* p = pill(row, W - RM_UNGROUP_W - 12, (RM_HEAD_H - 36) / 2, RM_UNGROUP_W, 36, nullptr,
                           &font_text_14, tr("Ungroup"), onRoomGroup, nullptr, nullptr);
        lv_obj_remove_event_cb(p, onRoomGroup);
        lv_obj_add_event_cb(p, onRoomGroup, LV_EVENT_CLICKED, RM_UD(idx, RM_ACT_UNGROUP));
        auraSetFill(p, AU_FILL_SURFACE);   // on the raised card
    }
}

// The selected group's volume, under its heading.
static void roomVolume(lv_obj_t* blk, int vol) {
    const int W = rm_host.w;
    lv_obj_t* row = auraBox(blk, -1, -1, W, RM_VOL_H, AU_FILL_NONE, 0);
    lv_obj_t* ic = auraIcon(row, &font_aura_16, AU_TEXT3, AU_IC_VOL);
    lv_obj_set_pos(ic, SX(24), SY(13));
    rm_vol_slider = auraSlider(row, 56, 18, W - 56 - 64, 6, 20, AU_FILL_TEXT2);
    // On the raised card the track steps up to the line colour, as designed.
    lv_obj_remove_style(rm_vol_slider, &aura_st_raised, LV_PART_MAIN);
    lv_obj_add_style(rm_vol_slider, &aura_st_line_fill, LV_PART_MAIN);
    lv_slider_set_range(rm_vol_slider, 0, 100);
    lv_slider_set_value(rm_vol_slider, vol, LV_ANIM_OFF);
    lv_obj_add_event_cb(rm_vol_slider, onRoomVol, LV_EVENT_ALL, nullptr);
    char v[8];
    snprintf(v, sizeof(v), "%d", vol);
    rm_vol_lbl = auraLabel(row, &font_text_16, AU_TEXT, v, 40);
    lv_obj_set_style_text_align(rm_vol_lbl, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_pos(rm_vol_lbl, SX(W - 16 - 40), SY(11));
}

// One room's own slider. As the group's: nothing is sent while it moves, one
// command when it is let go, and a drag that ends any other way sends nothing.
static void onRoomOwnVol(lv_event_t* e) {
    const lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* s = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_PRESSED) {
        rm_dragging = true;
    } else if (code == LV_EVENT_VALUE_CHANGED) {
        for (int i = 0; i < rm_own_n; i++)
            if (rm_own[i].slider == s && rm_own[i].lbl)
                lv_label_set_text_fmt(rm_own[i].lbl, "%d", (int)lv_slider_get_value(s));
    } else if (code == LV_EVENT_RELEASED) {
        rm_dragging = false;
        rm_own_release_ms = millis();
        const int idx = (int)(intptr_t)lv_event_get_user_data(e);
        // That room alone (RenderingControl::SetVolume), not the group.
        if (sonos.getDevice(idx) && !justWoke()) sonos.setRoomVolume(idx, lv_slider_get_value(s));
    } else if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_DELETE) {
        rm_dragging = false;
    }
}

// A room of the selected group: its name, and its own slider under it, built
// from the group volume row's parts one size down. Greyed out until it has a level.
static void roomOwnVolume(lv_obj_t* blk, int idx, bool* degraded) {
    if (rm_own_n >= MAX_SONOS_DEVICES) return;
    SonosDevice* d = sonos.getDevice(idx);
    if (!d) return;
    const int W = rm_host.w;
    char name[48];
    deviceName(d, name, sizeof(name), degraded, DR_LOCK_MS);

    lv_obj_t* row = auraBox(blk, -1, -1, W, RM_OWN_H, AU_FILL_NONE, 0);
    lv_obj_t* n = auraLabel(row, &font_text_14, AU_TEXT3, name, W - 56 - 64);
    lv_obj_set_pos(n, SX(56), SY(2));
    lv_obj_t* s = auraSlider(row, 56, 28, W - 56 - 64, 4, 16, AU_FILL_TEXT2);
    lv_obj_remove_style(s, &aura_st_raised, LV_PART_MAIN);
    lv_obj_add_style(s, &aura_st_line_fill, LV_PART_MAIN);
    lv_slider_set_range(s, 0, 100);
    lv_obj_add_event_cb(s, onRoomOwnVol, LV_EVENT_ALL, (void*)(intptr_t)idx);
    lv_obj_t* v = auraLabel(row, &font_text_14, AU_TEXT2, "--", 40);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_pos(v, SX(W - 16 - 40), SY(21));
    // Drawn at full height from the start and greyed out until a level is
    // read, so nothing below moves when it arrives (a row that appeared late
    // pushed the rooms and "+" buttons down under a tap that was landing).
    lv_obj_add_state(s, LV_STATE_DISABLED);
    lv_obj_set_style_opa(s, LV_OPA_40, LV_PART_MAIN);
    lv_obj_set_style_opa(v, LV_OPA_40, LV_PART_MAIN);
    rm_own[rm_own_n++] = { row, s, v, idx };
}

// Greys a room's own slider out (no level known: it takes no touch) or back.
// Same look as Settings > Clock's "After" slider when it means nothing.
static void roomOwnEnable(RoomOwnVol& r, bool on) {
    if (lv_obj_has_state(r.slider, LV_STATE_DISABLED) != on) return;
    lv_obj_set_state(r.slider, LV_STATE_DISABLED, !on);
    lv_obj_set_style_opa(r.slider, on ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
    lv_obj_set_style_opa(r.lbl, on ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
}

// Shows each room's own level once it has been read, and greys out the slider
// of a room that has none. Not while a slider is held, not under a finger, and
// not for RM_VOL_HOLD_MS after a room slider is let go (its command is on the
// way). `fresh`: rows just built, which have nothing to show but this.
static void roomsOwnSync(bool fresh) {
    if (!rm_own_n || !rm_own_armed || rm_dragging) return;
    if (!fresh && (millis() - rm_own_release_ms < RM_VOL_HOLD_MS || fingerOn(rm_host.list))) return;
    int v[MAX_SONOS_DEVICES];
    SemaphoreHandle_t dm = sonos.getDeviceMutex();
    if (!dm || xSemaphoreTake(dm, pdMS_TO_TICKS(fresh ? DR_LOCK_MS : 10)) != pdTRUE) return;
    for (int i = 0; i < rm_own_n; i++) v[i] = sonos.roomVolume(rm_own[i].idx);
    xSemaphoreGive(dm);
    for (int i = 0; i < rm_own_n; i++) {
        RoomOwnVol& r = rm_own[i];
        if (v[i] < 0) {
            setText(r.lbl, "--");
            roomOwnEnable(r, false);
            continue;
        }
        if (lv_slider_get_value(r.slider) != v[i]) lv_slider_set_value(r.slider, v[i], LV_ANIM_OFF);
        char t[8];
        snprintf(t, sizeof(t), "%d", v[i]);
        setText(r.lbl, t);
        roomOwnEnable(r, true);
    }
}

// One room under its heading, on the tree line. `last` ends the line here.
static void roomMember(lv_obj_t* blk, int idx, bool selGroup, bool last, bool isCur, bool* degraded) {
    const int W = rm_host.w;
    SonosDevice* d = sonos.getDevice(idx);
    if (!d) return;
    char name[48];
    deviceName(d, name, sizeof(name), degraded, DR_LOCK_MS);

    lv_obj_t* row = auraBox(blk, -1, -1, W, RM_MEMBER_H, AU_FILL_NONE, 0);
    // The tree: down from the heading's disc, and across to the name.
    lv_obj_t* v = auraBox(row, RM_GUIDE_X, 0, 2, last ? RM_MEMBER_H / 2 : RM_MEMBER_H, AU_FILL_LINE, 0);
    lv_obj_set_width(v, 2);
    lv_obj_t* hz = auraBox(row, RM_GUIDE_X, RM_MEMBER_H / 2 - 1, 14, 2, AU_FILL_LINE, 0);
    lv_obj_set_height(hz, 2);

    const int act = selGroup ? RM_ACT_LEAVE : (rm_coord_idx >= 0 ? RM_ACT_JOIN : RM_ACT_NONE);
    lv_obj_t* host = auraTap(row, RM_MEMBER_X - 6, 4, W - RM_MEMBER_X - RM_ACT_W - 2, RM_MEMBER_H - 8,
                             AU_FILL_NONE, 12, onRoomSelect, (void*)(intptr_t)idx);
    lv_obj_t* n = auraLabel(host, &font_text_16, isCur ? AU_ACCENT : (selGroup ? AU_TEXT : AU_TEXT2), name,
                            W - RM_MEMBER_X - RM_ACT_W - 16);
    lv_obj_align(n, LV_ALIGN_LEFT_MID, SX(6), 0);
    lv_obj_t* bat = batteryBadgeCreate(row, idx, false, n);
    lv_obj_align(bat, LV_ALIGN_RIGHT_MID, -SX(RM_ACT_W + 10), 0);
    if (act != RM_ACT_NONE) actDisc(row, RM_MEMBER_H, idx, act);
}

static void roomsSub(int cnt, int groups, bool haveCur) {
    char sub[64];
    if (cnt == 0)       snprintf(sub, sizeof(sub), tr("No speakers found"));
    else if (!haveCur)  snprintf(sub, sizeof(sub), tr("Choose a room to control"));
    else if (cnt == 1)  snprintf(sub, sizeof(sub), tr("Search to find other rooms"));
    else                snprintf(sub, sizeof(sub), groups == 1 ? tr("%d rooms · %d group") : tr("%d rooms · %d groups"), cnt, groups);
    roomsStatus(sub);
}

static void roomsFill(void) {
    lv_obj_t* list = rm_host.list;
    if (!list) return;
    const int32_t sy = lv_obj_get_scroll_y(list);
    // The slider goes with the clean, and a delete mid-drag never sends RELEASED.
    rm_vol_slider = rm_vol_lbl = rm_scan_lbl = nullptr;
    rm_dragging = false;
    rm_dirty = false;
    rm_own_n = 0;
    lv_obj_clean(list);

    int cnt = sonos.getDeviceCount();
    if (cnt > MAX_SONOS_DEVICES) cnt = MAX_SONOS_DEVICES;
    SonosDevice* cur = sonos.getCurrentDevice();

    // Who follows whom, in one hold. uuidEquals() takes no lock and allocates
    // nothing, so it is safe in here; O(n^2) on at most 32 rooms. A busy lock
    // leaves every room on its own for this draw (the next fill corrects it).
    int8_t coordOf[MAX_SONOS_DEVICES];
    int    curIdx = -1;
    bool   playing = false;
    int    vol = 0;
    char   track[96] = "";
    bool   degraded = false;
    for (int i = 0; i < cnt; i++) {
        coordOf[i] = (int8_t)i;
        if (sonos.getDevice(i) == cur) curIdx = i;
    }
    SemaphoreHandle_t dm = sonos.getDeviceMutex();
    if (dm && xSemaphoreTake(dm, pdMS_TO_TICKS(DR_LOCK_MS)) == pdTRUE) {
        for (int i = 0; i < cnt; i++) {
            SonosDevice* d = sonos.getDevice(i);
            if (!d || d->isGroupCoordinator || !d->groupCoordinatorUUID.length()) continue;
            for (int j = 0; j < cnt; j++) {
                SonosDevice* c = sonos.getDevice(j);
                if (j != i && c && SonosController::uuidEquals(c->rinconID, d->groupCoordinatorUUID)) {
                    coordOf[i] = (int8_t)j;
                    break;
                }
            }
        }
        if (cur) {
            playing = cur->isPlaying;
            vol = cur->volume;
            strlcpy(track, cur->displayTrack.c_str(), sizeof(track));
        }
        xSemaphoreGive(dm);
    } else {
        degraded = true;
        if (cur) { playing = cur->isPlaying; vol = cur->volume; }
    }
    // One more step for a room whose coordinator itself follows someone
    // (topology mid-change); anything still not under a heading stands alone.
    for (int i = 0; i < cnt; i++) coordOf[i] = coordOf[(int)coordOf[i]];
    for (int i = 0; i < cnt; i++)
        if (coordOf[(int)coordOf[i]] != coordOf[i]) coordOf[i] = (int8_t)i;

    const int selCoord = curIdx >= 0 ? coordOf[curIdx] : -1;
    rm_coord_idx = selCoord;
    rm_member_n = 0;
    int groups = 0;
    for (int c = 0; c < cnt; c++) if (coordOf[c] == c) groups++;

    const bool drawer = rm_host.drawer;
    const int  W = rm_host.w;
    auto block = [&](bool sel) -> lv_obj_t* {
        // The controlled group raised; the others plain in the drawer (which
        // is the surface already) and on surface cards in Settings.
        lv_obj_t* b = auraBox(list, -1, -1, W, -1, sel ? AU_FILL_RAISED : (drawer ? AU_FILL_NONE : AU_FILL_SURFACE),
                              16);
        lv_obj_set_height(b, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_bottom(b, SY(6), LV_PART_MAIN);
        return b;
    };
    auto groupRows = [&](lv_obj_t* blk, int c, bool sel) {
        int members = 0;
        for (int i = 0; i < cnt; i++) if (i != c && coordOf[i] == c) members++;
        roomHead(blk, c, sel, members, playing, c == curIdx, sel ? track : "", &degraded);
        if (sel && cur) roomVolume(blk, vol);
        if (sel && cur && drawer && members > 0) {
            roomOwnVolume(blk, c, &degraded);
            for (int i = 0; i < cnt; i++)
                if (i != c && coordOf[i] == c) roomOwnVolume(blk, i, &degraded);
        }
        int seen = 0;
        for (int i = 0; i < cnt; i++) {
            if (i == c || coordOf[i] != c) continue;
            seen++;
            if (sel && rm_member_n < MAX_SONOS_DEVICES) rm_members[rm_member_n++] = (int8_t)i;
            roomMember(blk, i, sel, seen == members, i == curIdx, &degraded);
        }
    };

    // The group this panel controls, then a "Group with ..." section holding
    // every other group in list order. The section is there even when it is
    // empty, with a line saying why: grouping is this panel's job, and a
    // one-room system must not look as if the option was taken away.
    if (selCoord >= 0) groupRows(block(true), selCoord, true);
    if (selCoord >= 0) {
        char lead[48], head[72];
        deviceName(sonos.getDevice(selCoord), lead, sizeof(lead), &degraded, DR_LOCK_MS);
        snprintf(head, sizeof(head), tr("Group with %s"), lead);
        // Full width with its own inset: the drawer's list centres children.
        lv_obj_t* h = auraLabel(list, &font_text_14, AU_TEXT3, head, 0);
        lv_obj_set_width(h, SX(W));
        lv_obj_set_height(h, lv_font_get_line_height(&font_text_14));   // one line, ellipsised
        lv_label_set_long_mode(h, LV_LABEL_LONG_DOT);
        lv_obj_set_style_pad_left(h, SX(12), LV_PART_MAIN);
        lv_obj_set_style_margin_top(h, SY(14), LV_PART_MAIN);
        lv_obj_set_style_margin_bottom(h, SY(2), LV_PART_MAIN);
    }
    int others = 0;
    for (int c = 0; c < cnt; c++) {
        if (coordOf[c] != c || c == selCoord) continue;
        others++;
        groupRows(block(false), c, false);
    }
    if (selCoord >= 0 && others == 0 && cnt > 0) {
        lv_obj_t* l = auraLabel(list, &font_text_14, AU_TEXT2,
                                tr("No other rooms found yet. Every room your Sonos system has shows here, "
                                "with + to play it together with this one."), 0);
        lv_obj_set_width(l, SX(W));   // inset like its heading, on both hosts
        lv_obj_set_style_pad_hor(l, SX(12), LV_PART_MAIN);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }

    if (cnt == 0) {
        lv_obj_t* l = auraLabel(list, &font_text_14, AU_TEXT2,
                                tr("The panel and your Sonos must be on the same network."), 0);
        lv_obj_set_width(l, SX(W - 24));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_margin_top(l, SY(8), LV_PART_MAIN);
    }

    // A fast boot knows one room. The others now arrive with the topology read
    // roomsOpen() makes (refreshGroupTopology() learns every room the household
    // reply names), so this search is the fallback: for a reply that could not
    // be read, or a room it left out. Still one room after that read means it
    // is the way to the rest, so it stays the accent until it has found them.
    lv_obj_t* scan_ic = nullptr;
    lv_obj_t* scan = pill(list, -1, -1, drawer ? W - 24 : W, 44, AU_IC_REFRESH, &font_text_14,
                          cnt <= 1 ? tr("Find my other speakers") : tr("Search again"), onRoomScan, &scan_ic,
                          &rm_scan_lbl);
    lv_obj_set_style_margin_top(scan, SY(10), LV_PART_MAIN);
    lv_obj_set_style_margin_bottom(scan, SY(16), LV_PART_MAIN);
    if (cnt <= 1) {
        auraSetFill(scan, AU_FILL_ACCENT);
        if (scan_ic) auraSetInk(scan_ic, AU_ON_ACCENT);
        auraSetInk(rm_scan_lbl, AU_ON_ACCENT);
    } else if (!drawer) {
        auraSetFill(scan, AU_FILL_SURFACE);
    }

    roomsSub(cnt, groups, cur != nullptr);
    // Each room's own level: what is known now, and a read when the selected
    // group is not the one last asked about (a room joined or left). Only
    // after roomsOpen() has made the first read - until then the sliders stay
    // greyed out, so a level left from an earlier opening is never drawn.
    if (rm_own_armed) {
        if (rm_own_n) roomsOwnSync(true);
        uint32_t sig;
        roomsOwnMask(&sig);
        if (sig != rm_own_sig) roomsOwnRead(false);
    }
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, sy, LV_ANIM_OFF);
}

static void roomsTick(void) {
    if (!rm_host.list) return;
    if (rm_dirty && !rm_dragging && !fingerOn(rm_host.list)) roomsFill();
    roomsOwnSync(false);
    // Keep the level honest while the list is up: the volume moves from the
    // app and the buttons too. Not while it is held, and not until the poll
    // has had time to read back what was just sent.
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d || !rm_vol_slider || rm_dragging || millis() - rm_release_ms < RM_VOL_HOLD_MS) return;
    const int v = d->volume;
    if (lv_slider_get_value(rm_vol_slider) == v) return;
    lv_slider_set_value(rm_vol_slider, v, LV_ANIM_OFF);
    if (rm_vol_lbl) lv_label_set_text_fmt(rm_vol_lbl, "%d", v);
}

// Draw into a host, then read the topology and draw again: group topology is
// not polled, so a group made in the Sonos app only shows after a read.
//
// The same read is what fills the list after a fast boot. The reply names every
// room in the household and refreshGroupTopology() appends the ones it has not
// met to the device list, so the second roomsFill() below draws them - no
// search, no extra request. Appended only: the rows drawn by the first fill
// keep their indexes.
static void roomsOpen(lv_obj_t* list, lv_obj_t* sub, int w, bool drawer) {
    rm_host = { list, sub, w, drawer };
    rm_own_armed = false;   // no per-room read until the topology below is in
    rm_own_sig = 0;
    roomsFill();
    if (sonos.getCurrentDevice() && !sonos.isDiscovering()) {
        roomsStatus(tr("Checking groups..."));
        // The read is one blocking request on this thread, so the search pill
        // shows it in two steps: sent, then answered. roomsFill() rebuilds the
        // pill (and its label) afterwards. The steps are drawn here rather than
        // through ui_busy_progress, because refreshGroupTopology() also runs on
        // the polling task, which must never reach an LVGL hook.
        lv_obj_t* scan = rm_scan_lbl ? lv_obj_get_parent(rm_scan_lbl) : nullptr;
        if (scan) {
            setText(rm_scan_lbl, tr("Checking groups..."));
            lv_obj_update_layout(scan);
            auraPillProgress(scan, 40);
        }
        lv_refr_now(NULL);
        sonos.refreshGroupTopology(true);
        if (scan && rm_host.list == list && lv_obj_is_valid(scan)) {
            auraPillProgress(scan, 100);
            lv_refr_now(NULL);
        }
        if (rm_host.list == list) roomsFill();
    }
    // Each room's own volume, when the selected room is grouped: read now,
    // and again by roomsFill() whenever the group's rooms change.
    if (drawer && rm_host.list == list) {
        rm_own_armed = true;
        roomsOwnRead(true);
    }
}

bool auraShowRooms(void) {
    if (!openShell(DR_ROOMS, tr("Rooms"))) return false;
    dr_list = bodyList(480 - DR_BODY_Y, 6);
    roomsOpen(dr_list, dr_sub, DR_ROW_W, true);
    return true;
}

// Settings > Speakers: the same list, in that page's own column.
void auraRoomsAttach(lv_obj_t* list, lv_obj_t* sub, int w) {
    roomsOpen(list, sub, w, false);
}

void auraRoomsDetach(lv_obj_t* list) {
    if (rm_host.list != list) return;
    rm_host = { nullptr, nullptr, 0, false };
    rm_vol_slider = rm_vol_lbl = rm_scan_lbl = nullptr;
    rm_dragging = false;
    if (list) lv_obj_clean(list);
}

void auraRoomsTick(void) {
    if (rm_host.list && !rm_host.drawer) roomsTick();
}

// ════════════════════════════════════════════════════════════════════════════
// Queue
// ════════════════════════════════════════════════════════════════════════════
// The speaker's queue arrives as a 10-track window that the polling task
// fetches on request (SONOS_QUEUE_BATCH_SIZE; deliberately small for DMA).
// Opening asks for the window around the current track, as ev_queue() does;
// "Earlier tracks" and "Load more" ask for the neighbouring windows. A request
// can wait behind the DMA gate, so the cached window is always drawn at once.

static void queueRequest(int start, int dir) {
    if (start < 0) start = 0;
    queue_fetch_start_index = start;   // the index first, then the flag
    queue_fetch_requested   = true;
    q_req_start = start;
    q_req_dir   = dir;
    q_req_ms    = millis();
}

// The window centred on the current track (ui_handlers.cpp ev_queue).
static int queueCentreStart(SonosDevice* d) {
    int start = 0;
    if (d && d->currentTrackNumber > 0) {
        start = d->currentTrackNumber - SONOS_QUEUE_BATCH_SIZE / 2;
        if (start < 0) start = 0;
        if (d->totalTracks > 0 && start + SONOS_QUEUE_BATCH_SIZE > d->totalTracks)
            start = d->totalTracks - SONOS_QUEUE_BATCH_SIZE;
        if (start < 0) start = 0;
    }
    return start;
}

static int durationSecs(const char* s) {
    int a = 0, b = 0, c = 0;
    const int n = sscanf(s, "%d:%d:%d", &a, &b, &c);
    if (n == 3) return a * 3600 + b * 60 + c;
    if (n == 2) return a * 60 + b;
    return -1;
}

static void onQueueRow(lv_event_t* e) {
    if (justWoke() || !sonos.getCurrentDevice()) return;
    const uint32_t now = millis();
    if (now - q_last_play_ms < Q_PLAY_DEBOUNCE_MS) return;
    q_last_play_ms = now;
    const int tn = (int)(intptr_t)lv_event_get_user_data(e);
    if (tn <= 0) return;
    sonos.playQueueItem(tn);   // the 1-based ABSOLUTE position, not the row
    auraCloseDrawer();
}

static void onQueuePage(lv_event_t* e) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) return;
    const int dir = (int)(intptr_t)lv_event_get_user_data(e);
    const int qsize = d->queueSize;
    if (qsize <= 0 || qsize > QUEUE_ITEMS_MAX) return;
    // trackNumber is an int: a word read, no lock needed (map §0.3).
    const int first = d->queue[0].trackNumber;
    const int last  = d->queue[qsize - 1].trackNumber;
    const int total = d->totalTracks;
    int start;
    if (dir < 0) {
        start = first - 1 - SONOS_QUEUE_BATCH_SIZE;
    } else {
        start = last;   // 1-based last row == the next row's 0-based index
        if (total > 0 && start + SONOS_QUEUE_BATCH_SIZE > total) start = total - SONOS_QUEUE_BATCH_SIZE;
    }
    queueRequest(start, dir);
    lv_obj_t* b = (lv_obj_t*)lv_event_get_current_target(e);
    q_page_lbl = lv_obj_get_child(b, 0);
    setText(q_page_lbl, tr("Loading..."));
}

static void onQueueShuffle(lv_event_t*) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d || justWoke()) return;
    sonos.setShuffle(!d->shuffleMode);
}

static void clearPaint(bool armed) {
    auraSetInk(q_clear_ico, armed ? AU_ACCENT : AU_TEXT2);
    auraSetInk(q_clear_lbl, armed ? AU_ACCENT : AU_TEXT);
    setText(q_clear_lbl, armed ? tr("Sure?") : tr("Clear"));
}

// Two taps. RemoveAllTracksFromQueue is irreversible and household-wide, and
// this pill sits 12 px from Shuffle. The first tap arms it for four seconds and
// says what the next one will do (Amber's pattern, kept).
static void onQueueClear(lv_event_t*) {
    if (justWoke() || !sonos.getCurrentDevice()) return;
    const bool armed = q_clear_armed_ms && millis() - q_clear_armed_ms < Q_CLEAR_ARM_MS;
    if (!armed) {
        q_clear_armed_ms = millis();
        clearPaint(true);
        return;
    }
    q_clear_armed_ms = 0;
    clearPaint(false);
    sonos.clearQueue();   // empties queue[] and sends UPDATE_QUEUE, which redraws
}

static lv_obj_t* queuePageRow(int dir) {
    lv_obj_t* b = auraTap(dr_list, -1, -1, DR_ROW_W, 48, AU_FILL_NONE, 12, onQueuePage,
                          (void*)(intptr_t)dir);
    const bool waiting = q_req_start >= 0 && q_req_dir == dir;
    lv_obj_t* l = auraLabel(b, &font_text_14, AU_TEXT2,
                            waiting ? tr("Loading...") : (dir < 0 ? tr("Earlier tracks") : tr("Load more")), 0);
    lv_obj_center(l);
    if (waiting) q_page_lbl = l;
    return b;
}

static lv_obj_t* queueRow(int tn, bool now, const char* title, const char* dur) {
    lv_obj_t* row = auraTap(dr_list, -1, -1, DR_ROW_W, 48, now ? AU_FILL_RAISED : AU_FILL_NONE, 12,
                            onQueueRow, (void*)(intptr_t)tn);
    if (now) {
        lv_obj_t* dot = auraBox(row, -1, -1, -1, -1, AU_FILL_ACCENT, 999);
        lv_obj_set_size(dot, SMIN(8), SMIN(8));
        lv_obj_align(dot, LV_ALIGN_LEFT_MID, SX(12 + 6), 0);
    } else {
        // The number is centred under the dot (x 22) in a label as wide as
        // "0000" in the panel's own font, straight in the row. It used to sit in
        // a 20 px OVERFLOW_VISIBLE box, but LVGL 9.5 still clips a box's children
        // to the box (+ its ext draw size, 0 here), so "245" lost its edges, worst
        // on the 7" where font_text_14 is Montserrat 16. 1-4 digits fit centred
        // before the title (SX(44)) on both panels. 5 digits take the 12 face,
        // which is smaller only on the 4": on the 7" it is Montserrat 16 too, and
        // "40000" (the Sonos queue limit) is 55 px against a 56 px column. So a
        // number that cannot stay centred is pushed left to keep a gap.
        const lv_font_t* f = tn >= 10000 ? &font_text_12 : &font_text_14;
        char num[12];
        snprintf(num, sizeof(num), "%d", tn);
        lv_point_t p4, pn;
        lv_text_get_size(&p4, "0000", f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_text_get_size(&pn, num, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const int32_t w = LV_MAX(p4.x, pn.x);
        lv_obj_t* l = auraLabel(row, f, AU_TEXT3, num, 0);
        lv_obj_set_width(l, w);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        const int32_t x = LV_MIN(SX(12 + 10) - w / 2, SX(44) - SX(4) - w);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, LV_MAX(0, x), 0);
    }
    lv_obj_t* t = auraLabel(row, &font_text_16, now ? AU_ACCENT : AU_TEXT, title,
                            DR_ROW_W - 44 - 12 - 52 - 12);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, SX(44), 0);
    if (dur[0]) {
        lv_obj_t* l = auraLabel(row, &font_text_14, AU_TEXT3, dur, 52);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_align(l, LV_ALIGN_RIGHT_MID, -SX(12), 0);
    }
    return row;
}

static void queueFill(void) {
    if (!dr_list) return;
    const int32_t sy = lv_obj_get_scroll_y(dr_list);
    q_page_lbl = nullptr;
    dr_dirty = false;
    lv_obj_clean(dr_list);

    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) {
        setText(dr_sub, tr("No speaker"));
        return;
    }
    const int qsize = d->queueSize;   // latched once; the poller can zero it mid-build
    const int total = d->totalTracks;
    // Radio, line-in and TV play from somewhere else; the queue is still there
    // (issue #198) but no row of it is "now".
    const bool fromQueue = !(d->isRadioStation || d->isLineIn || d->isTvAudio);
    const int  curTn = d->currentTrackNumber;

    int first = 0, last = 0;
    if (qsize > 0 && qsize <= QUEUE_ITEMS_MAX) {
        first = d->queue[0].trackNumber;
        last  = d->queue[qsize - 1].trackNumber;
    }

    // Did the window we asked for land? There is no "your fetch" signal, only
    // UPDATE_QUEUE, so compare the first row with what was requested.
    int mode = q_scroll_mode;
    if (q_req_start >= 0 && qsize > 0 && first == q_req_start + 1) {
        mode = q_req_dir < 0 ? Q_SCROLL_BOTTOM : (q_req_dir > 0 ? Q_SCROLL_TOP : Q_SCROLL_CURRENT);
        q_req_start = -1;
    }
    q_scroll_mode = Q_SCROLL_KEEP;

    if (qsize > 0 && first > 1) queuePageRow(-1);

    lv_obj_t* nowRow = nullptr;
    lv_obj_t* lastRow = nullptr;
    int  secs = 0;
    bool secsKnown = true;
    int  built = 0;
    for (int i = 0; i < qsize && i < QUEUE_ITEMS_MAX; i++) {
        // Per row, 30 ms, re-checking the size inside the hold: updateQueue()
        // zeroes queueSize and rewrites these Strings under this lock.
        char title[128], dur[12];
        int tn = 0;
        bool have = false;
        SemaphoreHandle_t dm = sonos.getDeviceMutex();
        if (dm && xSemaphoreTake(dm, pdMS_TO_TICKS(30)) == pdTRUE) {
            if (i < d->queueSize) {
                QueueItem* it = &d->queue[i];
                tn = it->trackNumber;
                strlcpy(title, it->title.c_str(), sizeof(title));
                strlcpy(dur, it->duration.c_str(), sizeof(dur));
                have = true;
            }
            xSemaphoreGive(dm);
        }
        if (!have) break;
        const int ds = dur[0] ? durationSecs(dur) : -1;
        if (ds < 0) secsKnown = false;
        else        secs += ds;
        const bool now = fromQueue && tn == curTn;
        lastRow = queueRow(tn, now, title, dur);
        if (now) nowRow = lastRow;
        built++;
    }

    if (built > 0 && total > 0 && last < total) lastRow = queuePageRow(+1);

    // Header: the whole queue's length when the window IS the whole queue.
    char sub[64];
    if (built == 0) {
        snprintf(sub, sizeof(sub), "%s", total > 0 ? tr("Loading...") : tr("Queue is empty"));
        lv_obj_t* l = auraLabel(dr_list, &font_text_14, AU_TEXT3,
                                total > 0 ? tr("Asking the speaker for its queue.")
                                          : tr("Play an album or a playlist and its tracks show up here."), 0);
        lv_obj_set_width(l, SX(DR_IW));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_margin_top(l, SY(8), LV_PART_MAIN);
    } else {
        const int n = total > 0 ? total : built;
        if (secsKnown && first == 1 && built == n && secs > 0) {
            const int len = snprintf(sub, sizeof(sub), n == 1 ? tr("%d track") : tr("%d tracks"), n);
            snprintf(sub + len, sizeof(sub) - len, " · %d min", (secs + 30) / 60);
        } else {
            snprintf(sub, sizeof(sub), n == 1 ? tr("%d track") : tr("%d tracks"), n);
        }
    }
    setText(dr_sub, sub);

    lv_obj_update_layout(dr_list);
    if (mode == Q_SCROLL_CURRENT && nowRow)        lv_obj_scroll_to_view(nowRow, LV_ANIM_OFF);
    else if (mode == Q_SCROLL_TOP)                 lv_obj_scroll_to_y(dr_list, 0, LV_ANIM_OFF);
    else if (mode == Q_SCROLL_BOTTOM && lastRow)   lv_obj_scroll_to_view(lastRow, LV_ANIM_OFF);
    else if (mode == Q_SCROLL_KEEP)                lv_obj_scroll_to_y(dr_list, sy, LV_ANIM_OFF);
}

static void queueTick(void) {
    if (dr_dirty && !fingerOn(dr_list)) queueFill();

    if (q_clear_armed_ms && millis() - q_clear_armed_ms >= Q_CLEAR_ARM_MS) {
        q_clear_armed_ms = 0;
        clearPaint(false);
    }
    // A page the polling task never fetched (it waits while DMA is low) gets
    // its label back, so it can be asked for again.
    if (q_req_start >= 0 && millis() - q_req_ms > Q_PAGE_GIVEUP_MS) {
        q_req_start = -1;
        if (q_page_lbl) setText(q_page_lbl, q_req_dir < 0 ? tr("Earlier tracks") : tr("Load more"));
        q_page_lbl = nullptr;
    }
    SonosDevice* d = sonos.getCurrentDevice();
    const int on = (d && d->shuffleMode) ? 1 : 0;
    if (q_shuffle_ico && on != q_shuffle_shown) {
        auraSetInk(q_shuffle_ico, on ? AU_ACCENT : AU_TEXT2);
        q_shuffle_shown = on;
    }
}

bool auraShowQueue(void) {
    if (!openShell(DR_QUEUE, tr("Queue"))) return false;
    dr_list = bodyList(7 * 48, 0);

    const int half = (DR_IW - 12) / 2;
    pill(dr_panel, DR_PAD, 424, half, 44, AU_IC_SHUFFLE, &font_text_14, tr("Shuffle"), onQueueShuffle,
         &q_shuffle_ico, nullptr);
    pill(dr_panel, DR_PAD + half + 12, 424, half, 44, AU_IC_X, &font_text_14, tr("Clear"), onQueueClear,
         &q_clear_ico, &q_clear_lbl);

    // Ask for the window around the current track, then draw what is cached;
    // the fetched window redraws through auraDrawersNotify(AURA_UPD_QUEUE).
    SonosDevice* d = sonos.getCurrentDevice();
    if (d) queueRequest(queueCentreStart(d), 0);
    q_scroll_mode = Q_SCROLL_CURRENT;
    queueFill();
    queueTick();
    return true;
}

// ════════════════════════════════════════════════════════════════════════════
// Sleep timer
// ════════════════════════════════════════════════════════════════════════════
// The countdown lives in the speaker (the group's coordinator), so a timer set
// by voice or in the Sonos app shows here too. setSleepTimer() writes the
// expected value at once and the speaker's answer replaces it a moment later;
// the drawer's one-second tick repaints from sleepTimerRemaining() either way.

static void tileSel(lv_obj_t* b, bool on) {
    if (!b) return;
    auraSetFill(b, on ? AU_FILL_ACCENT : AU_FILL_RAISED);
    const lv_style_selector_t pr = (lv_style_selector_t)LV_PART_MAIN | LV_STATE_PRESSED;
    lv_obj_remove_style(b, &aura_st_pressed, pr);
    lv_obj_remove_style(b, &aura_st_pressed_accent, pr);
    lv_obj_add_style(b, on ? &aura_st_pressed_accent : &aura_st_pressed, pr);
    auraSetInk(lv_obj_get_child(b, 0), on ? AU_ON_ACCENT : AU_TEXT);
    auraSetInk(lv_obj_get_child(b, 1), on ? AU_ON_ACCENT : AU_TEXT3);
}

static void onSleepPick(lv_event_t* e) {
    if (justWoke() || !sonos.getCurrentDevice()) return;
    sonos.setSleepTimer((int)(intptr_t)lv_event_get_user_data(e) * 60);
    sleepPaint();
}

static void onSleepOff(lv_event_t*) {
    if (justWoke() || !sonos.getCurrentDevice()) return;
    sonos.setSleepTimer(0);
    sleepPaint();
}

// Five 52x64 tiles, 12 apart: exactly the inner width.
static void sleepTiles(lv_obj_t* parent, int y, lv_obj_t** keep) {
    for (int i = 0; i < 5; i++) {
        lv_obj_t* b = auraTap(parent, DR_PAD + i * (52 + 12), y, 52, 64, AU_FILL_RAISED, 16, onSleepPick,
                              (void*)(intptr_t)kSleepMin[i]);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(b, SY(2), LV_PART_MAIN);
        char n[4];
        snprintf(n, sizeof(n), "%d", kSleepMin[i]);
        auraLabel(b, &font_text_20, AU_TEXT, n, 0);
        auraLabel(b, &font_text_12, AU_TEXT3, "min", 0);
        if (keep) keep[i] = b;
    }
}

static void sleepPaint(void) {
    if (dr_kind != DR_SLEEP) return;
    SonosDevice* d = sonos.getCurrentDevice();
    const int left = d ? sonos.sleepTimerRemaining() : 0;
    const bool armed = left > 0;   // -1 (not read yet) shows as off until it is
    setText(dr_sub, !d ? tr("No speaker") : (armed ? tr("On") : tr("Off")));
    setHidden(sl_pick, armed);
    setHidden(sl_armed, !armed);
    if (!armed) return;

    const int mins = sleep_timer::minutesLeft(left);
    char buf[40];
    snprintf(buf, sizeof(buf), "%d", mins);
    setText(sl_left, buf);
    char at[16];
    if (auraStopTimeText(left, at, sizeof(at))) snprintf(buf, sizeof(buf), tr("Music stops at %s"), at);
    else                                        buf[0] = '\0';   // before NTP: no clock to quote
    setText(sl_at, buf);

    // The preset whose span the countdown is in: 28 left lights 30.
    int sel = -1, prev = 0;
    for (int i = 0; i < 5; i++) {
        if (mins > prev && mins <= kSleepMin[i]) { sel = i; break; }
        prev = kSleepMin[i];
    }
    if (sel != sl_sel) {
        for (int i = 0; i < 5; i++) tileSel(sl_tiles[i], i == sel);
        sl_sel = sel;
    }
}

bool auraShowSleep(void) {
    if (!openShell(DR_SLEEP, tr("Sleep timer"))) return false;
    // A timer may have been set or changed elsewhere since the last read.
    if (sonos.getCurrentDevice()) sonos.refreshSleepTimer();

    // ── No timer: the presets ───────────────────────────────────────────────
    sl_pick = auraBox(dr_panel, 0, 0, DR_W, 480, AU_FILL_NONE, 0);
    lv_obj_set_pos(auraLabel(sl_pick, &font_text_14, AU_TEXT2, tr("Stop the music after"), DR_IW),
                   SX(DR_PAD), SY(92));
    sleepTiles(sl_pick, 122, nullptr);
    auraHair(sl_pick, DR_PAD, 214, DR_IW);
    lv_obj_set_pos(auraIcon(sl_pick, &font_aura_24, AU_TEXT3, AU_IC_INFO), SX(DR_PAD), SY(232));
    lv_obj_t* hint = auraLabel(sl_pick, &font_text_14, AU_TEXT3,
                               tr("Set by voice or in the Sonos app? It shows up here too."), 0);
    lv_obj_set_width(hint, SX(DR_IW - 36));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(hint, SX(DR_PAD + 36), SY(232));

    // ── A timer running ─────────────────────────────────────────────────────
    sl_armed = auraBox(dr_panel, 0, 0, DR_W, 480, AU_FILL_NONE, 0);
    lv_obj_t* big = auraBox(sl_armed, DR_PAD, 88, LV_SIZE_CONTENT, LV_SIZE_CONTENT, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(big, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(big, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(big, SX(10), LV_PART_MAIN);
    sl_left = auraLabel(big, &font_text_48, AU_ACCENT, "", 0);
    lv_obj_t* unit = auraLabel(big, &font_text_16, AU_TEXT2, tr("min left"), 0);
    // Bottom-aligned boxes put the two baselines apart by the difference in
    // descent; lift the small one by exactly that so they share a baseline.
    const int lift = (int)font_text_48.base_line - (int)font_text_16.base_line;
    if (lift > 0) lv_obj_set_style_pad_bottom(unit, lift, LV_PART_MAIN);
    sl_at = auraLabel(sl_armed, &font_text_14, AU_TEXT3, "", DR_IW);
    lv_obj_set_pos(sl_at, SX(DR_PAD), SY(150));
    lv_obj_t* chg = auraLabel(sl_armed, &font_text_12, AU_TEXT3, tr("CHANGE TO"), DR_IW);
    lv_obj_set_style_text_letter_space(chg, 2, LV_PART_MAIN);
    lv_obj_set_pos(chg, SX(DR_PAD), SY(196));
    sleepTiles(sl_armed, 220, sl_tiles);
    pill(sl_armed, DR_PAD, 416, DR_IW, 48, nullptr, &font_text_16, tr("Turn off"), onSleepOff, nullptr, nullptr);

    sl_sel = -2;
    sleepPaint();
    return true;
}

// ════════════════════════════════════════════════════════════════════════════
// Shared
// ════════════════════════════════════════════════════════════════════════════
static void onTick(lv_timer_t*) {
    if (!dr_root) return;
    switch (dr_kind) {
        case DR_ROOMS: roomsTick(); break;
        case DR_QUEUE: queueTick(); break;
        case DR_SLEEP: sleepPaint(); break;
        default: break;
    }
}

void auraCloseDrawer(void) {
    // onRootDelete() takes the screen callback off, stops the timer and nulls
    // every pointer, whichever way the root goes.
    if (dr_root) lv_obj_delete(dr_root);
}

bool auraDrawerOpen(void) {
    return dr_root != nullptr;
}

void auraDrawersNotify(uint32_t what) {
    // Never rebuild a list under a finger: it would delete the row or slider
    // being touched mid-gesture. The tick picks the refresh up once it lifts.
    if ((what & AURA_UPD_QUEUE) && dr_root && dr_kind == DR_QUEUE) {
        if (fingerOn(dr_list)) dr_dirty = true;
        else                   queueFill();
    }
    // Rooms wherever it is drawn: the drawer, or Settings > Speakers.
    if ((what & AURA_UPD_GROUPS) && rm_host.list) {
        if (rm_dragging || fingerOn(rm_host.list)) rm_dirty = true;
        else                                       roomsFill();
    }
}

#if AURA_DEV_NAV
// `nav bar rooms N` (src/dev/devnav.cpp): freeze the search pill at N% so it can
// be screenshotted; the real search blocks the thread the capture runs on.
void auraRoomsDevBar(int pct) {
    if (rm_scan_lbl) auraPillProgress(lv_obj_get_parent(rm_scan_lbl), pct);
}
#endif
