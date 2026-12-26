/**
 * Aura settings - Clock: when it shows, the face and that face's options
 * (Now playing, Weather, Photo background, Low light), 12/24-hour, the photo
 * source, weather and its location, and the time zone. Sub-pages: Face and
 * Location; pickers are option dialogs, coordinates use the number pad.
 * Design: screens/SettingsMore.py (clock, faces, pickers, coordinates) and
 * Extras.py location(). Semantics and NVS keys: legacy ui_clock_settings.cpp
 * (deleted in 2.5.0; see git history).
 *
 * Faces come from the CLOCK_FACES registry (clock_face.h), never a fixed list:
 * each face may paint its own thumbnail (ClockFaceDef.thumb); a face without
 * one shows its name.
 */
#include "aura_settings_int.h"
#include "i18n.h"
#include "ui_common.h"
#include "clock_screen.h"
#include "clock_face.h"
#include "config.h"
#include <string.h>
#include <stdlib.h>

#define LOC_AUTO   0
#define LOC_CITY   1
#define LOC_CUSTOM 2

static const int REFRESH_MIN[] = { 1, 2, 5, 10, 15, 20, 30, 45, 60 };
#define REFRESH_N ((int)(sizeof(REFRESH_MIN) / sizeof(REFRESH_MIN[0])))

static lv_obj_t* s_scr = nullptr;
static lv_obj_t* s_after_val = nullptr;
static lv_obj_t* s_after_slider = nullptr;
static lv_obj_t* s_show_note = nullptr;   // under card 1: what the picked option does
static lv_obj_t* s_show_seg = nullptr;
static lv_obj_t* s_face_val = nullptr;
static lv_obj_t* s_face_desc = nullptr;
static lv_obj_t* s_region_val = nullptr;
static lv_obj_t* s_refresh_val = nullptr;
static lv_obj_t* s_loc_val = nullptr;
static lv_obj_t* s_loc_desc = nullptr;
static lv_obj_t* s_tz_val = nullptr;
static lv_obj_t* s_tz_desc = nullptr;

// The current face's four options: the switches and the descriptions that
// depend on other settings (the Weather master, night hours).
static lv_obj_t* s_opt_player = nullptr;
static lv_obj_t* s_opt_weather = nullptr;
static lv_obj_t* s_opt_weather_desc = nullptr;
static lv_obj_t* s_opt_photo = nullptr;
static lv_obj_t* s_opt_low = nullptr;
static lv_obj_t* s_opt_low_desc = nullptr;

static lv_obj_t* s_face_scr = nullptr;
static lv_obj_t* s_face_card = nullptr;

static lv_obj_t* s_loc_scr = nullptr;
static lv_obj_t* s_loc_seg = nullptr;
static lv_obj_t* s_city_card = nullptr;
static lv_obj_t* s_city_val = nullptr;
static lv_obj_t* s_city_shown = nullptr;
static lv_obj_t* s_coord_card = nullptr;
static lv_obj_t* s_lat_val = nullptr;
static lv_obj_t* s_lon_val = nullptr;
static lv_obj_t* s_name_val = nullptr;
static char      s_lat[16];
static char      s_lon[16];

// ── shared ──────────────────────────────────────────────────────────────────
static int locMethod(void) {
    if (clock_weather_city_idx == CLOCK_LOC_CUSTOM_IDX) return LOC_CUSTOM;
    if (clock_weather_city_idx >= 1 && clock_weather_city_idx < CLOCK_CITY_COUNT) return LOC_CITY;
    return LOC_AUTO;
}

// "Europe/Lisbon" -> "Lisbon".
static const char* cityShort(int idx) {
    if (idx < 0 || idx >= CLOCK_CITY_COUNT) return "";
    const char* l = CLOCK_CITIES[idx].label;
    const char* s = strrchr(l, '/');
    return s ? s + 1 : l;
}

static void locationChanged(void) {
    wifiPrefs.putInt(NVS_KEY_CLOCK_WEATHER_CITY, clock_weather_city_idx);
    clock_wx_valid = false;
    clock_weather_needs_refetch = true;
}

static void minText(lv_obj_t* l, int m) { lv_label_set_text_fmt(l, "%d min", m); }

