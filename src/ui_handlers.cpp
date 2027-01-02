/**
 * UI Event Handlers and Utilities
 * All event callbacks, WiFi, OTA, brightness control, and UI update functions
 */

#include "ui_common.h"
#include "i18n.h"
#include "reboot_log.h"
#include "ui_icons.h"
#include <vector>
#include "config.h"
#include "aura.h"
#include "aura_ui.h"
#include "ui_theme.h"
#include "lyrics.h"
#include "position_estimate.h"
#include "clock_screen.h"
#include <esp_task_wdt.h>
#include <esp_ota_ops.h>    // pending-verify guard in ev_install_update()
#include <mbedtls/sha256.h> // download digest check in performOTAUpdate()
#include "analytics.h"      // analyticsNoteInstall() after a finished install
#include "ui_fonts.h"

// ============================================================================
// Brightness Control
// ============================================================================
void setBrightness(int level) {
    brightness_level = constrain(level, MIN_BRIGHTNESS, MAX_BRIGHTNESS);
    display_set_brightness(brightness_level);
    wifiPrefs.putInt(NVS_KEY_BRIGHTNESS, brightness_level);
}

// Night hours (issue #172). Minutes past midnight, and the window normally
// crosses midnight, so 21:00-07:00 is "x >= from OR x < to". Closed at the end:
// at 07:00 exactly it is morning again, and the panel goes back to normal on its
// own - nothing to switch back.
//
// Before NTP syncs, time() is 1970 plus uptime. That is not a clock, and judging
// night by it would dim a panel at noon, so this is false until the clock is real.
bool nightNow() {
    if (!night_enabled) return false;
    const time_t now = time(nullptr);
    if (now < 1600000000) return false;
    struct tm tm;
    localtime_r(&now, &tm);
    const int x = tm.tm_hour * 60 + tm.tm_min;
    return night_from_min < night_to_min ? (x >= night_from_min && x < night_to_min)
                                         : (x >= night_from_min || x < night_to_min);
}

// Brightness animation callback for smooth dimming
static void brightness_anim_cb(void* var, int32_t v) {
    // Remember an actual black rest, not whether it is still night at the
    // next touch. A wake fade can start at zero too: do not rearm it or
    // declare a track wake visible before the first lit frame.
    if (screen_dimmed && v == 0) touch_set_dark(true);
    display_set_brightness(v);
    if (!screen_dimmed && v > 0) touch_set_dark(false);
}

// The clock's own "someone used the panel" stamp: every resetScreenTimeout()
// (a touch, the boot hand-over, leaving the clock), but NOT a new track. A new
// track still wakes the screen through screenWake(), so auto-dim is unchanged,
// but it no longer restarts the clock's After wait: with After 5 min and an
// album playing, Always never came. LVGL task only.
uint32_t clock_activity_ms = 0;

// True only on a boot that otaQuietBootApply() dimmed: the restarts of an
// automatic overnight install, on a panel that was resting dimmed. False on
// every other boot, where the two tests below read it and change nothing.
// setup() writes it before the LVGL task exists; after that, LVGL task only.
static bool s_ota_quiet_hold = false;

void resetScreenTimeout() {
    clock_activity_ms = millis();
    s_ota_quiet_hold = false;   // someone is at the panel: the quiet restart is over
    screenWake();
}

void screenWake() {
    touch_note_activity();
    if (!screen_dimmed) return;
    // Quiet restart: the player asking for the cover of the track it finds at
    // boot is not a new track, and must not light a dark room at 3 a.m. Held
    // for OTA_QUIET_HOLD_MS of uptime only; a touch clears it at once (above).
    if (s_ota_quiet_hold) {
        if (millis() < OTA_QUIET_HOLD_MS) return;
        s_ota_quiet_hold = false;
    }
    screen_dimmed = false;

    // Stop the auto-dim fade first. It drives the same backlight through the same
    // callback, so a touch landing inside its 1s run left two animations fighting
    // - and on the instant path below, the fade simply carried on pulling the
    // screen back down after the wake.
    lv_anim_delete(NULL, brightness_anim_cb);

    if (!nightNow()) {
        // Instant wake-up - no animation
        display_set_brightness(brightness_level);
        touch_set_dark(false);
        return;
    }

    // At night, wake gently and only part way: a bedside panel snapping to 100%
    // in a dark room is the complaint this feature exists for. The clock screen
    // reads night_wake_ms so this same touch does not also dismiss the clock.
    night_wake_ms = millis();
    const int target = constrain(night_touch_level, NIGHT_TOUCH_MIN, NIGHT_TOUCH_MAX);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, NULL);
    lv_anim_set_values(&anim, constrain(night_level, 0, 100), target);
    lv_anim_set_duration(&anim, NIGHT_WAKE_FADE_MS);
    lv_anim_set_exec_cb(&anim, brightness_anim_cb);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

void checkAutoDim() {
    if (autodim_timeout == 0) return;  // Auto-dim disabled
    if (screen_dimmed) return;  // Already dimmed

    // Read the sampler's stamp first: a new sample between reads must not
    // make the subtraction wrap and dim the screen under a moving finger.
    const uint32_t last = touch_last_activity_ms();
    if ((millis() - last) > (autodim_timeout * 1000)) {
        // Floor per panel (issue #172): 1% on the 4", 5% on the 7" - see config.h.
        // During night hours the screen rests at the night level instead, which
        // may be 0: the backlight goes off entirely, which both panels can do.
        int dimmed = nightNow() ? constrain(night_level, 0, 100)
                                : constrain(brightness_dimmed, BRIGHTNESS_DIM_MIN, 100);

        // Smooth fade to dimmed brightness (1 second fade). Starts from where the
        // screen actually is: a wake during night hours leaves it at the touch
        // level, not at brightness_level, and starting from the latter made the
        // fade jump up before going down.
        const int from = nightNow() ? constrain(night_touch_level, NIGHT_TOUCH_MIN, NIGHT_TOUCH_MAX)
                                    : brightness_level;
        lv_anim_delete(NULL, brightness_anim_cb);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, NULL);
        lv_anim_set_values(&anim, from, dimmed);
        lv_anim_set_duration(&anim, 1000);  // 1 second smooth fade
        lv_anim_set_exec_cb(&anim, brightness_anim_cb);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_in);
        lv_anim_start(&anim);

        screen_dimmed = true;
    }
}

// ============================================================================
// Playback Position
// ============================================================================
// The panel's own clock for where the track is, so the progress bar and the
// lyrics move continuously instead of stepping whenever a poll happens to land.
// Lives on the LVGL thread and nothing else touches it; see
// include/position_estimate.h for why it exists and how it defers to the
// speaker.
static position_estimate::Estimator s_pos;

// The panel seeked. Show the destination at once rather than waiting out the
// command queue, the SOAP call and the next poll — about a second in which the
// bar would otherwise spring back under the finger that just moved it.
static void playbackPositionSeeked(int seconds) { s_pos.onSeek(seconds, millis()); }

// Different music from here on: a track change, a room change, a disconnect.
static void playbackPositionReset(void) { s_pos.reset(); }

// ============================================================================
// Playback Event Handlers
// ============================================================================
void ev_play(lv_event_t* e) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (d) d->isPlaying ? sonos.pause() : sonos.play();
}

void ev_prev(lv_event_t* e) {
    sonos.previous();
}

void ev_next(lv_event_t* e) {
    sonos.next();
}

void ev_shuffle(lv_event_t* e) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (d) sonos.setShuffle(!d->shuffleMode);
}

void ev_repeat(lv_event_t* e) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) return;
    if (d->repeatMode == "NONE") sonos.setRepeat("ALL");
    else if (d->repeatMode == "ALL") sonos.setRepeat("ONE");
    else sonos.setRepeat("NONE");
}

void ev_progress(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSING) dragging_prog = true;
    else if (code == LV_EVENT_RELEASED) {
        SonosDevice* d = sonos.getCurrentDevice();
        if (d && d->durationSeconds > 0) {
            const int target = (int)(((int64_t)lv_slider_get_value(slider_progress)
                                      * d->durationSeconds) / PROGRESS_SLIDER_MAX);
            sonos.seek(target);
            playbackPositionSeeked(target);
        }
        dragging_prog = false;
    }
}

void ev_vol_slider(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSING) dragging_vol = true;
    else if (code == LV_EVENT_RELEASED) {
        sonos.setVolume(lv_slider_get_value(slider_vol));
        dragging_vol = false;
    }
}

void ev_mute(lv_event_t* e) {
    SonosDevice* d = sonos.getCurrentDevice();
    if (d) sonos.setMute(!d->isMuted);
}

// ============================================================================
// Navigation Event Handlers
// ============================================================================
void ev_devices(lv_event_t* e) {
    // Amber and Immersive draw Rooms as a modal over their player. Aura gets
    // the Aura Rooms drawer, which builds itself over whatever screen is up.
    if (amberShowRooms()) return;
    auraShowRooms();
}

void ev_queue(lv_event_t* e) {
    // Show cached data immediately, then request a fresh windowed fetch.
    // The polling task picks up queue_fetch_requested and calls updateQueue(startIndex)
    // on its next cycle (safe: no SOAP on UI thread).
    SonosDevice* d = sonos.getCurrentDevice();
    int start = 0;
    if (d && d->currentTrackNumber > 0) {
        start = d->currentTrackNumber - SONOS_QUEUE_BATCH_SIZE / 2;
        if (start < 0) start = 0;
        if (d->totalTracks > 0 && start + SONOS_QUEUE_BATCH_SIZE > d->totalTracks)
            start = d->totalTracks - SONOS_QUEUE_BATCH_SIZE;
        if (start < 0) start = 0;
    }
    queue_fetch_start_index = start;
    queue_fetch_requested   = true;
    // Amber and Immersive draw their own queue drawer over the player; Aura gets
    // the Aura one. The windowed fetch above is requested either way.
    if (amberShowQueue()) return;
    auraShowQueue();
}

void ev_settings(lv_event_t* e) {
    // Every theme's gear opens the Aura settings on Appearance: the section
    // whose controls never need a network round-trip to mean something.
    auraOpenSettings(AURA_SET_APPEARANCE);
}

void ev_back_main(lv_event_t* e) {
    lv_screen_load(scr_main);
}

// ============================================================================
// OTA Update Functions
// ============================================================================
// True only when `candidate` is strictly newer than `current` by major.minor.patch.
// The check used to be a raw `!=`, which treats ANY difference as an update: a
// re-tagged release, a rollback, or a hand-edited version.json would all offer the
// fleet a silent DOWNGRADE with an "Update available" label. Parsing stops at the
// first non-digit/non-dot, so a "-nightly.abc1234" suffix is ignored here.
static bool isSemverNewer(const String& candidate, const String& current) {
    auto parse = [](const String& v, int out[3]) {
        out[0] = out[1] = out[2] = 0;
        int part = 0, val = 0;
        for (unsigned i = 0; i < v.length() && part < 3; i++) {
            char c = v[i];
            if (c >= '0' && c <= '9')      val = val * 10 + (c - '0');
            else if (c == '.')           { out[part++] = val; val = 0; }
            else break;                    // prerelease suffix ends the numeric part
        }
        if (part < 3) out[part] = val;
    };
    int a[3], b[3];
    parse(candidate, a);
    parse(current, b);
    for (int i = 0; i < 3; i++) if (a[i] != b[i]) return a[i] > b[i];
    return false;                          // numerically equal is not newer
}

// The release asset's SHA-256 as 64 lowercase hex characters, or "" when there
// is none. GitHub's releases API gives each asset a "digest" of the form
// "sha256:<hex>"; releases published before GitHub added the field have no
// digest, and anything malformed is treated the same way, so the download
// then runs exactly as it did before the check existed.
static String assetSha256(JsonObject asset) {
    const char* d = asset["digest"] | "";
    if (strncmp(d, "sha256:", 7) != 0) return "";
    d += 7;
    if (strlen(d) != 64) return "";
    String hex;
    hex.reserve(64);
    for (int i = 0; i < 64; i++) {
        const char c = d[i];
        if (!isxdigit((unsigned char)c)) return "";
        hex += (char)tolower((unsigned char)c);
    }
    return hex;
}

// ── What the last Stable check found, for the automatic install ─────────────
// otaAutoInstallTick() may act only on a result that came from the Stable
// channel, is still the one sitting in latest_version / download_url, and is
// recent. Those globals cannot say so by themselves: a Nightly check, the
// System page's reset on load and a check that returned half way all write
// some of them. So the one place that publishes ota_update_available also
// notes here exactly what it published, and the tick compares the two.
// Written and read on the LVGL thread only (checkForUpdates runs there).
static struct {
    bool     valid = false;   // a Stable check found a newer release with a build for this panel
    String   version;         // latest_version at that moment
    String   url;             // download_url at that moment
    uint32_t found_ms = 0;    // millis() of that check
    time_t   published = 0;   // the release's published_at (UTC seconds), 0 = not readable
} s_ota_auto_found;

// "2026-12-17T09:41:07Z" (GitHub's published_at, always UTC) as seconds since
// 1970, or 0 when the text is not that shape. Worked out by hand: mktime()
// reads its input as local time, and the answer must not depend on the zone.
static time_t otaParseUtc(const char* s) {
    if (!s || strlen(s) < 19) return 0;
    if (s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':') return 0;
    static const uint8_t digit_at[] = { 0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 17, 18 };
    for (uint8_t i : digit_at) {
        if (s[i] < '0' || s[i] > '9') return 0;
    }
    auto two = [s](int i) { return (s[i] - '0') * 10 + (s[i + 1] - '0'); };
    const int Y = two(0) * 100 + two(2), M = two(5), D = two(8);
    const int h = two(11), mi = two(14), sec = two(17);
    if (Y < 2020 || Y > 2099 || M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || mi > 59 || sec > 60) return 0;
    // Days from 1970-01-01 to a Gregorian date, counting years from March so
    // the leap day falls at the end (the usual days-from-civil arithmetic).
    const int y   = Y - (M <= 2 ? 1 : 0);
    const int era = y / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long days = (long)era * 146097L + doe - 719468L;
    return (time_t)days * 86400 + h * 3600 + mi * 60 + sec;
}

