/**
 * Clock / Screensaver Screen
 *
 * Full-screen clock with NTP time, optional Bing daily-wallpaper background.
 * Activates based on user-configured inactivity or playback-state triggers.
 * All Sonos art/lyrics tasks are stopped while the clock is shown.
 *
 * Architecture:
 *  - checkClockTrigger()  : called every loop() iteration, drives state machine
 *  - clockBgTask          : FreeRTOS task that downloads + decodes Flickr JPEG
 *  - exitClockScreen()    : called from touch handler or when music resumes
 */

#include "ui_common.h"
#include "config.h"
#include "ui_network_guard.h"
#include "clock_screen.h"
#include "aura_devnav.h"
#include "aura.h"
#include "aura_ui.h"
#include "clock_face.h"
#include "../aura/clock_kit.h"   // ckScreenStyle

#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// Undefine shared macros before JPEGDEC
#undef INTELSHORT
#undef INTELLONG
#undef MOTOSHORT
#undef MOTOLONG
#include <JPEGDEC.h>
#include "ui_fonts.h"

// ============================================================================
// Keeps only images[].urlbase from Bing's reply.
//
// The response carries titles, copyright strings, descriptions and several URL
// variants per image, in whatever language the market speaks. Filtering at
// parse time means the JSON document only ever holds the handful of short
// strings actually used, instead of a few KB of prose this code discards.
static const JsonDocument& bingFilter() {
    static StaticJsonDocument<64> filter;
    if (filter.isNull() || filter.size() == 0) {
        filter["images"][0]["urlbase"] = true;
    }
    return filter;
}

