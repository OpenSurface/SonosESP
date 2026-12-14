/**
 * Aura settings - Clock: when it shows, the face, 12/24-hour, the photo
 * backdrop, weather and its location, and the time zone. Sub-pages: Face and
 * Location; pickers are option dialogs, coordinates use the number pad.
 * Design: screens/SettingsMore.py (clock, faces, pickers, coordinates) and
 * Extras.py location(). Semantics and NVS keys: legacy ui_clock_settings.cpp
 * (deleted in 2.5.0; see git history).
 *
 * Faces come from the CLOCK_FACES registry (clock_face.h), never a fixed list:
 * the four Aura faces get the design's thumbnails by name, any other face a
 * plain one.
 */
#include "aura_settings_int.h"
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
static lv_obj_t* s_face_val = nullptr;
static lv_obj_t* s_face_desc = nullptr;
static lv_obj_t* s_region_val = nullptr;
static lv_obj_t* s_refresh_val = nullptr;
static lv_obj_t* s_loc_val = nullptr;
static lv_obj_t* s_loc_desc = nullptr;
static lv_obj_t* s_tz_val = nullptr;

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

static const ClockFaceDef* faceAt(int i) { return (i >= 0 && i < CLOCK_FACE_COUNT) ? &CLOCK_FACES[i] : nullptr; }

// ── the Clock page values ───────────────────────────────────────────────────
static void clockRefresh(void) {
    const ClockFaceDef* f = faceAt(clock_style);
    lv_label_set_text(s_face_val, f ? f->name : "");
    lv_label_set_text(s_face_desc, f ? f->desc : "");
    const int r = (clock_bg_kw_idx >= 0 && clock_bg_kw_idx < CLOCK_BG_REGION_COUNT) ? clock_bg_kw_idx : 0;
    lv_label_set_text(s_region_val, CLOCK_BG_REGIONS[r].label);
    minText(s_refresh_val, clock_refresh_min);
    switch (locMethod()) {
        case LOC_CITY:
            lv_label_set_text(s_loc_val, cityShort(clock_weather_city_idx));
            lv_label_set_text(s_loc_desc, "Picked from the city list");
            break;
        case LOC_CUSTOM:
            if (clock_custom_name[0]) lv_label_set_text(s_loc_val, clock_custom_name);
            else lv_label_set_text_fmt(s_loc_val, "%s, %s", s_lat[0] ? s_lat : "?", s_lon[0] ? s_lon : "?");
            lv_label_set_text(s_loc_desc, "Typed coordinates");
            break;
        default:
            lv_label_set_text(s_loc_val, "Where I am");
            lv_label_set_text(s_loc_desc, "Found from your IP address");
            break;
    }
    const int z = (clock_tz_idx >= 0 && clock_tz_idx < CLOCK_ZONES_COUNT) ? clock_tz_idx : 0;
    lv_label_set_text(s_tz_val, CLOCK_ZONES[z].name);
}

static void clockLoadStart(lv_event_t*) { clockRefresh(); }

// ── Clock page handlers (legacy side effects) ───────────────────────────────
static void modeChanged(lv_event_t* e) {
    clock_mode = auraSegGet((lv_obj_t*)lv_event_get_current_target(e));
    wifiPrefs.putInt(NVS_KEY_CLOCK_MODE, clock_mode);
}

static void afterChanged(lv_event_t* e) {
    clock_timeout_min = lv_slider_get_value((lv_obj_t*)lv_event_get_current_target(e));
    minText(s_after_val, clock_timeout_min);
}

static void afterEnd(lv_event_t*) { wifiPrefs.putInt(NVS_KEY_CLOCK_TIMEOUT, clock_timeout_min); }

static void h24Changed(lv_event_t* e) {
    clock_12h = !lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_CLOCK_12H, clock_12h);
}

static void photoChanged(lv_event_t* e) {
    clock_picsum_enabled = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_CLOCK_PICSUM, clock_picsum_enabled);
}