static void checkForUpdates() {
    if (WiFi.status() != WL_CONNECTED) {
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_ALERT " No WiFi connection");
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
        return;
    }

    // CRITICAL: Prevent rapid clicking - minimum 5 seconds between checks
    // Rapid HTTPS checks exhaust SDIO buffer pool even with cooldowns
    static unsigned long last_check_time = 0;
    unsigned long now = millis();
    if (last_check_time > 0 && (now - last_check_time) < OTA_CHECK_DEBOUNCE_MS) {
        unsigned long wait_sec = (OTA_CHECK_DEBOUNCE_MS - (now - last_check_time)) / 1000 + 1;
        if (lbl_ota_status) {
            lv_label_set_text_fmt(lbl_ota_status, MDI_ALERT " Please wait %lu seconds", wait_sec);
            lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
        }
        return;
    }
    last_check_time = now;

    // Disable check button during check
    if (btn_check_update) lv_obj_add_state(btn_check_update, LV_STATE_DISABLED);

    if (lbl_ota_status) {
        lv_label_set_text(lbl_ota_status, MDI_REFRESH " Checking for updates...");
        lv_obj_set_style_text_color(lbl_ota_status, COL_ACCENT, 0);
    }
    lv_refr_now(NULL);  // nested lv_timer_handler would be a no-op; see ev_wifi_scan

    WiFiClientSecure client;
    client.setInsecure();  // Skip certificate validation

    HTTPClient http;

    // Choose API endpoint based on channel
    const char* apiUrl;
    if (ota_channel == 0) {
        // Stable: Get only latest non-prerelease
        apiUrl = "https://api.github.com/repos/" GITHUB_REPO "/releases/latest";
        Serial.println("[OTA] Checking Stable channel (latest stable release)");
    } else {
        // Nightly: Get recent releases (GitHub API doesn't sort prereleases first)
        // We'll fetch multiple and filter for the most recent nightly
        apiUrl = "https://api.github.com/repos/" GITHUB_REPO "/releases?per_page=5";
        Serial.println("[OTA] Checking Nightly channel (fetching recent releases)");
    }

    // CRITICAL: Acquire network_mutex BEFORE http.begin() to prevent SDIO overlap
    if (!xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS))) {
        Serial.println("[OTA] Failed to acquire network mutex - check aborted");
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_ALERT " Network busy, try again");
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
        if (btn_check_update) lv_obj_remove_state(btn_check_update, LV_STATE_DISABLED);
        return;
    }

    // The check's progress bar (ui_common.h). The GET is one blocking call, so
    // it moves in steps: link held, each attempt, done. Display only.
    auto checkStep = [](int pct) {
        if (!ui_busy_progress) return;
        ui_busy_progress(pct);
        lv_tick_inc(10);
        lv_refr_now(NULL);
    };
    checkStep(20);

    // CRITICAL: Wait for general SDIO cooldown (200ms since last network op)
    now = millis();
    unsigned long elapsed = now - last_network_end_ms;
    if (last_network_end_ms > 0 && elapsed < 200) {
        vTaskDelay(pdMS_TO_TICKS(200 - elapsed));
    }

    // CRITICAL: Wait for HTTPS-specific cooldown (2000ms since last HTTPS)
    now = millis();
    elapsed = now - last_https_end_ms;
    if (last_https_end_ms > 0 && elapsed < OTA_HTTPS_COOLDOWN_MS) {
        vTaskDelay(pdMS_TO_TICKS(OTA_HTTPS_COOLDOWN_MS - elapsed));
    }

    int httpCode = -1;
    String payload = "";

    // Retry once on connection failure — TLS to api.github.com needs ~114KB DMA;
    // a brief wait lets previous sessions fully release their DMA buffers.
    for (int attempt = 1; attempt <= 2 && httpCode < 0; attempt++) {
        if (attempt > 1) {
            Serial.printf("[OTA] Retry (attempt %d) — free DMA: %d bytes\n",
                          attempt, heap_caps_get_free_size(MALLOC_CAP_DMA));
            vTaskDelay(pdMS_TO_TICKS(3000));
        } else {
            Serial.printf("[OTA] Free DMA before check: %d bytes\n",
                          heap_caps_get_free_size(MALLOC_CAP_DMA));
        }
        checkStep(attempt == 1 ? 35 : 60);

        http.begin(client, apiUrl);
        http.addHeader("Accept", "application/vnd.github.v3+json");
        http.addHeader("User-Agent", "SonosESP/" FIRMWARE_VERSION);
        http.setTimeout(OTA_CHECK_TIMEOUT_MS);

        httpCode = http.GET();

        if (httpCode == 200) {
            // Cap before getString() — it reserves from Content-Length, so an oversized
            // response would allocate that much internal DRAM. Leaving payload empty
            // falls into the existing "no payload" path rather than short-circuiting
            // out of here, which would skip http.end() / client.stop() below.
            const int body_len = http.getSize();
            if (body_len > OTA_MAX_JSON_BYTES) {
                Serial.printf("[OTA] Release JSON too large (%d bytes, cap %d) — ignoring\n",
                              body_len, OTA_MAX_JSON_BYTES);
            } else {
                payload = http.getString();
            }
        }

        http.end();
        client.stop();
        vTaskDelay(pdMS_TO_TICKS(OTA_CHECK_CLEANUP_MS));
    }
    checkStep(90);

    // Update timestamps before releasing mutex
    last_network_end_ms = millis();
    last_https_end_ms = millis();

    // Release mutex after ALL network activity including TLS cleanup
    xSemaphoreGive(network_mutex);

    if (btn_check_update) lv_obj_remove_state(btn_check_update, LV_STATE_DISABLED);

    if (httpCode == 200) {
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, payload);

        if (!error) {
            // For nightly channel, search array for first nightly release
            JsonVariant releaseObj;
            if (ota_channel == 1) {
                // Nightly: response is an array, find LATEST nightly release by published_at
                if (doc.is<JsonArray>() && doc.size() > 0) {
                    bool found = false;
                    String latest_published = "";

                    for (JsonVariant release : doc.as<JsonArray>()) {
                        String tag = release["tag_name"].as<String>();
                        // Check if this is a nightly release
                        if (tag.indexOf("-nightly") >= 0) {
                            String published = release["published_at"].as<String>();

                            // Compare published timestamps to find the latest
                            if (!found || published > latest_published) {
                                releaseObj = release;
                                latest_published = published;
                                found = true;
                                Serial.printf("[OTA] Found nightly release: %s (published: %s)\n",
                                            tag.c_str(), published.c_str());
                            }
                        }
                    }
                    if (!found) {
                        Serial.println("[OTA] No nightly releases found in recent releases");
                        if (lbl_ota_status) {
                            lv_label_set_text(lbl_ota_status, MDI_ALERT " No nightly releases found");
                            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                        }
                        if (lbl_latest_version) {
                            lv_label_set_text(lbl_latest_version, "None");
                        }
                        return;
                    }
                } else {
                    Serial.println("[OTA] Error: Expected array response for nightly channel");
                    if (lbl_ota_status) {
                        lv_label_set_text(lbl_ota_status, MDI_ALERT " No nightly releases found");
                        lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                    }
                    return;
                }
            } else {
                // Stable: response is a single object
                releaseObj = doc.as<JsonVariant>();
            }

            latest_version = releaseObj["tag_name"].as<String>();
            latest_version.replace("v", "");  // Remove 'v' prefix

            bool isPrerelease = releaseObj["prerelease"].as<bool>();
            const char* channelName = ota_channel == 0 ? "Stable" : "Nightly";

            // CRITICAL: Filter out nightly versions from Stable channel
            // A nightly version may have been incorrectly marked as stable (prerelease=false)
            // Always check the tag name to ensure Stable channel only shows stable versions
            if (ota_channel == 0 && latest_version.indexOf("-nightly") >= 0) {
                Serial.printf("[OTA] Skipping nightly version in Stable channel: v%s\n", latest_version.c_str());
                if (lbl_ota_status) {
                    lv_label_set_text(lbl_ota_status, MDI_ALERT " No stable releases found");
                    lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                }
                if (lbl_latest_version) {
                    lv_label_set_text(lbl_latest_version, "None");
                }
                return;
            }

            // CRITICAL: Filter out stable versions from Nightly channel
            // Nightly channel should only show prerelease versions with "-nightly" in tag
            if (ota_channel == 1 && latest_version.indexOf("-nightly") < 0) {
                Serial.printf("[OTA] Skipping stable version in Nightly channel: v%s\n", latest_version.c_str());

                // Check if user is already on a nightly version
                String current_version = FIRMWARE_VERSION;
                if (current_version.indexOf("-nightly") >= 0) {
                    // User is on a nightly, and latest release is stable = user is on latest nightly
                    if (lbl_ota_status) {
                        lv_label_set_text(lbl_ota_status, MDI_CHECK " You're on the latest nightly version!");
                        lv_obj_set_style_text_color(lbl_ota_status, COL_OK, 0);
                    }
                    if (lbl_latest_version) {
                        lv_label_set_text_fmt(lbl_latest_version, "v%s", current_version.c_str());
                    }
                    if (btn_install_update) {
                        lv_obj_set_hidden(btn_install_update, true);
                    }
                } else {
                    // User is on stable, no nightlies available
                    if (lbl_ota_status) {
                        lv_label_set_text(lbl_ota_status, MDI_ALERT " No nightly releases found");
                        lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                    }
                    if (lbl_latest_version) {
                        lv_label_set_text(lbl_latest_version, "None");
                    }
                }
                return;
            }

            if (lbl_latest_version) {
                if (isPrerelease && ota_channel == 1) {
                    lv_label_set_text_fmt(lbl_latest_version, "v%s (pre)", latest_version.c_str());
                } else {
                    lv_label_set_text_fmt(lbl_latest_version, "v%s", latest_version.c_str());
                }
            }

            Serial.printf("[OTA] Latest %s version: v%s (prerelease: %s)\n",
                          channelName, latest_version.c_str(), isPrerelease ? "yes" : "no");

            // Find the firmware asset for THIS screen variant.
            // Preferred: firmware-4inch.bin / firmware-7inch.bin (published since v1.9.0).
            // Fallback:  the legacy unsuffixed firmware.bin, which is a copy of the 4"
            //            build — correct for the 4" only, and scheduled for removal.
            //            A 7" unit must never take it or it flashes 4" firmware.
            // Note "firmware-4inch.bin".indexOf("firmware.bin") is -1 (no substring match),
            // so the legacy check cannot accidentally swallow a variant asset.
            //
            // The rev3 builds (#203) are separate assets, one per screen:
            // firmware-4inch-r3.bin and firmware-7inch-r3.bin. Rev3 differs in
            // ROM function addresses, ISA extensions, the internal memory map
            // and compile-time HAL register layouts, so an image runs only on
            // the revision family it was built for (platformio.ini has detail).
            //
            // Images after v2.4.0 also carry their chip window in the header
            // (scripts/stamp_chip_window.py: pre-rev3 1..199, rev3 301..399),
            // so a wrong one fails Update.end() - esp_ota_set_boot_partition()
            // verifies the image against this chip - and is never activated.
            // Up to v2.4.0 the headers said 0..65535 and a wrong image was
            // accepted, then died before the backlight came on. The asset
            // name chosen here is still what picks the file, which is why it
            // must match exactly; the header is the backstop.
            //
            // The substring match is exact in every direction that matters:
            // "firmware-4inch-r3.bin" does not contain "firmware-4inch.bin"
            // (".bin" does not follow "4inch"), the same holds for the 7", and
            // neither screen's name contains the other's. So a release carrying
            // all four cannot feed any of them to the wrong panel or silicon.
            //
            // kAllowLegacy is FALSE everywhere but the pre-rev3 4": every
            // unsuffixed firmware.bin ever published is a pre-rev3 4" build.
            #if SCREEN_SIZE == 7 && !CONFIG_ESP32P4_SELECTS_REV_LESS_V3
                const char* kVariantAsset = "firmware-7inch-r3.bin";
                const bool  kAllowLegacy  = false;   // legacy asset is the 4" build
            #elif SCREEN_SIZE == 7
                const char* kVariantAsset = "firmware-7inch.bin";
                const bool  kAllowLegacy  = false;   // legacy asset is the 4" build
            #elif !CONFIG_ESP32P4_SELECTS_REV_LESS_V3
                const char* kVariantAsset = "firmware-4inch-r3.bin";
                const bool  kAllowLegacy  = false;   // legacy asset is pre-rev3
            #else
                const char* kVariantAsset = "firmware-4inch.bin";
                const bool  kAllowLegacy  = true;
            #endif

            // Reset before scanning: on a release with no matching asset this otherwise
            // retains the URL from a previous check and the UI still offers to install it.
            // The digest travels with the URL it belongs to, through every path
            // below, so a stale one can never be checked against another file.
            download_url = "";
            download_sha256 = "";
            String legacy_url = "";
            String legacy_sha256 = "";
            JsonArray assets = releaseObj["assets"];
            for (JsonObject asset : assets) {
                String name = asset["name"].as<String>();
                if (name.indexOf(kVariantAsset) >= 0) {
                    download_url = asset["browser_download_url"].as<String>();
                    download_sha256 = assetSha256(asset);
                    // Use HTTPS directly - ESP32-P4 supports it with WiFiClientSecure
                    break;  // exact variant match wins
                }
                if (kAllowLegacy && name.indexOf("firmware.bin") >= 0) {
                    legacy_url = asset["browser_download_url"].as<String>();
                    legacy_sha256 = assetSha256(asset);
                }
            }
            if (download_url.length() == 0 && legacy_url.length() > 0) {
                Serial.println("[OTA] Variant asset not found - using legacy firmware.bin");
                download_url = legacy_url;
                download_sha256 = legacy_sha256;
            }
            if (download_url.length() == 0) {
                Serial.printf("[OTA] No firmware asset for this build (%s) in release\n", kVariantAsset);
            }

            // Compare versions. Nightly builds all share the same major.minor.patch
            // and differ only by commit hash, so there ANY difference is a new build;
            // Stable must be strictly newer, or a re-tag reads as an update and
            // installs an older image over a newer one.
            const bool update_available = (ota_channel == 1)
                ? (latest_version != FIRMWARE_VERSION)
                : isSemverNewer(latest_version, FIRMWARE_VERSION);

            // Published for the toast. Only true when there is something the
            // user can actually install: a release with no asset for this panel
            // is not worth interrupting them about, so the no-download-url case
            // below deliberately leaves this false.
            ota_update_available = update_available && download_url.length() > 0;

            // The same result, noted for the opt-in automatic install (see
            // s_ota_auto_found). published_at is in the reply already parsed
            // above; nothing is requested for it. Stable only: a Nightly
            // result is recorded as "nothing to install".
            s_ota_auto_found.valid     = (ota_channel == 0) && ota_update_available;
            s_ota_auto_found.version   = s_ota_auto_found.valid ? latest_version : String();
            s_ota_auto_found.url       = s_ota_auto_found.valid ? download_url : String();
            s_ota_auto_found.found_ms  = millis();
            s_ota_auto_found.published = s_ota_auto_found.valid
                ? otaParseUtc(releaseObj["published_at"].as<const char*>()) : 0;

            if (update_available && download_url.length() == 0) {
                // Newer release exists but carries no asset this build can install —
                // don't offer an Install button that would download nothing.
                if (lbl_ota_status) {
                    lv_label_set_text_fmt(lbl_ota_status, MDI_ALERT " v%s available, no build for this screen", latest_version.c_str());
                    lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
                }
                if (btn_install_update) {
                    lv_obj_set_hidden(btn_install_update, true);
                }
            } else if (update_available) {
                if (lbl_ota_status) {
                    lv_label_set_text_fmt(lbl_ota_status, MDI_DOWNLOAD " Update available: v%s", latest_version.c_str());
                    lv_obj_set_style_text_color(lbl_ota_status, COL_OK, 0);
                }
                if (btn_install_update) {
                    lv_obj_set_hidden(btn_install_update, false);
                }
            } else {
                if (lbl_ota_status) {
                    lv_label_set_text(lbl_ota_status, MDI_CHECK " You're on the latest version!");
                    lv_obj_set_style_text_color(lbl_ota_status, COL_OK, 0);
                }
                if (btn_install_update) {
                    lv_obj_set_hidden(btn_install_update, true);
                }
            }
        } else {
            if (lbl_ota_status) {
                lv_label_set_text(lbl_ota_status, MDI_ALERT " Failed to parse response");
                lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
            }
        }
    } else {
        if (lbl_ota_status) {
            lv_label_set_text_fmt(lbl_ota_status, MDI_ALERT " Check failed (HTTP %d)", httpCode);
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
    }
}

// Helper: Restore all tasks and state after OTA failure
static void otaRecovery() {
    // Close HTTP/TLS cleanup
    Serial.println("[OTA] === RECOVERY: Restoring normal operation ===");

    // Update HTTPS timestamps so art/lyrics tasks use proper cooldown after restarting.
    // performOTAUpdate() always does HTTPS before calling otaRecovery() on failure,
    // so art/lyrics must not fire HTTPS immediately after.
    last_network_end_ms = millis();
    last_https_end_ms = millis();

    // Hide progress bar and re-enable buttons
    if (bar_ota_progress) {
        lv_obj_set_hidden(bar_ota_progress, true);
    }
    if (btn_check_update) lv_obj_remove_state(btn_check_update, LV_STATE_DISABLED);
    if (btn_install_update) lv_obj_remove_state(btn_install_update, LV_STATE_DISABLED);

    // Re-enable WiFi features
    WiFi.setAutoReconnect(true);

    // Clear OTA flag
    if (xSemaphoreTake(ota_progress_mutex, pdMS_TO_TICKS(1000))) {
        ota_in_progress = false;
        xSemaphoreGive(ota_progress_mutex);
    }

    // Resume Sonos background tasks.
    //
    // Guarded, because this function is reachable BEFORE sonos.begin() has run.
    // performOTAUpdate() is only ever entered from triggerPendingOTA() in setup(),
    // which sits ahead of both sonos.begin() and the art_mutex creation -- so on
    // any failure exit of a boot OTA (retries exhausted, budget expired, HTTP 4xx,
    // bad Content-Length, Update.begin() failure) the controller's queues and
    // mutexes are all still NULL from the constructor.
    //
    // Unguarded, resumeTasks() would start SonosNet at priority 2, which reaches
    // xQueueReceive(commandQueue, ...) within ~20ms. With assertions compiled in
    // -- and they are, CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE=y in the
    // shipped sdkconfig -- configASSERT(pxQueue) aborts. The user loses the
    // "Download failed" message they were meant to read, and the reboot log
    // records a crash instead of CAUSE_OTA_FAILED, destroying the one diagnostic
    // this path exists to leave behind.
    if (sonos.getDeviceMutex()) sonos.resumeTasks();

    // ALWAYS clear ALL shutdown/abort flags before restarting tasks.
    // These must be cleared unconditionally — tasks can't start cleanly if any
    // flag is still set. Add any new task's flags here when adding new features.
    art_shutdown_requested         = false;
    art_abort_download             = false;
    lyrics_shutdown_requested      = false;
    lyrics_abort_requested         = false;
    clock_bg_shutdown_requested    = false;
    sonos_tasks_shutdown_requested = false;  // resumeTasks() also resets this, belt-and-suspenders

    // Restart album art task if it isn't already running. Same guard, same reason:
    // the task takes art_mutex on its first loop iteration, and on a failed boot
    // OTA that mutex has not been created yet.
    if (art_mutex && albumArtTaskHandle == NULL) {
        Serial.println("[OTA] Restarting album art task");
        createArtTask();  // PSRAM stack — frees 20KB internal SRAM for SDIO/WiFi DMA
    }

    Serial.println("[OTA] === Recovery complete ===");
}

