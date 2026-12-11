/**
 * Anonymous install counter — see include/analytics.h for exactly what is sent
 * and what deliberately is not.
 */

#include "analytics.h"
#include "ui_common.h"
#include "config.h"
#include "ui_network_guard.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_task_wdt.h>   // the bracket below; not relied on transitively
#include <esp_ota_ops.h>    // analyticsNoteRollback()
#include <Preferences.h>
#include <ctype.h>

// One shot per boot, but spent on a real attempt rather than on reaching this
// function. The first version set it at the top, which meant a panel that was
// merely busy at t=90s — artwork holding network_mutex, a cooldown still
// running, DMA momentarily under the gate — was never counted for that entire
// boot. Those are the conditions a device playing music is in most of the time,
// so it biased the count against exactly the panels that are being used.
//
// Transient skips now back off and retry instead. The budget is what stops a
// dead endpoint or a permanently busy radio becoming a ping loop: after
// ANALYTICS_MAX_TRIES the boot is written off, uncounted and quietly.
static bool     s_analytics_done = false;
static uint8_t  s_tries          = 0;
static uint32_t s_next_try_ms    = 0;
static bool     s_boot_sent      = false;   // the boot ping's real attempt is spent

// Rollback report (analytics.h). Both empty unless analyticsNoteRollback()
// found a rolled-back image this panel has not reported yet.
static char s_rollback_path[64] = "";   // "/rolledback/<version>/<4|7>in"
static char s_rollback_mark[80] = "";   // NVS_KEY_STATS_RB value once handled

// Record the pending rollback as dealt with, sent or not, so no later boot
// sends it. The NVS write is the whole cost and happens once per failed image.
static void rollbackMarkHandled(const char* outcome) {
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.putString(NVS_KEY_STATS_RB, s_rollback_mark);
        prefs.end();
    }
    Serial.printf("[STATS] Rollback %s %s\n", s_rollback_path, outcome);
    s_rollback_path[0] = '\0';
}

// It goes into a URL query, so only [0-9A-Za-z._-] survives: a version string
// can never add a parameter or break the request.
static void sanitizeVersion(const char* in, char* out, size_t cap) {
    size_t n = 0;
    for (; n < cap - 1 && in[n]; n++) {
        const char c = in[n];
        out[n] = (isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_') ? c : '_';
    }
    out[n] = '\0';
    if (n == 0) snprintf(out, cap, "unknown");
}

// First 8 bytes of the image's ELF SHA-256, as 16 hex chars. Filled in per
// build by elf2image, so it tells any two builds apart.
static void elfShaPrefix(const esp_app_desc_t& desc, char out[17]) {
    for (int i = 0; i < 8; i++) {
        snprintf(out + 2 * i, 3, "%02x", desc.app_elf_sha256[i]);
    }
}

void analyticsNoteInstall(const char* url) {
    // Why this exists: the slot's app descriptor cannot say which SonosESP
    // release it holds. desc.version is the precompiled Arduino libraries'
    // build id (arduino-lib-builder's PROJECT_VER, "14a0af9" on the pinned
    // core), the same in every release we ship. So the version is taken from
    // the asset URL - .../releases/download/v<version>/<asset> on both
    // channels - and stored next to the new image's ELF SHA-256 prefix, which
    // analyticsNoteRollback() matches before using it. Local only: nothing is
    // sent from here.
    if (!url) return;
    static const char kMarker[] = "/releases/download/";
    const char* p = strstr(url, kMarker);
    if (!p) return;
    p += sizeof(kMarker) - 1;
    if (*p == 'v' || *p == 'V') p++;
    const char* end = strchr(p, '/');
    if (!end || end == p) return;
    char raw[32];
    const size_t len = ((size_t)(end - p) < sizeof(raw) - 1) ? (size_t)(end - p) : sizeof(raw) - 1;
    memcpy(raw, p, len);
    raw[len] = '\0';
    char version[32];
    sanitizeVersion(raw, version, sizeof(version));

    // After Update.end() the running slot is unchanged, so the "next update"
    // slot is the one just written and now set to boot.
    const esp_partition_t* slot = esp_ota_get_next_update_partition(NULL);
    esp_app_desc_t desc;
    if (!slot || esp_ota_get_partition_description(slot, &desc) != ESP_OK) return;
    char sha[17];
    elfShaPrefix(desc, sha);

    char rec[56];
    snprintf(rec, sizeof(rec), "%s:%s", sha, version);
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.putString(NVS_KEY_STATS_RBVER, rec);
        prefs.end();
    }
    // Silent in practice: performOTAUpdate() has already called Serial.end()
    // (#156). The bench evidence is the next boot after a forced rollback,
    // "[STATS] Update rolled back: v<real version>" instead of "vunknown".
    Serial.printf("[STATS] Installing v%s (image %s) into slot %s\n", version, sha, slot->label);
}