static const ClockFaceDef* faceAt(int i) { return (i >= 0 && i < CLOCK_FACE_COUNT) ? CLOCK_FACES[i] : nullptr; }

static void swSet(lv_obj_t* sw, bool on) {
    if (sw) lv_obj_set_state(sw, LV_STATE_CHECKED, on);
}

// ── Show the clock ──────────────────────────────────────────────────────────
// Segment order is the stored order: Never, When music stops, Always.
//
// The note under the card says what the picked option does, with the live
// After value. The night line only shows while Night mode is on (it is set in
// Settings > Screen, so this is re-read on every visit); with it on, the note
// keeps a two-line height so switching options does not move the cards below.
static void showRefresh(void) {
    if (!s_show_note) return;
    const int m = clock_timeout_min;
    switch (clock_show) {
        case CLOCK_SHOW_MUSIC_STOPS:
            if (night_enabled)
                lv_label_set_text_fmt(s_show_note,
                    tr("The player while music plays, the clock %d min after it stops.\n"
                    "At night the clock stays when music starts."), m);
            else
                lv_label_set_text_fmt(s_show_note,
                    tr("The player while music plays, the clock %d min after it stops."), m);
            break;
        case CLOCK_SHOW_ALWAYS:
            lv_label_set_text_fmt(s_show_note, tr("The clock %d min after your last touch, even with music on."), m);
            break;
        default:
            lv_label_set_text(s_show_note, tr("The player stays on screen."));
            break;
    }
    lv_obj_set_height(s_show_note,
                      night_enabled ? 2 * lv_font_get_line_height(&font_text_14) : LV_SIZE_CONTENT);

    // After means nothing on Never: greyed out, value kept. Child by child,
    // skipping the row's first child, the hairline above it, which must stay
    // like every other divider.
    if (s_after_slider) {
        const bool never = (clock_show == CLOCK_SHOW_NEVER);
        lv_obj_set_state(s_after_slider, LV_STATE_DISABLED, never);
        lv_obj_t* row = lv_obj_get_parent(s_after_slider);
        const uint32_t n = lv_obj_get_child_count(row);
        for (uint32_t i = 1; i < n; i++)
            lv_obj_set_style_opa(lv_obj_get_child(row, i), never ? LV_OPA_40 : LV_OPA_COVER, LV_PART_MAIN);
    }
}

#if AURA_DEV_NAV
// Dev builds only (`nav clockshow N`): pick an option in RAM, for screenshots.
// Not saved.
void asClockDevShow(int v) {
    if (v < CLOCK_SHOW_NEVER || v > CLOCK_SHOW_ALWAYS) return;
    clock_show = v;
    if (s_show_seg) auraSegSet(s_show_seg, v);
    showRefresh();
}
#endif