// Signals all background tasks to stop, waits up to 12s for clean exit,
// force-kills stragglers, recreates the network mutex, sets ota_in_progress.
// Returns true if any task was force-killed (indicates possible DMA leak).
static bool otaStopTasks() {
    if (lbl_ota_status) {
        lv_label_set_text(lbl_ota_status, MDI_REFRESH " Stopping background tasks...");
    }
    lv_tick_inc(10);
    lv_refr_now(NULL);

    // Signal ALL tasks to stop SIMULTANEOUSLY — do this before any waiting
    // so all tasks start their shutdown paths in parallel at t=0.
    art_abort_download            = true;
    art_shutdown_requested        = true;
    lyrics_shutdown_requested     = true;
    lyrics_abort_requested        = true;
    clock_bg_shutdown_requested   = true;
    sonos_tasks_shutdown_requested = true;

    bool force_killed = false;
    {
        const uint32_t SHUTDOWN_BUDGET_MS = 12000;
        uint32_t shutdown_start = millis();
        Serial.println("[OTA] Waiting for all tasks to exit (parallel)...");

        while (millis() - shutdown_start < SHUTDOWN_BUDGET_MS) {
            if (albumArtTaskHandle == nullptr &&
                lyricsTaskHandle   == nullptr &&
                clockBgTaskHandle  == nullptr) break;
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_task_wdt_reset();
        }

        if (albumArtTaskHandle) {
            Serial.println("[OTA] WARNING: Force-killing art task (possible DMA leak)");
            vTaskDelete(albumArtTaskHandle);
            albumArtTaskHandle = nullptr;
            force_killed = true;
        }
        if (lyricsTaskHandle) {
            Serial.println("[OTA] WARNING: Force-killing lyrics task (possible DMA leak)");
            vTaskDelete(lyricsTaskHandle);
            lyricsTaskHandle = nullptr;
            force_killed = true;
        }
        if (clockBgTaskHandle) {
            Serial.println("[OTA] WARNING: Force-killing clock bg task (possible DMA leak)");
            vTaskDelete(clockBgTaskHandle);
            clockBgTaskHandle = nullptr;
            force_killed = true;
        }
        if (force_killed) {
            vTaskDelay(pdMS_TO_TICKS(500));
            esp_task_wdt_reset();
        }
        Serial.printf("[OTA] Task shutdown in %lums — DMA: %d bytes\n",
                      (unsigned long)(millis() - shutdown_start),
                      heap_caps_get_free_size(MALLOC_CAP_DMA));
    }

    Serial.println("[OTA] Suspending Sonos tasks...");
    sonos.suspendTasks();

    // Recreate network mutex — a force-killed task may have left it poisoned.
    if (network_mutex) {
        vSemaphoreDelete(network_mutex);
        network_mutex = xSemaphoreCreateMutex();
        Serial.println("[OTA] Network mutex recreated (clean state)");
    }

    if (xSemaphoreTake(ota_progress_mutex, pdMS_TO_TICKS(1000))) {
        ota_in_progress = true;
        xSemaphoreGive(ota_progress_mutex);
    }

    return force_killed;
}

// Waits for TIME_WAIT TCP sockets to release DMA after task shutdown.
// If DMA remains below OTA_TARGET_FREE_DMA after OTA_DMA_POLL_MS, saves URL
// to NVS and calls ESP.restart() — does NOT return in that case.
// On success, configures WiFi for the download and returns normally.
static void otaCheckDMA() {
    // ================================================================
    // PHASE 4: CLEAR NETWORK STATE AND VERIFY DMA
    // ================================================================
    // DMA may be low because recent HTTPS sessions (OTA check, lyrics, weather)
    // leave their TCP sockets in TIME_WAIT for ~12s (lwIP: 2×MSL = 2×6s).
    // Each TIME_WAIT socket holds ~5-6KB DMA. With 3 sessions: ~15KB held.
    // Wait up to OTA_DMA_POLL_MS (15s) for them to expire naturally — no WiFi
    // disruption needed. WiFi.disconnect/reconnect is NEVER done here: it
    // destabilises the ESP32-C6 SDIO transport driver and causes download crashes.
    //
    // Only reboot if DMA is STILL insufficient after 15s. That would indicate an
    // mbedTLS DMA leak from a force-killed task — extremely rare with clean shutdown.
    uint32_t free_dma = heap_caps_get_free_size(MALLOC_CAP_DMA);
    Serial.printf("[OTA] DMA after task cleanup: %d bytes (need %d)\n", free_dma, OTA_TARGET_FREE_DMA);

    if (free_dma < OTA_TARGET_FREE_DMA) {
        // TIME_WAIT sockets are still alive — poll until they expire (up to 15s).
        // Exit early if DMA plateaus for 3 consecutive seconds (no more recovery
        // possible — mbedTLS state is permanent until full restart).
        Serial.println("[OTA] Waiting for TIME_WAIT sockets to expire...");
        uint32_t poll_start = millis();
        size_t prev_dma = 0;
        int plateau_count = 0;
        while (millis() - poll_start < OTA_DMA_POLL_MS) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            esp_task_wdt_reset();
            free_dma = heap_caps_get_free_size(MALLOC_CAP_DMA);
            uint32_t elapsed = (millis() - poll_start) / 1000;
            Serial.printf("[OTA] DMA: %d bytes (need %d) — %lus elapsed\n",
                free_dma, OTA_TARGET_FREE_DMA, (unsigned long)elapsed);
            if (lbl_ota_status) {
                lv_label_set_text_fmt(lbl_ota_status,
                    MDI_REFRESH " Freeing memory... (%d/%d KB)",
                    (int)(free_dma / 1024), (int)(OTA_TARGET_FREE_DMA / 1024));
                lv_obj_set_style_text_color(lbl_ota_status, COL_TEXT3, 0);
            }
            lv_tick_inc(1000);
            lv_refr_now(NULL);
            if (free_dma >= OTA_TARGET_FREE_DMA) break;
            // Plateau detection: if DMA hasn't changed in 3s, reboot now
            if (free_dma == prev_dma) {
                if (++plateau_count >= OTA_DMA_PLATEAU_COUNT) {
                    Serial.printf("[OTA] DMA plateaued at %d bytes — restarting early\n", free_dma);
                    break;
                }
            } else {
                plateau_count = 0;
            }
            prev_dma = free_dma;
        }
    }

    if (free_dma < OTA_TARGET_FREE_DMA) {
        // Still insufficient after 15s — likely an mbedTLS DMA leak from a
        // force-killed task. Only a full restart can reclaim it.
        // Save URL to NVS; auto-trigger on next boot skips checkForUpdates() HTTPS.
        Serial.printf("[OTA] DMA still insufficient (%d / %d) — restarting\n",
            free_dma, OTA_TARGET_FREE_DMA);
        Preferences prefs;
        prefs.begin(NVS_NAMESPACE, false);
        prefs.putBool(NVS_KEY_OTA_PENDING, true);
        prefs.putString(NVS_KEY_OTA_URL, download_url.c_str());
        prefs.putString(NVS_KEY_OTA_SHA256, download_sha256.c_str());
        prefs.end();
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_REFRESH " Restarting to apply update...");
            lv_obj_set_style_text_color(lbl_ota_status, COL_TEXT, 0);
        }
        lv_tick_inc(10);
        lv_refr_now(NULL);
        vTaskDelay(pdMS_TO_TICKS(2000));
        rebootNoteCause(reboot_log::CAUSE_OTA);
        display_prepare_for_restart();
        ESP.restart();
        return;  // unreachable
    }

    // WiFi already connected; disable auto-reconnect and power-save for download
    WiFi.setAutoReconnect(false);
    WiFi.setSleep(false);
}

