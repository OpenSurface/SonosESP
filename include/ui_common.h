#ifndef UI_COMMON_H
#define UI_COMMON_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <Update.h>
#include <ArduinoJson.h>
#include "lvgl.h"
#include "ui_icons.h"
#include "display_driver.h"
#include "touch_driver.h"
#include "sonos_controller.h"
#include "esp_heap_caps.h"
#include "ui_scale.h"   // SX()/SY()/SMIN() resolution-relative scaling

// Default WiFi credentials (empty = force WiFi setup via UI)
#define DEFAULT_WIFI_SSID ""
#define DEFAULT_WIFI_PASSWORD ""

// Firmware version
#define FIRMWARE_VERSION "2.7.2"
#define GITHUB_REPO "OpenSurface/SonosESP"

// Album art configuration
//
// ART_SIZE is the DESIGN-space square, like every other number wrapped in
// SX/SY/SMIN. ART_PX is what the art is actually decoded at, which must equal
// the on-screen box or LVGL ends up transforming the image to fit.
//
// That distinction is the whole of issue #89's rounded-corner complaint. The
// 7" drew a 420px bitmap scaled up into a 525px widget, and lv_image builds its
// clip mask from the SOURCE dimensions:
//
//     lv_area_set(&draw_dsc.image_area, x1, y1, x1 + img->w - 1, y1 + img->h - 1);
//     draw_dsc.clip_radius = lv_obj_get_style_radius(obj, LV_PART_MAIN);
//
// so the rounded mask covered only the top-left 420x420 of a 525x525 draw and
// the real corners were never masked — square on the 7", correct on the 4"
// where the scale is exactly 1:1 and nothing transforms. Decoding at ART_PX
// removes the transform entirely, which fixes the corners and also stops the
// 7" showing an upscaled, soft image.
//
// On the 4" SMIN(420) == 420, so ART_PX == ART_SIZE and nothing changes at all.
#define ART_SIZE 420
#define ART_PX   SMIN(ART_SIZE)
// 512KB. Was 280KB "to allow Spotify 640x640", but a Sonos Five serving
// x-sonosapi-hls-static art at maxWidth=600 returns 292KB - over the old cap, so
// that cover could never load and fell back to the placeholder. Streaming
// services have simply outgrown the number.
//
// It is one PSRAM allocation and the panel idles with ~25MB of PSRAM free, so
// the extra 232KB is not a meaningful cost. Kept finite because the buffer is
// filled from a chunked stream with no declared length: without a ceiling a
// misbehaving server could stream until the heap gives out.
#define MAX_ART_SIZE 512000          // 512KB max - streaming-service art runs ~300KB
#define ART_CHUNK_SIZE 4096          // 4KB chunks for HTTP downloads

// Network configuration
#define NETWORK_MUTEX_TIMEOUT_MS 5000    // Timeout for acquiring network mutex (SOAP)
#define NETWORK_MUTEX_TIMEOUT_ART_MS 10000 // Longer timeout for album art downloads


// ============================================================================
// Color Theme - extern declarations
// ============================================================================
// Surfaces — COL_SCREEN is the page itself; COL_BG is a panel/list sitting on
// it. They are NOT interchangeable and were never meant to be the same value.
extern lv_color_t COL_SCREEN;        // screen background
extern lv_color_t COL_BG;            // panel / list background
extern lv_color_t COL_CARD;          // raised card
extern lv_color_t COL_CARD2;         // card in a highlighted / current row
extern lv_color_t COL_MENU;          // open dropdown list

// Controls
extern lv_color_t COL_BTN;
extern lv_color_t COL_SELECTED;      // selection highlight, and the slider/bar groove

// Text
extern lv_color_t COL_TEXT;          // primary
extern lv_color_t COL_TEXT2;         // secondary
extern lv_color_t COL_TEXT3;         // tertiary / hint
extern lv_color_t COL_TEXT_FAINT;    // faint status text laid over artwork

// Semantic — these carry meaning, so they are not interchangeable with the
// accent even when they happen to look similar.
extern lv_color_t COL_ACCENT;
extern lv_color_t COL_ERROR;         // failure / offline
extern lv_color_t COL_OK;            // success / online
extern lv_color_t COL_WARN;          // caution
extern lv_color_t COL_HEART;         // favourite — a role, not a generic red
// Semantic SURFACE colours. COL_ERROR/COL_OK are foreground tints (light salmon,
// light green) and are unreadable as button backgrounds, so destructive and
// affirmative buttons need their own dark surfaces. These carry the exact values
// that were previously inline literals, so nothing changes visually.
extern lv_color_t COL_ERROR_SURFACE;        // destructive button bg (Remove)
extern lv_color_t COL_OK_SURFACE;           // affirmative button bg (Add)
extern lv_color_t COL_OK_SURFACE_PRESSED;   // ...its pressed state
extern lv_color_t COL_OK_STRONG;            // prominent confirm CTA (boot panel wizard)