static void regionText(int i, char* buf, size_t n) { strlcpy(buf, CLOCK_BG_REGIONS[i].label, n); }
static void regionPicked(int i, void*) {
    clock_bg_kw_idx = i;
    wifiPrefs.putInt(NVS_KEY_CLOCK_KW, clock_bg_kw_idx);
    clockRefresh();
}
static void regionClick(lv_event_t*) {
    asOptionDialog("Region", "Each region has its own daily photos", CLOCK_BG_REGION_COUNT,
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
    asOptionDialog("New photo every", nullptr, REFRESH_N + (s_refresh_extra ? 1 : 0), sel, refreshText,
                   refreshPicked, nullptr);
}

static void weatherChanged(lv_event_t* e) {
    clock_weather_enabled = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_CLOCK_WEATHER_EN, clock_weather_enabled);
}

static void unitChanged(lv_event_t* e) {
    clock_wx_fahrenheit = auraSegGet((lv_obj_t*)lv_event_get_current_target(e)) == 1;
    wifiPrefs.putBool(NVS_KEY_CLOCK_WEATHER_FAHR, clock_wx_fahrenheit);
    clock_weather_needs_refetch = true;
}

static void tzText(int i, char* buf, size_t n) { strlcpy(buf, CLOCK_ZONES[i].name, n); }
static void tzPicked(int i, void*) {
    clock_tz_idx = i;
    wifiPrefs.putInt(NVS_KEY_CLOCK_TZ, clock_tz_idx);
    setenv("TZ", CLOCK_ZONES[clock_tz_idx].posix, 1);
    tzset();
    Serial.printf("[CLOCK] Timezone: %s (%s)\n", CLOCK_ZONES[clock_tz_idx].name, CLOCK_ZONES[clock_tz_idx].posix);
    clockRefresh();
}
static void tzClick(lv_event_t*) {
    asOptionDialog("Time zone", "For the clock, sunrise and sunset", CLOCK_ZONES_COUNT,
                   (clock_tz_idx >= 0 && clock_tz_idx < CLOCK_ZONES_COUNT) ? clock_tz_idx : 0, tzText, tzPicked,
                   nullptr);
}

static void openFace(lv_event_t*) { asLoad(s_face_scr); }
static void openLocation(lv_event_t*) { asLoad(s_loc_scr); }
static void backToClock(lv_event_t*) { asLoad(s_scr); }

// ── Face sub-page ───────────────────────────────────────────────────────────
// The Dial sketch: ring, rim arc and two hands, painted from the live palette.
static void dialThumbDraw(lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int32_t cx = a.x1 + SMIN(8 + 28), cy = a.y1 + SMIN(8 + 28);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = cx;
    arc.center.y = cy;
    arc.radius = SMIN(25);
    arc.width = SMIN(3);
    arc.color = lv_color_hex(aura_pal.raised);
    arc.start_angle = 0;
    arc.end_angle = 360;
    lv_draw_arc(layer, &arc);
    arc.color = lv_color_hex(aura_pal.accent);
    arc.rounded = 1;
    arc.start_angle = 270;
    arc.end_angle = 30;
    lv_draw_arc(layer, &arc);
    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.color = lv_color_hex(aura_pal.text);
    ln.round_start = 1;
    ln.round_end = 1;
    ln.width = SMIN(3);
    ln.p1.x = cx;
    ln.p1.y = cy;
    ln.p2.x = cx - SMIN(2);
    ln.p2.y = cy + SMIN(12);
    lv_draw_line(layer, &ln);
    ln.width = SMIN(2);
    ln.p2.x = cx + SMIN(10);
    ln.p2.y = cy + SMIN(14);
    lv_draw_line(layer, &ln);
}

static void thumbBar(lv_obj_t* t, int x, int y, int w, int h, AuraFill fill) {
    auraBox(t, x, y, w, h, fill, h / 2 > 0 ? h / 2 : 1);
}

static void thumbDisc(lv_obj_t* t, int x, int y, int d, AuraFill fill) {
    lv_obj_t* b = auraBox(t, x, y, d, d, fill, 999);
    lv_obj_set_size(b, SMIN(d), SMIN(d));
}