static void performOTAUpdate() {
    if (download_url.length() == 0) {
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_ALERT " No update URL found");
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
        return;
    }

    // ================================================================
    // PHASE 1: IMMEDIATE UI FEEDBACK
    // ================================================================
    // Show "Preparing..." IMMEDIATELY so user knows button press registered
    if (btn_install_update) lv_obj_add_state(btn_install_update, LV_STATE_DISABLED);
    if (btn_check_update) lv_obj_add_state(btn_check_update, LV_STATE_DISABLED);
    if (lbl_ota_status) {
        lv_label_set_text(lbl_ota_status, MDI_REFRESH " Preparing update...");
        lv_obj_set_style_text_color(lbl_ota_status, COL_ACCENT, 0);
    }
    if (bar_ota_progress) {
        lv_obj_set_hidden(bar_ota_progress, false);
        lv_bar_set_value(bar_ota_progress, 0, LV_ANIM_OFF);
    }
    lv_tick_inc(10);
    lv_refr_now(NULL);  // Force immediate refresh so user sees feedback

    Serial.println("[OTA] ========================================");
    Serial.println("[OTA] PREPARING FOR FIRMWARE UPDATE");
    Serial.println("[OTA] ========================================");

    // ================================================================
    // PHASE 2: WAIT FOR PREVIOUS HTTPS CLEANUP
    // ================================================================
    unsigned long now = millis();
    unsigned long elapsed = now - last_https_end_ms;
    if (last_https_end_ms > 0 && elapsed < OTA_HTTPS_COOLDOWN_MS) {
        unsigned long wait_ms = OTA_HTTPS_COOLDOWN_MS - elapsed;
        Serial.printf("[OTA] Waiting for previous HTTPS cleanup: %lums\n", wait_ms);
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_REFRESH " Waiting for network cleanup...");
        }
        lv_tick_inc(10);
        lv_refr_now(NULL);
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
    }

    // ================================================================
    // PHASE 3: STOP ALL BACKGROUND TASKS
    // ================================================================
    bool force_killed = otaStopTasks();

    // ================================================================
    // PHASE 4: CLEAR NETWORK STATE AND VERIFY DMA
    // ================================================================
    otaCheckDMA();  // polls TIME_WAIT sockets; restarts if DMA still low; sets WiFi mode

    // ── Download digest ──────────────────────────────────────────────────────
    //
    // Every byte handed to Update.write() is also fed to a running SHA-256, and
    // the result must match the release asset's "digest" before Update.end()
    // is allowed to switch the boot slot. That proves the bytes in the slot are
    // the file GitHub published, byte for byte, across every resume.
    //
    // What it catches: a truncated, corrupted or mis-spliced download (a Range
    // resume that appended the wrong bytes), checked against an independent
    // reference rather than the image itself. To be accurate about the margin:
    // Update.end() -> esp_ota_set_boot_partition() already runs
    // esp_image_verify(), which checks the image checksum and the SHA-256
    // appended to it (hash_appended=1 in our headers, checked on a 4" build),
    // so a damaged image was already refused there, as "Could Not Activate The
    // Firmware". What only this check proves is that a self-consistent image is
    // the asset that was offered, and it names the failure as the download.
    //
    // What it does NOT catch: a man-in-the-middle. The digest arrives over the
    // same setInsecure() TLS as the firmware, so anyone able to swap the file
    // can swap the digest too. This is an integrity check, not authenticity.
    //
    // Cost: one ~110-byte context, static like `buff` and for the same reason:
    // this runs on loopTask's 8KB stack in the same frame as a full TLS
    // handshake, and config.h keeps OTA state off that stack. The function
    // runs once per boot and is not reentrant, so static loses nothing. No
    // buffers: the hardware SHA engine reads `buff` in place (internal,
    // DMA-capable), so nothing is allocated per chunk. Any hashing error turns the check off for this
    // download rather than failing it, because a hashing fault is not evidence
    // that the image is bad: the install then proceeds as it did before.
    // The early exits further down return without mbedtls_sha256_free(). That
    // is fine on this port: free only zeroises the context, and the engine's
    // lock is taken and released inside each update() call, never held across.
    bool digest_check = download_sha256.length() == 64;
    for (unsigned i = 0; digest_check && i < 64; i++) {
        if (!isxdigit((unsigned char)download_sha256[i])) digest_check = false;
    }
    if (digest_check) {
        Serial.printf("[OTA] Expected SHA-256: %s\n", download_sha256.c_str());
    } else {
        Serial.println("[OTA] Release asset has no SHA-256 digest - skipping the digest check");
    }
    static mbedtls_sha256_context sha_ctx;
    mbedtls_sha256_init(&sha_ctx);
    // Starts (or restarts) the running hash at byte 0 of the file.
    auto shaRestart = [&]() {
        if (!digest_check) return;
        mbedtls_sha256_free(&sha_ctx);
        mbedtls_sha256_init(&sha_ctx);
        if (mbedtls_sha256_starts(&sha_ctx, 0) != 0) digest_check = false;
    };
    shaRestart();

    // ── Close the USB console before the download window (issue #156) ───────
    //
    // A 7" unit panicked here, and the register dump named it exactly:
    //
    //   MEPC 0x4006f33e -> HWCDC::read()          HWCDC.cpp:586
    //   RA   0x4006f250 -> flushTXBuffer(...)     HWCDC.cpp:240
    //   MCAUSE 0x7 (store access fault)   MTVAL 0x500d2000
    //
    // Not an OTA bug at all: a store into the USB Serial/JTAG peripheral's
    // register block. T1..T6 held 0x3d3d3d3d ("===="), so it died mid-banner.
    //
    // HWCDC's write path calls flushTXBuffer() -> usb_serial_jtag_ll_txfifo_flush()
    // whenever the host is NOT connected, and that touches the peripheral. If the
    // host has just gone away - closing the web console detaches it, and on this
    // chip that can reset the USB peripheral (the same ESP_RST_USB other logs
    // show) - the write lands on a block that is no longer there.
    //
    // Ending the port makes every later Serial call a no-op: cdc0_write_char
    // returns immediately once tx_ring_buf is NULL. Done at this point on
    // purpose. The console is still healthy here so end() itself is safe, and
    // every diagnostic worth having - task teardown, DMA, TIME_WAIT - has
    // already been printed. What is given up is download-progress logging, a
    // fair trade for an update path that does not panic when someone watches it.
    Serial.flush();
    Serial.end();

    // ================================================================
    // PHASE 5+6: CONNECT AND DOWNLOAD (retry on connection failure)
    // ================================================================
    // TLS handshake allocates ~71KB DMA (mbedTLS context + certificate chain +
    // crypto operation buffers). These remain allocated for the entire download
    // — TLS must stay active to decrypt the incoming firmware stream.
    // Called from setup() boot OTA path: ~125KB pre-TLS → ~54KB post-TLS (safe).
    // The retry loop retries on connection-level failures (stream drops,
    // 0 bytes received). Stall and timeout are fatal — do not retry.
    if (lbl_ota_status) {
        lv_label_set_text(lbl_ota_status, MDI_DOWNLOAD " Connecting to server...");
    }
    if (lbl_ota_progress) {
        lv_label_set_text(lbl_ota_progress, "0%");
    }
    lv_tick_inc(10);
    lv_refr_now(NULL);
    vTaskDelay(pdMS_TO_TICKS(100));

    WiFiClientSecure* clientPtr = nullptr;
    HTTPClient* httpPtr = nullptr;
    int contentLength = 0;          // TOTAL firmware size, learned from the first 200 response
    size_t written = 0;             // Bytes handed to Update. NOT reset per attempt — see below.
    uint32_t download_start = 0;
    static uint8_t buff[OTA_BUFFER_SIZE];

    // The Update session and the byte counter deliberately span all attempts.
    // Root cause this addresses: esp-hosted-mcu #184 — on ESP32-P4 + C6 over SDIO,
    // inbound TCP stalls once the C6's RX buffers fill and the host mishandles
    // backpressure. It is a platform bug we cannot prevent, so instead we survive
    // it: each retry reconnects and RESUMES via an HTTP Range request rather than
    // re-downloading all ~2.4MB. Update.write() buffers into a 4KB sector buffer
    // held inside UpdateClass, so a partially-filled sector survives the reconnect
    // and the byte stream stays contiguous (keeping the MD5 valid) — provided we
    // never call Update.abort() on a retryable failure.
    bool update_begun = false;
    const uint32_t ota_started_ms = millis();

    for (int attempt = 1; attempt <= OTA_TLS_MAX_RETRIES; attempt++) {
        // Wall-clock guard: OTA_DOWNLOAD_TIMEOUT_MS is per-attempt, so the retry
        // ladder as a whole needs its own ceiling.
        if (millis() - ota_started_ms > OTA_TOTAL_BUDGET_MS) {
            Serial.printf("[OTA] Total budget %lus exhausted at %u/%d bytes — giving up\n",
                (unsigned long)(OTA_TOTAL_BUDGET_MS / 1000), (unsigned)written, contentLength);
            break;
        }

        if (attempt > 1) {
            uint32_t wait_sec = (uint32_t)(attempt - 1) * (OTA_TLS_RETRY_DELAY_MS / 1000);
            Serial.printf("[OTA] Connection failed - waiting %lus before retry %d/%d\n",
                (unsigned long)wait_sec, attempt, OTA_TLS_MAX_RETRIES);

            const int resume_pct = (contentLength > 0) ? (int)(written * 100 / contentLength) : 0;

            for (uint32_t s = wait_sec; s > 0; s--) {
                if (lbl_ota_status) {
                    lv_label_set_text_fmt(lbl_ota_status,
                        MDI_REFRESH " Retrying in %lus... (%d/%d)",
                        (unsigned long)s, attempt, OTA_TLS_MAX_RETRIES);
                    lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
                }
                lv_tick_inc(1000);
                lv_refr_now(NULL);
                esp_task_wdt_reset();
                vTaskDelay(pdMS_TO_TICKS(1000));
            }

            if (lbl_ota_status) {
                // Say "Resuming" when we actually are, so the screen matches what
                // docs/TROUBLESHOOTING.md tells people to expect.
                if (written > 0)
                    lv_label_set_text_fmt(lbl_ota_status,
                        MDI_DOWNLOAD " Resuming from %d%%... (%d/%d)",
                        resume_pct, attempt, OTA_TLS_MAX_RETRIES);
                else
                    lv_label_set_text_fmt(lbl_ota_status,
                        MDI_DOWNLOAD " Connecting (attempt %d/%d)...", attempt, OTA_TLS_MAX_RETRIES);
                lv_obj_set_style_text_color(lbl_ota_status, COL_ACCENT, 0);
            }
            lv_tick_inc(10);
            lv_refr_now(NULL);
        }

        // --- CONNECT ---
        clientPtr = new WiFiClientSecure();
        clientPtr->setInsecure();
        httpPtr = new HTTPClient();

        Serial.println("[OTA] ========================================");
        Serial.printf("[OTA] DOWNLOAD ATTEMPT %d/%d\n", attempt, OTA_TLS_MAX_RETRIES);
        Serial.printf("[OTA] Free DMA: %d bytes | Free heap: %d bytes\n",
            heap_caps_get_free_size(MALLOC_CAP_DMA), ESP.getFreeHeap());
        Serial.println("[OTA] ========================================");

        // Update UI BEFORE GET() — lv_refr_now() after GET() causes a ~50ms delay during
        // which lwIP buffers 40–50 KB of firmware into DMA-backed TCP receive buffers,
        // consuming DMA needed for AES encryption and the SDIO RX pool (→ AES failure /
        // sdio_push_data_to_queue assert crash). Rendering before TLS connect is safe:
        // no firmware is flowing yet so no unexpected lwIP DMA consumption occurs.
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_DOWNLOAD " Downloading firmware...");
            lv_obj_set_style_text_color(lbl_ota_status, COL_ACCENT, 0);
        }
        lv_tick_inc(10);
        lv_refr_now(NULL);

        // Always re-request the original github.com URL — never a cached redirect
        // target. GitHub 302s to a signed release-assets.githubusercontent.com URL
        // whose JWT is valid for only 300s (exp - nbf), so a cached one would expire
        // mid-retry on exactly the slow links that need resuming. Re-requesting mints
        // a fresh signature every attempt.
        httpPtr->begin(*clientPtr, download_url);
        httpPtr->setTimeout(60000);
        httpPtr->setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

        // Resume request. GitHub release assets honour Range (verified: 206 with
        // Content-Range against release-assets.githubusercontent.com). HTTPClient's
        // setURL() -> beginInternal() does not clear _headers for an absolute
        // redirect, so this survives the 302 — but upstream considers that a bug
        // (arduino-esp32 #4487), so we verify the response below instead of trusting it.
        const bool resuming = (written > 0 && contentLength > 0);
        if (resuming) {
            char range_hdr[40];
            snprintf(range_hdr, sizeof(range_hdr), "bytes=%u-", (unsigned)written);
            httpPtr->addHeader("Range", range_hdr);
            Serial.printf("[OTA] Resuming: Range %s (of %d total)\n", range_hdr, contentLength);
        }

        int httpCode = httpPtr->GET();
        size_t post_tls_total = heap_caps_get_free_size(MALLOC_CAP_DMA);
        Serial.printf("[OTA] HTTP %d - Post-TLS DMA: %d bytes\n", httpCode, post_tls_total);

        // 200 = full body, 206 = partial (resume). A transient network/server fault
        // (negative HTTPClient code, or 5xx) is worth retrying now that retries
        // resume; a 4xx means the asset is genuinely wrong and never will be.
        if (httpCode != 200 && httpCode != 206) {
            const bool retryable = (httpCode < 0 || httpCode >= 500);
            Serial.printf("[OTA] HTTP %d — %s\n", httpCode, retryable ? "retryable" : "fatal");
            if (lbl_ota_status) {
                lv_label_set_text_fmt(lbl_ota_status, MDI_ALERT " Download failed (HTTP %d)", httpCode);
                lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
            }
            httpPtr->end(); clientPtr->stop();
            delete httpPtr; delete clientPtr;
            httpPtr = nullptr; clientPtr = nullptr;
            if (retryable && attempt < OTA_TLS_MAX_RETRIES) continue;
            if (update_begun) Update.abort();
            otaRecovery();
            return;
        }

        if (resuming) {
            // Verify the server honoured the Range rather than trusting either the
            // server or HTTPClient's header handling. A 200 here means it sent the
            // WHOLE file — appending that to what we already flashed would corrupt
            // the image, so drop everything and start clean.
            const int part_len = httpPtr->getSize();
            const int expected = contentLength - (int)written;
            if (httpCode != 206 || part_len != expected) {
                Serial.printf("[OTA] Range not honoured (HTTP %d, %d bytes, expected %d) — restarting from 0\n",
                    httpCode, part_len, expected);
                if (update_begun) { Update.abort(); update_begun = false; }
                written = 0;
                shaRestart();   // the next attempt hashes the file from byte 0 again
                httpPtr->end(); clientPtr->stop();
                delete httpPtr; delete clientPtr;
                httpPtr = nullptr; clientPtr = nullptr;
                if (attempt < OTA_TLS_MAX_RETRIES) continue;
                otaRecovery();
                return;
            }
            Serial.printf("[OTA] Resume accepted: %d bytes remaining\n", part_len);
        } else {
            contentLength = httpPtr->getSize();
            if (contentLength <= 0 || contentLength > OTA_MAX_FIRMWARE_SIZE) {
                Serial.printf("[OTA] Invalid firmware size: %d bytes\n", contentLength);
                if (lbl_ota_status) {
                    lv_label_set_text(lbl_ota_status, MDI_ALERT " Invalid firmware file");
                    lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                }
                httpPtr->end(); clientPtr->stop();
                delete httpPtr; delete clientPtr;
                httpPtr = nullptr; clientPtr = nullptr;
                otaRecovery();
                return;
            }
            Serial.printf("[OTA] Firmware: %d bytes (%.1f KB)\n", contentLength, contentLength / 1024.0);
        }

        // Post-TLS DMA check: if total free DMA is below the threshold, SDIO RX buffers
        // will be starved during download causing an assert crash. Retry the full TLS
        // handshake — the previous session's DMA will be returned to the pool first.
        // Note: heap_caps_get_largest_free_block(MALLOC_CAP_DMA) always returns 0 on
        // ESP32-P4 (DMA heap is managed outside the standard allocator), so we check
        // total free only. If TLS session resumption leaves a fragmented heap and causes
        // an mbedTLS AES failure downstream, the natural retry (continue) will start a
        // fresh full handshake from clean ~126KB DMA state and resume where we left off.
        if (post_tls_total < OTA_MIN_DMA_AFTER_TLS) {
            Serial.printf("[OTA] Post-TLS DMA too low (%d bytes, need %d) — retrying\n",
                post_tls_total, OTA_MIN_DMA_AFTER_TLS);
            if (lbl_ota_status) {
                lv_label_set_text_fmt(lbl_ota_status,
                    MDI_REFRESH " Low memory after TLS (%d KB) - retrying...",
                    post_tls_total / 1024);
                lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
            }
            lv_tick_inc(10);
            lv_refr_now(NULL);
            httpPtr->end(); clientPtr->stop();
            delete httpPtr; delete clientPtr;
            httpPtr = nullptr; clientPtr = nullptr;
            continue;  // Retry — do not call otaRecovery()
        }

        // --- DOWNLOAD ---
        // Update.begin() is deferred (lazy) — called only on first received byte.
        // This avoids allocating the DMA-backed flash write buffer (~11KB) before we
        // know data actually flows; an early connection drop would otherwise leak that
        // allocation across retry attempts, starving DMA for the next TLS handshake.
        WiFiClient* stream = httpPtr->getStreamPtr();
        int lastPercent = -1;
        uint32_t lastUIUpdate = millis();
        int chunk_count = 0;
        download_start = millis();
        uint32_t last_data_time = millis();
        bool fatal_abort = false;
        // Stall and per-attempt timeout are NOT fatal any more: they are the
        // signature of esp-hosted-mcu #184, and they are exactly what resuming
        // exists to recover from. Only an unrecoverable flash-side error is fatal.
        bool attempt_failed = false;

        Serial.printf("[OTA] Downloading from %u/%d... DMA: %d bytes\n",
            (unsigned)written, contentLength, heap_caps_get_free_size(MALLOC_CAP_DMA));

        while (httpPtr->connected() && (written < (size_t)contentLength)) {
            if ((millis() - last_data_time) > OTA_STALL_TIMEOUT_MS) {
                Serial.printf("[OTA] STALL: No data for %ds at %d%% (%u bytes) — will resume\n",
                    OTA_STALL_TIMEOUT_MS / 1000, (int)(written * 100 / contentLength), (unsigned)written);
                if (lbl_ota_status) {
                    lv_label_set_text(lbl_ota_status, MDI_REFRESH " Download stalled - resuming...");
                    lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
                }
                lv_tick_inc(10);
                lv_refr_now(NULL);
                attempt_failed = true;
                break;
            }

            if ((millis() - download_start) > OTA_DOWNLOAD_TIMEOUT_MS) {
                Serial.printf("[OTA] TIMEOUT: >%ds at %d%% (%u bytes) — will resume\n",
                    OTA_DOWNLOAD_TIMEOUT_MS / 1000, (int)(written * 100 / contentLength), (unsigned)written);
                if (lbl_ota_status) {
                    lv_label_set_text(lbl_ota_status, MDI_REFRESH " Download slow - resuming...");
                    lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
                }
                lv_tick_inc(10);
                lv_refr_now(NULL);
                attempt_failed = true;
                break;
            }

            size_t available = stream->available();
            if (available) {
                last_data_time = millis();

                // Lazy Update.begin() — only allocate the DMA-backed flash write buffer
                // once actual data starts flowing. This prevents ~11KB DMA leaks when the
                // connection drops before any bytes arrive (e.g. AES failure path).
                if (!update_begun) {
                    if (!Update.begin(contentLength)) {
                        Serial.println("[OTA] Update.begin() failed — not enough flash space");
                        if (lbl_ota_status) {
                            lv_label_set_text(lbl_ota_status, MDI_ALERT " Not enough space for OTA");
                            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                        }
                        lv_tick_inc(10);
                        lv_refr_now(NULL);
                        fatal_abort = true;
                        break;
                    }
                    update_begun = true;
                    Serial.printf("[OTA] Update.begin() OK — DMA: %d bytes\n",
                        heap_caps_get_free_size(MALLOC_CAP_DMA));
                }

                size_t toRead = (available < OTA_READ_SIZE) ? available : OTA_READ_SIZE;
                if (toRead > sizeof(buff)) toRead = sizeof(buff);
                int bytesRead = stream->readBytes(buff, toRead);
                if (bytesRead > 0) {
                    // A short write means bytes left the socket but never reached flash.
                    // Resuming from `written` would then skip them and corrupt the image,
                    // so this has to be fatal rather than retryable.
                    size_t w = Update.write(buff, (size_t)bytesRead);
                    if (w != (size_t)bytesRead) {
                        Serial.printf("[OTA] Short write: %u/%d at %u bytes — %s\n",
                            (unsigned)w, bytesRead, (unsigned)written, Update.errorString());
                        if (lbl_ota_status) {
                            lv_label_set_text_fmt(lbl_ota_status,
                                MDI_ALERT " Flash write failed: %s", Update.errorString());
                            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                        }
                        lv_tick_inc(10);
                        lv_refr_now(NULL);
                        written += w;
                        fatal_abort = true;
                        break;
                    }
                    written += w;
                    // Exactly the bytes that reached Update, in order. A resume
                    // continues the same running hash, as it continues `written`.
                    if (digest_check && mbedtls_sha256_update(&sha_ctx, buff, w) != 0) {
                        digest_check = false;
                    }
                }

                chunk_count++;
                if (chunk_count % OTA_DMA_CHECK_INTERVAL == 0) {
                    size_t cur_free_dma = heap_caps_get_free_size(MALLOC_CAP_DMA);
                    if (cur_free_dma < OTA_DMA_CRITICAL) {
                        vTaskDelay(pdMS_TO_TICKS(80));
                    } else if (cur_free_dma < OTA_DMA_LOW) {
                        vTaskDelay(pdMS_TO_TICKS(30));
                    } else {
                        vTaskDelay(pdMS_TO_TICKS(OTA_BASE_DELAY_MS));
                    }
                } else {
                    vTaskDelay(pdMS_TO_TICKS(OTA_BASE_DELAY_MS));
                }

                esp_task_wdt_reset();

                int percent = (written * 100) / contentLength;
                if (percent != lastPercent) {
                    if (lbl_ota_progress) {
                        lv_label_set_text_fmt(lbl_ota_progress, "%d%%", percent);
                    }
                    if (bar_ota_progress) {
                        lv_bar_set_value(bar_ota_progress, percent, LV_ANIM_OFF);
                    }
                    lastPercent = percent;

                    if (percent % OTA_PROGRESS_LOG_INTERVAL == 0) {
                        uint32_t ui_now = millis();
                        lv_tick_inc(ui_now - lastUIUpdate);
                        lv_refr_now(NULL);
                        lastUIUpdate = ui_now;
                        Serial.printf("[OTA] %d%% (%d/%d bytes) - Free DMA: %d bytes\n",
                            percent, written, contentLength, heap_caps_get_free_size(MALLOC_CAP_DMA));
                    }
                }
            } else {
                esp_task_wdt_reset();
                vTaskDelay(pdMS_TO_TICKS(1));
            }
        }

        if (fatal_abort) {
            // Flash-side failure (no space, short write) — retrying cannot help.
            if (update_begun) Update.abort();
            httpPtr->end(); clientPtr->stop();
            delete httpPtr; delete clientPtr;
            httpPtr = nullptr; clientPtr = nullptr;
            otaRecovery();
            return;
        }

        if (written == (size_t)contentLength) {
            httpPtr->end(); clientPtr->stop();
            delete httpPtr; delete clientPtr;
            httpPtr = nullptr; clientPtr = nullptr;
            break;  // SUCCESS — exit retry loop
        }

        // Stalled or the connection dropped early. Tear down the socket but KEEP the
        // Update session: the next attempt resumes from `written` via Range, so the
        // bytes already flashed (and the partial sector still buffered inside
        // UpdateClass) are preserved. This is the whole point of the rework — before
        // it, every attempt restarted at 0 and a deterministic mid-file failure could
        // never be beaten by retrying.
        Serial.printf("[OTA] Attempt %d/%d ended at %u/%d bytes (%d%%) after %lus — %s\n",
            attempt, OTA_TLS_MAX_RETRIES, (unsigned)written, contentLength,
            contentLength > 0 ? (int)(written * 100 / contentLength) : 0,
            (unsigned long)((millis() - download_start) / 1000),
            attempt_failed ? "stalled, will resume" : "connection dropped, will resume");
        httpPtr->end(); clientPtr->stop();
        delete httpPtr; delete clientPtr;
        httpPtr = nullptr; clientPtr = nullptr;
    }

    // Reached when every attempt was used up, or the total budget expired.
    if (written != (size_t)contentLength) {
        Serial.printf("[OTA] Giving up after %d attempts (written=%u, expected=%d) — recovering\n",
            OTA_TLS_MAX_RETRIES, (unsigned)written, contentLength);
        if (update_begun) Update.abort();
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_ALERT " Download failed - try again later");
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
        lv_tick_inc(10);
        lv_refr_now(NULL);
        otaRecovery();
        return;
    }

    // ================================================================
    // PHASE 7: VERIFY AND INSTALL
    // ================================================================
    // Reaches here only on full successful download (written == contentLength).
    if (bar_ota_progress) lv_bar_set_value(bar_ota_progress, 100, LV_ANIM_OFF);
    if (lbl_ota_progress) lv_label_set_text(lbl_ota_progress, "100%");
    if (lbl_ota_status) lv_label_set_text(lbl_ota_status, MDI_CHECK " Download complete!");
    lv_tick_inc(10);
    lv_refr_now(NULL);

    Serial.printf("[OTA] Download complete: %d bytes in %lus\n", written, (millis() - download_start) / 1000);
    vTaskDelay(pdMS_TO_TICKS(500));

    // Digest gate (see "Download digest" above). Before Update.end(), which is
    // what selects the new slot: a mismatch must leave the running build as the
    // boot image. Update.abort() drops the session without touching otadata.
    if (digest_check) {
        static uint8_t got[32];       // static for the stack reason above
        static char got_hex[65];
        if (mbedtls_sha256_finish(&sha_ctx, got) == 0) {
            for (int i = 0; i < 32; i++) snprintf(got_hex + 2 * i, 3, "%02x", got[i]);
            if (strcasecmp(got_hex, download_sha256.c_str()) != 0) {
                mbedtls_sha256_free(&sha_ctx);
                Update.abort();
                if (lbl_ota_status) {
                    lv_label_set_text(lbl_ota_status, MDI_ALERT " Download corrupted - try again");
                    lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
                }
                lv_tick_inc(10);
                lv_refr_now(NULL);
                otaRecovery();
                return;
            }
        }
        // finish() failing is a hashing fault, not a bad image: fall through
        // and let Update.end() verify the image the way it always has.
    }
    mbedtls_sha256_free(&sha_ctx);

    // START INSTALL
    if (bar_ota_progress) lv_bar_set_value(bar_ota_progress, 0, LV_ANIM_OFF);
    if (lbl_ota_progress) lv_label_set_text(lbl_ota_progress, "");
    if (lbl_ota_status) lv_label_set_text(lbl_ota_status, MDI_REFRESH " Installing & verifying...");
    lv_tick_inc(10);
    lv_refr_now(NULL);

    // Animate install progress
    for (int i = 0; i <= 100; i += 10) {
        if (bar_ota_progress) lv_bar_set_value(bar_ota_progress, i, LV_ANIM_OFF);
        lv_tick_inc(50);
        lv_refr_now(NULL);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (Update.end()) {
        if (Update.isFinished()) {
            // Which release is going in, for the rollback report should this
            // image fail its trial (analytics.h). Local NVS only.
            analyticsNoteInstall(download_url.c_str());

            // Install complete. The install overlay lights its Restart step from
            // this text (aura_settings_system.cpp); one frame of it, then go.
            // There used to be a black "REBOOTING..." screen and a 1s hold here,
            // from before display_prepare_for_restart() blanked the panel and
            // ended the blue flash; it no longer does anything.
            if (lbl_ota_status) lv_label_set_text(lbl_ota_status, MDI_REFRESH " Update installed, restarting");
            // The steps are painted by the bar's draw callback, so the bar has
            // to redraw too, not only the label.
            if (bar_ota_progress) lv_obj_invalidate(bar_ota_progress);
            lv_tick_inc(10);
            lv_refr_now(NULL);
            vTaskDelay(pdMS_TO_TICKS(300));

            rebootNoteCause(reboot_log::CAUSE_OTA);
            display_prepare_for_restart();

            ESP.restart();
        } else {
            if (lbl_ota_status) {
                lv_label_set_text(lbl_ota_status, MDI_ALERT " Update failed: Not finished");
                lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
            }
        }
    } else {
        if (lbl_ota_status) {
            lv_label_set_text_fmt(lbl_ota_status, MDI_ALERT " Update failed: %s", Update.errorString());
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
    }

    // The socket is already closed and freed by the success path in the retry loop —
    // both pointers are null here. Kept null-guarded so a future early exit can't
    // double-free.
    if (httpPtr)   { httpPtr->end(); delete httpPtr; httpPtr = nullptr; }
    if (clientPtr) { clientPtr->stop(); delete clientPtr; clientPtr = nullptr; }
    otaRecovery();
}

void ev_check_update(lv_event_t* e) {
    // Same watchdog bracket as otaBackgroundCheckTick(), and for the same
    // reason. This is an LVGL event callback, so it runs inside
    // lv_timer_handler() — which is only ever called from mainAppTask, the
    // watchdog-subscribed task. loopTask is idle and is not subscribed in
    // steady state. checkForUpdates() can block for 5s mutex + 2.2s cooldowns
    // + two (connect 5s + read OTA_CHECK_TIMEOUT_MS) attempts + a 3s retry gap
    // = ~37s against a 30s WATCHDOG_TIMEOUT_SEC with trigger_panic=true, so a
    // user tapping "Check for Updates" behind a captive portal that accepts
    // :443 and goes quiet panics the panel.
    esp_task_wdt_delete(NULL);
    checkForUpdates();
    esp_task_wdt_add(NULL);
}

// Background update check, called once per mainAppTask iteration.
//
// Nothing checked in the background before this: checkForUpdates() ran only
// from the Updates screen's own button, so the only way to hear about a release
// was to go looking for it. That is why the toast needed this to exist at all.
//
// Runs on mainAppTask, the same thread as lv_timer_handler(), so the LVGL work
// inside checkForUpdates() and the toast are both on the right thread.
void otaBackgroundCheckTick() {
    static uint32_t next_check_ms = OTA_BGCHECK_FIRST_MS;
    static bool     toast_pending = false;

    // Show a result found on a previous tick. Separated from the check itself so
    // the toast never appears in the same iteration as an HTTPS session — the
    // animation would be competing with TLS teardown for the same few
    // milliseconds, on the thread that draws.
    // Never over the screensaver. The toast lives on lv_layer_top(), so it draws
    // above scr_clock and takes the tap that would otherwise reach the clock's
    // own LV_EVENT_CLICKED handler — the only thing that calls exitClockScreen()
    // in Always. Loading scr_ota from under it leaves clock_state
    // at CLOCK_ACTIVE with art_shutdown_requested still set, so album art and
    // lyrics never come back and clockBgTask keeps fetching photos. Hold the
    // notice instead: toast_pending stays set and it appears once the user is
    // back on a real screen.
    // toast_owed stays set after the first show, deliberately. If the
    // screensaver takes the toast away before the user acts, updateToastHide()
    // clears the announced-version dedupe, and this re-shows it on the next
    // tick where the clock is idle. Without that the notice was lost for good:
    // shown for a second, hidden, and never announced again for the rest of the
    // boot because the dedupe still said "already told them".
    //
    // updateToastShow() is idempotent - it returns immediately when the version
    // has already been announced - so evaluating this every tick costs a string
    // compare and cannot produce a second toast or re-nag a notice the user
    // ignored or tapped. Those two paths leave the dedupe set on purpose.
    static bool toast_owed = false;
    if (toast_pending) { toast_pending = false; toast_owed = true; }
    if (toast_owed && clock_state == CLOCK_IDLE &&
        ota_update_available && latest_version.length() > 0) {
        updateToastShow(latest_version.c_str());
    }

    // Wrap-safe. A plain `millis() < next_check_ms` breaks at 49.7 days: the
    // re-arm below computes millis() + 86,400,000, which overflows uint32_t on
    // the 49th daily check and lands in the past. The comparison is then false
    // forever, so this runs on every mainAppTask iteration (~3ms) for the ~17
    // hours until millis() itself wraps — OTA_CHECK_DEBOUNCE_MS caps that at one
    // GitHub TLS session every 5s, which is still thousands of handshakes each
    // holding network_mutex. Subtract-then-compare-signed is wrap-immune and is
    // what lastWifiCheck/lastHeapLog in main.cpp already use.
    if ((int32_t)(millis() - next_check_ms) < 0) return;

    // Re-arm first, so every early return below still backs off a full interval
    // rather than retrying this condition on the very next iteration.
    next_check_ms = millis() + OTA_BGCHECK_INTERVAL_MS;

    if (WiFi.status() != WL_CONNECTED) return;

    // Never during an OTA, and never while artwork is mid-download: both hold
    // the radio, and an update notice is the least urgent thing on this device.
    // clock_photo_in_progress is not optional here. Until the photo had its own
    // flag, its use of art_download_in_progress is what kept a GitHub TLS
    // session out of the photo window; splitting the flags without adding it
    // here would let a handshake start during an in-flight Bing download — a
    // new overlap, on an SDIO path, introduced by the fix itself.
    if (ota_in_progress || art_download_in_progress || clock_photo_in_progress) {
        next_check_ms = millis() + OTA_BGCHECK_RETRY_MS;   // look again shortly
        return;
    }

    // Same DMA floor the artwork path uses. A TLS session is never worth an
    // allocation the next album cover needs.
    if (heap_caps_get_free_size(MALLOC_CAP_DMA) < ART_MIN_DMA_PRE_BURST) {
        next_check_ms = millis() + OTA_BGCHECK_RETRY_MS;
        return;
    }

    Serial.println("[UPDATE] Background check");

    // Unsubscribe from the task watchdog across the check, then re-subscribe.
    //
    // mainAppTask is the only WDT-subscribed task in steady state and feeds the
    // dog once per loop iteration (main.cpp). checkForUpdates() contains no
    // esp_task_wdt_reset() of its own and can block far longer than the 30s
    // WATCHDOG_TIMEOUT_SEC: mutex 5s + cooldowns 2.2s + TLS connect 5s + a
    // header stall at OTA_CHECK_TIMEOUT_MS + a body stall at the same, plus one
    // retry. A connection that opens and then goes quiet — the documented
    // signature of esp-hosted #184, and equally a captive portal that accepts
    // :443 and never answers — reaches ~40s and panics with trigger_panic=true.
    //
    // Because next_check_ms is a function static, the reboot rearms it at
    // OTA_BGCHECK_FIRST_MS: a persistently stalling path would reboot the panel
    // every ten minutes indefinitely, unattended.
    //
    // The Updates-screen button reaches the same code and needs the same
    // bracket — see ev_check_update(). An earlier version of this comment
    // claimed that path was safe because "loopTask is the subscriber"; that is
    // wrong. lv_timer_handler() is only called from mainAppTask, so an LVGL
    // event callback runs on the watchdog-subscribed task too. What is new here
    // is that it happens unattended and repeats.
    //
    // Known trade: while unsubscribed the task is genuinely unwatched, so a
    // slow-drip response body (HTTPClient restarts its timeout on every byte —
    // config.h records one download sitting inside HTTPS for 209 SECONDS)
    // freezes the panel instead of rebooting it. For a once-a-day check against
    // api.github.com that is the better failure, but it is a trade, not a bound.
    //
    // Unsubscribing is safe because the operation is bounded by its own
    // timeouts — it always returns — so the worst case becomes a slow tick
    // rather than a reboot loop. The user-initiated path is left alone.
    esp_task_wdt_delete(NULL);
    checkForUpdates();          // sets ota_update_available + latest_version
    esp_task_wdt_add(NULL);

    toast_pending = true;       // announced on the next iteration
}

// True while the running image is still on its OTA trial (main.cpp,
// OTA_TRIAL_MS = 60s) and esp_ota_mark_app_valid_cancel_rollback() has not run
// yet.
//
// Installing inside that window does not do what the user asked for.
// ev_install_update() saves the URL and restarts, and the bootloader treats a
// restart of an image still in ESP_OTA_IMG_PENDING_VERIFY as a failed trial:
// bootloader_utility.c marks it ABORTED and boots the previous build. That
// build then finds the saved URL, downloads ~2.4MB again and installs it - so
// one tap in the first minute after an update costs a silent rollback, a second
// download and a second trial, and the screen never says why. Sipquel refuses
// the same way (src/platform/ota.cpp, ota_pending_confirmation()).
//
// Fails open. If the state cannot be read, the install goes ahead, which is
// exactly what happened before this guard existed. Refusing on an unreadable
// state could leave a panel that never accepts an update again.
static bool otaRunningImagePendingVerify() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    return running && esp_ota_get_state_partition(running, &st) == ESP_OK &&
           st == ESP_OTA_IMG_PENDING_VERIFY;
}