// ============================================================================
// Global Objects - extern declarations
// ============================================================================
extern SonosController sonos;
extern Preferences wifiPrefs;

// Display brightness settings
extern int brightness_level;
extern int brightness_dimmed;
extern int autodim_timeout;
// Night (issue #172): see nightNow() in ui_handlers.cpp. Times are minutes past
// midnight, so the window can cross midnight.
extern bool night_enabled;
extern int  night_from_min;
extern int  night_to_min;
extern int  night_level;        // where the screen rests at night; 0 = off
extern int  night_touch_level;  // what a touch at night wakes it to
// millis() of the last wake-from-dim during night hours. The clock screen reads
// it so the touch that lit the screen does not also dismiss the clock.
extern volatile uint32_t night_wake_ms;

// True when night hours are on AND the clock has a real time AND now is inside
// the window. Before NTP syncs there is no clock to judge by, so it is false.
bool nightNow();
extern int panel_variant;   // PANEL_VARIANT_* — which 7" LCD panel is fitted
extern bool lyrics_enabled;
// Amber player theme only: swap the Next-up / lyrics shelf for a clock (#199).
extern bool amber_shelf_clock;
// Anonymous install counter (see analytics.h for the full payload). Persisted
// to NVS; ANALYTICS_ENABLED is only the factory default.
extern bool analytics_enabled;
extern bool blur_bg_enabled;
extern String pending_wifi_ssid;        // issue #85: creds awaiting persistence
extern String pending_wifi_pass;
extern volatile bool wifi_creds_need_save;
// Written by touchSamplerTask (core 0), read/written by checkAutoDim() on
// mainAppTask (core 1). volatile so core 1 cannot hold a stale cached value and
// re-dim the screen under the user's finger immediately after a wake.
extern volatile uint32_t last_touch_time;
extern volatile bool screen_dimmed;

// Screen objects
extern lv_obj_t *scr_main, *scr_ota, *scr_clock;

// Main screen UI elements
extern lv_obj_t *img_album, *lbl_title, *lbl_artist, *lbl_album, *lbl_time, *lbl_time_remaining;
extern lv_obj_t *lbl_lyrics_status;  // Lyrics status indicator (top of album art)
// The "LRC" chip in the player header. An INDICATOR, not a control: it lights
// when the current track actually has synced lyrics. Turning lyrics on and off
// belongs in Settings > Appearance and having two places to do it invites them to
// disagree. NULL for a theme that has no such chip.
extern lv_obj_t *btn_lyrics;
extern lv_obj_t *btn_play, *btn_prev, *btn_next, *btn_mute, *btn_shuffle, *btn_repeat, *btn_queue;
extern lv_obj_t *slider_progress, *slider_vol;
extern lv_obj_t *panel_right, *panel_art;
extern lv_obj_t *img_next_album, *lbl_next_title, *lbl_next_artist, *lbl_next_header;
extern lv_obj_t *lbl_device_name;

// Artwork placeholder
extern lv_obj_t *art_placeholder;

// Album art — rendering state
extern lv_img_dsc_t art_dsc;
extern uint16_t *art_buffer;
extern uint16_t *art_temp_buffer;
extern String last_art_url, pending_art_url;
extern String art_buffer_url;   // URL whose pixels art_buffer holds; under art_mutex (ui_globals.cpp)
extern String lyrics_last_track;
extern volatile bool art_ready;
extern volatile bool art_show_placeholder;
extern SemaphoreHandle_t art_mutex;
extern volatile uint32_t dominant_color;   // art task writes, UI reads — aligned 32-bit, atomic on RISC-V
extern volatile bool color_ready;

// Blur background — blurred art scaled to full screen (replaces ambient color animation)
extern lv_img_dsc_t blur_bg_dsc;
extern uint16_t*    blur_bg_buf;
extern volatile bool blur_bg_ready;
extern volatile bool blur_bg_valid;   // blur_bg_buf matches the current artwork
extern lv_obj_t*    img_blur_bg;
extern lv_obj_t*    lbl_linein_icon;
extern lv_obj_t*    lbl_linein_subtitle;
extern lv_obj_t*    lbl_tv_icon;
extern lv_obj_t*    lbl_tv_subtitle;