void analyticsNoteRollback() {
    // Cheapest test first, because this runs in setup() on every boot. Our
    // partition table has two OTA slots, so the only place a failed update can
    // be is the slot we are not running from. Its otadata state is ABORTED
    // (the bootloader found it still in PENDING_VERIFY at a restart, i.e. it
    // crashed, hung or was restarted inside main.cpp's OTA_TRIAL_MS) or
    // INVALID, and it stays that way until the next update overwrites the
    // slot, which is why the NVS record exists. Reading otadata is a couple of
    // small flash reads; every boot without a rollback stops here.
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* other   = esp_ota_get_next_update_partition(NULL);
    if (!running || !other || other->address == running->address) return;
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(other, &st) != ESP_OK) return;
    if (st != ESP_OTA_IMG_ABORTED && st != ESP_OTA_IMG_INVALID) return;

    // The failed image's app descriptor (one ~256-byte read). No descriptor
    // means no valid image in the slot, which the full check below would
    // refuse anyway, so there is nothing to report. Its ELF SHA-256 prefix
    // identifies the image; it stays local, in NVS, never in the request.
    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(other, &desc) != ESP_OK) return;
    char sha[17];
    elfShaPrefix(desc, sha);

    // Read-only open. If NVS cannot be read there is no report this boot -
    // never a reason for setup() to do anything differently.
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) return;
    const String done = prefs.getString(NVS_KEY_STATS_RB, "");
    const String rec  = prefs.getString(NVS_KEY_STATS_RBVER, "");
    prefs.end();

    // The release this image is, as analyticsNoteInstall() recorded it when
    // the install finished - only if that record is for this exact image.
    // NOT desc.version: that is the Arduino core's build id, the same for
    // every SonosESP release. No matching record (an image installed by a
    // build older than this code) reports "unknown".
    char version[32] = "unknown";
    if (rec.length() > 17 && rec.startsWith(sha) && rec[16] == ':') {
        sanitizeVersion(rec.c_str() + 17, version, sizeof(version));
    }
    snprintf(s_rollback_mark, sizeof(s_rollback_mark), "%s:%s:%s", other->label, version, sha);
    if (done == s_rollback_mark) return;   // this image was already handled

    // Only now the expensive confirmation, once per failed image rather than
    // on every boot until the next update: esp_ota_get_last_invalid_partition()
    // runs image_validate() over the whole ~2.4MB slot. It is what keeps a
    // half-written slot from being reported - the Arduino Updater withholds the
    // first 16 header bytes until Update.end(), so a download cut short leaves
    // a slot that fails validation and this returns NULL. That case is not
    // recorded in NVS on purpose: the same build can be downloaded whole later,
    // fail its trial, and then it must still be reported. The price is a full
    // verify per boot only while a rolled-back slot holds a cut-short download.
    const esp_partition_t* bad = esp_ota_get_last_invalid_partition();
    if (!bad || bad->address != other->address) return;

    snprintf(s_rollback_path, sizeof(s_rollback_path), "/rolledback/%s/%din", version, SCREEN_SIZE);
    Serial.printf("[STATS] Update rolled back: v%s in slot %s\n", version, bad->label);

    // Off means not sent, now or later. Recording it as handled here is what
    // stops switching the stats back on next week from reporting it then.
    if (!analytics_enabled) rollbackMarkHandled("not reported - stats are off");
}

// Back off and come back, unless the budget is gone.
static void analyticsRetryLater(const char* why) {
    if (++s_tries >= ANALYTICS_MAX_TRIES) {
        s_analytics_done = true;
        Serial.printf("[STATS] Giving up after %d tries (%s)\n", s_tries, why);
        return;
    }
    s_next_try_ms = millis() + ANALYTICS_RETRY_MS;
    Serial.printf("[STATS] %s - retry %d/%d in %lus\n", why, s_tries,
                  ANALYTICS_MAX_TRIES - 1, ANALYTICS_RETRY_MS / 1000UL);
}