// ── the Clock page values ───────────────────────────────────────────────────
static void clockRefresh(void) {
    showRefresh();
    const ClockFaceDef* f = faceAt(clock_style);
    lv_label_set_text(s_face_val, f ? f->name : "");
    lv_label_set_text(s_face_desc, f ? tr(f->desc) : "");
    // The option rows act on the face picked above: re-read them, so coming
    // back from the Face page shows the new face's options.
    const ClockFaceOpts o = clockFaceOpts(clock_style);
    swSet(s_opt_player, o.player);
    swSet(s_opt_weather, o.weather);
    swSet(s_opt_photo, o.photo);
    swSet(s_opt_low, o.low_light);
    if (s_opt_weather_desc)
        lv_label_set_text(s_opt_weather_desc, clock_weather_enabled ? tr("Temperature and forecast")
                                                                    : tr("Turn on Weather below first"));
    if (s_opt_low_desc)
        lv_label_set_text(s_opt_low_desc, night_enabled ? tr("Dim red during night hours")
                                                        : tr("Night mode is off in Settings > Screen"));
    const int r = (clock_bg_kw_idx >= 0 && clock_bg_kw_idx < CLOCK_BG_REGION_COUNT) ? clock_bg_kw_idx : 0;
    lv_label_set_text(s_region_val, CLOCK_BG_REGIONS[r].label);
    minText(s_refresh_val, clock_refresh_min);
    switch (locMethod()) {
        case LOC_CITY:
            lv_label_set_text(s_loc_val, cityShort(clock_weather_city_idx));
            lv_label_set_text(s_loc_desc, tr("Picked from the city list"));
            break;
        case LOC_CUSTOM:
            if (clock_custom_name[0]) lv_label_set_text(s_loc_val, clock_custom_name);
            else lv_label_set_text_fmt(s_loc_val, "%s, %s", s_lat[0] ? s_lat : "?", s_lon[0] ? s_lon : "?");
            lv_label_set_text(s_loc_desc, tr("Typed coordinates"));
            break;
        default:
            lv_label_set_text(s_loc_val, tr("Where I am"));
            lv_label_set_text(s_loc_desc, tr("Found from your IP address"));
            break;
    }
    // Automatic: the zone in use on the right, how it is found underneath.
    // It follows the weather of Where I am only, so it says when it cannot.
    if (clock_tz_auto) {
        const char* a = clockTzAutoName();
        lv_label_set_text(s_tz_val, a[0] ? a : "UTC");
        if (!clock_weather_enabled)        lv_label_set_text(s_tz_desc, tr("Automatic needs Weather on"));
        else if (locMethod() != LOC_AUTO)  lv_label_set_text(s_tz_desc, tr("Automatic needs Where I am"));
        else if (!a[0])                    lv_label_set_text(s_tz_desc, tr("Automatic, set with the weather"));
        else                               lv_label_set_text(s_tz_desc, tr("Automatic, from your location"));
    } else {
        const int z = (clock_tz_idx >= 0 && clock_tz_idx < CLOCK_ZONES_COUNT) ? clock_tz_idx : 0;
        lv_label_set_text(s_tz_val, CLOCK_ZONES[z].name);
        lv_label_set_text(s_tz_desc, tr("For the clock, sunrise and sunset"));
    }
}

static void clockLoadStart(lv_event_t*) { clockRefresh(); }

// ── Clock page handlers (legacy side effects) ───────────────────────────────
static void showChanged(lv_event_t* e) {
    const int v = auraSegGet((lv_obj_t*)lv_event_get_current_target(e));
    clock_show = (v >= CLOCK_SHOW_NEVER && v <= CLOCK_SHOW_ALWAYS) ? v : CLOCK_SHOW_NEVER;
    wifiPrefs.putInt(NVS_KEY_CLOCK_SHOW, clock_show);
    showRefresh();
}

static void afterChanged(lv_event_t* e) {
    clock_timeout_min = lv_slider_get_value((lv_obj_t*)lv_event_get_current_target(e));
    minText(s_after_val, clock_timeout_min);
    showRefresh();   // the note quotes the minutes
}

static void afterEnd(lv_event_t*) { wifiPrefs.putInt(NVS_KEY_CLOCK_TIMEOUT, clock_timeout_min); }

static void h24Changed(lv_event_t* e) {
    clock_12h = !lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_CLOCK_12H, clock_12h);
}

// The four per-face options: user data says which one. They act on the CURRENT
// face; clockFaceSetOpts() persists the byte and re-applies a live clock.
enum { OPT_PLAYER = 0, OPT_WEATHER, OPT_PHOTO, OPT_LOW };
static void optChanged(lv_event_t* e) {
    const bool on = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    ClockFaceOpts o = clockFaceOpts(clock_style);
    switch ((int)(intptr_t)lv_event_get_user_data(e)) {
        case OPT_PLAYER:  o.player = on; break;
        case OPT_WEATHER: o.weather = on; break;
        case OPT_PHOTO:   o.photo = on; break;
        default:          o.low_light = on; break;
    }
    clockFaceSetOpts(clock_style, o, true);
}

static lv_obj_t* optToggle(lv_obj_t* card, const char* label, const char* desc, bool on, int which,
                           lv_obj_t** desc_out) {
    lv_obj_t* sw = asToggle(card, label, desc, on, nullptr, desc_out);
    lv_obj_add_event_cb(sw, optChanged, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)which);
    return sw;
}

static void regionText(int i, char* buf, size_t n) { strlcpy(buf, CLOCK_BG_REGIONS[i].label, n); }
static void regionPicked(int i, void*) {
    clock_bg_kw_idx = i;
    wifiPrefs.putInt(NVS_KEY_CLOCK_KW, clock_bg_kw_idx);
    clockRefresh();
}
static void regionClick(lv_event_t*) {
    asOptionDialog(tr("Region"), tr("Each region has its own daily photos"), CLOCK_BG_REGION_COUNT,
                   (clock_bg_kw_idx >= 0 && clock_bg_kw_idx < CLOCK_BG_REGION_COUNT) ? clock_bg_kw_idx : 0,
                   regionText, regionPicked, nullptr);
}