// SDIO crash defence — network timing globals
extern SemaphoreHandle_t network_mutex;
extern volatile unsigned long last_network_end_ms;
extern volatile unsigned long last_https_end_ms;
extern volatile unsigned long last_queue_fetch_time;
extern volatile bool          art_download_in_progress;
// The clock photo's own suppression flag. Separate from art_download_in_progress
// because the two tasks overlap at screensaver exit and were clobbering each
// other's flag; the art task's protocol is deliberately unbalanced (abort paths
// leave it set) so a shared flag or a refcount cannot express both.
extern volatile bool          clock_photo_in_progress;
extern volatile bool          art_dma_recovery_requested;  // Set by art task; mainAppTask handles WiFi stop+reconnect/restart
extern volatile unsigned long last_art_download_end_ms;
extern volatile unsigned long last_track_change_ms;
extern volatile unsigned long last_transient_500_ms;

// On-demand queue window fetch
extern volatile bool queue_fetch_requested;
extern volatile int  queue_fetch_start_index;

// UI state
extern String ui_title, ui_artist, ui_repeat;
extern int ui_vol;
extern bool ui_playing, ui_shuffle, ui_muted;
extern bool dragging_vol, dragging_prog;

// Set to force updateUI() to re-push every value to the widgets on its next pass,
// bypassing the "only write when changed" caches. Needed after the player screen
// is rebuilt (theme switch): the new widgets start blank while the caches still
// hold the playing track, so nothing would be redrawn until the song changed.
// Covers the caches that live as function-local statics and can't be reset directly.
extern volatile bool ui_force_refresh;

// WiFi state
extern String selectedSSID;
extern String wifiNetworks[20];
extern int wifiNetworkCount;

// OTA update state
extern lv_obj_t *lbl_ota_status;
extern lv_obj_t *lbl_ota_progress;
extern lv_obj_t *lbl_current_version;
extern lv_obj_t *lbl_latest_version;
extern lv_obj_t *btn_check_update;
extern lv_obj_t *btn_install_update;
extern lv_obj_t *bar_ota_progress;
extern String latest_version;
extern String download_url;
extern String download_sha256;  // download_url's asset digest, 64 lowercase hex or ""
extern int ota_channel;  // 0=Stable, 1=Nightly
extern bool ota_auto_install;  // Settings > System > Install updates automatically (NVS_KEY_OTA_AUTO)
bool otaAutoNeedsTimeZone(void);  // Automatic time zone, none found yet: no automatic install until there is one
extern volatile bool ota_in_progress;  // Flag to skip non-essential tasks during OTA
extern SemaphoreHandle_t ota_progress_mutex;  // Protects OTA progress updates and state

// ============================================================================
// Function Declarations - Screen Creation
// ============================================================================
void createMainScreen();
void createClockScreen();

// ============================================================================
// Function Declarations - UI Refresh
// ============================================================================

// Starts the timer that advances the progress bar, the two time clocks and the
// lyric line between Sonos polls (include/position_estimate.h). Call once, after
// the player exists; it is idempotent and survives a theme rebuild, since it
// drives the widget globals rather than any one theme's widgets.
void playbackPositionInit(void);

// ============================================================================
// Function Declarations - Event Handlers
// ============================================================================
void ev_play(lv_event_t *e);
void ev_prev(lv_event_t *e);
void ev_next(lv_event_t *e);
// Swipe left on the album cover = next, right = previous (ui_cover_swipe.cpp).
// The swipe only skips while the theme's own skip button is shown and live, so
// it follows the buttons for radio, TV and line-in. `buttons` holds the
// addresses of the theme's VISIBLE prev / next buttons; nullptr means the
// btn_prev / btn_next globals. Call once per player screen, from its builder.
struct CoverSwipeButtons { lv_obj_t **prev; lv_obj_t **next; };
void coverSwipeAttach(lv_obj_t *scr, CoverSwipeButtons *buttons);
void ev_shuffle(lv_event_t *e);
void ev_repeat(lv_event_t *e);
void ev_progress(lv_event_t *e);
void ev_vol_slider(lv_event_t *e);
void ev_mute(lv_event_t *e);
void ev_devices(lv_event_t *e);
void ev_queue(lv_event_t *e);
void ev_settings(lv_event_t *e);
void ev_back_main(lv_event_t *e);
void ev_check_update(lv_event_t *e);
void ev_install_update(lv_event_t *e);
void otaConfirmBeforeUserRestart();   // main.cpp: keeps a new version that is restarted by hand

// ============================================================================
// Function Declarations - Utilities
// ============================================================================
void setBackgroundColor(uint32_t hex_color);
void runPanelWizard();   // 7": confirm-or-advance panel selection (no-op on 4")
void setBrightness(int level);
void resetScreenTimeout();
// resetScreenTimeout() without restarting the clock's After wait: a new track
// wakes the screen but is not someone using the panel.
void screenWake();
extern uint32_t clock_activity_ms;   // last resetScreenTimeout(), for the clock