// ── Don't show the same wallpaper twice in a row ────────────────────────────
//
// Bing does NOT give each market its own photos. Checked against the live
// endpoint: en-US and ja-JP share five of their eight images, differing only
// in the locale tag inside the urlbase -
//   /th?id=OHR.FallAspens_EN-US7211031109
//   /th?id=OHR.FallAspens_JA-JP7201900997
// - so "Shuffle all" across 12 markets does NOT give 12x8 photos. It gives a
// mostly-global set plus two or three local extras each, and the shared ones
// come up again and again. That is why the background felt like the same
// handful repeating.
//
// So the key is the photo NAME between "OHR." and "_", which is
// locale-independent and identifies the actual image across every market.
static uint32_t bingPhotoKey(const char* urlbase) {
    const char* p = strstr(urlbase, "OHR.");
    if (!p) return 0;
    p += 4;
    uint32_t h = 2166136261u;                 // FNV-1a
    for (; *p && *p != '_'; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    return h ? h : 1;                         // 0 means "no key"
}

// Small ring of recently shown photos. Eight covers more than a clock session
// at the default 10-minute refresh, and the pool is ~15 days deep per market
// once idx is randomised, so this rarely has to reject more than one.
#define CLOCK_BG_RECENT 8
// Set by LV_EVENT_SCREEN_UNLOADED on scr_clock (the exit fade has finished),
// cleared by exitClockScreen(). LVGL thread only.
static bool s_clock_unloaded = false;

static uint32_t s_bg_recent[CLOCK_BG_RECENT] = {0};
static uint8_t  s_bg_recent_at = 0;

static bool bingRecentlyShown(uint32_t key) {
    if (!key) return false;
    for (int i = 0; i < CLOCK_BG_RECENT; i++) if (s_bg_recent[i] == key) return true;
    return false;
}
static void bingRememberShown(uint32_t key) {
    if (!key) return;
    s_bg_recent[s_bg_recent_at] = key;
    s_bg_recent_at = (uint8_t)((s_bg_recent_at + 1) % CLOCK_BG_RECENT);
}

// JPEGDEC callback globals for clock background (file-scoped, not shared)
// ============================================================================
static uint16_t* clk_jpeg_dest   = nullptr;  // Points to clock_bg_buffer during decode
static int       clk_jpeg_stride = 0;        // Full image width (pixels) for row offset
static int       clock_decoded_w = 0;        // Actual pixels-written width  (set by callback, NOT getWidth())
static int       clock_decoded_h = 0;        // Actual pixels-written height

static int IRAM_ATTR clockJpegCallback(JPEGDRAW* pDraw) {
    if (!clk_jpeg_dest) return 0;

    for (int y = 0; y < pDraw->iHeight; y++) {
        int dst_y = pDraw->y + y;
        if (dst_y < 0 || dst_y >= CLOCK_BG_HEIGHT) continue;
        int dst_x = pDraw->x;
        if (dst_x < 0 || dst_x >= CLOCK_BG_WIDTH) continue;
        int copy_w = min(pDraw->iWidth, CLOCK_BG_WIDTH - dst_x);
        memcpy(
            clk_jpeg_dest + dst_y * clk_jpeg_stride + dst_x,
            pDraw->pPixels + y * pDraw->iWidth,
            (size_t)copy_w * 2
        );
        // Track the rightmost and bottommost pixel actually written.
        // This captures the true decoded region regardless of what getWidth()/getHeight() report,
        // which matters if the JPEG is partially decoded (e.g. truncated download or unsupported
        // encoding). LV_IMAGE_ALIGN_STRETCH will then scale this real region to fill the widget.
        int right  = dst_x + copy_w;
        int bottom = dst_y + 1;
        if (right  > clock_decoded_w) clock_decoded_w = right;
        if (bottom > clock_decoded_h) clock_decoded_h = bottom;
    }
    return 1;  // Always continue — never abort decode mid-image
}

// ============================================================================
// Auto-detected location cache — fetched once per clock session via ip-api.com.
// Reset when clock exits so next session re-detects (avoids stale IP location).
// ============================================================================
static float clock_auto_lat = 0.0f;
static float clock_auto_lon = 0.0f;
static bool  clock_auto_loc_valid = false;  // true once ip-api.com responded OK

// ============================================================================
// Clock tick — hands the second to the face (lv_timer, main thread only)
// ============================================================================
static lv_timer_t* clock_tick_timer = nullptr;
static void clock_tick_cb(lv_timer_t* timer);

// Builds the selected face (deleting any other) and starts a session: the next
// tick hands it everything (CK_CHG_ALL). Runs on every clock entry and when the
// face or its options change while the clock is up. The photo layer shows only
// when the face has its Photo option on.
static void applyClockStyle(void) {
    if (!scr_clock) return;
    clockFaceShow(scr_clock);
    if (clock_bg_img) lv_obj_set_hidden(clock_bg_img, !clockFaceWantsPhoto());
}

void clockStyleChanged(void) {
    // Not up: nothing is built; the face is built on the next entry.
    if (clock_state != CLOCK_ACTIVE) return;
    applyClockStyle();
    clock_tick_cb(nullptr);   // no second of stale colours
}

static void clock_tick_cb(lv_timer_t* /*timer*/) {
    if (!scr_clock) return;
    // auraNow() never blocks (the blocking getLocalTime parked the LVGL thread
    // for 100 ms of every second before NTP synced) and never misses a tick once
    // synced. Until then the face stays hidden (the numeral fonts have no glyph
    // to stand in for an unknown time).
    struct tm timeinfo;
    if (!auraNow(&timeinfo)) return;
    clockFaceTick(&timeinfo);
}

// ============================================================================
// Weather fetch — Open-Meteo API (no key, JSON, temp/humidity/wind/hourly).
// Step 1 (auto-detect only): GET http://ip-api.com/json → lat/lon via plain HTTP.
// Step 2: HTTPS to api.open-meteo.com → current + next 5 hours.
// Called from clockBgTask (FreeRTOS context); writes to clock_wx_* globals.
// ============================================================================
// ============================================================================
// clockNetAcquire — cooldowns + network_mutex for one clockBgTask request
// ============================================================================
// The album art task keeps running through the clock (beginClockEntry), so a
// track change can start a cover download at any point of this task's waits.
// sdioPreWait() alone cannot cover that: it reads last_art_download_end_ms
// once, BEFORE the art download that starts during its 3s sleep, and the
// xSemaphoreTake() after it then wakes ~0ms after art releases the mutex, so a
// TLS handshake would start right behind art's TCP close instead of 3s after
// it (the :928 overflow pattern, ui_network_guard.cpp step 4). The lyrics task
// carries exactly this guard (lyrics.cpp); this is the same one:
//   1. wait for an art download in flight to finish (bounded),
//   2. the cooldowns, now seeing art's fresh end stamp,
//   3. re-check after the cooldowns and again after the take; on a hit, give
//      the mutex back and go round, at most CLOCK_NET_TRIES times.
// `raise`, when given, is set after the cooldowns and before the take (the
// art task's protocol, see the photo step) and cleared again on failure.
// Returns true holding network_mutex; false = skip this request (the photo and
// weather are both re-tried by the next cycle).
#define CLOCK_NET_TRIES 3
static bool clockNetAcquire(const char* tag, uint32_t flags, uint32_t mutex_wait_ms,
                            volatile bool* raise) {
    const unsigned long gap = (flags & SDIO_WAIT_HTTPS_COOLDOWN) ? SDIO_HTTPS_COOLDOWN_MS
                                                                 : SDIO_INTER_DOWNLOAD_MS;
    auto artBusy = []() { return art_download_in_progress; };
    auto artRecent = [gap]() {
        return last_art_download_end_ms > 0 && millis() - last_art_download_end_ms < gap;
    };
    for (int t = 0; t < CLOCK_NET_TRIES; t++) {
        const unsigned long w0 = millis();
        while (artBusy() && millis() - w0 < LYRICS_ART_WAIT_TIMEOUT_MS) {
            if (clock_bg_shutdown_requested) return false;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (!sdioPreWait(tag, flags, &clock_bg_shutdown_requested)) return false;
        if (artBusy()) {
            Serial.printf("[%s] Art download started during the cooldown, waiting\n", tag);
            continue;
        }
        if (raise) *raise = true;
        if (xSemaphoreTake(network_mutex, pdMS_TO_TICKS(mutex_wait_ms)) != pdTRUE) {
            if (raise) *raise = false;
            Serial.printf("[%s] No mutex, skipping\n", tag);
            return false;
        }
        if (clock_bg_shutdown_requested) {
            if (raise) *raise = false;
            xSemaphoreGive(network_mutex);
            return false;
        }
        if (!artBusy() && !artRecent()) return true;
        // Art took the link while we waited for it: back off and let its
        // residue drain before this request goes out.
        if (raise) *raise = false;
        xSemaphoreGive(network_mutex);
        Serial.printf("[%s] Art download just ran, backing off\n", tag);
    }
    Serial.printf("[%s] Link kept busy by art, skipping this cycle\n", tag);
    return false;
}

// ============================================================================
// Time zone: Automatic
// ----------------------------------------------------------------------------
// The weather request already carries &timezone=auto, so Open-Meteo names the
// zone of the coordinates it was given ("timezone") and its current offset
// ("utc_offset_seconds"). With the weather location on Where I am that is the
// panel's own zone; with a city or typed coordinates it is that place's, so
// only Where I am counts. Nothing extra is requested: this reads a reply that
// was downloaded anyway.
//
// A name in CLOCK_ZONES[] gets that zone, daylight-saving rules included, as
// long as the table's rule gives the reply's offset right now. Some rows carry
// rules the country has since dropped (Sao Paulo, Mexico City, Caracas...), so
// a rule that disagrees with the reply loses: that zone, and any name not in
// the table, gets the reply's offset as a fixed zone. The weather comes every
// 15 min, so a daylight-saving change is picked up by the next reply.
//
// clockBgTask runs on a PSRAM stack and must not touch NVS or the TZ variable
// (see the custom-location branch below), so it only hands the pair over in a
// one-slot mailbox; checkClockTrigger() on the main task applies and saves it.
// ============================================================================
#define CLOCK_TZ_NONE  (-1)   // s_auto_idx: nothing resolved yet (UTC)
#define CLOCK_TZ_FIXED (-2)   // s_auto_idx: fixed s_auto_off (not in the table, or its rule is out of date)
#define CLOCK_TZ_NAME_LEN 48

// The zone Automatic uses. Main task writes; clockTzApply() may read the two
// ints from another task (single-word reads).
static char         s_auto_name[CLOCK_TZ_NAME_LEN] = "";
static volatile int s_auto_idx = CLOCK_TZ_NONE;
static volatile int s_auto_off = 0;           // seconds east of UTC

// The last zone a Where I am reply named, kept in RAM while Automatic is off,
// so turning it on applies at once without waiting for the next forecast.
static char s_seen_name[CLOCK_TZ_NAME_LEN] = "";
static int  s_seen_off = 0;

// Mailbox, clockBgTask -> main task. The writer fills it only while empty and
// sets the flag last; the reader copies it out, then clears the flag.
static char          s_tz_rx_name[CLOCK_TZ_NAME_LEN];
static volatile int  s_tz_rx_off   = 0;
static volatile bool s_tz_rx_ready = false;

// Names tzdata has renamed, which a reply may use while the table keeps the
// older one.
static const struct { const char* from; const char* to; } CLOCK_TZ_ALIASES[] = {
    {"Europe/Kyiv",   "Europe/Kiev"},
    {"Asia/Calcutta", "Asia/Kolkata"},
    {"Asia/Saigon",   "Asia/Ho_Chi_Minh"},
    {"Etc/UTC",       "UTC"},
};

static int clockZoneFind(const char* name) {
    if (!name || !name[0]) return CLOCK_TZ_NONE;
    for (size_t a = 0; a < sizeof(CLOCK_TZ_ALIASES) / sizeof(CLOCK_TZ_ALIASES[0]); a++) {
        if (strcmp(name, CLOCK_TZ_ALIASES[a].from) == 0) { name = CLOCK_TZ_ALIASES[a].to; break; }
    }
    for (int i = 0; i < CLOCK_ZONES_COUNT; i++) {
        if (strcmp(name, CLOCK_ZONES[i].name) == 0) return i;
    }
    return CLOCK_TZ_FIXED;
}

// A fixed offset as a POSIX TZ string. POSIX counts west of Greenwich as
// positive, so the sign is the reverse of the usual one: UTC+2 is "<+02>-2",
// UTC-3 is "<-03>3", UTC+5:30 is "<+0530>-5:30".
static void clockTzFixedPosix(int off, char* buf, size_t n) {
    if (off == 0) { strlcpy(buf, "UTC0", n); return; }
    const int a = off > 0 ? off : -off;
    const int h = a / 3600, m = (a % 3600) / 60;
    const char sign = off > 0 ? '+' : '-';
    const char* west = off > 0 ? "-" : "";
    if (m) snprintf(buf, n, "<%c%02d%02d>%s%d:%02d", sign, h, m, west, h, m);
    else   snprintf(buf, n, "<%c%02d>%s%d", sign, h, west, h);
}

void clockTzApply(void) {
    char tz[40];
    if (!clock_tz_auto) {
        const int z = (clock_tz_idx >= 0 && clock_tz_idx < CLOCK_ZONES_COUNT) ? clock_tz_idx : 0;
        strlcpy(tz, CLOCK_ZONES[z].posix, sizeof(tz));
    } else {
        const int ai = s_auto_idx;
        if (ai >= 0 && ai < CLOCK_ZONES_COUNT) strlcpy(tz, CLOCK_ZONES[ai].posix, sizeof(tz));
        else if (ai == CLOCK_TZ_FIXED)         clockTzFixedPosix(s_auto_off, tz, sizeof(tz));
        else                                   strlcpy(tz, "UTC0", sizeof(tz));
    }
    setenv("TZ", tz, 1);
    tzset();
}

const char* clockTzAutoName(void) { return s_auto_name; }

const char* clockTzName(void) {
    if (clock_tz_auto) return s_auto_name[0] ? s_auto_name : "UTC";
    const int z = (clock_tz_idx >= 0 && clock_tz_idx < CLOCK_ZONES_COUNT) ? clock_tz_idx : 0;
    return CLOCK_ZONES[z].name;
}

void clockTzLoad(void) {
    // Migration for panels from before Automatic existed: if the setting has
    // never been saved AND no zone was ever saved either, the user never
    // picked one, so the panel is Automatic. A saved zone is a zone someone
    // picked, UTC included: manual, nothing changes. (The zone key is only
    // written by a pick in Settings; an index of 0 alone cannot tell "picked
    // UTC" from "never picked".)
    // Not written back: the rule gives the same answer on every boot until
    // the user picks in Settings, which saves the setting.
    if (wifiPrefs.isKey(NVS_KEY_CLOCK_TZ_AUTO)) clock_tz_auto = wifiPrefs.getBool(NVS_KEY_CLOCK_TZ_AUTO, false);
    else                                        clock_tz_auto = !wifiPrefs.isKey(NVS_KEY_CLOCK_TZ);

    s_auto_name[0] = '\0';
    if (wifiPrefs.isKey(NVS_KEY_CLOCK_TZ_ANAME)) {
        String n = wifiPrefs.getString(NVS_KEY_CLOCK_TZ_ANAME, "");
        strlcpy(s_auto_name, n.c_str(), sizeof(s_auto_name));
    }
    s_auto_off = wifiPrefs.getInt(NVS_KEY_CLOCK_TZ_AOFF, 0);
    s_auto_idx = s_auto_name[0] ? clockZoneFind(s_auto_name) : CLOCK_TZ_NONE;
    // A table zone whose rule disagreed with the last reply stays on that
    // reply's offset, so the boot before the first forecast is right too.
    if (s_auto_idx >= 0 && wifiPrefs.isKey(NVS_KEY_CLOCK_TZ_AFIX) &&
        wifiPrefs.getBool(NVS_KEY_CLOCK_TZ_AFIX, false))
        s_auto_idx = CLOCK_TZ_FIXED;
}

// Main task. The offset (seconds east of UTC) that table zone idx's rule gives
// right now, or false while the clock is not set (same test as auraNow()).
// Switches TZ to the rule for one localtime_r, then puts the zone in effect
// back; once per weather reply.
static bool clockZoneOffsetNow(int idx, int* out) {
    const time_t now = time(nullptr);
    struct tm g = {}, l = {};
    gmtime_r(&now, &g);
    if (g.tm_year <= (2016 - 1900)) return false;
    setenv("TZ", CLOCK_ZONES[idx].posix, 1);
    tzset();
    localtime_r(&now, &l);
    clockTzApply();
    int days = l.tm_yday - g.tm_yday;
    if (l.tm_year != g.tm_year) days = (l.tm_year > g.tm_year) ? 1 : -1;
    *out = days * 86400 + (l.tm_hour - g.tm_hour) * 3600 + (l.tm_min - g.tm_min) * 60 + (l.tm_sec - g.tm_sec);
    return true;
}

// Main task. Takes the zone a reply named; saves and applies it only when it
// is a different zone (a table zone's offset moving at daylight saving is not:
// its rules already cover that), or when a table rule turns out to be out of
// date (then the reply's offset is used, and kept up to date, as a fixed zone).
static void clockTzAdopt(const char* name, int off) {
    int idx = clockZoneFind(name);
    if (idx >= 0) {
        // Already on this reply's own offset because the table rule disagreed:
        // ask the rule again once a day at most, not on every reply. In that
        // state clockZoneOffsetNow() swaps a short TZ string for a longer one,
        // and newlib's setenv() allocates a new block for the longer value
        // without freeing the old one: one lost block per weather reply, every
        // 15 minutes, for as long as the rule stays out of date. (On a table
        // zone both strings are the same and nothing is allocated.)
        static bool     s_rule_asked = false;
        static uint32_t s_rule_asked_ms = 0;
        const bool still_fixed = s_auto_idx == CLOCK_TZ_FIXED && s_auto_off == off &&
                                 strcmp(name, s_auto_name) == 0;
        int rule_off = 0;
        if (still_fixed && s_rule_asked && millis() - s_rule_asked_ms < 24UL * 3600UL * 1000UL) {
            idx = CLOCK_TZ_FIXED;
        } else if (clockZoneOffsetNow(idx, &rule_off)) {
            s_rule_asked = true;
            s_rule_asked_ms = millis();
            if (rule_off != off) idx = CLOCK_TZ_FIXED;
        } else if (strcmp(name, s_auto_name) == 0) {
            idx = s_auto_idx;   // clock not set yet: keep what the last check decided
        }
    }
    if (strcmp(name, s_auto_name) == 0 && s_auto_idx == idx && (idx >= 0 || s_auto_off == off)) return;
    strlcpy(s_auto_name, name, sizeof(s_auto_name));
    s_auto_off = off;
    s_auto_idx = idx;
    wifiPrefs.putString(NVS_KEY_CLOCK_TZ_ANAME, s_auto_name);
    wifiPrefs.putInt(NVS_KEY_CLOCK_TZ_AOFF, off);
    wifiPrefs.putBool(NVS_KEY_CLOCK_TZ_AFIX, idx == CLOCK_TZ_FIXED);
    clockTzApply();
    Serial.printf("[CLOCK] Automatic time zone: %s (%s, UTC%+d s)\n", s_auto_name,
                  idx >= 0 ? "table" : "fixed offset", off);
}

void clockTzSetAuto(bool on) {
    clock_tz_auto = on;
    wifiPrefs.putBool(NVS_KEY_CLOCK_TZ_AUTO, on);
    // A zone already seen this session for Where I am applies now.
    if (on && s_seen_name[0] && clock_weather_enabled && clock_weather_city_idx == 0)
        clockTzAdopt(s_seen_name, s_seen_off);
    clockTzApply();
    Serial.printf("[CLOCK] Timezone: %s%s\n", on ? "Automatic, " : "", clockTzName());
}

// clockBgTask side. Drops the hand-over while the last one is still unread
// (one every 15 min, so that only happens if the main task is stalled).
static void clockTzHandOver(const char* name, int off) {
    if (s_tz_rx_ready || !name) return;
    const size_t len = strlen(name);
    if (len == 0 || len >= sizeof(s_tz_rx_name)) return;
    for (size_t i = 0; i < len; i++) {
        const char c = name[i];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        c == '/' || c == '_' || c == '-' || c == '+';
        if (!ok) return;
    }
    if (off < -12 * 3600 || off > 14 * 3600) return;
    memcpy(s_tz_rx_name, name, len + 1);
    s_tz_rx_off = off;
    __sync_synchronize();   // name and offset land before the flag
    s_tz_rx_ready = true;
}

// Main task, every loop (from checkClockTrigger).
static void clockTzTick(void) {
    if (!s_tz_rx_ready) return;
    __sync_synchronize();
    char name[CLOCK_TZ_NAME_LEN];
    strlcpy(name, s_tz_rx_name, sizeof(name));
    const int off = s_tz_rx_off;
    __sync_synchronize();
    s_tz_rx_ready = false;   // the weather task may hand over the next one
    // Re-checked here: the location may have changed while the request was out.
    if (!clock_weather_enabled || clock_weather_city_idx != 0) return;
    strlcpy(s_seen_name, name, sizeof(s_seen_name));
    s_seen_off = off;
    if (clock_tz_auto) clockTzAdopt(name, off);
}

static void fetchClockWeather() {
    if (!clock_weather_enabled) return;

    // Step 1 — resolve coordinates ─────────────────────────────────────────
    float lat = 0.0f, lon = 0.0f;
    // Where I am: the reply's time zone is the panel's (Time zone: Automatic).
    const bool from_here = (clock_weather_city_idx == 0);

    if (from_here) {
        // Auto-detect: use cached result from earlier this session if available
        if (clock_auto_loc_valid) {
            lat = clock_auto_lat;
            lon = clock_auto_lon;
        } else {
            // First fetch this session — call ip-api.com (plain HTTP, no TLS)
            if (!clockNetAcquire("CLKWX", 0, 5000, nullptr)) return;

            WiFiClient ip_client;
            HTTPClient ip_http;
            ip_http.setTimeout(8000);
            bool ip_ok = false;
            if (ip_http.begin(ip_client, "http://ip-api.com/json?fields=lat,lon,city")) {
                int code = ip_http.GET();
                if (code == HTTP_CODE_OK) {
                    DynamicJsonDocument ip_doc(512);
                    WiFiClient* s = ip_http.getStreamPtr();
                    if (s && deserializeJson(ip_doc, *s) == DeserializationError::Ok) {
                        lat = ip_doc["lat"].as<float>();
                        lon = ip_doc["lon"].as<float>();
                        if (lat != 0.0f || lon != 0.0f) {
                            ip_ok = true;
                            clock_auto_lat = lat;
                            clock_auto_lon = lon;
                            clock_auto_loc_valid = true;
                            // Store city name for display
                            const char* cn = ip_doc["city"].as<const char*>();
                            if (cn && cn[0]) {
                                strlcpy(clock_wx_city_name, cn, sizeof(clock_wx_city_name));
                            }
                        }
                    }
                } else {
                    Serial.printf("[CLKWX] IP-locate HTTP %d\n", code);
                }
                ip_http.end();
                ip_client.stop();
            }
            last_network_end_ms = millis();
            xSemaphoreGive(network_mutex);

            if (!ip_ok) { Serial.println("[CLKWX] IP location failed"); return; }
            Serial.printf("[CLKWX] IP location: %.2f, %.2f\n", lat, lon);
        }
    } else if (clock_weather_city_idx == CLOCK_LOC_CUSTOM_IDX) {
        // Custom user-supplied coordinates (issue #74).
        // Read the atomic float globals directly — DO NOT touch NVS here. clockBgTask has a
        // PSRAM stack, and NVS reads internally call spi_flash_disable_interrupts_caches_
        // and_other_cpu() which asserts esp_task_stack_is_sane_cache_disabled() on PSRAM
        // stacks → cache_utils.c:129 panic. (4-byte aligned float reads are atomic.)
        float lat_val = clock_custom_lat;
        float lon_val = clock_custom_lon;
        if (lat_val == 0.0f && lon_val == 0.0f) {
            Serial.println("[CLKWX] Custom location selected but coords are unset");
            return;
        }
        if (lat_val < -90.0f  || lat_val > 90.0f  ||
            lon_val < -180.0f || lon_val > 180.0f) {
            Serial.printf("[CLKWX] Custom coords out of range: %.4f, %.4f\n", lat_val, lon_val);
            return;
        }
        lat = lat_val;
        lon = lon_val;
        // Prefer the user-supplied display name if set; otherwise fall back to "lat, lon".
        // Reading the char buffer is byte-level torn-read-safe (display-only, no crash).
        if (clock_custom_name[0] != '\0') {
            strlcpy(clock_wx_city_name, clock_custom_name, sizeof(clock_wx_city_name));
        } else {
            snprintf(clock_wx_city_name, sizeof(clock_wx_city_name), "%.2f, %.2f", lat, lon);
        }
        Serial.printf("[CLKWX] Using custom location: %.4f, %.4f (%s)\n", lat, lon, clock_wx_city_name);
    } else {
        lat = CLOCK_CITIES[clock_weather_city_idx].lat;
        lon = CLOCK_CITIES[clock_weather_city_idx].lon;
        // Use preset city label as display name
        strlcpy(clock_wx_city_name, CLOCK_CITIES[clock_weather_city_idx].label,
                sizeof(clock_wx_city_name));
    }

    // Step 2 — fetch Open-Meteo current conditions + next 6 future hours ──────
    // Request 7 hours: first entry is the current (already-started) hour, which
    // we skip when tm_min > 0, giving 6 strictly-future hours to display.
    // temperature_unit is passed directly so the API returns values in the right
    // unit — no client-side conversion needed.
    char url[400];   // worst case (long coordinates, fahrenheit) is 343
    snprintf(url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast"
        "?latitude=%.2f&longitude=%.2f"
        "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,uv_index,apparent_temperature"
        "&hourly=weather_code,temperature_2m&forecast_hours=7"
        "&daily=sunrise,sunset,temperature_2m_max,temperature_2m_min&forecast_days=2"
        "&timezone=auto"
        "&temperature_unit=%s",
        lat, lon, clock_wx_fahrenheit ? "fahrenheit" : "celsius");

    for (int attempt = 1; attempt <= 2 && !clock_bg_shutdown_requested; attempt++) {
        // SDIO crash-defence: general + HTTPS cooldowns before Open-Meteo HTTPS.
        // M-3: this IS an HTTPS call (WiFiClientSecure below) — pass the HTTPS-cooldown
        // flag so mbedTLS DMA teardown residue drains, matching the lyrics HTTPS path.
        if (!clockNetAcquire("CLKWX", SDIO_WAIT_HTTPS_COOLDOWN, 5000, nullptr)) return;

        WiFiClientSecure wx_client;
        wx_client.setInsecure();
        HTTPClient wx_http;
        wx_http.setTimeout(15000);

        bool success = false;
        if (wx_http.begin(wx_client, url)) {
            int code = wx_http.GET();
            if (code == HTTP_CODE_OK) {
                // Response with hourly + daily + UV is ~900 bytes; 3072 is generous.
                String body = wx_http.getString();
                DynamicJsonDocument doc(3072);
                auto err = deserializeJson(doc, body);
                body = String();  // Free immediately after parse
                if (err == DeserializationError::Ok) {
                    int cur_temp = (int)roundf(doc["current"]["temperature_2m"].as<float>());
                    int humidity = doc["current"]["relative_humidity_2m"].as<int>();
                    int wmo      = doc["current"]["weather_code"].as<int>();
                    int wind     = (int)roundf(doc["current"]["wind_speed_10m"].as<float>());
                    int uv_idx   = (int)roundf(doc["current"]["uv_index"].as<float>());
                    int apparent = (int)roundf(doc["current"]["apparent_temperature"].as<float>());

                    // Sunrise / sunset — daily[0] is today, format "2026-03-22T06:42"
                    char sunrise_str[8] = "--:--";
                    char sunset_str[8]  = "--:--";
                    JsonArray d_rise = doc["daily"]["sunrise"].as<JsonArray>();
                    JsonArray d_set  = doc["daily"]["sunset"].as<JsonArray>();
                    if (d_rise.size() > 0) {
                        const char* s = d_rise[0].as<const char*>();
                        if (s && strlen(s) >= 16) { strncpy(sunrise_str, s + 11, 5); sunrise_str[5] = '\0'; }
                    }
                    if (d_set.size() > 0) {
                        const char* s = d_set[0].as<const char*>();
                        if (s && strlen(s) >= 16) { strncpy(sunset_str, s + 11, 5); sunset_str[5] = '\0'; }
                    }
                    // Tomorrow's sunrise (the faces' evening arc) and today's
                    // high / low, from the same reply (forecast_days=2).
                    char rise_next_str[8] = "--:--";
                    if (d_rise.size() > 1) {
                        const char* s = d_rise[1].as<const char*>();
                        if (s && strlen(s) >= 16) { strncpy(rise_next_str, s + 11, 5); rise_next_str[5] = '\0'; }
                    }
                    JsonArray d_hi = doc["daily"]["temperature_2m_max"].as<JsonArray>();
                    JsonArray d_lo = doc["daily"]["temperature_2m_min"].as<JsonArray>();
                    const bool hilo_ok = d_hi.size() > 0 && d_lo.size() > 0 && d_hi[0].is<float>() &&
                                         d_lo[0].is<float>();
                    const int hi = hilo_ok ? (int)roundf(d_hi[0].as<float>()) : 0;
                    const int lo = hilo_ok ? (int)roundf(d_lo[0].as<float>()) : 0;

                    // Hourly forecast — next 6 FUTURE hours.
                    // Time format: "2025-02-24T15:00" — hour at chars [11..12].
                    // We fetched 7 entries; skip index 0 if we're already past the
                    // current hour's start (tm_min > 0), so display starts from the
                    // next full hour rather than the already-running hour.
                    JsonArray h_time = doc["hourly"]["time"].as<JsonArray>();
                    JsonArray h_wmo  = doc["hourly"]["weather_code"].as<JsonArray>();
                    JsonArray h_temp = doc["hourly"]["temperature_2m"].as<JsonArray>();
                    int arr_sz = (int)h_time.size();  // should be 7

                    struct tm ti = {};
                    getLocalTime(&ti, 100);
                    int skip = (ti.tm_min > 0) ? 1 : 0;

                    ClockWxHour hourly[6];
                    for (int i = 0; i < 6; i++) {
                        int src = i + skip;
                        const char* ts = (src < arr_sz) ? h_time[src].as<const char*>() : nullptr;
                        // Length-check before indexing +11 into the ISO timestamp:
                        // a short/truncated value ("", "2026") would make atoi read
                        // past the parsed JSON buffer. The sunrise/sunset parse above
                        // already guards this way; this loop did not.
                        hourly[i].hour = (ts && strlen(ts) >= 13) ? atoi(ts + 11) : 0;
                        hourly[i].wmo  = (src < arr_sz) ? h_wmo[src].as<int>()                 : wmo;
                        hourly[i].temp = (src < arr_sz) ? (int)roundf(h_temp[src].as<float>()) : cur_temp;
                    }

                    // NWP model (hourly) is more responsive to active precipitation than
                    // AWS observation (current.weather_code). Use hourly[skip] — the same
                    // entry as the first strip column — so icon/text match the strip.
                    if (arr_sz > skip) wmo = h_wmo[skip].as<int>();

                    clock_wx_temp     = cur_temp;
                    clock_wx_humidity = humidity;
                    clock_wx_wind     = wind;
                    clock_wx_wmo      = wmo;
                    clock_wx_uv       = uv_idx;
                    clock_wx_apparent = apparent;
                    strncpy(clock_wx_sunrise, sunrise_str, sizeof(clock_wx_sunrise));
                    strncpy(clock_wx_sunset,  sunset_str,  sizeof(clock_wx_sunset));
                    strncpy(clock_wx_sunrise_next, rise_next_str, sizeof(clock_wx_sunrise_next));
                    clock_wx_hi         = hi;
                    clock_wx_lo         = lo;
                    clock_wx_hilo_valid = hilo_ok;
                    memcpy(clock_wx_hourly, hourly, sizeof(hourly));
                    clock_wx_valid        = true;
                    clock_weather_updated = true;

                    // The zone of these coordinates (&timezone=auto), for
                    // Time zone: Automatic. Handed to the main task, which
                    // applies and saves it; nothing is set from here.
                    if (from_here && doc["utc_offset_seconds"].is<int>())
                        clockTzHandOver(doc["timezone"].as<const char*>(),
                                        doc["utc_offset_seconds"].as<int>());

                    Serial.printf("[CLKWX] %d°C feels=%d°C uv=%d rise=%s set=%s wmo=%d hum=%d%% wind=%dkm/h city=%s\n",
                                  cur_temp, apparent, uv_idx, sunrise_str, sunset_str,
                                  wmo, humidity, wind, clock_wx_city_name);
                    success = true;
                } else {
                    Serial.printf("[CLKWX] JSON error: %s (attempt %d/2)\n", err.c_str(), attempt);
                }
            } else {
                Serial.printf("[CLKWX] HTTP %d (attempt %d/2)\n", code, attempt);
            }
            wx_http.end();
            wx_client.stop();
        }
        last_https_end_ms   = millis();
        last_network_end_ms = millis();
        xSemaphoreGive(network_mutex);

        if (success) return;
        vTaskDelay(pdMS_TO_TICKS(3000));  // pause before retry (also satisfies HTTPS cooldown)
    }
}

// ============================================================================
// Background picture download + JPEG decode task (FreeRTOS, core 0)
// ============================================================================
void clockBgTask(void* /*param*/) {
    // Give the clock screen a moment to fully render before first download
    vTaskDelay(pdMS_TO_TICKS(1500));
    clock_weather_needs_refetch = true;  // ensure weather fetches on first cycle

    while (!clock_bg_shutdown_requested) {
        // --- Download the Bing daily wallpaper (HTTPS, one attempt) ---
        // Skipped entirely when the current face has its Photo option off
        // (weather-only mode).
        // Two-step: GET the wallpaper index as JSON → pick one → GET the image.
        //
        // picsum.photos is still NOT usable: it serves progressive JPEG and
        // JPEGDEC decodes baseline only. Re-tested including ?grayscale.
        // Bing's fixed-size variants are baseline, and 800x480 is pixel-exact
        // for the 4", so nothing is rescaled on the way in.
        uint8_t* dl_buf = nullptr;
        int dl_total = 0;

        if (clockFaceWantsPhoto() && !clock_bg_weather_only) {
            // DMA guard: skip photo if DMA is depleted. SDIO TX copy buffer (transport_drv.c:290)
            // fails during HTTP SYN when session DMA loss ≥ -66KB — confirmed log16 crash3.
            // Photo is non-critical; weather fetch runs regardless.
            if (heap_caps_get_free_size(MALLOC_CAP_DMA) < CLOCK_BG_MIN_DMA) {
                Serial.printf("[CLKBG] DMA too low (%uKB < %uKB) — skipping photo this cycle\n",
                              (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DMA) / 1024),
                              (unsigned)(CLOCK_BG_MIN_DMA / 1024));
            } else {
                dl_buf = (uint8_t*)heap_caps_malloc(
                    CLOCK_BG_MAX_DL_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            }
        }

        if (dl_buf) {
            // Clamp: the stored index survives across firmware versions, and this
            // list replaced a longer keyword list, so an old value can overrun it.
            int region_idx = clock_bg_kw_idx;
            if (region_idx < 0 || region_idx >= CLOCK_BG_REGION_COUNT) region_idx = 0;

            const char* mkt = CLOCK_BG_REGIONS[region_idx].mkt;
            // "Shuffle all" = empty market → draw a real one each fetch. Markets do
            // not share images, so this widens the pool from 8 to roughly 96.
            if (mkt[0] == '\0' && CLOCK_BG_REGION_COUNT > 1) {
                mkt = CLOCK_BG_REGIONS[1 + (esp_random() % (CLOCK_BG_REGION_COUNT - 1))].mkt;
            }

            // One attempt, not three.
            //
            // loremflickr's 401 is not transient, and the old three-attempt loop
            // meant three TLS handshakes, three mutex holds and three SDIO
            // cooldowns per cycle to fail three times. A photo is decoration: if
            // it does not arrive, the clock and weather are unaffected and the
            // next cycle tries again anyway.
            const int MAX_ATTEMPTS = 1;

            for (int attempt = 1; attempt <= MAX_ATTEMPTS && dl_total == 0 && !clock_bg_shutdown_requested; attempt++) {

                // HTTPS cooldown, which this path previously did NOT take.
                //
                // The old comment here said to keep the plain flag because both
                // steps were plain HTTP. That premise is gone: every candidate
                // host now 301s http to https — GitHub Pages, jsDelivr, Wikimedia,
                // picsum and Bing all do — so there is no plain-HTTP option left
                // anywhere, and mbedTLS residue is now real on this path.
                //
                // Its warning about the 3s silence is still worth respecting, but
                // fetchClockWeather() in this same task already takes exactly this
                // cooldown before its own WiFiClientSecure and has always worked.
                // The download that follows is also SMALLER than before: ~61KB of
                // pixel-exact baseline JPEG, against loremflickr's 100-250KB.
                bool mutex_held = false;
                if (!clockNetAcquire("CLKBG", SDIO_WAIT_HTTPS_COOLDOWN, 8000, nullptr)) break;
                mutex_held = true;

                if (attempt > 1) Serial.printf("[CLKBG] Retry %d/%d\n", attempt, MAX_ATTEMPTS);

                // Step 1: ask Bing which wallpapers are current, pick one at random.
                //
                // Returns ~3KB of JSON listing eight images, each with a "urlbase"
                // like "/th?id=OHR.BearsEars_EN-US9429791451". Appending
                // "_<size>.jpg" to that base yields the image at a fixed size —
                // 800x480 on the 4" is pixel-exact, so nothing is rescaled here.
                //
                // idx is randomised, not fixed at 0. idx is a day offset: idx=0
                // returns days 0-7, idx=7 returns days 7-14, and Bing CLAMPS it
                // there (idx=14 returns exactly the same set as idx=7). So the
                // archive is ~15 days deep and asking only for idx=0 was seeing
                // half of it. Verified against the live endpoint.
                char api_url[160];
                snprintf(api_url, sizeof(api_url),
                         "https://www.bing.com/HPImageArchive.aspx?format=js&idx=%u&n=8&mkt=%s",
                         (unsigned)(esp_random() % 8), mkt);

                String photoUrl = "";
                {
                    WiFiClientSecure api_client;
                    api_client.setInsecure();   // same posture as lyrics, weather, art and OTA
                    HTTPClient api_http;
                    api_http.setTimeout(10000);
                    api_http.setConnectTimeout(10000);

                    if (api_http.begin(api_client, api_url)) {
                        int code = api_http.GET();
                        if (code == HTTP_CODE_OK) {
                            // Cap the read: this is a third party, and getString()
                            // on a chunked reply would grow an Arduino String in
                            // internal DRAM with no bound. Eight entries is ~3KB.
                            const int len = api_http.getSize();
                            if (len > 0 && len <= CLOCK_BG_API_MAX_BYTES) {
                                String body = api_http.getString();
                                DynamicJsonDocument doc(CLOCK_BG_API_JSON_DOC);
                                // Only urlbase is needed; everything else is dropped
                                // before the document is allocated.
                                DeserializationError err = deserializeJson(
                                    doc, body, DeserializationOption::Filter(bingFilter()));
                                body = String();   // free immediately after parse
                                if (err == DeserializationError::Ok) {
                                    JsonArray imgs = doc["images"].as<JsonArray>();
                                    const int n = (int)imgs.size();
                                    if (n > 0) {
                                        // Start at a random entry, then walk forward
                                        // until one is not in the recent list. Walking
                                        // rather than re-rolling guarantees we try each
                                        // candidate exactly once and terminate.
                                        const int start = (int)(esp_random() % (uint32_t)n);
                                        const char* base = nullptr;
                                        uint32_t    key  = 0;
                                        for (int k = 0; k < n; k++) {
                                            const char* cand =
                                                imgs[(start + k) % n]["urlbase"].as<const char*>();
                                            if (!cand || !cand[0]) continue;
                                            const uint32_t ck = bingPhotoKey(cand);
                                            if (!base) { base = cand; key = ck; }  // fallback
                                            if (!bingRecentlyShown(ck)) { base = cand; key = ck; break; }
                                        }
                                        if (base && base[0]) {
                                            bingRememberShown(key);
                                            photoUrl = String("https://www.bing.com") + base +
                                                       "_" CLOCK_BG_BING_SIZE ".jpg";
                                        }
                                    }
                                } else {
                                    Serial.printf("[CLKBG] Bing JSON parse failed: %s\n", err.c_str());
                                }
                            } else {
                                Serial.printf("[CLKBG] Bing reply size %d rejected\n", len);
                            }
                        } else {
                            Serial.printf("[CLKBG] Bing API %d (%s)\n", code, mkt);
                        }
                        api_http.end();
                    }
                    api_client.stop();
                }
                last_network_end_ms = millis();
                last_https_end_ms   = millis();   // TLS teardown residue, as lyrics does

                // Release between the two requests.
                //
                // Holding across both starved the polling task: a flashed build
                // logged four consecutive "[SOAP] Failed to acquire network
                // mutex" plus a skipped stats ping during one photo cycle,
                // because two TLS handshakes and a 93KB download together
                // exceed the 5s NETWORK_MUTEX_TIMEOUT_MS the SOAP callers use.
                //
                // One request per hold is the shape every other path here uses
                // (art, lyrics, weather). The photo re-acquires below, behind
                // its own cooldown, so a SOAP that was waiting gets its turn.
                xSemaphoreGive(network_mutex);
                mutex_held = false;

                // Step 2: fetch the photo. HTTPS now — bing.com 301s plain HTTP,
                // as every other candidate host does.
                if (photoUrl.length() > 0) {
                    // Re-acquire for the download, behind the same cooldown the
                    // JSON call used. Skipping the photo when the radio is busy
                    // is the right trade: it is decoration, and the next cycle
                    // tries again.
                    // clockNetAcquire runs the cooldowns, then raises the flag,
                    // then takes the mutex - in that order, for these reasons.
                    //
                    // Raise the flag BEFORE the mutex acquire, not after.
                    //
                    // This is the art task's protocol and the order matters. A
                    // flashed build still logged two "[SOAP] Failed to acquire
                    // network mutex" with the flag set after the take: polling
                    // checks the guard at the top of its cycle and then commits
                    // to two SOAPs, so in the window between our take and our
                    // set it sees flag=false, enters sendSOAP(), and blocks on
                    // the mutex we now hold until its 5s NETWORK_MUTEX_TIMEOUT_MS
                    // expires. Setting it first means polling skips the cycle
                    // instead of committing, and anything already in flight
                    // finishes and releases before we get the lock.
                    //
                    // Still after sdioPreWait, never before: polling must keep
                    // running through the cooldown or SDIO goes quiet and the
                    // C6 DMA clock-gates, which is the crash this whole layer
                    // exists to avoid.
                    if (!clockNetAcquire("CLKBG", SDIO_WAIT_HTTPS_COOLDOWN, 8000, &clock_photo_in_progress))
                        break;   // the flag is already lowered again
                    mutex_held = true;

                    // Flag already raised above, before the mutex acquire.
                    //
                    // Why this path needs one at all: splitting the two requests
                    // shortened the hold but did not fix the symptom - a TLS
                    // handshake plus ~90KB still outlasts the 5s
                    // NETWORK_MUTEX_TIMEOUT_MS the SOAP callers wait on, so
                    // polling logged "[SOAP] Failed to acquire network mutex"
                    // rather than deferring. Failing is not how this codebase
                    // handles a busy radio; the artwork path raises a flag and
                    // polling logs "[POLL] Skip: ..." instead.
                    //
                    // Its OWN flag, not art_download_in_progress. Sharing that
                    // one meant the two clobbered each other at screensaver
                    // exit, where exitClockScreen() calls createArtTask()
                    // without waiting for this task: the returning art task
                    // cleared the photo's flag, and the photo cleared the art
                    // task's. Backstopped by CLOCK_PHOTO_FLAG_MAX_HOLD_MS.
                    Serial.printf("[CLKBG] Fetching: %s\n", photoUrl.c_str());
                    WiFiClientSecure photo_client;
                    photo_client.setInsecure();
                    HTTPClient photo_http;
                    photo_http.setTimeout(15000);
                    photo_http.setConnectTimeout(15000);
                    photo_http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);

                    if (photo_http.begin(photo_client, photoUrl)) {
                        int code = photo_http.GET();
                        if (code == HTTP_CODE_OK) {
                            WiFiClient* stream = photo_http.getStreamPtr();
                            uint32_t t0 = millis();
                            while (stream && dl_total < CLOCK_BG_MAX_DL_SIZE && !clock_bg_shutdown_requested) {
                                if (millis() - t0 > 20000) break;
                                if (!stream->connected() && !stream->available()) break;
                                int avail = stream->available();
                                if (avail <= 0) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
                                int n = stream->readBytes(dl_buf + dl_total,
                                                          min(avail, CLOCK_BG_MAX_DL_SIZE - dl_total));
                                if (n > 0) dl_total += n;
                                vTaskDelay(pdMS_TO_TICKS(5));
                            }
                            Serial.printf("[CLKBG] Downloaded %d bytes\n", dl_total);
                        } else {
                            Serial.printf("[CLKBG] Photo %d (attempt %d/%d)\n", code, attempt, MAX_ATTEMPTS);
                        }
                        photo_http.end();
                    }
                    photo_client.stop();
                    // Unconditional now that the flag is ours alone. Set and
                    // clear are both inside `if (photoUrl.length() > 0)` and
                    // every earlier break is above the set, so no path can set
                    // without clearing. The previous conditional
                    // (`if (!albumArtTaskHandle)`) only existed to avoid
                    // clobbering the art task's shared flag.
                    clock_photo_in_progress = false;        // polling may resume
                    last_network_end_ms      = millis();
                    last_https_end_ms        = millis();  // TLS teardown residue
                    last_art_download_end_ms = millis();  // gate art/lyrics inter-download cooldowns
                }

                // Conditional: the JSON step already released it, and the photo
                // step only re-takes it when there was a URL to fetch. Giving a
                // mutex we do not hold would corrupt its count.
                if (mutex_held) {
                    xSemaphoreGive(network_mutex);
                    mutex_held = false;
                }
            }
        }

        // --- Decode JPEG into clock_bg_buffer ---
        if (dl_total > 0 && clock_bg_buffer && !clock_bg_shutdown_requested) {
            Serial.printf("[CLKBG] Decoding %d bytes JPEG\n", dl_total);

            // Allocate JPEGDEC in PSRAM (~18KB struct — too large for task stack)
            JPEGDEC* jpeg = (JPEGDEC*)heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_SPIRAM);
            if (!jpeg) {
                Serial.println("[CLKBG] Failed to alloc JPEGDEC");
            } else {
                memset(jpeg, 0, sizeof(JPEGDEC));  // Zero-init (JPEGDEC is POD; equivalent to default construction)
                clk_jpeg_dest = clock_bg_buffer;

                if (jpeg->openRAM(dl_buf, dl_total, clockJpegCallback)) {
                    Serial.printf("[CLKBG] JPEG declared: %dx%d (expected %dx%d)\n",
                                  jpeg->getWidth(), jpeg->getHeight(),
                                  CLOCK_BG_WIDTH, CLOCK_BG_HEIGHT);
                    clk_jpeg_stride = CLOCK_BG_WIDTH;  // dest buffer stride (fixed, callback clips overflow)
                    clock_decoded_w = 0;               // reset — callback accumulates actual written region
                    clock_decoded_h = 0;
                    memset(clock_bg_buffer, 0, (size_t)CLOCK_BG_WIDTH * CLOCK_BG_HEIGHT * 2);
                    jpeg->setPixelType(RGB565_LITTLE_ENDIAN);  // Match LVGL color format
                    int rc = jpeg->decode(0, 0, 0);            // 0 = full resolution
                    jpeg->close();
                    Serial.printf("[CLKBG] Decode rc=%d, actual pixels: %dx%d\n",
                                  rc, clock_decoded_w, clock_decoded_h);
                    if (rc == 1 && clock_decoded_w > 0 && clock_decoded_h > 0) {
                        clock_bg_ready = true;
                        Serial.println("[CLKBG] Background ready");
                    } else {
                        Serial.printf("[CLKBG] JPEG decode failed or empty\n");
                    }
                } else {
                    Serial.println("[CLKBG] JPEG open failed");
                }
                clk_jpeg_dest = nullptr;

                heap_caps_free(jpeg);  // jpeg->close() already released internal buffers
            }
        }

        if (dl_buf) {
            heap_caps_free(dl_buf);
            dl_buf = nullptr;
        }

        // Fetch weather on first cycle (last_wx_fetch_ms=0 forces immediate fetch).
        // Weather refresh is decoupled from photo refresh: it uses its own
        // CLOCK_WX_REFRESH_MIN interval so it never fetches more often than needed
        // regardless of the photo refresh rate (which can be as low as 1 min).
        const uint32_t WX_REFRESH_MS = (uint32_t)CLOCK_WX_REFRESH_MIN * 60000UL;
        static uint32_t last_wx_fetch_ms = 0;

        if (clock_weather_needs_refetch || millis() - last_wx_fetch_ms >= WX_REFRESH_MS) {
            clock_weather_needs_refetch = false;
            last_wx_fetch_ms = millis();
            fetchClockWeather();
        }

        // Shelf-clock run: one fetch, then go. Deliberately NOT a long-lived
        // task - the player screen is up ~100% of the time, and a permanent
        // background task holding network_mutex there is exactly the kind of
        // always-on radio path the SDIO defences exist to limit. Re-checked
        // rather than latched so that if the screensaver opened mid-run and
        // cleared the flag, this becomes an ordinary full session.
        if (clock_bg_weather_only) break;

        // --- Wait photo refresh interval, checking shutdown every 500ms ---
        // Weather is also checked each tick: fetches when its own interval expires
        // or when unit toggle sets clock_weather_needs_refetch.
        uint32_t wait_ms = (uint32_t)clock_refresh_min * 60000UL;
        uint32_t waited  = 0;
        while (waited < wait_ms && !clock_bg_shutdown_requested) {
            vTaskDelay(pdMS_TO_TICKS(500));
            waited += 500;
            if (clock_weather_needs_refetch || millis() - last_wx_fetch_ms >= WX_REFRESH_MS) {
                clock_weather_needs_refetch = false;
                last_wx_fetch_ms = millis();
                fetchClockWeather();
            }
        }
    }

    Serial.println("[CLKBG] Task exiting");
    clockBgTaskHandle = nullptr;
    clock_bg_weather_only = false;
    vTaskDelete(NULL);
}