// The legacy slider allowed any minute 1-60; a saved value off these steps is
// offered as an extra first row so picking it again is possible.
static int s_refresh_extra = 0;
static int refreshAt(int i) {
    if (s_refresh_extra) {
        if (i == 0) return s_refresh_extra;
        i--;
    }
    return REFRESH_MIN[i];
}
static void refreshText(int i, char* buf, size_t n) { snprintf(buf, n, "%d min", refreshAt(i)); }
static void refreshPicked(int i, void*) {
    clock_refresh_min = refreshAt(i);
    wifiPrefs.putInt(NVS_KEY_CLOCK_REFRESH, clock_refresh_min);
    clockRefresh();
}
static void refreshClick(lv_event_t*) {
    s_refresh_extra = clock_refresh_min;
    int sel = 0;
    for (int i = 0; i < REFRESH_N; i++) {
        if (REFRESH_MIN[i] == clock_refresh_min) { s_refresh_extra = 0; sel = i; }
    }
    asOptionDialog(tr("New photo every"), nullptr, REFRESH_N + (s_refresh_extra ? 1 : 0), sel, refreshText,
                   refreshPicked, nullptr);
}

static void weatherChanged(lv_event_t* e) {
    clock_weather_enabled = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_CLOCK_WEATHER_EN, clock_weather_enabled);
    clockRefresh();   // the face's Weather row explains the master
}

static void unitChanged(lv_event_t* e) {
    clock_wx_fahrenheit = auraSegGet((lv_obj_t*)lv_event_get_current_target(e)) == 1;
    wifiPrefs.putBool(NVS_KEY_CLOCK_WEATHER_FAHR, clock_wx_fahrenheit);
    clock_weather_needs_refetch = true;
}

// Row 0 is Automatic (the zone of the Where I am weather, clock_screen.h);
// row i + 1 is CLOCK_ZONES[i]. Picking a named zone is a manual choice.
static void tzText(int i, char* buf, size_t n) {
    if (i == 0) {
        const char* a = clockTzAutoName();
        if (a[0]) snprintf(buf, n, tr("Automatic (%s)"), a);
        else strlcpy(buf, tr("Automatic"), n);
        return;
    }
    strlcpy(buf, CLOCK_ZONES[i - 1].name, n);
}
static void tzPicked(int i, void*) {
    if (i > 0) {
        clock_tz_idx = i - 1;
        wifiPrefs.putInt(NVS_KEY_CLOCK_TZ, clock_tz_idx);
    }
    clockTzSetAuto(i == 0);   // saves, applies the zone, logs
    clockRefresh();
}
static void tzClick(lv_event_t*) {
    const int z = (clock_tz_idx >= 0 && clock_tz_idx < CLOCK_ZONES_COUNT) ? clock_tz_idx : 0;
    asOptionDialog(tr("Time zone"), tr("For the clock, sunrise and sunset"), CLOCK_ZONES_COUNT + 1,
                   clock_tz_auto ? 0 : z + 1, tzText, tzPicked, nullptr);
}

static void openFace(lv_event_t*) { asLoad(s_face_scr); }
static void openLocation(lv_event_t*) { asLoad(s_loc_scr); }
static void backToClock(lv_event_t*) { asLoad(s_scr); }

// ── Face sub-page ───────────────────────────────────────────────────────────
// A 120x72 sketch: the face paints its own (ClockFaceDef.thumb), in the Aura
// settings palette; a face without one shows its name.
static void buildThumb(lv_obj_t* row, const ClockFaceDef* f) {
    lv_obj_t* t = auraBox(row, AS_PAD, 10, 120, 72, AU_FILL_BG, 8);
    lv_obj_set_style_clip_corner(t, true, LV_PART_MAIN);
    if (f->thumb) {
        f->thumb(t);
        return;
    }
    lv_obj_t* l = auraLabel(t, &font_text_14, AU_TEXT2, f->name, 0);
    lv_obj_center(l);
}