static void buildThumb(lv_obj_t* row, const char* name) {
    lv_obj_t* t = auraBox(row, AS_PAD, 10, 120, 72, AU_FILL_BG, 8);
    lv_obj_set_style_clip_corner(t, true, LV_PART_MAIN);
    if (strcmp(name, "Aura") == 0) {
        lv_obj_t* l = auraLabel(t, &font_text_24, AU_TEXT, "18:24", 0);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, SY(6));
        auraBox(t, 10, 46, 100, 16, AU_FILL_RAISED, 8);
        thumbDisc(t, 92, 49, 10, AU_FILL_ACCENT);
    } else if (strcmp(name, "Duo") == 0) {
        auraBox(t, 10, 10, 38, 38, AU_FILL_RAISED, 0);
        lv_obj_t* l = auraLabel(t, &font_text_20, AU_TEXT, "18:24", 0);
        asPos(l, 56, 16);
        thumbBar(t, 10, 56, 56, 4, AU_FILL_LINE);
        thumbDisc(t, 98, 52, 12, AU_FILL_ACCENT);
    } else if (strcmp(name, "Dial") == 0) {
        lv_obj_add_event_cb(t, dialThumbDraw, LV_EVENT_DRAW_MAIN_END, nullptr);
        thumbBar(t, 74, 16, 36, 5, AU_FILL_TEXT2);
        thumbBar(t, 74, 28, 26, 4, AU_FILL_ACCENT);
        thumbDisc(t, 74, 46, 12, AU_FILL_ACCENT);
    } else {
        // "Quiet", and any face the registry gains later.
        lv_obj_t* l = auraLabel(t, &font_text_24, AU_TEXT, "18:24", 0);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, SY(14));
        thumbBar(t, 44, 52, 32, 3, AU_FILL_LINE);
    }
}

static void faceClick(lv_event_t* e);