void ev_install_update(lv_event_t* e) {
    if (download_url.isEmpty()) {
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_ALERT " No firmware URL - check for updates first");
            lv_obj_set_style_text_color(lbl_ota_status, COL_ERROR, 0);
        }
        return;
    }

    // Before anything is saved or restarted: see otaRunningImagePendingVerify().
    // Nothing is queued either - the user taps Install again once the trial is
    // over, which is the only moment the restart is harmless. The wording is
    // shorter than it could be on purpose: lbl_ota_status is one DOT-ellipsised
    // line, 68% of the content width, and the longer phrasing measured past it
    // on both panels (montserrat_16 on the 4", _20 on the 7").
    if (otaRunningImagePendingVerify()) {
        Serial.println("[OTA] Install refused - this build is still on its trial run");
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_ALERT " Finishing last update - try in a minute");
            lv_obj_set_style_text_color(lbl_ota_status, COL_WARN, 0);
        }
        return;
    }

    // Save URL to NVS and restart immediately.
    // The firmware download runs at the START of the next boot, before any background
    // tasks (art, Sonos, lyrics) are created. This gives TLS the full ~125KB DMA
    // headroom it needs. The ~71KB consumed by the TLS handshake leaves ~54KB free —
    // enough for the SDIO RX pool, AES alignment buffers, and Update.begin() buffer.
    //
    // Attempting a live download (tasks running) leaves only ~34KB DMA after TLS,
    // which starves the SDIO RX pool → sdio_push_data_to_queue assert crash.
    Preferences prefs;
    prefs.begin(NVS_NAMESPACE, false);
    prefs.putBool(NVS_KEY_OTA_PENDING, true);
    prefs.putString(NVS_KEY_OTA_URL, download_url.c_str());
    prefs.putString(NVS_KEY_OTA_SHA256, download_sha256.c_str());
    prefs.end();

    Serial.println("[OTA] URL saved to NVS — restarting for boot OTA");
    if (lbl_ota_status) {
        lv_label_set_text(lbl_ota_status, MDI_REFRESH " Restarting to install update...");
        lv_obj_set_style_text_color(lbl_ota_status, COL_TEXT, 0);
    }
    lv_tick_inc(10);
    lv_refr_now(NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));  // let user see the message
    rebootNoteCause(reboot_log::CAUSE_OTA);
    display_prepare_for_restart();
    ESP.restart();
}

// ============================================================================
// Automatic install (opt-in: Settings > System > Install updates automatically)
// ============================================================================
// Nothing here downloads or flashes. When every gate holds it calls
// ev_install_update(), the Install button's own handler, so an automatic
// install is that button pressed at a quiet moment and takes the same road:
// URL and digest to NVS, restart, download at the start of the next boot, the
// 60 s trial, the bootloader's rollback. No network request is made to decide.

// The quiet-restart note is still in NVS after this boot took its share (set by
// otaQuietBootApply()). Reaching normal operation means the install's restarts
// are over, so otaAutoInstallTick() removes it. False on every ordinary boot.
static bool s_ota_quiet_note_left = false;

// Automatic time zone with nothing resolved yet: the clock runs on UTC, and
// 03:00 UTC is the middle of the day for half the world, so the night window
// cannot be told and no automatic install happens. This does not clear by
// itself on a panel whose weather is off or set to a named city, so Settings >
// System says so under the switch (aura_settings_system.cpp).
bool otaAutoNeedsTimeZone(void) {
    return clock_tz_auto && clockTzAutoName()[0] == '\0';
}

// Why an automatic install is not happening right now, or nullptr when every
// gate holds. Lasting reasons first, so the logged reason does not flap.
// `tried` is the version an automatic install already attempted (NVS).
static const char* otaAutoBlockedBy(const String& tried) {
    // Stable only. A Nightly is a test build someone chose to look at.
    if (ota_channel != 0) return "the channel is Nightly";

    // What the last check found, and still the very thing Install would take.
    if (!s_ota_auto_found.valid || !ota_update_available) return "no newer Stable version found yet";
    if (latest_version.length() == 0 || download_url.length() == 0 ||
        latest_version != s_ota_auto_found.version || download_url != s_ota_auto_found.url)
        return "the check result was cleared - waiting for the next check";
    if (latest_version.indexOf("-nightly") >= 0 || !isSemverNewer(latest_version, FIRMWARE_VERSION))
        return "the version found is not a newer Stable release";
    if (millis() - s_ota_auto_found.found_ms > OTA_AUTO_INFO_MAX_MS)
        return "the check result is old - waiting for the next check";

    // One try per version, across restarts. A failed download, an image that
    // would not activate and a build that rolled back all end here: the "is
    // ready" popup and the Install button are what is left for that version.
    if (tried == latest_version) return "already tried once - install it from Settings";

    // A real clock, in a known zone. Before NTP syncs time() is 1970 plus
    // uptime (see nightNow()).
    const time_t now = time(nullptr);
    if (now < 1600000000) return "the clock is not set";
    if (otaAutoNeedsTimeZone()) return "the time zone is not known yet";

    // Out for long enough (config.h). A date that could not be read counts as
    // too new rather than as old enough.
    if (s_ota_auto_found.published == 0) return "the release date could not be read";
    if (now < s_ota_auto_found.published + (time_t)OTA_AUTO_MIN_AGE_S) return "the release is too new";

    struct tm tm;
    localtime_r(&now, &tm);
    const int x = tm.tm_hour * 60 + tm.tm_min;
    const bool in_window = (OTA_AUTO_FROM_MIN) < (OTA_AUTO_TO_MIN)
        ? (x >= (OTA_AUTO_FROM_MIN) && x < (OTA_AUTO_TO_MIN))
        : (x >= (OTA_AUTO_FROM_MIN) || x < (OTA_AUTO_TO_MIN));
    if (!in_window) return "outside the night window";

    // Nobody at the panel. Both stamps: clock_activity_ms is a touch (or
    // leaving the clock), last_touch_time is also moved by a new track. The
    // stamps are read before millis(), so a touch landing in between cannot
    // make the subtraction wrap into "idle for 49 days".
    const uint32_t used  = clock_activity_ms;
    const uint32_t touch = touch_last_activity_ms();
    const uint32_t ms    = millis();
    if (ms - used < OTA_AUTO_IDLE_MS || ms - touch < OTA_AUTO_IDLE_MS) return "the panel was used recently";

    if (WiFi.status() != WL_CONNECTED) return "Wi-Fi is not connected";

    // Nothing on the radio. The first three are the background check's own
    // gates; lyrics, a DMA recovery, a speaker search and any exchange holding
    // the network mutex are the rest of what can be in flight.
    if (ota_in_progress || art_download_in_progress || clock_photo_in_progress ||
        lyrics_fetching || art_dma_recovery_requested)
        return "a download is in flight";
    if (sonos.isDiscovering() || sonosDeferredLoadBusy()) return "a speaker search is running";
    if (network_mutex && xSemaphoreGetMutexHolder(network_mutex) != NULL) return "the network is busy";

    // No music playing on the selected speaker. Read under the device lock like
    // every other reader on this thread; a busy lock is "not now", never "no".
    // The TV and line-in inputs do not count, the same rule as the clock's
    // "When music stops" (musicOn(), ui_clock_screen.cpp): a soundbar left on
    // its TV input reports PLAYING around the clock, TV on or off, and would
    // keep this gate shut for good. The night window and the idle gate above
    // still hold, and restarting the panel does not touch the speaker's sound.
    SonosDevice* d = sonos.getCurrentDevice();
    if (d) {
        SemaphoreHandle_t dm = sonos.getDeviceMutex();
        if (!dm || !xSemaphoreTake(dm, pdMS_TO_TICKS(30))) return "the speaker state is busy";
        const bool music = d->isPlaying && !d->isTvAudio && !d->isLineIn;
        xSemaphoreGive(dm);
        if (music) return "something is playing";
    }

    // The Install button's own refusal, checked here so that a refusal does
    // not use up this version's one try.
    if (otaRunningImagePendingVerify()) return "this build is still on its trial run";

    return nullptr;
}