// ============================================================================
// clockRequestWeatherRefresh — a weather fetch without the clock screen (#199)
//
// clockBgTask is created on screensaver entry and dies on exit, so the Amber
// player's shelf clock would otherwise show whatever the last screensaver
// session left behind — or nothing at all on a device that has never idled.
//
// This spawns the SAME task in one-shot, weather-only mode: it skips the photo
// download entirely and breaks out after a single fetch, so the network path is
// bounded rather than permanent. All of fetchClockWeather()'s SDIO cooldowns
// (sdioPreWait with SDIO_WAIT_HTTPS_COOLDOWN) still apply, unchanged.
//
// Safe to call every UI tick: it rate-limits itself, refuses while a task is
// already alive, and does nothing without Wi-Fi.
// ============================================================================
void clockRequestWeatherRefresh() {
    if (!clock_weather_enabled)        return;
    if (WiFi.status() != WL_CONNECTED) return;
    if (clockBgTaskHandle)             return;   // one already running
    // The Aura player asks once a minute from its caption clock, so this is now
    // a steady background caller: never start a TLS fetch while art or an
    // update is downloading, or when DMA is already below the art floor.
    if (art_download_in_progress || ota_in_progress) return;
    if (heap_caps_get_free_size(MALLOC_CAP_DMA) < ART_MIN_DMA_PRE_BURST) return;

    // Same cadence the screensaver uses, measured from the last SUCCESSFUL
    // fetch so a failing network does not turn into a retry storm.
    static uint32_t last_req_ms = 0;
    const uint32_t  REFRESH_MS  = (uint32_t)CLOCK_WX_REFRESH_MIN * 60000UL;
    if (clock_wx_valid && last_req_ms && (millis() - last_req_ms) < REFRESH_MS) return;
    // Retry floor for the not-yet-valid case, so a down network or a bad
    // location is re-tried every five minutes rather than every tick.
    if (!clock_wx_valid && last_req_ms && (millis() - last_req_ms) < 300000UL) return;
    last_req_ms = millis();

    if (!clkbg_task_stack) {
        clkbg_task_stack = (StackType_t*)heap_caps_malloc(
            CLOCK_BG_TASK_STACK, MALLOC_CAP_SPIRAM);
    }
    if (!clkbg_task_stack) return;   // no SRAM fallback: this one is optional

    clock_bg_shutdown_requested = false;
    clock_bg_weather_only       = true;
    clock_weather_needs_refetch = true;
    clockBgTaskHandle = xTaskCreateStaticPinnedToCore(
        clockBgTask, "ClkBg",
        CLOCK_BG_TASK_STACK / sizeof(StackType_t),
        NULL, 1, clkbg_task_stack, &clkbgTaskTCB, 0);
    if (!clockBgTaskHandle) clock_bg_weather_only = false;
}