static void fillFaces(lv_event_t*) {
    lv_obj_clean(s_face_card);
    for (int i = 0; i < CLOCK_FACE_COUNT; i++) {
        const ClockFaceDef* f = &CLOCK_FACES[i];
        const bool on = (i == clock_style);
        lv_obj_t* row = auraTap(s_face_card, -1, -1, AS_CW, 92, AU_FILL_NONE, 0, faceClick, (void*)(intptr_t)i);
        if (i) auraHair(row, AS_PAD, 0, AS_CW - 2 * AS_PAD);
        buildThumb(row, f->name);
        lv_obj_t* n = auraLabel(row, &font_text_16, on ? AU_ACCENT : AU_TEXT, f->name, 320);
        asPos(n, AS_PAD + 136, 24);
        lv_obj_t* d = auraLabel(row, &font_text_14, AU_TEXT3, f->desc ? f->desc : "", 330);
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
    s_face_scr = asScreen(AURA_SET_CLOCK, "Face", true, backToClock);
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
    lv_label_set_text(s_lat_val, s_lat[0] ? s_lat : "Not set");
    lv_label_set_text(s_lon_val, s_lon[0] ? s_lon : "Not set");
    lv_label_set_text(s_name_val, clock_custom_name[0] ? clock_custom_name : "Coordinates");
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
    asOptionDialog("City", nullptr, CLOCK_CITY_COUNT - 1, sel, cityText, cityPicked, nullptr);
}

// The pad's keys are the legacy field's accepted set ("0123456789.-").
static void padDone(const char* text, void* user) {
    char* dst = user ? s_lat : s_lon;
    strlcpy(dst, text, sizeof(s_lat));
    coordsPersist();
    locRefresh();
}
static void latClick(lv_event_t*) { asNumberPad("Latitude", "-90 to 90", s_lat, padDone, (void*)1); }
static void lonClick(lv_event_t*) { asNumberPad("Longitude", "-180 to 180", s_lon, padDone, nullptr); }

static void nameBack(lv_event_t*) { asLoad(s_loc_scr); }
static void nameDone(const char* text, void*) {
    strlcpy(clock_custom_name, text, sizeof(clock_custom_name));
    coordsPersist();
    asLoad(s_loc_scr);
}
static void nameClick(lv_event_t*) {
    asTextEntryOpen("Location", "Shown as", "Save", clock_custom_name, 60, "e.g. New York", nameDone, nullptr,
                    nameBack);
}

static void buildLocation(void) {
    s_loc_scr = asScreen(AURA_SET_CLOCK, "Location", true, backToClock);
    lv_obj_t* list = asList(s_loc_scr);
    lv_obj_t* how = asCard(list);
    s_loc_seg = asSegRow(how, "Find the weather for", "Where I am\nA city\nCoordinates", locMethod(), methodChanged);

    s_city_card = asCard(list);
    s_city_val = asChoice(s_city_card, "City", nullptr, "", cityClick, nullptr, nullptr, nullptr);
    s_city_shown = asInfo(s_city_card, "Shown as", "");

    s_coord_card = asCard(list);
    s_lat_val = asChoice(s_coord_card, "Latitude", nullptr, "", latClick, nullptr, nullptr, nullptr);
    s_lon_val = asChoice(s_coord_card, "Longitude", nullptr, "", lonClick, nullptr, nullptr, nullptr);
    s_name_val = asChoice(s_coord_card, "Shown as", "Optional. The clock shows it with the weather", "", nameClick,
                          nullptr, nullptr, nullptr);

    lv_obj_t* note = auraLabel(list, &font_text_14, AU_TEXT3, "", 0);
    lv_obj_set_width(note, SX(AS_CW - 8));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_label_set_text(note, "Where I am uses your public IP address, once, to find the nearest city. "
                            "Coordinates lets you type a latitude and a longitude.");
    lv_obj_set_style_margin_left(note, SX(4), LV_PART_MAIN);
    lv_obj_add_event_cb(s_loc_scr, locLoadStart, LV_EVENT_SCREEN_LOAD_START, nullptr);
}

// ── build ───────────────────────────────────────────────────────────────────
void asBuildClock(void) {
    coordsInit();
    s_scr = asScreen(AURA_SET_CLOCK, "Clock", false, nullptr);
    lv_obj_t* list = asList(s_scr);

    lv_obj_t* c1 = asCard(list);
    asSegRow(c1, "Show the clock", "Never\nOn inactivity\nWhen paused\nWhen stopped",
             (clock_mode >= 0 && clock_mode <= 3) ? clock_mode : 0, modeChanged);
    lv_obj_t* after = asSlider(c1, "After", 1, 60, clock_timeout_min, &s_after_val);
    minText(s_after_val, clock_timeout_min);
    lv_obj_add_event_cb(after, afterChanged, LV_EVENT_VALUE_CHANGED, nullptr);
    asOnSliderEnd(after, afterEnd, nullptr);

    lv_obj_t* c2 = asCard(list);
    s_face_val = asChoice(c2, "Face", "", "", openFace, nullptr, nullptr, &s_face_desc);
    asToggle(c2, "24-hour time", nullptr, !clock_12h, h24Changed, nullptr);

    lv_obj_t* c3 = asCard(list);
    asToggle(c3, "Photo background", "Bing's daily photo behind the clock", clock_picsum_enabled, photoChanged,
             nullptr);
    s_region_val = asChoice(c3, "Region", nullptr, "", regionClick, nullptr, nullptr, nullptr);
    s_refresh_val = asChoice(c3, "New photo every", nullptr, "", refreshClick, nullptr, nullptr, nullptr);

    lv_obj_t* c4 = asCard(list);
    asToggle(c4, "Weather", "Temperature, wind and a 6-hour forecast", clock_weather_enabled, weatherChanged,
             nullptr);
    s_loc_val = asChoice(c4, "Location", "", "", openLocation, nullptr, nullptr, &s_loc_desc);
    asPick(c4, "Temperature", nullptr, "\xC2\xB0" "C\n\xC2\xB0" "F", clock_wx_fahrenheit ? 1 : 0, 140, unitChanged);

    lv_obj_t* c5 = asCard(list);
    s_tz_val = asChoice(c5, "Time zone", "For the clock, sunrise and sunset", "", tzClick, nullptr, nullptr, nullptr);

    clockRefresh();
    lv_obj_add_event_cb(s_scr, clockLoadStart, LV_EVENT_SCREEN_LOAD_START, nullptr);
    asRegisterSection(AURA_SET_CLOCK, s_scr);

    buildFaces();
    buildLocation();
}