void otaAutoInstallTick() {
    if (s_ota_quiet_note_left) {
        s_ota_quiet_note_left = false;
        wifiPrefs.remove(NVS_KEY_OTA_QUIET);
    }

    if (!ota_auto_install) return;   // the setting is off: nothing else runs

    // The gates are a few compares and one localtime_r, but they do not need
    // to run every 3 ms. First look OTA_AUTO_EVAL_MS after boot.
    static uint32_t last_eval_ms = 0;
    if (millis() - last_eval_ms < OTA_AUTO_EVAL_MS) return;
    last_eval_ms = millis();

    static bool   tried_loaded = false;
    static String tried;
    if (!tried_loaded) {
        tried_loaded = true;
        if (wifiPrefs.isKey(NVS_KEY_OTA_AUTO_VER)) tried = wifiPrefs.getString(NVS_KEY_OTA_AUTO_VER, "");
    }

    // One line when the reason changes, so a log shows what it is waiting for
    // without a line every 30 s.
    static const char* last_wait = nullptr;
    const char* wait = otaAutoBlockedBy(tried);
    if (wait) {
        if (wait != last_wait) {
            last_wait = wait;
            Serial.printf("[OTA] Auto-install (v%s) waiting: %s\n",
                          s_ota_auto_found.valid ? s_ota_auto_found.version.c_str() : "-", wait);
        }
        return;
    }
    last_wait = nullptr;

    Serial.printf("[OTA] Auto-install: every gate holds - installing v%s (checked %lu min ago)\n",
                  latest_version.c_str(),
                  (unsigned long)((millis() - s_ota_auto_found.found_ms) / 60000UL));

    // Remember the try BEFORE the restart, and do not go without it: a version
    // whose try could not be recorded would be tried again every night.
    if (wifiPrefs.putString(NVS_KEY_OTA_AUTO_VER, latest_version.c_str()) == 0) {
        Serial.println("[OTA] Auto-install: could not record the attempt - not installing");
        tried = latest_version;   // not again this boot either
        return;
    }
    tried = latest_version;

    // A panel resting dimmed (or off, at night) stays at that level through
    // the restarts that follow: see otaQuietBootApply(). The level is the one
    // checkAutoDim() rests at now. A panel that is lit has nothing to keep.
    const bool quiet = screen_dimmed;
    if (quiet) {
        const int rest = nightNow() ? constrain(night_level, 0, 100)
                                    : constrain(brightness_dimmed, BRIGHTNESS_DIM_MIN, 100);
        wifiPrefs.putInt(NVS_KEY_OTA_QUIET, OTA_QUIET_BOOTS * 1000 + rest);
    }

    ev_install_update(nullptr);   // restarts; the event is not used

    // Only reached if it refused after all. The try stays used.
    if (quiet) wifiPrefs.remove(NVS_KEY_OTA_QUIET);
    Serial.println("[OTA] Auto-install: the install did not start");
}

// Keeps the backlight where an automatic install found it. Without this the
// panel, resting dimmed or dark in the night, comes up at full brightness for
// the install boot, the download and the boot of the new image.
//
// The note is "boots left * 1000 + backlight %", written by
// otaAutoInstallTick() just before it restarts. It is honoured only on a boot
// that belongs to that install:
//   - the restart that led here was the update's own (the reboot log's cause),
//   - and this is the install boot (the URL is still pending), or the image
//     that install was for (its version is the one recorded as tried), or the
//     same build back after the download failed.
// It is spent one boot at a time and removed by anything else: a crash, a
// power cut, the Restart button, a later install by hand, or the panel
// reaching normal operation. The version test is what stops a note left
// behind under a build without this code (which never spends it) from dimming
// the boot after some later, unrelated update.
//
// Not covered: the fraction of a second between the panel driver's init, which
// starts the backlight at 100%, and this call. That is in every restart today.
void otaQuietBootApply() {
    if (!wifiPrefs.isKey(NVS_KEY_OTA_QUIET)) return;   // every ordinary boot ends here

    const int note  = wifiPrefs.getInt(NVS_KEY_OTA_QUIET, 0);
    const int boots = note / 1000;
    const int level = note % 1000;

    const reboot_log::Entry* last = reboot_log::at(rebootLogHistory(), 0);
    const bool sw_restart  = last && last->reason == reboot_log::RST_SW;
    const bool failed      = sw_restart && last->cause == reboot_log::CAUSE_OTA_FAILED;
    const bool from_update = failed || (sw_restart && last->cause == reboot_log::CAUSE_OTA);
    const bool this_install =
        failed ||
        wifiPrefs.getBool(NVS_KEY_OTA_PENDING, false) ||
        (wifiPrefs.isKey(NVS_KEY_OTA_AUTO_VER) &&
         wifiPrefs.getString(NVS_KEY_OTA_AUTO_VER, "") == FIRMWARE_VERSION);
    const bool ok = from_update && this_install && note > 0 && boots >= 1 &&
                    boots <= OTA_QUIET_BOOTS && level >= 0 && level <= 100;

    if (ok && boots > 1) {
        wifiPrefs.putInt(NVS_KEY_OTA_QUIET, (boots - 1) * 1000 + level);
        s_ota_quiet_note_left = true;
    } else {
        wifiPrefs.remove(NVS_KEY_OTA_QUIET);
    }
    if (!ok) return;

    // display_set_brightness(), not setBrightness(): the saved brightness is
    // untouched. screen_dimmed makes this the ordinary dimmed state, so the
    // first touch wakes it the usual way and auto-dim does not fire again.
    touch_set_dark(level == 0);
    display_set_brightness((uint8_t)level);
    screen_dimmed    = true;
    s_ota_quiet_hold = true;
    Serial.printf("[OTA] Quiet restart after an automatic install: backlight held at %d%%\n", level);
}

// Called from setup() if NVS_KEY_OTA_PENDING was saved before the previous reboot.
// Uses the URL saved before reboot - skips checkForUpdates() entirely so no HTTPS session
// consumes DMA before the OTA TLS handshake. This breaks the reboot loop.
// Put the player into its "this track has no artwork" state: hide the art, show
// the placeholder, and drop the blurred backdrop generated from the PREVIOUS
// track.
//
// This exists because there are TWO independent ways to reach that state and
// they were drifting apart. v1.14.1 fixed the backdrop for the download-failed
// path (art_show_placeholder) but not for the far more common one — a track
// that simply has no art URL, handled inline in updateUI() — so #49 came back
// with the reporter still seeing the previous album behind the placeholder.
//
// blur_bg_valid must be cleared as well as the HIDDEN flag: it is what
// themeSet() and the Display-settings blur toggle consult when they republish
// existing artwork, so hiding the object alone lets the stale image return the
// moment either of those runs.
static void showNoArtwork(void) {
    if (img_album)       lv_obj_set_hidden(img_album, true);
    if (art_placeholder) lv_obj_set_hidden(art_placeholder, false);
    if (img_blur_bg)     lv_obj_set_hidden(img_blur_bg, true);
    blur_bg_valid = false;
    blur_bg_ready = false;
}

void triggerPendingOTA() {
    // Load saved URL - skip checkForUpdates() (its HTTPS session costs ~8KB DMA we can't afford)
    Preferences prefs;
    prefs.begin(NVS_NAMESPACE, false);
    String saved_url = prefs.getString(NVS_KEY_OTA_URL, "");
    // Saved alongside the URL by the same writer. Absent when the previous
    // build predates the digest check, which simply skips it.
    String saved_sha256 = prefs.getString(NVS_KEY_OTA_SHA256, "");
    prefs.remove(NVS_KEY_OTA_URL);
    prefs.remove(NVS_KEY_OTA_SHA256);
    prefs.end();

    lv_screen_load(scr_ota);
    lv_tick_inc(10);
    lv_refr_now(NULL);
    vTaskDelay(pdMS_TO_TICKS(500));

    if (saved_url.length() > 0) {
        Serial.printf("[OTA] Auto-trigger: using saved URL (no pre-OTA HTTPS - max DMA preserved)\n");
        download_url = saved_url;
        download_sha256 = saved_sha256;
        if (lbl_ota_status) {
            lv_label_set_text(lbl_ota_status, MDI_REFRESH " Resuming update after restart...");
            lv_obj_set_style_text_color(lbl_ota_status, COL_TEXT, 0);
        }
        lv_tick_inc(10);
        lv_refr_now(NULL);
        performOTAUpdate();
    } else {
        // No saved URL (e.g. flag set manually) - fall back to normal check
        Serial.println("[OTA] Auto-trigger: no saved URL - running check");
        checkForUpdates();
        if (download_url.length() > 0) {
            performOTAUpdate();
        }
    }
}

// ============================================================================
// ============================================================================
// updateUI() Sub-Functions (static — implementation details, not in any header)
// ============================================================================

// Handles disconnect/reconnect UI state. Returns true if device is connected
// and updateUI() should continue. Returns false → caller must return immediately.
static bool updateConnectionState(SonosDevice* d) {
    static bool was_connected  = false;
    static bool ui_cleared     = false;
    static bool last_conn_state = false;

    if (d->connected != last_conn_state) {
        Serial.printf("[UI] Connection state changed: %s (errorCount=%d)\n",
                     d->connected ? "CONNECTED" : "DISCONNECTED", d->errorCount);
        last_conn_state = d->connected;
    }

    if (!d->connected) {
        if (was_connected || !ui_cleared) {
            lv_label_set_text(lbl_title, tr("Device Not Connected"));
            lv_label_set_text(lbl_artist, "");
            lv_label_set_text(lbl_album, "");
            lv_label_set_text(lbl_time, "0:00");
            lv_label_set_text(lbl_time_remaining, "0:00");
            lv_slider_set_value(slider_progress, 0, LV_ANIM_OFF);
            playbackPositionReset();   // whatever comes back, it starts over

            lv_obj_set_hidden(img_album, true);
            lv_obj_set_hidden(art_placeholder, false);

            lv_obj_set_hidden(img_next_album, true);
            lv_obj_set_hidden(lbl_next_title, true);
            lv_obj_set_hidden(lbl_next_artist, true);
            lv_obj_set_hidden(lbl_next_header, true);

            if (panel_art)   lv_obj_set_style_bg_color(panel_art,   COL_BG, 0);
            if (panel_right) lv_obj_set_style_bg_color(panel_right, COL_BG, 0);

            // PLAY, not pause. This is the "nothing is playing" path — it clears
            // the title to "Not Playing" and then drew a pause glyph, offering to
            // pause silence.
            //
            // The font IS set, and the second half of the old comment here —
            // "the font is the builder's business too" — was wrong. It reads as a
            // deliberate decision, and it is why the same line was later deleted
            // from updateUI(), which produced a visibly low play glyph. Writing an
            // MDI codepoint into a label whose font is the theme's icon face means
            // the glyph comes from the fallback while the baseline comes from the
            // primary: font_icon_40 wraps lv_font_amber_40 at line_height 42 versus
            // the MDI font's 36, so the glyph drops six pixels. See the fuller note
            // at the updateUI() play/pause site.
            lv_obj_t* lbl = lv_obj_get_child(btn_play, 0);
            lv_label_set_text(lbl, MDI_PLAY);
            lv_obj_set_style_text_font(lbl, &lv_font_mdi_40, 0);
            lv_obj_center(lbl);

            ui_title = "";
            ui_artist = "";
            was_connected = false;
            ui_cleared = true;
            Serial.println("[UI] Device disconnected - UI cleared");
        }
        return false;  // not connected
    }

    if (d->connected && !was_connected) {
        was_connected = true;
        ui_cleared = false;
        ui_title = "";
        ui_artist = "";
        Serial.println("[UI] Device reconnected - forcing UI refresh");
    }
    return true;  // connected
}

// Album art used to change in a hard cut. The cover is fetched and decoded in
// the background, so it lands a second or three AFTER the track already
// changed: the old sleeve sat there, then the new one appeared between two
// frames. That reads as a glitch rather than as the artwork arriving.
//
// Fading it up says "this just loaded". The clock screen already cross-fades,
// so this is the house language rather than a new idea.
static void artFadeCb(void* var, int32_t v) {
    lv_obj_set_style_opa((lv_obj_t*)var, (lv_opa_t)v, 0);
}

// Land on exactly COVER. A rapid track change deletes the running fade
// mid-way, and without this the cover could be left at a partial opacity for
// good - the same collision that the brightness fade hit.
static void artFadeDone(lv_anim_t* a) {
    lv_obj_set_style_opa((lv_obj_t*)a->var, LV_OPA_COVER, 0);
}

static void artFadeIn(lv_obj_t* img) {
    if (!img) return;
    lv_anim_delete(img, artFadeCb);            // never two fades on one image
    lv_obj_set_style_opa(img, LV_OPA_TRANSP, 0);   // before the unhide, so it
                                                   // cannot flash at full first
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, img);
    lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_duration(&a, ART_FADE_MS);
    lv_anim_set_exec_cb(&a, artFadeCb);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, artFadeDone);
    lv_anim_start(&a);
}

// Displays art or placeholder from the background art task.
// Must be called on the main LVGL thread. Takes art_mutex internally.
static void displayCompletedArt() {
    if (!xSemaphoreTake(art_mutex, 0)) return;

    // Reconcile: we hold decoded art for the current track, but the widget is
    // not showing it. Re-publish.
    //
    // art_ready is a one-shot, and there are four places that clear it - the
    // display below plus three "discard a just-completed download" sites on the
    // URI-change paths. Any of those can fire between the art task raising the
    // flag and this function consuming it, which loses the art with no way back:
    // last_seen_album_art/last_seen_station have already recorded the URL, so
    // artChanged stays false and it is never re-requested.
    //
    // Radio is where this bites, and why issue #190 is radio-only. A station's
    // URI changes on every song while its artwork URL does not, so the discard
    // throws away art that was still correct and the memo then says "already
    // have it" - permanently. An album's art URL changes with the track, so the
    // next track re-requests and it self-heals.
    //
    // themeSet() already recovers from this by re-raising art_ready from
    // art_buffer, which is exactly why switching theme and back was the
    // workaround people found. This makes that automatic.
    //
    // The condition is deliberately narrow, and the last clause is what keeps it
    // out of line-in and TV mode. Those hide the artwork too, but they hide the
    // PLACEHOLDER as well, because they put their own hero in that space -
    // republishing there would paint album art over it. The broken state we are
    // repairing looks different: artwork hidden while the placeholder is
    // showing, i.e. the panel is displaying "no artwork" while holding perfectly
    // good artwork for the current track.
    //
    // last_art_url is the proof that the art in the buffer belongs to the track
    // playing now. showNoArtwork() itself does NOT clear it - its callers do,
    // under art_mutex, on the paths where the track genuinely has no art - so a
    // track with no artwork cannot be dragged back into showing the previous
    // one.
    //
    // last_art_url alone turned out NOT to be that proof (#219): every path that
    // gives up on a URL (a 404 after five tries, a timeout, a decode failure)
    // sets last_art_url to it as a "don't ask again" memo, with no pixels behind
    // it. This republished the previous track's cover or, on the first track
    // since boot, uninitialised PSRAM - a flat pink square. art_buffer_url is set
    // only where pixels are copied in, so requiring the two to match is the real
    // proof. Both Strings are safe to read here: this whole function runs under
    // art_mutex (taken at the top).
    if (!art_ready && !art_show_placeholder && art_buffer &&
        last_art_url.length() > 0 && art_buffer_url == last_art_url &&
        img_album       && lv_obj_is_hidden(img_album) &&
        art_placeholder && !lv_obj_is_hidden(art_placeholder)) {
        Serial.println("[ART] Holding art for this track but showing the placeholder - republishing");
        art_ready = true;
    }

    if (art_ready) {
        // Build art_dsc here on the main thread — same thread as lv_timer_handler() /
        // LVGL renderer — so there is never concurrent read+write of the descriptor.
        // The background art task only writes art_buffer (pixels); we set the header here.
        memset(&art_dsc, 0, sizeof(art_dsc));
        art_dsc.header.w    = ART_PX;
        art_dsc.header.h    = ART_PX;
        art_dsc.header.cf   = LV_COLOR_FORMAT_RGB565;
        art_dsc.data_size   = ART_PX * ART_PX * 2;
        art_dsc.data        = (const uint8_t*)art_buffer;
        lv_image_set_src(img_album, &art_dsc);
        themeApplyArtGeometry(img_album);   // centred full size (Aura) vs scaled (Immersive/Amber)
        artFadeIn(img_album);               // fade up; see the note on artFadeIn
        lv_obj_set_hidden(img_album, false);
        lv_obj_set_hidden(art_placeholder, true);
        art_ready = false;
        art_show_placeholder = false;
        aura_art_gen++;                     // the clock faces' second view re-binds
    } else if (art_show_placeholder) {
        // Download failed or was abandoned — see showNoArtwork().
        showNoArtwork();
        art_show_placeholder = false;
        aura_art_gen++;
    }
    // Ambient/Immersive themes paint a solid backdrop instead — themeUsesBlurBg()
    // keeps the blurred art hidden so it can't sit on top of that colour.
    if (blur_bg_ready && img_blur_bg && blur_bg_buf && themeUsesBlurBg()) {
        memset(&blur_bg_dsc, 0, sizeof(blur_bg_dsc));
        blur_bg_dsc.header.w  = DISPLAY_WIDTH;
        blur_bg_dsc.header.h  = DISPLAY_HEIGHT;
        blur_bg_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        blur_bg_dsc.data_size = DISPLAY_WIDTH * DISPLAY_HEIGHT * 2;
        blur_bg_dsc.data      = (const uint8_t*)blur_bg_buf;
        lv_image_set_src(img_blur_bg, &blur_bg_dsc);
        lv_obj_set_hidden(img_blur_bg, false);
        blur_bg_ready = false;
    }
    if (color_ready) {
        // Restore progress bar + button pressed accent colors from dominant art color.
        // Panel bg changes in setBackgroundColor are invisible (panels are transparent)
        // but slider_progress indicator/knob + button pressed highlights still update.
        setBackgroundColor(dominant_color);
        // Aura's palette (player, drawers, Library, Settings, faces) follows the
        // cover for every theme; the legacy animation above skips Aura widgets.
        auraOnCoverColour(aura_cover_rgb);
        color_ready = false;
    }
    xSemaphoreGive(art_mutex);
}