static void faceClick(lv_event_t* e);

static void fillFaces(lv_event_t*) {
    lv_obj_clean(s_face_card);
    for (int i = 0; i < CLOCK_FACE_COUNT; i++) {
        const ClockFaceDef* f = CLOCK_FACES[i];
        const bool on = (i == clock_style);
        lv_obj_t* row = auraTap(s_face_card, -1, -1, AS_CW, 92, AU_FILL_NONE, 0, faceClick, (void*)(intptr_t)i);
        if (i) auraHair(row, AS_PAD, 0, AS_CW - 2 * AS_PAD);
        buildThumb(row, f);
        lv_obj_t* n = auraLabel(row, &font_text_16, on ? AU_ACCENT : AU_TEXT, f->name, 320);
        asPos(n, AS_PAD + 136, 24);
        lv_obj_t* d = auraLabel(row, &font_text_14, AU_TEXT3, f->desc ? tr(f->desc) : "", 330);
        asPos(d, AS_PAD + 136, 48);
        lv_obj_t* outer = nullptr;
        lv_obj_t* in = asEdgedBox(row, AS_CW - AS_PAD - 28, 32, 28, 28, 14, 2, on ? AU_FILL_ACCENT : AU_FILL_LINE,
                                  on ? AU_FILL_ACCENT : AU_FILL_SURFACE, &outer);
        lv_obj_set_style_radius(outer, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_radius(in, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        if (on) lv_obj_center(auraIcon(in, &font_aura_16, AU_ON_ACCENT, AU_IC_CHECK));
    }
}

static void faceClick(lv_event_t* e) {
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i == clock_style) return;
    // Legacy face dropdown, verbatim.
    clock_style = i;
    clockFaceClampStyle();
    wifiPrefs.putInt(NVS_KEY_CLOCK_STYLE, clock_style);
    clockStyleChanged();   // swap faces on the already-built clock screen
    // Rebuild after this click has finished with its row.
    lv_obj_t* scr = s_face_scr;
    lv_async_call([](void* s) { if (lv_screen_active() == (lv_obj_t*)s) fillFaces(nullptr); }, scr);
}

static void buildFaces(void) {
    s_face_scr = asScreen(AURA_SET_CLOCK, tr("Face"), true, backToClock);
    lv_obj_t* list = asList(s_face_scr);
    s_face_card = asCard(list);
    lv_obj_add_event_cb(s_face_scr, fillFaces, LV_EVENT_SCREEN_LOAD_START, nullptr);
}

// ── Location sub-page ───────────────────────────────────────────────────────
static void coordsInit(void) {
    s_lat[0] = s_lon[0] = 0;
    if (clock_custom_lat != 0.0f || clock_custom_lon != 0.0f) {
        snprintf(s_lat, sizeof(s_lat), "%.4f", (double)clock_custom_lat);
        snprintf(s_lon, sizeof(s_lon), "%.4f", (double)clock_custom_lon);
    }
}

static void locRefresh(void) {
    const int m = locMethod();
    auraSegSet(s_loc_seg, m);
    lv_obj_set_hidden(s_city_card, m != LOC_CITY);
    lv_obj_set_hidden(s_coord_card, m != LOC_CUSTOM);
    const int c = (m == LOC_CITY) ? clock_weather_city_idx : 1;
    lv_label_set_text(s_city_val, cityShort(c));
    lv_label_set_text(s_city_shown, cityShort(c));
    lv_label_set_text(s_lat_val, s_lat[0] ? s_lat : tr("Not set"));
    lv_label_set_text(s_lon_val, s_lon[0] ? s_lon : tr("Not set"));
    lv_label_set_text(s_name_val, clock_custom_name[0] ? clock_custom_name : tr("Coordinates"));
}

static void locLoadStart(lv_event_t*) { locRefresh(); }

// Legacy persist_custom_loc_from_textareas(): writes all three together.
static void coordsPersist(void) {
    clock_custom_lat = (float)atof(s_lat);
    clock_custom_lon = (float)atof(s_lon);
    wifiPrefs.putString(NVS_KEY_CLOCK_WX_CUSTOM_LAT, s_lat);
    wifiPrefs.putString(NVS_KEY_CLOCK_WX_CUSTOM_LON, s_lon);
    wifiPrefs.putString(NVS_KEY_CLOCK_WX_CUSTOM_NAME, clock_custom_name);
    clock_wx_valid = false;
    clock_weather_needs_refetch = true;
    Serial.printf("[CLOCK] Custom location saved: %.4f, %.4f (%s)\n", (double)clock_custom_lat,
                  (double)clock_custom_lon, clock_custom_name[0] ? clock_custom_name : "no name");
}

static void methodChanged(lv_event_t* e) {
    const int m = auraSegGet((lv_obj_t*)lv_event_get_current_target(e));
    if (m == locMethod()) return;
    if (m == LOC_AUTO) clock_weather_city_idx = 0;
    else if (m == LOC_CITY) {
        if (clock_weather_city_idx == 0 || clock_weather_city_idx == CLOCK_LOC_CUSTOM_IDX) clock_weather_city_idx = 1;
    } else {
        clock_weather_city_idx = CLOCK_LOC_CUSTOM_IDX;
    }
    locationChanged();
    locRefresh();
}

static void cityText(int i, char* buf, size_t n) { strlcpy(buf, CLOCK_CITIES[i + 1].label, n); }
static void cityPicked(int i, void*) {
    clock_weather_city_idx = i + 1;
    locationChanged();
    locRefresh();
}
static void cityClick(lv_event_t*) {
    const int sel = (clock_weather_city_idx >= 1 && clock_weather_city_idx < CLOCK_CITY_COUNT)
                        ? clock_weather_city_idx - 1 : 0;
    asOptionDialog(tr("City"), nullptr, CLOCK_CITY_COUNT - 1, sel, cityText, cityPicked, nullptr);
}

// The pad's keys are the legacy field's accepted set ("0123456789.-").
static void padDone(const char* text, void* user) {
    char* dst = user ? s_lat : s_lon;
    strlcpy(dst, text, sizeof(s_lat));
    coordsPersist();
    locRefresh();
}
static void latClick(lv_event_t*) { asNumberPad(tr("Latitude"), tr("-90 to 90"), s_lat, padDone, (void*)1); }
static void lonClick(lv_event_t*) { asNumberPad(tr("Longitude"), tr("-180 to 180"), s_lon, padDone, nullptr); }

static void nameBack(lv_event_t*) { asLoad(s_loc_scr); }
static void nameDone(const char* text, void*) {
    strlcpy(clock_custom_name, text, sizeof(clock_custom_name));
    coordsPersist();
    asLoad(s_loc_scr);
}
static void nameClick(lv_event_t*) {
    asTextEntryOpen(tr("Location"), tr("Shown as"), tr("Save"), clock_custom_name, 60, tr("e.g. New York"), nameDone, nullptr,
                    nameBack);
}

static void buildLocation(void) {
    s_loc_scr = asScreen(AURA_SET_CLOCK, tr("Location"), true, backToClock);
    lv_obj_t* list = asList(s_loc_scr);
    lv_obj_t* how = asCard(list);
    s_loc_seg = asSegRow(how, tr("Find the weather for"), tr("Where I am\nA city\nCoordinates"), locMethod(), methodChanged);

    s_city_card = asCard(list);
    s_city_val = asChoice(s_city_card, tr("City"), nullptr, "", cityClick, nullptr, nullptr, nullptr);
    s_city_shown = asInfo(s_city_card, tr("Shown as"), "");

    s_coord_card = asCard(list);
    s_lat_val = asChoice(s_coord_card, tr("Latitude"), nullptr, "", latClick, nullptr, nullptr, nullptr);
    s_lon_val = asChoice(s_coord_card, tr("Longitude"), nullptr, "", lonClick, nullptr, nullptr, nullptr);
    s_name_val = asChoice(s_coord_card, tr("Shown as"), tr("Optional. The clock shows it with the weather"), "", nameClick,
                          nullptr, nullptr, nullptr);

    lv_obj_t* note = auraLabel(list, &font_text_14, AU_TEXT3, "", 0);
    lv_obj_set_width(note, SX(AS_CW - 8));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_label_set_text(note, tr("Where I am uses your public IP address, once, to find the nearest city. "
                            "Coordinates lets you type a latitude and a longitude."));
    lv_obj_set_style_margin_left(note, SX(4), LV_PART_MAIN);
    lv_obj_add_event_cb(s_loc_scr, locLoadStart, LV_EVENT_SCREEN_LOAD_START, nullptr);
}

// ── build ───────────────────────────────────────────────────────────────────
void asBuildClock(void) {
    coordsInit();
    s_scr = asScreen(AURA_SET_CLOCK, tr("Clock"), false, nullptr);
    lv_obj_t* list = asList(s_scr);

    lv_obj_t* c1 = asCard(list);
    // One row decides both when the clock comes up and what music does to it
    // (#229). v2.6.0 had two rows and eight combinations, several identical.
    s_show_seg = asSegRow(c1, tr("Show the clock"), tr("Never\nWhen music stops\nAlways"),
             (clock_show >= CLOCK_SHOW_NEVER && clock_show <= CLOCK_SHOW_ALWAYS) ? clock_show : CLOCK_SHOW_NEVER,
             showChanged);
    lv_obj_t* after = asSlider(c1, tr("After"), 1, 60, clock_timeout_min, &s_after_val);
    s_after_slider = after;
    minText(s_after_val, clock_timeout_min);
    lv_obj_add_event_cb(after, afterChanged, LV_EVENT_VALUE_CHANGED, nullptr);
    asOnSliderEnd(after, afterEnd, nullptr);

    // Same style as the location note on the Location page.
    s_show_note = auraLabel(list, &font_text_14, AU_TEXT3, "", 0);
    lv_obj_set_width(s_show_note, SX(AS_CW - 8));
    lv_label_set_long_mode(s_show_note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_margin_left(s_show_note, SX(4), LV_PART_MAIN);

    // The face, then what it shows. The rows below the Face row act on the
    // face named in it; clockRefresh() re-reads them when the face changes.
    const ClockFaceOpts o = clockFaceOpts(clock_style);
    lv_obj_t* c2 = asCard(list);
    s_face_val = asChoice(c2, tr("Face"), "", "", openFace, nullptr, nullptr, &s_face_desc);
    s_opt_player = optToggle(c2, tr("Now playing"), tr("Cover, track and play controls"), o.player, OPT_PLAYER, nullptr);
    s_opt_weather = optToggle(c2, tr("Weather"), tr("Temperature and forecast"), o.weather, OPT_WEATHER,
                              &s_opt_weather_desc);
    s_opt_photo = optToggle(c2, tr("Photo background"), tr("Bing's daily photo behind this face"), o.photo, OPT_PHOTO,
                            nullptr);
    s_opt_low = optToggle(c2, tr("Low light at night"), tr("Dim red during night hours"), o.low_light, OPT_LOW,
                          &s_opt_low_desc);

    lv_obj_t* ct = asCard(list);
    asToggle(ct, tr("24-hour time"), nullptr, !clock_12h, h24Changed, nullptr);

    lv_obj_t* c3 = asCard(list);
    s_region_val = asChoice(c3, tr("Region"), tr("For faces with Photo background on"), "", regionClick, nullptr, nullptr,
                            nullptr);
    s_refresh_val = asChoice(c3, tr("New photo every"), nullptr, "", refreshClick, nullptr, nullptr, nullptr);

    lv_obj_t* c4 = asCard(list);
    asToggle(c4, tr("Weather"), tr("Fetch the forecast for the clock and the player"), clock_weather_enabled,
             weatherChanged, nullptr);
    s_loc_val = asChoice(c4, tr("Location"), "", "", openLocation, nullptr, nullptr, &s_loc_desc);
    asPick(c4, tr("Temperature"), nullptr, "\xC2\xB0" "C\n\xC2\xB0" "F", clock_wx_fahrenheit ? 1 : 0, 140, unitChanged);

    lv_obj_t* c5 = asCard(list);
    s_tz_val = asChoice(c5, tr("Time zone"), tr("For the clock, sunrise and sunset"), "", tzClick, nullptr, nullptr,
                        &s_tz_desc);

    clockRefresh();
    lv_obj_add_event_cb(s_scr, clockLoadStart, LV_EVENT_SCREEN_LOAD_START, nullptr);
    asRegisterSection(AURA_SET_CLOCK, s_scr);

    buildFaces();
    buildLocation();
}