// True while main.cpp's deferred task is loading the cached speaker (Wi-Fi came
// up after boot). It writes the device table without setting
// sonos.isDiscovering(), so a manual search must not start under it. Read-only.
bool sonosDeferredLoadBusy();

// ── Update notice (src/screens/ui_update_toast.cpp) ──────────────────────────
// Shows a tappable pill at the top of whatever is on screen. No-ops if this
// version was already announced, so a daily check that keeps finding the same
// release does not nag. Lives on lv_layer_top(), so it survives screen changes
// and theme rebuilds.
void updateToastShow(const char* version);
void updateToastHide(void);

// Set by the background update check; read by the toast scheduler.
extern volatile bool ota_update_available;

// One-shot: suppresses the Updates screen's on-load reset for the next load.
// Set by auraOpenUpdate() (the toast's way in), which arrives carrying a result
// the reset would immediately throw away. See aura_settings_system.cpp.
extern bool ota_skip_load_reset;

// Periodic "is there a newer release" check. Call once per mainAppTask
// iteration; a cheap no-op until its interval is due.
void otaBackgroundCheckTick();
// The opt-in automatic install (config.h, OTA_AUTO_*). Call once per
// mainAppTask iteration, after otaBackgroundCheckTick(): two bool tests while
// the setting is off. No network; it acts on what the last check found.
void otaAutoInstallTick();
// Once, in setup(), right after the initial setBrightness(): keeps a panel that
// an automatic install restarted at the dimmed level it was resting at. Does
// nothing on any other boot.
void otaQuietBootApply();
void checkAutoDim();
void requestAlbumArt(const String &url);
bool isAlbumArtPending();   // H-4: thread-safe `pending_art_url != last_art_url` (takes art_mutex)
void clearAlbumArtCache();  // Empty the cover cache (playback stopped); NOT on track change (#157)
void updateUI();
void processUpdates();
void triggerPendingOTA();  // Called from setup() if NVS_KEY_OTA_PENDING was saved before reboot — runs OTA at boot before background tasks start (full DMA headroom)
// (cleanupBrowseData removed — browse rows now free their ItemData via LV_EVENT_DELETE)

// HTML entity decoding helper (inline to avoid code duplication)
inline String decodeHTMLEntities(const String& str) {
    String result = str;
    result.replace("&lt;", "<");
    result.replace("&gt;", ">");
    result.replace("&quot;", "\"");
    result.replace("&#39;", "'");
    result.replace("&amp;", "&");  // Must be last to avoid double-decoding
    return result;
}

// Network tasks — FreeRTOS handles and shutdown signals
// Art and lyrics stacks live in PSRAM to free internal SRAM for SDIO/WiFi DMA buffers
extern TaskHandle_t albumArtTaskHandle;
extern StaticTask_t albumArtTaskTCB;
extern StackType_t* art_task_stack;
extern volatile bool art_shutdown_requested;

// Progress of the blocking search or check the user is waiting on, 0..100.
// The long jobs that run on the LVGL thread (discoverDevices, checkForUpdates)
// report through it at the points where they already flush the screen; the UI
// that started the job sets it for the length of the call and clears it after.
// nullptr (the default) costs one compare. LVGL thread only.
extern void (*ui_busy_progress)(int pct);
static inline void uiBusyProgress(int pct) {
    if (ui_busy_progress) ui_busy_progress(pct);
}
extern volatile bool art_abort_download;
void albumArtTask(void *param);
void createArtTask();   // PSRAM-stack wrapper — use instead of xTaskCreatePinnedToCore directly

extern TaskHandle_t lyricsTaskHandle;
extern StaticTask_t lyricsTaskTCB;
extern StackType_t* lyrics_task_stack;
extern volatile bool lyrics_shutdown_requested;

extern volatile bool sonos_tasks_shutdown_requested;

// Clock / screensaver
void checkClockTrigger();
void exitClockScreen();
void clockBgTask(void* param);

// Radio mode UI adaptation
void setRadioMode(bool enable);
// Clears the latched mode state after themeSet() rebuilds the player widgets.
// See the comment at the definition; without these a theme change during radio,
// line-in or TV playback leaves the new player in the wrong mode.
void radioModeForget(void);
void updateRadioModeUI();

// Line-in mode UI adaptation
void setLineInMode(bool enable);
void lineInModeForget(void);
void updateLineInUI(const String& track);   // track: updateUI's locked copy of currentTrack

// TV audio mode UI adaptation
void setTvAudioMode(bool enable);
void tvAudioModeForget(void);
void updateTvAudioUI();

#endif // UI_COMMON_H