// Updates the "Next Up" track labels from the cached queue.
static void updateNextTrackUI(SonosDevice* d) {
    static String last_next_title = "";

    // CR-1 follow-up: queue[].title/artist and repeatMode are Strings the polling task
    // rewrites under deviceMutex (updateQueue/updateTrackInfo). Walk the queue and extract
    // the next title/artist INTO locals while holding the lock, then do all LVGL work below
    // outside it (never call LVGL while holding the mutex). Scalars/bools (queueSize,
    // currentTrackNumber, isRadioStation…) are atomic single-word reads and stay direct.
    bool show = false;       // found a valid next track → update labels
    bool hideAll = false;    // next track truly unavailable → hide labels
    String nextTitle, nextArtist;

    if (!d->isRadioStation && !d->isLineIn && !d->isTvAudio && d->queueSize > 0 && d->currentTrackNumber > 0) {
        if (xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(30))) {
            int nextIdx = -1;

            // Find next track after current
            for (int i = 0; i < d->queueSize; i++) {
                if (d->queue[i].trackNumber == d->currentTrackNumber + 1) {
                    nextIdx = i;
                    break;
                }
            }

            // If we're on last track and repeat is on, show first track
            if (nextIdx < 0 && (d->repeatMode == "ALL" || d->repeatMode == "ONE")) {
                for (int i = 0; i < d->queueSize; i++) {
                    if (d->queue[i].trackNumber == 1) {
                        nextIdx = i;
                        break;
                    }
                }
            }

            if (nextIdx >= 0 && d->queue[nextIdx].title.length() > 0) {
                nextTitle  = d->queue[nextIdx].title;
                nextArtist = d->queue[nextIdx].artist;
                show = true;
            } else if (nextIdx < 0) {
                hideAll = true;  // next track truly unavailable (not just temporarily)
            }
            // nextIdx>=0 with empty title → leave display as-is (matches prior behavior)
            xSemaphoreGive(sonos.getDeviceMutex());
        } else {
            return;  // polling is mid-write; skip this UI tick (retries in ~200ms)
        }
    } else {
        hideAll = true;
    }

    // ── LVGL work happens outside the lock ──
    if (show) {
        if (nextTitle != last_next_title || ui_force_refresh) {
            lv_label_set_text(lbl_next_title, nextTitle.c_str());
            lv_label_set_text(lbl_next_artist, nextArtist.c_str());
            lv_obj_set_hidden(lbl_next_header, false);
            lv_obj_set_hidden(lbl_next_title, false);
            lv_obj_set_hidden(lbl_next_artist, false);
            last_next_title = nextTitle;
        }
    } else if (hideAll) {
        if (last_next_title != "") {
            lv_obj_set_hidden(lbl_next_header, true);
            lv_obj_set_hidden(lbl_next_title, true);
            lv_obj_set_hidden(lbl_next_artist, true);
            last_next_title = "";
        }
    }
}

// Selects the correct art URL and calls requestAlbumArt() when needed.
// Also handles URI change detection and "not playing" transitions.
// What the DEVICE last reported for artwork, at the moment we last asked for
// it. updateAlbumArtRequest() only re-requests when one of these differs from
// what the device reports now, so between them they mean "we already have the
// art for this".
//
// File scope, not function statics, so artForgetWhatWeHave() can reach them.
// That matters: every place that throws the artwork away has to clear these in
// the same breath, and when they were locals only one of the four such places
// did. See the note on artForgetWhatWeHave().
static String last_seen_album_art = "";
static String last_seen_station   = "";

// Throwing the artwork away and keeping the memo is what makes a placeholder
// permanent, so the two must always happen together.
//
// The memo is the ONLY thing gating a re-request. Clear the art without
// clearing it and updateAlbumArtRequest() concludes "we already have this",
// artChanged stays false, and the panel shows the note until the track URL
// itself changes - which for a radio station it does not, because the station
// URL is stable while its URI changes every song. That is issue #190, and it
// had four separate entry points:
//
//   * the URI-change reset        - survived, artChanged includes uri_changed
//   * "Not Playing"               - dead end: it clears pending_art_url too,
//                                   so even the art task could not retry. This
//                                   is the pause-then-play case John reported.
//   * "no art URL for this track" - dead end
//   * "no art available"          - partial; the art task could still retry
//
// Call this wherever the art is abandoned. It is cheap and idempotent.
static inline void artForgetWhatWeHave() {
    last_seen_album_art = "";
    last_seen_station   = "";
}

static void updateAlbumArtRequest(SonosDevice* d) {
    static String last_track_uri = "";
    static String last_source_prefix = "";
    static bool had_track = false;

    // CR-1 follow-up: currentURI / currentTrack / albumArtURL / radioStationArtURL are
    // Strings the polling task rewrites under deviceMutex (updateTrackInfo/updateMediaInfo).
    // Snapshot them into locals once under the lock, then use the locals throughout —
    // lock-free reads risked a torn/dangling pointer. No LVGL call is made under the lock.
    String s_uri, s_track, s_albumArtURL, s_stationURL;
    if (xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(30))) {
        s_uri         = d->currentURI;
        s_track       = d->currentTrack;
        s_albumArtURL = d->albumArtURL;
        s_stationURL  = d->radioStationArtURL;
        xSemaphoreGive(sonos.getDeviceMutex());
    } else {
        return;  // polling is mid-write; skip this UI tick (retries in ~200ms)
    }

    // Extract source prefix to detect actual source changes (not just track changes)
    String current_source_prefix = "";
    if (s_uri.startsWith("x-sonos-vli:")) {
        current_source_prefix = "x-sonos-vli";  // Spotify, Apple Music, etc
    } else if (s_uri.startsWith("hls-radio://")) {
        current_source_prefix = "hls-radio";  // Radio
    } else if (s_uri.startsWith("x-sonos-http:")) {
        current_source_prefix = "x-sonos-http";  // Radio
    } else if (s_uri.startsWith("x-rincon-mp3radio:")) {
        current_source_prefix = "x-rincon-mp3radio";  // Radio
    } else {
        // Extract first part before colon for unknown sources
        int colonPos = s_uri.indexOf(':');
        if (colonPos > 0) {
            current_source_prefix = s_uri.substring(0, colonPos);
        }
    }

    // Detect ACTUAL source changes (Spotify→Radio, not Spotify track1→track2)
    bool actual_source_change = (current_source_prefix != last_source_prefix && current_source_prefix.length() > 0);

    // Detect any URI change (track or source)
    bool uri_changed = (s_uri != last_track_uri);

    if (uri_changed) {
        // Always update last_track_uri (even when empty) to prevent repeated firing
        // when Sonos reports empty URI in stopped state
        last_track_uri = s_uri;

        if (s_uri.length() > 0) {
            if (actual_source_change) {
                Serial.printf("[ART] SOURCE CHANGE: %s -> %s\n", last_source_prefix.c_str(), current_source_prefix.c_str());
                last_source_prefix = current_source_prefix;
            } else {
                Serial.printf("[ART] Track changed (same source: %s)\n", current_source_prefix.c_str());
            }
            // CRITICAL: Abort any in-progress album art download immediately
            // Applies to ALL track changes (not just source changes) so the art task
            // doesn't wait for a 10-second HTTP timeout before processing the new track
            art_abort_download = true;
            // CRITICAL: Must hold art_mutex when writing last_art_url/pending_art_url -
            // the art task reads both under mutex, and String assignment is not atomic.
            if (xSemaphoreTake(art_mutex, pdMS_TO_TICKS(50))) {
                last_art_url    = "";  // Force art refresh on any URI change
                pending_art_url = "";  // Prevent art task downloading old song's art during
                                       // the window between URI detection and requestAlbumArt()
                                       // call ~100 lines below. Without this, art task wakes,
                                       // sees pending=old_url != last_art_url="" and starts
                                       // downloading wrong art, wasting SDIO traffic and setting
                                       // last_art_download_end_ms (adding 1s cooldown for new art).
                art_ready = false;  // Discard any just-completed download — prevents old art
                                    // flashing for the new track if displayCompletedArt() fires
                                    // before the new art task iteration starts.
                xSemaphoreGive(art_mutex);
            }
            // The LRU cache is NOT cleared here any more. It used to be, against
            // the OLD track's cover reappearing for the new one - but a cache hit
            // needs this track's own URL or, for the album match, a key the art
            // task only builds while the speaker still reports this exact cover
            // URL (see the album key in albumArtTask). Clearing it on every
            // change meant the #157 one-download-per-album cache never hit.
            // Show placeholder immediately (main thread = LVGL-safe)
            if (img_album)       lv_obj_set_hidden(img_album, true);
            if (art_placeholder) lv_obj_set_hidden(art_placeholder, false);
        }
    }

    // Show placeholder when device transitions to "Not Playing" (no active track)
    // Without this, the last track's art stays frozen when playback stops
    bool has_track = (s_track.length() > 0);
    if (had_track && !has_track) {
        Serial.println("[ART] Not playing - clearing art display");
        art_abort_download = true;  // Stop any in-progress download immediately
        clearAlbumArtCache();
        if (img_album) lv_obj_set_hidden(img_album, true);
        if (art_placeholder) lv_obj_set_hidden(art_placeholder, false);
        if (xSemaphoreTake(art_mutex, pdMS_TO_TICKS(50))) {
            last_art_url = "";
            pending_art_url = "";  // Prevent art task re-fetching the old URL
            art_ready = false;     // Discard any just-completed download (prevents art flash)
            xSemaphoreGive(art_mutex);
        }
        // This is the pause-then-play case from #190, and it was the worst of
        // the four: clearing pending_art_url above stops the art task retrying,
        // so the memo was the only remaining way back and it was left set.
        // Pausing a radio station empties the track, which lands here; pressing
        // play restores the SAME station, so every URL matches the memo,
        // artChanged is false, and the note stays up for good.
        artForgetWhatWeHave();
    }
    had_track = has_track;

    // Request album art if a URL is present and it, or the track, changed.
    //
    // Never compare against pending_art_url: the art task rewrites it to HTTP
    // internally, so an HTTPS-vs-HTTP comparison always reads as "changed" and
    // calls requestAlbumArt() every frame. That was the first version of this bug.
    // Track what the DEVICE REPORTED, not what we chose to fetch.
    //
    // This used to keep one `last_requested_art_url` and assign the CHOSEN url to
    // it, while testing `artChanged` against the REPORTED one. Any path that fetches
    // something other than what was reported therefore left the two permanently
    // unequal, so artChanged was true on every frame — forever. Two such paths:
    //
    //   * radio, where a generic getaa icon is swapped for the station logo below;
    //   * Apple Music, where 1400x1400 is rewritten to 400x400.
    //
    // updateUI() runs every 200ms and the poll posts an event every 300ms, so this
    // re-requested art ~5x/s for as long as that station or album played. The worst
    // consequence is not the wasted fetch: requestAlbumArt() calls screenWake(),
    // which stamps last_touch_time — so **auto-dim could never fire** (and, before
    // v2.6.1, when it called resetScreenTimeout(), neither could the clock),
    // including all night on a bedside panel. It also pinned last_track_change_ms and put ~10 log lines/s into the CDC.
    //
    // Comparing reported-against-reported also makes the original HTTPS-vs-HTTP
    // note below unnecessary rather than merely satisfied: both sides now come from
    // the same field, so they cannot differ by scheme.
    bool hasArt = !d->isLineIn && !d->isTvAudio &&
                  ((s_albumArtURL.length() > 0) || (d->isRadioStation && s_stationURL.length() > 0));
    bool artChanged = uri_changed ||
                      (s_albumArtURL.length() > 0 && s_albumArtURL != last_seen_album_art) ||
                      (d->isRadioStation && s_stationURL.length() > 0 &&
                       s_stationURL != last_seen_station);

    if (!hasArt && uri_changed) {
        // Track changed but has NO art URL — clear old art and show placeholder immediately
        // (Without this, the old track's art stays on screen forever)
        Serial.println("[ART] No art URL for this track - showing placeholder");
        // Was hiding the art and showing the placeholder but leaving the
        // blurred backdrop up, so the previous album stayed on screen
        // behind it (#49).
        showNoArtwork();
        if (xSemaphoreTake(art_mutex, pdMS_TO_TICKS(50))) {
            last_art_url = "";
            pending_art_url = "";  // Prevent art task re-fetching the old URL
            art_ready = false;     // Discard any just-completed download (prevents art flash)
            xSemaphoreGive(art_mutex);
        }
        // Forget what we last fetched, or this placeholder becomes permanent.
        //
        // Reported by John on #190 after v2.2.5 fixed the first-play case:
        // pause a radio station and press play again and only the note shows,
        // while Settings still has the thumbnail.
        //
        // Pause/resume makes Sonos report the URI as empty and then back again,
        // so uri_changed fires while the art metadata is still a poll behind.
        // hasArt is false for that one frame and we land here. A frame later the
        // metadata arrives - but it is the SAME station, so s_albumArtURL and
        // s_stationURL both equal what these already hold, uri_changed has gone
        // false, and artChanged is therefore false. Nothing re-requests the art
        // and the placeholder stays up for the rest of the session.
        //
        // Clearing them restores the invariant: we have just thrown the art
        // away, so we must stop claiming we already have it. The next frame
        // then sees a real change and re-requests. The reconciliation added in
        // v2.2.5 cannot cover this path because it deliberately keys on
        // last_art_url, which the block above has just cleared - correctly, as
        // the art we hold may genuinely belong to a different track.
        artForgetWhatWeHave();
    } else if (hasArt && artChanged) {
        String artURL = "";

        // Determine which art to use
        if (s_albumArtURL.length() > 0) {
            artURL = s_albumArtURL;
        }

        // RADIO STATION LOGO FALLBACK:
        // If playing radio and no song art available, use station logo instead
        if (d->isRadioStation) {
            bool hasSongArt = (artURL.length() > 0);
            bool hasStationLogo = (s_stationURL.length() > 0);
            Serial.printf("[ART] Radio check - hasSongArt=%d, hasStationLogo=%d, artURL='%s', stationURL='%s'\n",
                         hasSongArt, hasStationLogo, artURL.c_str(), s_stationURL.c_str());

            // If no song art but have station logo, use the logo
            if (!hasSongArt && hasStationLogo) {
                artURL = s_stationURL;
                Serial.println("[ART] Radio: Using station logo (no song art)");
            }
            // If song art is just a generic Sonos radio icon, prefer the actual station logo
            else if (hasSongArt && hasStationLogo && artURL.indexOf("/getaa?") > 0) {
                // Check if it's pointing to the radio URI (generic icon)
                if (artURL.indexOf("x-sonosapi-stream") > 0 ||
                    artURL.indexOf("x-rincon-mp3radio") > 0 ||
                    artURL.indexOf("x-sonosapi-radio") > 0 ||
                    artURL.indexOf("x-sonosapi-hls") > 0) {
                    artURL = s_stationURL;
                    Serial.println("[ART] Radio: Using station logo (replacing generic icon)");
                }
            }
        }

        if (artURL.length() > 0) {
            // Note: Using ESP32-P4 hardware JPEG decoder - can handle full 640x640 Spotify images!

            // Apple Music: reduce image size to avoid "too large" errors (1400x1400 can be 500KB+)
            if (artURL.indexOf("mzstatic.com") > 0) {
                if (artURL.indexOf("/1400x1400bb.jpg") > 0) {
                    artURL.replace("/1400x1400bb.jpg", "/400x400bb.jpg");
                    Serial.println("[ART] Apple Music - reduced to 400x400");
                } else if (artURL.indexOf("/1080x1080cc.jpg") > 0) {
                    artURL.replace("/1080x1080cc.jpg", "/400x400cc.jpg");
                    Serial.println("[ART] Apple Music - reduced to 400x400");
                }
            }

            requestAlbumArt(artURL);
            // Record the REPORTED values, not artURL — artURL may be the station
            // logo or a resized Apple Music link, and storing that is what made
            // this fire every frame. See the note at the artChanged test above.
            last_seen_album_art = s_albumArtURL;
            last_seen_station   = s_stationURL;
        } else {
            // No art available - clear display
            Serial.println("[ART] No art URL - clearing display");
            if (img_album) lv_obj_set_hidden(img_album, true);
            if (art_placeholder) lv_obj_set_hidden(art_placeholder, false);
            // CRITICAL: Must hold art_mutex when writing last_art_url (not atomic)
            if (xSemaphoreTake(art_mutex, pdMS_TO_TICKS(50))) {
                last_art_url = "";  // Clear to allow next art request
                xSemaphoreGive(art_mutex);
            }
            // We got here with artChanged true but nothing to fetch, so the memo
            // below was never updated and still describes the art we just threw
            // away. Leaving it would block the re-request once a URL does
            // appear. Milder than the other three - pending_art_url survives, so
            // the art task could still retry - but the invariant is the same.
            artForgetWhatWeHave();
        }
    }
}