// ============================================================================
// Create the clock screen (called once at boot, like all other screens)
// ============================================================================
void createClockScreen() {
    scr_clock = lv_obj_create(NULL);
    // The face's own ground, not black: with a photo background the face drops
    // its fill for scrims, and until the photo arrives (or for the whole session
    // if it does not) this is what shows through - amber for an Amber-themed
    // face. A shared kit style (ckPalReset sets it), not a local colour.
    ckScreenStyle(scr_clock);
    lv_obj_set_scrollable(scr_clock, false);

    // Background image (hidden until clockBgTask fetches a photo)
    clock_bg_img = lv_image_create(scr_clock);
    lv_obj_set_size(clock_bg_img, CLOCK_BG_WIDTH, CLOCK_BG_HEIGHT);
    lv_obj_set_pos(clock_bg_img, 0, 0);
    lv_obj_set_style_image_opa(clock_bg_img, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(clock_bg_img, false);
    // Stretch image to fill widget — handles any decoded size (especially when
    // the JPEG dimensions differ from CLOCK_BG_WIDTH×CLOCK_BG_HEIGHT)
    lv_image_set_align(clock_bg_img, LV_IMAGE_ALIGN_STRETCH);

    // No face yet: only the current face exists, and only while the clock is up
    // (applyClockStyle() on entry builds it above the photo; exit deletes it).

    // Touch anywhere on the screen to dismiss — except the touch that just woke
    // the screen during night hours (issue #172). At 3am you want to see the
    // time, not the player: the first tap lights the clock, the next one leaves.
    lv_obj_set_clickable(scr_clock, true);
    lv_obj_add_event_cb(scr_clock, [](lv_event_t* /*e*/) {
        if (night_wake_ms && millis() - night_wake_ms < NIGHT_WAKE_GRACE_MS) {
            night_wake_ms = 0;   // consumed: the next tap dismisses as usual
            return;
        }
        exitClockScreen();
    }, LV_EVENT_CLICKED, NULL);
    // The fade back to the player has finished drawing this screen: the face
    // can go (CLOCK_EXITING). Tied to the screen, not a timer, because the
    // fade runs on the LVGL tick and the loop can stall during the exit.
    lv_obj_add_event_cb(scr_clock, [](lv_event_t* /*e*/) {
        s_clock_unloaded = true;
    }, LV_EVENT_SCREEN_UNLOADED, NULL);
}

#if AURA_DEV_NAV
// `nav fakephoto` (src/dev/devnav.cpp): a synthetic dusk photo, no network, so the
// photo states of every face can be captured deterministically. A dark sky, a
// bright band across the middle (y 160-240 in design rows: the hard case for a
// scrim) and a dark lower third. CLOCK_ACTIVE picks it up like a real photo.
void clockDevFakePhoto(void) {
    // clockBgTask decodes into the same buffer: never write it while the task
    // is alive (a real photo would also replace the fake mid-session).
    if (clockBgTaskHandle != nullptr || clock_photo_in_progress) {
        Serial.println("[CLOCK] fakephoto: photo task running, try again when it is idle");
        return;
    }
    const size_t px = (size_t)CLOCK_BG_WIDTH * CLOCK_BG_HEIGHT;
    if (!clock_bg_buffer)
        clock_bg_buffer = (uint16_t*)heap_caps_malloc(px * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!clock_bg_buffer) return;
    for (int y = 0; y < CLOCK_BG_HEIGHT; y++) {
        const int dy = y * 480 / CLOCK_BG_HEIGHT;   // design row
        int r, g, b;
        if (dy < 160)      { r = 20 + dy * 210 / 160; g = 30 + dy * 110 / 160; b = 70 + dy * 20 / 160; }
        else if (dy < 240) { r = 250; g = 200 - (dy - 160) / 3; b = 140 - (dy - 160) / 3; }
        else if (dy < 320) { r = 240 - (dy - 240) * 2; g = 175 - (dy - 240) * 3 / 2; b = 115 - (dy - 240); }
        else               { r = 26; g = 22; b = 28; }
        for (int x = 0; x < CLOCK_BG_WIDTH; x++) {
            // A soft vertical stripe pattern in the lower third: texture, not flat.
            int rr = r, gg = g, bb = b;
            if (dy >= 320 && ((x / 40) & 1)) { rr += 14; gg += 12; bb += 10; }
            clock_bg_buffer[(size_t)y * CLOCK_BG_WIDTH + x] =
                (uint16_t)(((rr & 0xF8) << 8) | ((gg & 0xFC) << 3) | ((bb & 0xF8) >> 3));
        }
    }
    clock_decoded_w = CLOCK_BG_WIDTH;
    clock_decoded_h = CLOCK_BG_HEIGHT;
    clock_bg_ready = true;
}
#endif

// ============================================================================
// exitClockScreen — called from touch handler OR when music auto-resumes.
// Starts the CLOCK_EXITING state; cleanup finishes in checkClockTrigger().
// MUST be called from the main thread (LVGL context).
// ============================================================================
void exitClockScreen() {
    if (clock_state != CLOCK_ACTIVE) return;

    Serial.println("[CLOCK] Exiting clock screen");
    clock_state = CLOCK_EXITING;
    clock_exiting_start_ms = millis();
    s_clock_unloaded = false;

    // Stop the 1-second tick timer immediately
    if (clock_tick_timer) {
        lv_timer_delete(clock_tick_timer);
        clock_tick_timer = nullptr;
    }

    clock_weather_updated = false;
    // Reset auto-detect cache so next session re-checks (device may have moved)
    clock_auto_loc_valid = false;

    // Tell background task to stop
    clock_bg_shutdown_requested = true;

    // Record exit time so we don't immediately re-trigger
    last_clock_exit_ms = millis();
    resetScreenTimeout();

    // Restart art + lyrics tasks — Sonos may have a pending art URL
    art_shutdown_requested    = false;
    lyrics_shutdown_requested = false;  // Was set on clock entry; must clear on exit
    // The art task runs through the clock, so it already holds the current
    // cover and forcing a re-fetch would only repeat a 45-160KB download (with
    // polling held off while it runs). Only when the task is gone (an OTA
    // stopped it) is the cached URL cleared, so the restarted task fetches.
    // Under art_mutex: every writer of last_art_url takes it, because two
    // String writes to one buffer at once is a double free.
    if (!albumArtTaskHandle && art_mutex && xSemaphoreTake(art_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        last_art_url = "";
        xSemaphoreGive(art_mutex);
    }
    lyrics_last_track = "";  // Force lyrics re-fetch — display cleared during clock (issue #62)
    if (!albumArtTaskHandle) {
        createArtTask();  // PSRAM stack — frees 20KB internal SRAM for SDIO/WiFi DMA
    }

    // Transition back to main screen
    lv_screen_load_anim(scr_main, LV_SCR_LOAD_ANIM_FADE_IN, 300, 0, false);
}

// Starts CLOCK_ENTERING: asks lyrics to stop. The art task keeps running, photo
// background or not. The faces are players (cover, track, transport) and the
// clock stays up while music plays, so the cover has to follow the music.
//
// It used to stop when a photo background was on, so the photo download had the
// radio to itself, and the face froze on the cover that was up when the clock
// came on. That was never needed for safety: the photo and the art download both
// hold network_mutex for their whole transfer, and sdioPreWait's inter-download
// gate (last_art_download_end_ms, set by both) spaces them in either order,
// 3s before the photo's HTTPS and 1s before art's HTTP. It is the same pairing
// the player runs all day with lyrics.
static void beginClockEntry(void) {
    // A wake from a new track (screenWake) can leave night_wake_ms set; it must
    // not swallow the first real tap on the clock.
    night_wake_ms           = 0;
    clock_state             = CLOCK_ENTERING;
    clock_entering_start_ms = millis();
    art_shutdown_requested    = false;
    lyrics_shutdown_requested = true;
}

// ── Is music playing? (#229) ────────────────────────────────────────────────
// One tracker feeds both when the clock comes up and when it hands back to the
// player, updated on every loop pass before any early return.
//
// "Music" is music or radio on a reachable speaker. TV audio and line-in are
// NOT music: a soundbar reports PLAYING for as long as the TV input is selected
// (even with the TV silent or off), and a turntable input can sit PLAYING all
// day. Counting them as music kept the clock away all evening, and threw
// v2.6.0's "Show the player" users onto an empty TV Audio player the moment
// the TV came on (John, #229). An unreachable speaker is not
// music either: ui_playing freezes at its last value while d->connected is
// false, and must not hold the clock off all day.
//
// A session ends after CLOCK_RETURN_QUIET_MS of no music, so the not-playing
// blip at a track change (and the longer one when polling is held off while the
// new cover loads) does not end it. Reads are single-byte scalars on the LVGL
// task, the same unlocked pattern as the Aura player's mode switch.
//
// Timestamps are stored as millis() unchanged, with a separate "set" flag. The
// usual `now | 1` (never 0) trick stores now+1 on an even millisecond, and
// `millis() - (now+1)` in the same millisecond wraps to ~49 days: every quiet
// and hold test passed at once on half the edges.
static bool     s_on        = false;      // a listening session is open
static uint32_t s_on_since  = 0;          // ... since
static bool     s_off       = false;      // music is off right now
static uint32_t s_off_since = 0;          // ... since
static bool     s_on_from_night = false;  // this session played during night hours
static uint32_t s_clock_active_ms = 0;   // when the clock came up (fade-in guard)
static uint32_t s_seen_use = 0;          // clock_activity_ms already looked at in CLOCK_ACTIVE
static bool     s_unreach_grace = false; // speaker briefly unreachable: judge nothing

static bool musicOn(void) {
    SonosDevice* d = sonos.getCurrentDevice();
    return ui_playing && d && d->connected && !d->isTvAudio && !d->isLineIn;
}

// nightNow() runs localtime_r; once a second is plenty for minute-granular hours.
static bool clockNight(void) {
    static bool     checked = false;
    static uint32_t last_ms = 0;
    static bool     night   = false;
    if (!checked || millis() - last_ms >= 1000) {
        checked = true;
        last_ms = millis();
        night   = nightNow();
    }
    return night;
}

static void trackMusic(void) {
    const uint32_t now = millis();

    // A short outage freezes the tracker. One failed connect marks the speaker
    // unreachable at once and the poll only retries every ~2 s, so counting it
    // as "no music" brought the clock up over music that never stopped. Past
    // CLOCK_DISCONNECT_GRACE_MS it does count, so a speaker that is gone for
    // good cannot hold the clock off with a frozen ui_playing.
    static bool     s_unreach       = false;
    static uint32_t s_unreach_since = 0;
    SonosDevice* d = sonos.getCurrentDevice();
    if (d && !d->connected) {
        if (!s_unreach) { s_unreach = true; s_unreach_since = now; }
        // Time is frozen too: musicQuietFor() and musicPlaying() answer no
        // while this is set, or a blip already under way when the speaker
        // dropped would keep ageing into a "pause" inside the grace.
        s_unreach_grace = (now - s_unreach_since < CLOCK_DISCONNECT_GRACE_MS);
        if (s_unreach_grace) return;
    } else {
        s_unreach = false;
        s_unreach_grace = false;
    }

    if (musicOn()) {
        if (!s_on) { s_on = true; s_on_since = now; }
        s_off = false;
    } else {
        if (!s_off) { s_off = true; s_off_since = now; }
        if (now - s_off_since >= CLOCK_RETURN_QUIET_MS) s_on = false;
    }

    // Night carries over short gaps. A track change while the next cover loads
    // can hold the play state off for longer than CLOCK_RETURN_QUIET_MS, which
    // ends the session; forgetting the night with it handed the panel back to
    // the player, at full brightness, at the first track change of the morning.
    if (s_on) {
        if (clockNight()) s_on_from_night = true;
    } else if (s_off && now - s_off_since >= CLOCK_NIGHT_FORGET_MS) {
        s_on_from_night = false;
    }
}

// No music for at least `ms`.
static bool musicQuietFor(uint32_t ms) {
    return !s_unreach_grace && s_off && millis() - s_off_since >= ms;
}

// Music on right now, and the session has lasted CLOCK_MUSIC_HOLD_MS.
static bool musicPlaying(void) {
    return !s_unreach_grace && s_on && !s_off && millis() - s_on_since >= CLOCK_MUSIC_HOLD_MS;
}

// When music stops hands the clock back to the player when music plays, by day
// only. At night music never does (#172): a phone or an alarm must not light a
// bedroom up. A tap still does.
static bool playerWins(void) {
    return clock_show == CLOCK_SHOW_MUSIC_STOPS && !clockNight();
}

// How long the clock has waited, for the After setting.
//   Always:           since the last real use of the panel (clock_activity_ms:
//                     a touch, or leaving the clock; a new track is not one).
//   When music stops: since the later of that and the moment the music
//                     stopped, so "the clock After min after it stops" holds,
//                     and a short pause or stopping an album you sat through
//                     untouched does not bring the clock at once.
// 0 while music plays in When music stops.
static uint32_t clockWaitedMs(void) {
    const uint32_t now = millis();
    const uint32_t since_use = now - clock_activity_ms;
    if (clock_show != CLOCK_SHOW_MUSIC_STOPS) return since_use;
    if (!s_off || s_unreach_grace) return 0;
    const uint32_t since_off = now - s_off_since;
    return since_off < since_use ? since_off : since_use;
}

// ============================================================================
// checkClockTrigger — call every loop() iteration.
// Drives the clock state machine without blocking the main thread.
// ============================================================================
void checkClockTrigger() {
    clockTzTick();   // a time zone the weather handed over (Automatic)
    trackMusic();
    switch (clock_state) {

        // ------------------------------------------------------------------
        case CLOCK_IDLE: {
#if AURA_DEV_NAV
            // Dev builds only: the serial `nav clock` command opens the clock now.
            const bool dev_force = aura_dev_force_clock;
            if (dev_force) aura_dev_force_clock = false;
#else
            const bool dev_force = false;
#endif
            // Not re-triggering soon after a manual dismiss
            if (!dev_force && millis() - last_clock_exit_ms < CLOCK_EXIT_COOLDOWN_MS) return;
            if (!dev_force && clock_show == CLOCK_SHOW_NEVER) return;
            // Only from the player. Leaving the clock always loads the player,
            // so coming up over Settings, the Library or an open drawer would
            // throw away the page (or a half-typed password). The old Home
            // screen clock had this rule; every mode has it now.
            if (!dev_force && (!scr_main || lv_screen_active() != scr_main || auraDrawerOpen())) return;

            const uint32_t after_ms = (uint32_t)clock_timeout_min * 60000UL;

            // When music stops: the player stays while music or radio plays (by
            // day and by night), and the clock comes once it has been off for
            // CLOCK_ENTER_QUIET_MS - not the 2 s session gap, so a radio stream
            // rebuffering is not a stop - with no cover or photo download in
            // flight (a track change sets art_download_in_progress, so the
            // clock does not fire while the next song is about to start).
            // TV audio and line-in count as stopped (the tracker above).
            const bool stopped_and_stable = musicQuietFor(CLOCK_ENTER_QUIET_MS) &&
                                            !art_download_in_progress && !clock_photo_in_progress;

            // Periodic debug: which condition is blocking the screensaver.
            // Behind the telemetry flag and below the early returns, so it only
            // speaks when the screensaver is genuinely armed and waiting (an
            // unconditional print here once fed the USB CDC ISR of issue #164).
            {
                static uint32_t last_dbg_ms = 0;
                if (millis() - last_dbg_ms >= 30000) {
                    last_dbg_ms = millis();
                    DMA_LOG("[CLOCK DBG] show=%d after=%dmin | waited=%lus since_use=%lus music=%d off=%d(%lus) stable=%d unreach=%d night=%d art_dl=%d\n",
                        clock_show, clock_timeout_min,
                        (unsigned long)(clockWaitedMs() / 1000),
                        (unsigned long)((millis() - clock_activity_ms) / 1000),
                        (int)musicOn(), (int)s_off,
                        (unsigned long)(s_off ? (millis() - s_off_since) / 1000 : 0),
                        (int)stopped_and_stable, (int)s_unreach_grace, (int)clockNight(),
                        (int)art_download_in_progress);
                }
            }

            if (!dev_force) {
                if (clockWaitedMs() < after_ms) return;
                if (clock_show == CLOCK_SHOW_MUSIC_STOPS && !stopped_and_stable) return;
            }

            Serial.println("[CLOCK] Trigger — entering clock screen");
            beginClockEntry();
            break;
        }

        // ------------------------------------------------------------------
        case CLOCK_ENTERING: {
            bool lyrics_done = (lyricsTaskHandle   == nullptr);
            bool timed_out   = (millis() - clock_entering_start_ms > CLOCK_ENTER_TIMEOUT_MS);

            // Wait until the lyrics task has exited (the art task keeps
            // running through the clock), or until the timeout expires
            if (!lyrics_done && !timed_out) return;

            // Apply timezone via POSIX TZ string
            clockTzApply();

            // Build the face for this visit and start its session. No photo is
            // on screen yet: the face shows its own ground until one lands.
            clockFacePhotoShown(false);
            applyClockStyle();

            // Allocate and zero pixel buffer for background (800×480 RGB565 = 768 KB in PSRAM)
            if (clockFaceWantsPhoto() && !clock_bg_buffer) {
                size_t buf_sz = (size_t)CLOCK_BG_WIDTH * CLOCK_BG_HEIGHT * 2;
                clock_bg_buffer = (uint16_t*)heap_caps_malloc(
                    buf_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (!clock_bg_buffer) {
                    Serial.println("[CLOCK] Failed to allocate bg buffer — photo disabled");
                } else {
                    memset(clock_bg_buffer, 0, buf_sz);  // Zero so partial decodes show black, not garbage
                }
            }

            // Start background task for photo download and/or weather fetch.
            // Run if either feature is enabled (task skips photo section when picsum is off).
            if (clockFaceWantsPhoto() || clock_weather_enabled) {
                clock_bg_shutdown_requested = false;
                clock_bg_ready              = false;
                // A shelf-clock weather run may be in flight. The guard below
                // refuses to re-create a live task, so clear the one-shot flag
                // instead: that run then keeps looping as this session's task
                // rather than exiting and leaving the screensaver with none.
                clock_bg_weather_only       = false;
                if (clockFaceWantsPhoto()) memset(&clock_bg_dsc, 0, sizeof(clock_bg_dsc));
                // Allocate stack in PSRAM to free 8KB of DMA SRAM for SDIO RX buffers.
                // Same pattern as art task (20KB) and lyrics task (8KB).
                // Safe: clockBgTask never calls NVS/flash write functions.
                if (!clkbg_task_stack) {
                    clkbg_task_stack = (StackType_t*)heap_caps_malloc(
                        CLOCK_BG_TASK_STACK, MALLOC_CAP_SPIRAM);
                }
                // Guard against a second create on the SAME static TCB + stack. CLOCK_EXITING
                // gives up after 2s, but a photo GET can block for 15s+, so the task can
                // still be alive when the next screensaver entry lands here. Re-initialising
                // a live TCB puts two tasks on one 8KB stack → scheduler list corruption.
                // (Every other task site in the project already guards on its handle.)
                if (clockBgTaskHandle) {
                    Serial.println("[CLOCK] BG task still running from previous session — not recreating");
                } else if (clkbg_task_stack) {
                    clockBgTaskHandle = xTaskCreateStaticPinnedToCore(
                        clockBgTask, "ClkBg",
                        CLOCK_BG_TASK_STACK / sizeof(StackType_t),
                        NULL, 1, clkbg_task_stack, &clkbgTaskTCB, 0);
                } else {
                    // PSRAM alloc failed — fall back to internal SRAM
                    xTaskCreatePinnedToCore(
                        clockBgTask, "ClkBg",
                        CLOCK_BG_TASK_STACK, NULL, 1,
                        &clockBgTaskHandle, 0);
                }
            }

            // Start 1-second clock tick
            clock_tick_timer = lv_timer_create(clock_tick_cb, 1000, NULL);
            clock_tick_cb(nullptr);  // Immediate first update

            // Never leave the update toast on lv_layer_top() above scr_clock.
            //
            // otaBackgroundCheckTick() refuses to SHOW a toast over an active
            // screensaver, but the reverse order is just as reachable: the
            // toast holds for UPDATE_TOAST_HOLD_MS (14s), and the clock can
            // trigger inside that window. The top layer is per-display and
            // draws above every screen, so the pill would sit over the clock
            // and take the user's first tap — the tap that would otherwise
            // reach scr_clock's CLICKED handler, the only caller of
            // exitClockScreen() in Always. Loading scr_ota from
            // under it strands clock_state at CLOCK_ACTIVE: no lyrics,
            // clockBgTask still fetching photos, and no recovery short of a
            // reboot.
            //
            // Runs on mainAppTask, so the lv_obj_delete() inside is on the right
            // thread. Harmless when no toast is up.
            updateToastHide();

            clock_state = CLOCK_ACTIVE;
            s_clock_active_ms = millis();
            s_seen_use        = clock_activity_ms;
            // A clock that comes up by day starts with a clean slate: music
            // that then starts is a daytime start, even if the last session
            // carried over from the night.
            if (!clockNight()) s_on_from_night = false;
            lv_screen_load_anim(scr_clock, LV_SCR_LOAD_ANIM_FADE_IN, 500, 0, false);
            Serial.println("[CLOCK] Clock screen active");
            break;
        }

        // ------------------------------------------------------------------
        case CLOCK_ACTIVE: {
            // Always: no auto-exit. The faces carry the player (cover, track,
            // play controls), so pressing play on the clock, or music starting
            // from the Sonos app, keeps the clock up. A tap anywhere else
            // dismisses it.
            //
            // When music stops (#229): by day, music or radio playing for
            // CLOCK_MUSIC_HOLD_MS goes back to the full player, through the
            // same exit as a tap.
            // A state, not an edge, so a start missed during the fade-in, or a
            // TV-to-music switch with no silence between, still hands back.
            // TV audio and line-in never do: there is no track to show.
            // Music that was playing during night hours never does either, so
            // the end of night does not light the panel up under it.
            // A touch by day on the clock (its only touches that do not leave
            // are the face keys) is someone up and using it: the night is over.
            // Judged on the pass after the touch (one loop later), so a tap made
            // at night - just to see the time - does not count once night ends.
            if (clock_activity_ms != s_seen_use) {
                s_seen_use = clock_activity_ms;
                if (!clockNight()) s_on_from_night = false;
            }

            // Not inside the 500 ms fade-in: let the clock finish appearing.
            // Not within CLOCK_TOUCH_HOLD_MS of a touch: Play on a face sets the
            // play state at once, before the speaker answers, and a Play that
            // fails (empty queue) blocks the next state read for 3 s. Waiting
            // out that window means a failed Play leaves you on the clock.
            if (playerWins() && musicPlaying() && !s_on_from_night &&
                millis() - s_clock_active_ms >= 500 &&
                millis() - clock_activity_ms >= CLOCK_TOUCH_HOLD_MS) {
                Serial.println("[CLOCK] Music playing - back to the player (#229)");
                exitClockScreen();
                return;
            }

            // Apply new background image when the bg task has one ready
            if (clock_bg_ready && clock_bg_buffer && clock_bg_img) {
                clock_bg_ready = false;

                memset(&clock_bg_dsc, 0, sizeof(clock_bg_dsc));
                // Use actual decoded dimensions — LV_IMAGE_ALIGN_STRETCH will scale to widget size.
                // stride is the fixed buffer row width (800px), not the decoded image width.
                clock_bg_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
                clock_bg_dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
                clock_bg_dsc.header.w      = (uint32_t)(clock_decoded_w > 0 ? clock_decoded_w : CLOCK_BG_WIDTH);
                clock_bg_dsc.header.h      = (uint32_t)(clock_decoded_h > 0 ? clock_decoded_h : CLOCK_BG_HEIGHT);
                clock_bg_dsc.header.stride = CLOCK_BG_WIDTH * 2;  // bytes per row in PSRAM buffer
                clock_bg_dsc.data_size     = CLOCK_BG_WIDTH * CLOCK_BG_HEIGHT * 2;
                clock_bg_dsc.data          = (const uint8_t*)clock_bg_buffer;

                lv_image_set_src(clock_bg_img, &clock_bg_dsc);
                lv_obj_set_style_image_opa(clock_bg_img, LV_OPA_TRANSP, 0);  // Start hidden
                lv_obj_invalidate(clock_bg_img);
                // The face swaps its ground for its photo scrims on the next tick.
                clockFacePhotoShown(true);

                // Fade in the new photo over 1.5 seconds
                lv_anim_t a;
                lv_anim_init(&a);
                lv_anim_set_var(&a, clock_bg_img);
                lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
                lv_anim_set_duration(&a, 300);
                lv_anim_set_exec_cb(&a, [](void* obj, int32_t v) {
                    lv_obj_set_style_image_opa((lv_obj_t*)obj, (lv_opa_t)v, 0);
                });
                lv_anim_start(&a);
            }
            break;
        }

        // ------------------------------------------------------------------
        case CLOCK_EXITING: {
            // The 300 ms fade back to the player draws the old screen: the face
            // must outlive it before it is deleted below. LV_EVENT_SCREEN_UNLOADED
            // says the fade is done; the timeout is only a fallback.
            if (!s_clock_unloaded && millis() - clock_exiting_start_ms < CLOCK_FACE_FREE_TIMEOUT_MS) return;
            // Wait for the background task to finish writing its buffer
            bool bg_done  = (clockBgTaskHandle == nullptr);
            bool timed_out = (millis() - clock_exiting_start_ms > 2000);
            bool bg_was_running = (clockFaceWantsPhoto() || clock_weather_enabled);

            if (!bg_done && !timed_out && bg_was_running) return;

            // Hide the background image BEFORE freeing the buffer to prevent
            // LVGL from rendering a dangling pointer during the transition.
            if (clock_bg_img) {
                lv_obj_set_style_image_opa(clock_bg_img, LV_OPA_TRANSP, 0);
                lv_image_set_src(clock_bg_img, nullptr);
            }

            // Free the pixel buffer ONLY if the background task has actually exited.
            // On the timeout path the task is still running and may be mid-JPEG-decode:
            // it captured clock_bg_buffer before its last shutdown check and memsets +
            // decodes 768KB into it with no re-check, so freeing here was a use-after-free
            // into PSRAM. Leaking it until the task exits is the safe trade — the next
            // entry reuses the existing allocation rather than allocating a second one.
            if (clock_bg_buffer && clockBgTaskHandle == nullptr) {
                heap_caps_free(clock_bg_buffer);
                clock_bg_buffer = nullptr;
            } else if (clock_bg_buffer) {
                Serial.println("[CLOCK] BG task still alive — retaining buffer (freed on next clean exit)");
            }
            // Zero out descriptor so it no longer references freed memory
            memset(&clock_bg_dsc, 0, sizeof(clock_bg_dsc));

            // Only the current face exists, and only while the clock is up.
            clockFacePhotoShown(false);
            clockFaceHide();

            clock_state = CLOCK_IDLE;
            Serial.println("[CLOCK] Exit complete");
            break;
        }
    }
}
