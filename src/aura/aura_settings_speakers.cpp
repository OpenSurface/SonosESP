/**
 * Aura settings - Speakers: every room, in its groups.
 *
 * The list is the Rooms drawer's (aura_drawers.cpp draws both), at this page's
 * width: the group this panel controls on a raised card with its volume and a
 * remove control on each member; every other group under it as a card, its
 * rooms on a tree line beneath the heading, each with an add control; battery
 * on every speaker that has one; "Search again" at the end. Tapping a heading
 * or a room makes it the one the player controls, and the page stays.
 *
 * Built once at boot like every section; the rows exist only while the page
 * shows - attached on load, cleaned on unload - so nothing here reads device
 * state behind the user's back.
 */
#include "aura_settings_int.h"
#include "i18n.h"
#include "ui_common.h"

static lv_obj_t*   s_scr   = nullptr;
static lv_obj_t*   s_list  = nullptr;
static lv_obj_t*   s_sub   = nullptr;
static lv_timer_t* s_timer = nullptr;

static void onLoad(lv_event_t*)   { auraRoomsAttach(s_list, s_sub, AS_CW); }
static void onUnload(lv_event_t*) { auraRoomsDetach(s_list); }

static void tick(lv_timer_t*) {
    if (s_scr && lv_screen_active() == s_scr) auraRoomsTick();
}

void asBuildSpeakers(void) {
    s_scr = asScreen(AURA_SET_SPEAKERS, tr("Speakers"), false, nullptr);
    // The status line, right of the title: counts, then what an action is doing.
    s_sub = auraLabel(s_scr, &font_text_14, AU_TEXT3, "", 320);
    lv_obj_set_style_text_align(s_sub, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    asPos(s_sub, AS_X0 + AS_CW - 320, 30);
    s_list = asList(s_scr);
    // LOADED, not LOAD_START: the topology read blocks, and its "Checking
    // groups..." frame has to be drawn on this page, not the one being left.
    lv_obj_add_event_cb(s_scr, onLoad, LV_EVENT_SCREEN_LOADED, nullptr);
    lv_obj_add_event_cb(s_scr, onUnload, LV_EVENT_SCREEN_UNLOAD_START, nullptr);
    if (!s_timer) s_timer = lv_timer_create(tick, 1000, nullptr);
    asRegisterSection(AURA_SET_SPEAKERS, s_scr);
}