void analyticsTick() {
    if (s_analytics_done) return;
    if (millis() < ANALYTICS_BOOT_DELAY_MS) return;
    if (s_next_try_ms && (int32_t)(millis() - s_next_try_ms) < 0) return;
    if (WiFi.status() != WL_CONNECTED) return;   // try again once the link is up

    if (!analytics_enabled) {
        s_analytics_done = true;                 // a setting, not a transient
        Serial.println("[STATS] Disabled - nothing sent");
        // Switched off after boot: the owed report is dropped, not deferred.
        if (s_rollback_path[0]) rollbackMarkHandled("not reported - stats are off");
        return;
    }

    // DMA floor, checked before anything is allocated. A TLS session costs
    // ~32KB of DMA, and a usage counter is never worth an allocation the next
    // artwork download needs. Skipping is the correct outcome: the count is
    // approximate by design and one missing panel-boot changes nothing.
    if (heap_caps_get_free_size(MALLOC_CAP_DMA) < ART_MIN_DMA_PRE_BURST) {
        analyticsRetryLater("DMA too low");
        return;
    }

    // Same envelope as every other network path in this firmware: the general
    // cooldown plus the HTTPS/TLS-teardown gate, then network_mutex. Discovery
    // skipping this is what caused #182, so nothing new gets to skip it either.
    // Would sdioPreWait() actually wait? Check without blocking, and defer if
    // so.
    //
    // This matters more than it looks. sdioPreWait() enforces its cooldowns
    // with vTaskDelay - up to 200ms general + 3000ms HTTPS + 3000ms
    // inter-download = 6.2s - and we are on mainAppTask, so every one of those
    // milliseconds is a millisecond lv_timer_handler() does not run and the
    // touchscreen is dead. A retry budget that pays 6.2s per attempt would turn
    // one stall into twelve. Mirroring the guard's own conditions here makes a
    // deferral cost microseconds, which is what makes the budget affordable.
    const unsigned long now = millis();
    const bool radio_busy =
        art_download_in_progress ||
        (last_network_end_ms      && now - last_network_end_ms      < SDIO_GENERAL_COOLDOWN_MS) ||
        (last_https_end_ms        && now - last_https_end_ms        < SDIO_HTTPS_COOLDOWN_MS)   ||
        (last_art_download_end_ms && now - last_art_download_end_ms < SDIO_HTTPS_COOLDOWN_MS);
    if (radio_busy) {
        analyticsRetryLater("radio busy");
        return;
    }

    // Now a near-no-op, but still called: it is the documented envelope every
    // network path goes through, and skipping it is what caused #182. The
    // false branch is unreachable (sdioPreWait only returns false from its
    // abort checks and this caller passes no abort flags) - kept so the
    // contract still holds if one is ever added.
    if (!sdioPreWait("STATS", SDIO_WAIT_HTTPS_COOLDOWN)) {
        analyticsRetryLater("SDIO busy");
        return;
    }

    if (!network_mutex ||
        xSemaphoreTake(network_mutex, pdMS_TO_TICKS(ANALYTICS_MUTEX_WAIT_MS)) != pdTRUE) {
        analyticsRetryLater("network busy");
        return;
    }

    // Past every transient gate: this is the one real attempt for whichever
    // ping is due. Spend it here so a dead endpoint cannot turn into a ping
    // loop. The boot ping always goes first. A rollback report, when one is
    // owed, is a second one-shot with its own retry budget, starting
    // ANALYTICS_FOLLOWUP_MS later.
    const bool rollback_turn = s_boot_sent;
    s_boot_sent = true;
    if (rollback_turn || s_rollback_path[0] == '\0') {
        s_analytics_done = true;
    } else {
        s_tries       = 0;
        s_next_try_ms = millis() + ANALYTICS_FOLLOWUP_MS;
    }

    // Version and panel size, as a path. GoatCounter shows each as its own row,
    // so the dashboard gives the version spread and the 4"/7" split for free.
    // scripts/fetch_stats.py only counts /boot/ paths, so a rollback report
    // never shows up as a boot on the homepage.
    char url[160];
    if (rollback_turn) {
        snprintf(url, sizeof(url),
                 "https://%s/count?p=%s&t=SonosESP+rollback",
                 ANALYTICS_HOST, s_rollback_path);
    } else {
        snprintf(url, sizeof(url),
                 "https://%s/count?p=/boot/%s/%din&t=SonosESP+boot",
                 ANALYTICS_HOST, FIRMWARE_VERSION, SCREEN_SIZE);
    }
    bool rollback_sent = false;

    WiFiClientSecure client;
    client.setInsecure();          // same posture as lyrics, weather, art and OTA
    HTTPClient http;
    http.setTimeout(8000);
    http.setConnectTimeout(8000);

    // Same watchdog bracket as the background update check, same reason.
    // Worst case here is sdioPreWait 6.2s + mutex 5s + connect 8s + read 8s,
    // which is ~27s against a 30s WATCHDOG_TIMEOUT_SEC — under it, but three
    // seconds of margin is not a margin. This runs once per boot on
    // mainAppTask, the only WDT-subscribed task, which feeds the dog once per
    // loop iteration and gets no chance to while this blocks.
    esp_task_wdt_delete(NULL);

    if (http.begin(client, url)) {
        // Identifies the fleet in the dashboard's browser column, and keeps the
        // request from being filtered as an unknown bot. No device identifier.
        http.setUserAgent("SonosESP/" FIRMWARE_VERSION " (esp32-p4)");
        int code = http.GET();
        Serial.printf("[STATS] %s %s (%d)\n", rollback_turn ? "Rollback report" : "Ping",
                      code == 200 ? "ok" : "failed", code);
        // Recorded only once GoatCounter has taken it. A failure leaves it
        // owed and the next boot tries again: still at most one request per
        // boot, the ceiling the boot ping already has.
        rollback_sent = rollback_turn && code >= 200 && code < 300;
        http.end();
    } else {
        Serial.println("[STATS] Ping failed - begin()");
    }
    client.stop();

    // Stamp both, exactly as the weather and lyrics paths do, so the next SOAP
    // and the next artwork download still see their drain window.
    last_network_end_ms = millis();
    last_https_end_ms   = millis();
    xSemaphoreGive(network_mutex);

    // After the mutex, not under it: an NVS write has no business holding the
    // radio's lock.
    if (rollback_sent) rollbackMarkHandled("reported");

    esp_task_wdt_add(NULL);   // re-subscribe; every path above reaches here
}