// ============================================================================
// Playback position → the bar, the clocks and the lyrics
// ============================================================================
// Everything read here is a single 32-bit scalar, so it is read without
// deviceMutex like the rest of updateUI()'s scalars. The Strings are not
// touched — that is why the radio clock stays behind in updateUI(), where the
// snapshot under the lock lives.
static void refreshPlaybackPosition(SonosDevice* d) {
    if (!d || !slider_progress || !lbl_time || !lbl_time_remaining) return;

    const uint32_t now = millis();
    s_pos.tick(d->relTimeSeconds, d->durationSeconds, d->isPlaying, d->posReadMs, now);

    const int32_t pos_ms = s_pos.positionMs(now);
    if (pos_ms < 0) return;   // nothing read yet — leave the widgets as they are

    if (d->durationSeconds > 0) {
        const int el = pos_ms / 1000;
        char buf[16];

        // Both clocks carry whole seconds, so nine of every ten writes would be
        // the same text — and LVGL reallocates and invalidates on set_text
        // whatever the content. Compared against what the label already holds
        // rather than against a remembered value: reading the widget back means
        // a rebuilt player (a theme switch) repaints on the very next tick,
        // where a cache would have left both clocks blank until the second
        // turned.
        //
        // Hours only when there are hours: "1:02:15", else "2:15". The old code
        // got that by trimming a leading "0:" off the speaker's own string.
        if (el >= 3600) snprintf(buf, sizeof(buf), "%d:%02d:%02d", el / 3600, (el / 60) % 60, el % 60);
        else            snprintf(buf, sizeof(buf), "%d:%02d", el / 60, el % 60);
        if (strcmp(lv_label_get_text(lbl_time), buf) != 0) lv_label_set_text(lbl_time, buf);

        // Remaining as a negative countdown: -M:SS (Apple Music / Spotify style)
        int rem = d->durationSeconds - el;
        if (rem < 0) rem = 0;
        snprintf(buf, sizeof(buf), "-%d:%02d", rem / 60, rem % 60);
        if (strcmp(lv_label_get_text(lbl_time_remaining), buf) != 0)
            lv_label_set_text(lbl_time_remaining, buf);

        if (!dragging_prog) {
            const int32_t v = (int32_t)(((int64_t)pos_ms * PROGRESS_SLIDER_MAX)
                                        / ((int64_t)d->durationSeconds * 1000));
            lv_slider_set_value(slider_progress, v, LV_ANIM_OFF);
        }
    }

    // Lyrics run off the same clock, in milliseconds, so a line lands on its
    // beat instead of up to a second late.
    updateLyricsDisplay(pos_ms);
}

// Keeps the bar moving between Sonos events. processUpdates() only calls
// updateUI() when the speaker has said something, and at most every 200ms;
// polling itself goes quiet for seconds at a time while album art downloads.
// Neither is a reason for the music to appear to stop.
static void playbackPositionTickCb(lv_timer_t*) {
    if (lv_screen_active() != scr_main) return;   // player not on screen
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d || !d->connected) return;
    refreshPlaybackPosition(d);
}

void playbackPositionInit(void) {
    static lv_timer_t* t = nullptr;
    if (!t) t = lv_timer_create(playbackPositionTickCb, PROGRESS_TICK_MS, nullptr);
}

// ============================================================================
// UI Update Function
// ============================================================================
void updateUI() {
    SonosDevice* d = sonos.getCurrentDevice();
    if (!d) return;

    if (!updateConnectionState(d)) return;

    // Device is connected - update UI normally

    // CR-1: snapshot the racy String fields under deviceMutex once, then read the locals
    // below. The polling task reassigns these Strings under the same mutex; reading them
    // lock-free risked a torn/dangling pointer → crash. Scalars (ints/bools) are atomic
    // single-word reads and stay direct. No LVGL call is made while holding the lock.
    String s_track, s_title, s_artist, s_album, s_room, s_relTime, s_repeat;
    if (xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(30))) {
        s_track   = d->currentTrack;
        s_title   = d->displayTrack;   // what the label shows; s_track keys lyrics and change logic
        s_artist  = d->currentArtist;
        s_album   = d->currentAlbum;
        s_room    = d->roomName;
        s_relTime = d->relTime;
        s_repeat  = d->repeatMode;
        xSemaphoreGive(sonos.getDeviceMutex());
    } else {
        return;  // polling is mid-write; skip this UI tick (retries in ~200ms)
    }

    // Title
    if (s_title != ui_title) {
        lv_label_set_text(lbl_title, s_title.length() > 0 ? s_title.c_str() : tr("Not Playing"));
        ui_title = s_title;
    }

    // Artist
    if (s_artist != ui_artist) {
        lv_label_set_text(lbl_artist, s_artist.c_str());
        ui_artist = s_artist;
    }

    // Fetch synced lyrics when track changes
    // lyrics_last_track is a global (ui_globals.cpp) so clock exit can reset it to ""
    // forcing a re-fetch for the current track when returning from the clock screen.
    String lyrics_key = s_artist + "|" + s_track;
    if (lyrics_key != lyrics_last_track && s_track.length() > 0) {
        last_track_change_ms = millis();
        // New track: the old anchor describes music that is no longer playing.
        // Polling is suppressed for a second after a track change, so without
        // this the bar would keep climbing through the gap on the previous
        // track's position.
        playbackPositionReset();
        if (lyrics_enabled && !d->isRadioStation && !d->isLineIn && !d->isTvAudio) {
            // Abort any running task FIRST. requestLyrics() checks artist.length()==0
            // at line 1 and returns false without ever touching lyrics_abort_requested —
            // so for podcasts/audiobooks the old task keeps running, finishes, writes
            // stale lyrics into the buffer, and main thread displays them even after
            // clearLyrics(). Setting the flag here stops the old task before clear.
            lyrics_abort_requested = true;
            clearLyrics();
            // requestLyrics() returns false if the previous task is still running
            // (e.g. blocked inside http.GET() with up to 10s timeout). In that case
            // we do NOT update lyrics_last_track — the condition fires again next
            // frame until the old task exits and requestLyrics() can safely spawn.
            // This prevents TCB/stack reuse while the old task is alive, which would
            // permanently leak ~32KB of TLS DMA buffers per rapid track change.
            if (requestLyrics(s_artist, s_track, d->durationSeconds)) {
                lyrics_last_track = lyrics_key;
            } else if (!lyrics_fetching) {
                // Task not running and spawn failed (e.g. empty artist for podcast/audiobook,
                // buffer not initialised). Accept "no lyrics" to avoid a per-frame retry loop.
                lyrics_last_track = lyrics_key;
            }
        } else {
            lyrics_last_track = lyrics_key;
            clearLyrics();
        }
    }

    // Album name (below album art)
    static String ui_album_name = "";
    if (s_album != ui_album_name || ui_force_refresh) {
        lv_label_set_text(lbl_album, s_album.c_str());
        ui_album_name = s_album;
    }

    // Device name in header
    static String ui_device_name = "";
    if (s_room != ui_device_name || ui_force_refresh) {
        // Just the room. "Now Playing - " was 14 characters of prefix on the
        // now-playing screen, which pushed the only useful part of the string
        // ("Living Room") out of the box and into an ellipsis. Dropping it means
        // almost every room name now fits outright — which matters beyond
        // tidiness, because a label that fits does not run a scroll animation,
        // and animations on this screen cost frames.
        lv_label_set_text(lbl_device_name, s_room.c_str());
        ui_device_name = s_room;
    }

    // Consume the force-refresh request now that every cached block above has
    // had a chance to re-push its value into the (possibly rebuilt) widgets.
    ui_force_refresh = false;

    // Time display. A stream has no duration and no meaningful position, so the
    // speaker's own RelTime string is all there is; for a track both labels and
    // the bar are driven from the interpolated estimate instead, in
    // refreshPlaybackPosition() below.
    if (d->durationSeconds <= 0) {
        String t = s_relTime;
        if (t.startsWith("0:")) t = t.substring(2);
        lv_label_set_text(lbl_time, t.c_str());
    }

    // Progress bar, time labels and lyric timing. Called here so a poll shows
    // up immediately, and on its own timer so it keeps moving between polls.
    refreshPlaybackPosition(d);
    updateLyricsStatus();  // Update status indicator from main thread

    // Play/Pause button
    if (d->isPlaying != ui_playing) {
        lv_obj_t* lbl = lv_obj_get_child(btn_play, 0);
        lv_label_set_text(lbl, d->isPlaying ? MDI_PAUSE : MDI_PLAY);
        // The font MUST be set here, because the text above is an MDI codepoint.
        //
        // This line was removed once on the theory that "the font is the builder's
        // business" — which is true for the repeat button, whose text stays in the
        // theme's own icon set. It is NOT true here. Amber's builder puts
        // AMB_IC_PAUSE (U+E00A) in font_icon_40, but this function overwrites the
        // text with MDI_PAUSE (U+F03E4), a codepoint that font does not contain.
        // It then resolves through the fallback chain to lv_font_mdi_40.
        //
        // LVGL positions a glyph using the LABEL's font metrics but the FALLBACK's
        // glyph box. font_icon_40 wraps lv_font_amber_40: line_height 42, base_line
        // 2, so the baseline lands 40px down. The MDI glyph was drawn for
        // line_height 36, baseline 34. Six pixels of drop — the play icon visibly
        // sits low in its circle. Setting the font makes the metrics match the
        // glyph again.
        //
        // The real fix is for the theme to expose its own play/pause codepoints so
        // this function never writes a foreign one. Until then, this line stays.
        lv_obj_set_style_text_font(lbl, &lv_font_mdi_40, 0);
        lv_obj_center(lbl);  // MDI icons are optically centered — no offset needed

        ui_playing = d->isPlaying;
    }

    // Volume slider update
    if (!dragging_vol && d->volume != ui_vol && slider_vol) {
        lv_slider_set_value(slider_vol, d->volume, LV_ANIM_ON);
        // LVGL does not raise VALUE_CHANGED for a programmatic set, and the
        // Amber player hangs its volume readout off exactly that event. Raising
        // it here keeps the number in step when the volume moves from the app or
        // another controller. ev_vol_slider ignores VALUE_CHANGED (it only acts
        // on PRESSING/RELEASED), so no command is issued.
        lv_obj_send_event(slider_vol, LV_EVENT_VALUE_CHANGED, NULL);
        ui_vol = d->volume;
    }

    // Mute button
    if (d->isMuted != ui_muted && btn_mute) {
        lv_obj_t* lbl = lv_obj_get_child(btn_mute, 0);
        lv_label_set_text(lbl, d->isMuted ? MDI_VOLUME_OFF : MDI_VOLUME_HIGH);
        ui_muted = d->isMuted;
    }

    // Shuffle
    if (d->shuffleMode != ui_shuffle) {
        lv_obj_t* lbl = lv_obj_get_child(btn_shuffle, 0);
        // Theme accessors, same as the repeat button below. Hardcoding COL_* here
        // handed Amber the original palette's gold (#D4A84B) instead of its own
        // (#E0B252) - close enough to look like a rendering artefact rather than
        // the wrong colour, which is exactly why it survived review.
        lv_obj_set_style_text_color(lbl, d->shuffleMode ? themeAccentColor()
                                                        : themeMutedColor(), 0);
        ui_shuffle = d->shuffleMode;
    }

    // Next track info - find next track in queue
    // SKIP FOR RADIO MODE - radio stations don't have a queue/next track
    updateNextTrackUI(d);

    // Repeat
    if (s_repeat != ui_repeat) {
        lv_obj_t* lbl = lv_obj_get_child(btn_repeat, 0);
        // The FONT is the builder's business, not this function's. Hardcoding
        // lv_font_mdi_32 here stamped Classic's face onto whichever theme was
        // active — Amber's 32px icon face on the 4", and on the 7" it pinned the
        // repeat glyph at 32 while every neighbour scaled to 40. The glyph itself
        // is safe to write: font_icon_* chains through MDI, so MDI_REPEAT_ONCE
        // resolves whichever theme built the button.
        //
        // Colour goes through the theme accessors, added for exactly this, so
        // Amber keeps its warm gold instead of being handed COL_ACCENT.
        const bool on = (s_repeat == "ONE" || s_repeat == "ALL");
        lv_label_set_text(lbl, s_repeat == "ONE" ? MDI_REPEAT_ONCE : MDI_REPEAT);
        lv_obj_set_style_text_color(lbl, on ? themeAccentColor() : themeMutedColor(), 0);
        ui_repeat = s_repeat;
    }

    // Album art - only request if URL changed to prevent download loops
    // NOTE: last_art_url is GLOBAL (extern in ui_common.h), don't shadow it!
    updateAlbumArtRequest(d);
    displayCompletedArt();

    // Line-in and TV audio modes take priority over radio mode — checked first.
    // setLineInMode/setTvAudioMode(false) restores UI when transitioning back to music/radio.
    if (d->isLineIn) {
        setTvAudioMode(false);
        updateLineInUI(s_track);
        return;
    }
    if (d->isTvAudio) {
        setLineInMode(false);
        updateTvAudioUI();
        return;
    }
    setLineInMode(false);
    setTvAudioMode(false);

    // Radio mode UI adaptation - must be at the END of updateUI()
    updateRadioModeUI();
}

void processUpdates() {
    static uint32_t lastUpdate = 0;
    UIUpdate_t upd;
    bool need = false;
    bool queue_updated = false;
    bool groups_updated = false;
    while (xQueueReceive(sonos.getUIUpdateQueue(), &upd, 0)) {
        need = true;
        if (upd.type == UPDATE_QUEUE)  queue_updated = true;
        if (upd.type == UPDATE_GROUPS) groups_updated = true;
    }
    if (need && (millis() - lastUpdate > 200)) { updateUI(); lastUpdate = millis(); }
    else displayCompletedArt();  // Run even without Sonos events (e.g. art ready while polling suppressed)
    // Auto-refresh queue list if the queue screen is visible when new data arrives
    if (queue_updated) amberRefreshQueue();   // no-op unless Amber's drawer is open
    // Latched from the drained events, not keyed on whether updateUI() ran: an
    // event inside the 200 ms window must still reach an open drawer.
    uint32_t aura_what = (queue_updated ? AURA_UPD_QUEUE : 0) | (groups_updated ? AURA_UPD_GROUPS : 0);
    if (aura_what) auraDrawersNotify(aura_what);
    // updateUI() returns early on several paths (line-in, TV, no device), so the
    // Aura player is synced here, after it. Not on every pass: a sync copies the
    // device Strings under deviceMutex, and this loop runs every few ms. 100 ms
    // is well under a frame of perceived lag; the player's 1 s tick covers gaps.
    {
        static uint32_t last_sync_ms = 0;
        if (millis() - last_sync_ms >= 100) {
            last_sync_ms = millis();
            auraPlayerSync();
        }
    }
}
