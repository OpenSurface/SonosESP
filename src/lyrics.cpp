/**
 * Synced Lyrics Display
 * Fetches time-synced lyrics from LRCLIB and displays them overlaid on album art
 */

#include "lyrics.h"
#include "i18n.h"
#include "ui_theme.h"   // themeUsesArtAccent()
#include "ui_common.h"
#include "config.h"
#include "ui_network_guard.h"
#include "dev_tools.h"   // DEV_TRACE: step-by-step memory trace, dev-tools builds only
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include "ui_fonts.h"

// Lyrics data - CRITICAL: Store in PSRAM to avoid RAM exhaustion
// 100 lines × 104 bytes = ~10.4KB - must be in PSRAM not DRAM
static LyricLine* lyric_lines = nullptr;  // Dynamically allocated in PSRAM
int lyric_count = 0;
volatile bool lyrics_ready = false;
volatile bool lyrics_fetching = false;
volatile bool lyrics_abort_requested = false;  // Abort flag for rapid track changes

// Set by the lyrics task immediately before vTaskDelete(NULL); requestLyrics() clears
// lyricsTaskHandle only after LYRICS_TCB_REAP_MS has elapsed. The task uses a STATIC TCB,
// which stays on FreeRTOS's termination list until the idle task reaps it — clearing the
// handle inside the task let mainAppTask (which re-polls every UI frame, ~3ms) observe
// NULL and re-initialise a TCB that was still queued for deletion → scheduler corruption.
static volatile unsigned long lyrics_task_exit_ms = 0;
int current_lyric_index = -1;
volatile uint32_t lyrics_gen = 0;      // see lyrics.h
static volatile int lyrics_pos_ms = 0; // the last position updateLyricsDisplay() was given

// Pending fetch parameters (use fixed buffers to avoid String allocation overhead)
static char pending_artist[128];
static char pending_title[128];
static int pending_duration = 0;
static int lyrics_retry_count = 0;  // Track retry attempts for failed fetches
static char lyrics_status_msg[64] = "";         // Status shown briefly after fetch completes
static unsigned long lyrics_status_start_ms = 0; // millis() when the status was posted
static volatile bool lyrics_status_active   = false;  // set on the lyrics task, read on the UI thread
#define LYRICS_STATUS_SHOW_MS 5000
// Track which song already failed so requestLyrics() doesn't re-spawn for same track.
// Cleared when a genuinely new track is detected (different artist or title).
static char lyrics_failed_artist[128] = "";
static char lyrics_failed_title[128]  = "";

// UI overlay objects
static lv_obj_t* lyrics_container = nullptr;
static lv_obj_t* lbl_lyric_prev = nullptr;
static lv_obj_t* lbl_lyric_current = nullptr;
static lv_obj_t* lbl_lyric_next = nullptr;

// Parse LRC timestamp "[MM:SS.CC]" → milliseconds
static int parseLrcTime(const char* s) {
    // Expected format: [MM:SS.CC] or [MM:SS.cc]
    if (s[0] != '[') return -1;
    int mm = 0, ss = 0, cc = 0;
    int n = sscanf(s, "[%d:%d.%d]", &mm, &ss, &cc);
    if (n < 2) return -1;
    return mm * 60000 + ss * 1000 + cc * 10;
}

// Parse synced LRC text into lyric_lines array
static void parseLRC(const String& lrc) {
    if (!lyric_lines) return;  // Buffer not allocated
    lyric_count = 0;
    int pos = 0;
    int len = lrc.length();

    while (pos < len && lyric_count < MAX_LYRIC_LINES) {
        // Find start of line
        int lineEnd = lrc.indexOf('\n', pos);
        if (lineEnd == -1) lineEnd = len;

        String line = lrc.substring(pos, lineEnd);
        line.trim();
        pos = lineEnd + 1;

        if (line.length() < 5 || line[0] != '[') continue;

        // Parse timestamp
        int bracketEnd = line.indexOf(']');
        if (bracketEnd == -1) continue;

        int time_ms = parseLrcTime(line.c_str());
        if (time_ms < 0) continue;

        // Extract text after "]"
        String text = line.substring(bracketEnd + 1);
        text.trim();

        // Skip empty lyric lines (instrumental breaks)
        if (text.length() == 0) continue;

        // Sanitize Unicode characters (reuses decodeHTML from SonosController)
        // Replaces curly quotes, accents, smart punctuation with ASCII equivalents
        text = sonos.decodeHTML(text);

        lyric_lines[lyric_count].time_ms = time_ms;
        strncpy(lyric_lines[lyric_count].text, text.c_str(), MAX_LYRIC_TEXT - 1);
        lyric_lines[lyric_count].text[MAX_LYRIC_TEXT - 1] = '\0';
        lyric_count++;
    }

    Serial.printf("[LYRICS] Parsed %d synced lines\n", lyric_count);
}

// URL-encode a string for query parameters
// Optimized: Uses fixed buffer to avoid String reallocation fragmentation
static String lyricsUrlEncode(const String& input) {
    static char encoded[512];  // Static buffer, artist/title rarely exceed 128 chars
    int out_idx = 0;

    for (int i = 0; i < (int)input.length() && out_idx < (int)sizeof(encoded) - 4; i++) {
        char c = input[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded[out_idx++] = c;
        } else if (c == ' ') {
            encoded[out_idx++] = '+';
        } else {
            int written = snprintf(&encoded[out_idx], 4, "%%%02X", (unsigned char)c);
            if (written > 0) out_idx += written;
        }
    }
    encoded[out_idx] = '\0';
    return String(encoded);
}

void initLyrics() {
    if (lyric_lines == nullptr) {
        // Allocate lyrics buffer in PSRAM to save precious DRAM
        lyric_lines = (LyricLine*)heap_caps_malloc(
            MAX_LYRIC_LINES * sizeof(LyricLine),
            MALLOC_CAP_SPIRAM
        );
        if (lyric_lines) {
            Serial.printf("[LYRICS] Allocated %d bytes in PSRAM for %d lines\n",
                MAX_LYRIC_LINES * sizeof(LyricLine), MAX_LYRIC_LINES);
        } else {
            Serial.println("[LYRICS] ERROR: Failed to allocate PSRAM for lyrics!");
        }
    }
}

// One lyrics fetch from LRCLIB, on the lyrics task. Returns on every path, and
// must: see lyricsTaskFunc() below for why nothing here may end the task.
// Retry loop is internal (no self-spawn) so a single PSRAM stack can be reused safely.
static void lyricsFetch(void) {
    // Initial delay: lets album art start first, reduces SDIO contention
    vTaskDelay(pdMS_TO_TICKS(1000));

    if (lyrics_abort_requested || lyrics_shutdown_requested) {
        lyrics_fetching = false;
        lyrics_abort_requested = false;
        return;  // lyricsTaskFunc() ends the task
    }

    Serial.printf("[LYRICS] Fetching: %s - %s\n", pending_artist, pending_title);

    // Build URL once — same URL for all retry attempts
    static char url[512];
    {
        String artist_enc = lyricsUrlEncode(pending_artist);
        String title_enc  = lyricsUrlEncode(pending_title);
        if (pending_duration > 0) {
            snprintf(url, sizeof(url),
                "https://lrclib.net/api/get?artist_name=%s&track_name=%s&duration=%d",
                artist_enc.c_str(), title_enc.c_str(), pending_duration);
        } else {
            snprintf(url, sizeof(url),
                "https://lrclib.net/api/get?artist_name=%s&track_name=%s",
                artist_enc.c_str(), title_enc.c_str());
        }
    }

    String payload = "";

    // Retry loop: max 2 attempts for transient errors.
    // HTTP -1 (connection failed) and 404 (no lyrics) give up immediately.
    // No self-spawn: loops internally so the single PSRAM stack is reused safely.
    while (true) {
        // PRE-WAIT cooldowns outside mutex so SOAP commands aren't blocked

        // Wait for art download to finish before HTTP fetch (concurrent art + lyrics overflows pkt_rxbuff)
        {
#if SONOS_DEV_TOOLS
            unsigned long _now = millis();
#endif
            DEV_TRACE("[LYRICS] PRE: art_dl=%d 500=%ldms net=%ldms art_end=%ldms heap=%u dma=%u stk=%u\n",
                (int)art_download_in_progress,
                last_transient_500_ms    ? (long)(_now - last_transient_500_ms)    : -1L,
                last_network_end_ms      ? (long)(_now - last_network_end_ms)      : -1L,
                last_art_download_end_ms ? (long)(_now - last_art_download_end_ms) : -1L,
                heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                heap_caps_get_free_size(MALLOC_CAP_DMA),
                uxTaskGetStackHighWaterMark(NULL));
        }
        {
            unsigned long wait_start = millis();
            // clock_photo_in_progress too: lyrics_shutdown_requested is cleared
            // in exitClockScreen(), the same function that starts the art task
            // without waiting for clockBgTask, so a lyrics fetch can spawn while
            // a photo is still in flight. Bounded by LYRICS_ART_WAIT_TIMEOUT_MS.
            while (art_download_in_progress || clock_photo_in_progress) {
                if (lyrics_abort_requested || lyrics_shutdown_requested) break;
                if (millis() - wait_start > LYRICS_ART_WAIT_TIMEOUT_MS) break;  // safety timeout
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            unsigned long art_waited = millis() - wait_start;
            if (art_waited > 50)
                Serial.printf("[LYRICS] Art-wait done: %lums (art_dl=%d)\n", art_waited, (int)art_download_in_progress);
        }

        // SDIO crash-defence: HTTPS cooldown + general cooldown.
        // First HTTPS session triggers ~77KB one-time mbedTLS global init (cipher tables,
        // entropy, RNG state). Subsequent sessions reuse this state and need only ~5KB DMA.
        // DMA floor after first lyrics fetch: ~20KB (97KB post-WiFi − 77KB mbedTLS).
        // SDIO_WAIT_HTTPS_COOLDOWN ensures 3s gap after any previous HTTPS session.
        if (!sdioPreWait("LYRICS", SDIO_WAIT_HTTPS_COOLDOWN, &lyrics_abort_requested, &lyrics_shutdown_requested)) {
            lyrics_fetching = false;
            lyrics_abort_requested = false;
            lyrics_retry_count = 0;
            return;  // lyricsTaskFunc() ends the task
        }

        // Re-check art_download_in_progress after sdioPreWait:
        // (1) requestLyrics() is called BEFORE requestAlbumArt() sets the flag in the same
        //     updateUI() call — lyrics task may start and pass the while loop above before
        //     the flag is set. (2) Track may change and set the flag mid-sdioPreWait.
        // Either way: loop back and wait for art to finish before attempting HTTPS.
        if (art_download_in_progress || clock_photo_in_progress) {
            Serial.println("[LYRICS] Art or clock photo in progress after pre-wait — retrying");
            continue;
        }

        // Acquire mutex (3s timeout — short so SOAP commands aren't blocked for long)
#if SONOS_DEV_TOOLS
        uint32_t t_lyr_mutex = millis();   // for the trace line below only
#endif
        if (!xSemaphoreTake(network_mutex, pdMS_TO_TICKS(3000))) {
            Serial.println("[LYRICS] Network busy, skipping fetch");
            lyrics_fetching = false;
            return;  // lyricsTaskFunc() ends the task
        }

        DEV_TRACE("[LYRICS] Mutex acquired after %lums | heap=%u dma=%u\n",
            millis() - t_lyr_mutex,
            heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
            heap_caps_get_free_size(MALLOC_CAP_DMA));
        // Inside-mutex check: final race guard. Track change may have set art_download_in_progress
        // between the recheck above and mutex acquisition (tiny window). Release and loop back.
        // Cannot livelock on the photo: clockBgTask raises clock_photo_in_progress
        // just before it blocks on network_mutex (clockNetAcquire), so giving the
        // mutex back lets the photo go first, and the wait above then holds us
        // until it is done.
        if (art_download_in_progress || clock_photo_in_progress) {
            Serial.println("[LYRICS] Art or clock photo started while acquiring mutex — retrying");
            xSemaphoreGive(network_mutex);
            continue;
        }

        // Inside-mutex rechecks: TCP drain time only (full cooldown already ran in sdioPreWait).
        {
            unsigned long now = millis();
            unsigned long elapsed_net  = now - last_network_end_ms;
            unsigned long elapsed_https = now - last_https_end_ms;
            if (last_network_end_ms > 0 && elapsed_net < SDIO_GENERAL_COOLDOWN_MS)
                vTaskDelay(pdMS_TO_TICKS(SDIO_GENERAL_COOLDOWN_MS - elapsed_net));
            if (last_https_end_ms > 0 && elapsed_https < SDIO_HTTPS_TCP_CLOSE_MS)
                vTaskDelay(pdMS_TO_TICKS(SDIO_HTTPS_TCP_CLOSE_MS - elapsed_https));
        }

        // DMA guard: esp-aes needs at least ~5KB DMA for HTTPS session.
        // Confirmed failure: dma=10,980 total → "Failed to allocate DMA descriptors".
        // NOTE: heap_caps_get_largest_free_block(MALLOC_CAP_DMA) returns wrong values
        // on ESP32-P4 (4-16 bytes even at 96KB free) — use get_free_size only.
        // Art auto-restart fires at 20s DMA floor, so this guard is belt-and-suspenders.
        {
            size_t dma_total = heap_caps_get_free_size(MALLOC_CAP_DMA);
            if (dma_total < LYRICS_MIN_FREE_DMA) {
                Serial.printf("[LYRICS] DMA too low (%u < %u) — skipping fetch\n",
                              (unsigned)dma_total, (unsigned)LYRICS_MIN_FREE_DMA);
                xSemaphoreGive(network_mutex);
                lyrics_fetching = false;
                return;  // lyricsTaskFunc() ends the task
            }
        }

        // HTTPS fetch — local WiFiClientSecure per song: TLS buffers (~32KB DMA) allocated for
        // handshake and freed by destructor at scope exit. Permanent loss ~6.8KB (fragmentation)
        // vs ~32KB if kept static. Critical: with static + setReuse the TLS record buffers are
        // never released → session DMA floor drops ~32KB extra → Song 2+ pre-GET too low → crash.
        {
            DEV_TRACE("[LYRICS] HTTPS open → lrclib.net | heap=%u dma=%u\n",
                heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                heap_caps_get_free_size(MALLOC_CAP_DMA));
            WiFiClientSecure client;
            client.setInsecure();
            HTTPClient http;
            http.begin(client, url);
            http.setTimeout(10000);
            http.addHeader("User-Agent", "SonosESP/1.0");

            uint32_t t_lyr_get = millis();
            int code = http.GET();
            Serial.printf("[LYRICS] HTTPS ← code=%d in %lums\n", code, millis() - t_lyr_get);
            if (code == 200) {
                // Cap the body BEFORE getString(): it reserves from Content-Length, so a
                // hostile or broken response drives a large Arduino String allocation in
                // internal DRAM — the scarcest memory here. lrclib is a third-party
                // service, so this can go wrong without an on-path attacker.
                // Deliberately NOT an early return: this is an RAII scope, and bailing
                // out would skip http.end() / client.stop() and orphan network_mutex.
                // Leaving payload empty falls into the existing empty-payload path.
                const int body_len = http.getSize();
                if (body_len > LYRICS_MAX_BODY_BYTES) {
                    Serial.printf("[LYRICS] Body too large (%d bytes, cap %d) — discarding\n",
                                  body_len, LYRICS_MAX_BODY_BYTES);
                } else {
                    payload = http.getString();
                    Serial.printf("[LYRICS] Payload: %u bytes\n", (unsigned)payload.length());
                    lyrics_retry_count = 0;
                }
            } else {
                const char* error_msg;
                switch (code) {
                    case -1:  error_msg = "Connection failed"; break;
                    case -2:  error_msg = "Send header failed"; break;
                    case -3:  error_msg = "Send payload failed"; break;
                    case -4:  error_msg = "Not connected"; break;
                    case -5:  error_msg = "Connection lost/timeout"; break;
                    case -6:  error_msg = "No stream"; break;
                    case -7:  error_msg = "No HTTP server"; break;
                    case -8:  error_msg = "Too less RAM"; break;
                    case -9:  error_msg = "Encoding error"; break;
                    case -10: error_msg = "Stream write error"; break;
                    case -11: error_msg = "Read timeout"; break;
                    default:  error_msg = "Unknown error"; break;
                }
                Serial.printf("[LYRICS] HTTP %d (%s)\n", code, error_msg);
                Serial.flush();

                if (code == -1 || code == 404) {
                    // No retry: -1 = connection failed, 404 = no lyrics exist
                    Serial.printf("[LYRICS] No retry for HTTP %d — marking song as failed\n", code);
                    strncpy(lyrics_failed_artist, pending_artist, sizeof(lyrics_failed_artist) - 1);
                    lyrics_failed_artist[sizeof(lyrics_failed_artist) - 1] = '\0';
                    strncpy(lyrics_failed_title, pending_title, sizeof(lyrics_failed_title) - 1);
                    lyrics_failed_title[sizeof(lyrics_failed_title) - 1] = '\0';
                    lyrics_retry_count = 0;
                } else {
                    lyrics_retry_count++;
                    if (lyrics_retry_count < 2) {
                        Serial.printf("[LYRICS] Retry %d/2 in 2s...\n", lyrics_retry_count);
                    } else {
                        Serial.println("[LYRICS] Max retries reached, giving up");
                        strncpy(lyrics_failed_artist, pending_artist, sizeof(lyrics_failed_artist) - 1);
                        lyrics_failed_artist[sizeof(lyrics_failed_artist) - 1] = '\0';
                        strncpy(lyrics_failed_title, pending_title, sizeof(lyrics_failed_title) - 1);
                        lyrics_failed_title[sizeof(lyrics_failed_title) - 1] = '\0';
                        lyrics_retry_count = 0;
                    }
                }
            }

            // Wait up to 200ms for server FIN (passive close → server gets TIME_WAIT, not us).
            if (WiFiClient* s = http.getStreamPtr()) {
                for (int i = 0; i < 200 && s->connected(); i++)
                    vTaskDelay(pdMS_TO_TICKS(1));
            }
            http.end();
            client.stop();  // Explicitly free mbedTLS record buffers (~32KB DMA) before destructor.
                            // Without this, TLS in/out record buffers linger until scope exit but
                            // destructor ordering is non-deterministic vs. HTTPClient destruction.
            DEV_TRACE("[LYRICS] HTTPS closed | heap=%u dma=%u\n",
                heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                heap_caps_get_free_size(MALLOC_CAP_DMA));
        }  // WiFiClientSecure and HTTPClient destroyed here; TLS buffers already freed by stop()

        // Cleanup wait + timestamp update before releasing mutex
        vTaskDelay(pdMS_TO_TICKS(SDIO_HTTPS_TCP_CLOSE_MS));  // drain TLS FIN-ACK
        last_network_end_ms = millis();
        last_https_end_ms   = millis();
        DEV_TRACE("[LYRICS] Mutex releasing | heap=%u dma=%u\n",
            heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
            heap_caps_get_free_size(MALLOC_CAP_DMA));
        xSemaphoreGive(network_mutex);

        // Abort check after mutex release
        if (lyrics_abort_requested) {
            lyrics_fetching = false;
            lyrics_abort_requested = false;
            lyrics_retry_count = 0;
            return;  // lyricsTaskFunc() ends the task
        }

        // Exit loop if we have a response OR no retries remain
        if (payload.length() > 0) break;
        if (lyrics_retry_count == 0) break;  // gave up (marked as failed or -1/404)

        // Transient error: wait before retry
        vTaskDelay(pdMS_TO_TICKS(LYRICS_RETRY_DELAY_MS));
        if (lyrics_abort_requested) {
            lyrics_fetching = false;
            lyrics_abort_requested = false;
            lyrics_retry_count = 0;
            return;  // lyricsTaskFunc() ends the task
        }
    }

    // Parse JSON response
    if (payload.length() > 0) {
        DynamicJsonDocument doc(2048);
        DeserializationError err = deserializeJson(doc, payload);
        if (!err) {
            const char* synced = doc["syncedLyrics"];
            if (synced && strlen(synced) > 0) {
                parseLRC(String(synced));
                if (lyric_count > 0) {
                    current_lyric_index = -1;
                    lyrics_gen++;
                    lyrics_ready = true;
                    Serial.printf("[LYRICS] Ready: %d lines\n", lyric_count);
                    strncpy(lyrics_status_msg, "Synced lyrics available", sizeof(lyrics_status_msg) - 1);
                }
            } else {
                Serial.println("[LYRICS] No synced lyrics available");
                strncpy(lyrics_status_msg, "No synced lyrics", sizeof(lyrics_status_msg) - 1);
            }
        } else {
            Serial.printf("[LYRICS] JSON parse error: %s\n", err.c_str());
            strncpy(lyrics_status_msg, "No lyrics", sizeof(lyrics_status_msg) - 1);
        }
    } else {
        strncpy(lyrics_status_msg, "No lyrics", sizeof(lyrics_status_msg) - 1);
    }

    lyrics_status_msg[sizeof(lyrics_status_msg) - 1] = '\0';
    // Elapsed form, not millis()+5000: the absolute deadline wraps at ~49.7 days
    // uptime and the status would never display for that one track.
    lyrics_status_start_ms = millis();
    lyrics_status_active   = true;

    lyrics_fetching = false;
}

// The task itself. The fetch runs in lyricsFetch() so that everything it
// allocated is released when that function returns, the reply text above all.
// vTaskDelete(NULL) never returns, so an object still in scope at that call is
// never destroyed: with the fetch written straight into the task function, the
// String holding lrclib's reply was left allocated on every fetch that got
// one. A reply under 4096 bytes sits in internal RAM (CONFIG_SPIRAM_MALLOC_
// ALWAYSINTERNAL), a larger one in PSRAM. Measured on both panels, 2026-12-21:
// about 0.8 KB of internal RAM per track change over three hours, nearly all
// of it on the tracks with a small reply, and 18.9 KB of PSRAM for every fetch
// of an 18,911-byte one.
static void lyricsTaskFunc(void* param) {
    (void)param;
    lyricsFetch();
    lyrics_task_exit_ms = millis();  // handle cleared by requestLyrics after reap grace
    vTaskDelete(NULL);
}

bool requestLyrics(const String& artist, const String& title, int durationSec) {
    if (artist.length() == 0 || title.length() == 0) return false;
    if (!lyric_lines) {
        Serial.println("[LYRICS] Buffer not initialized - call initLyrics() first");
        return false;
    }

    bool sameTrack = (strcmp(artist.c_str(), pending_artist) == 0 &&
                      strcmp(title.c_str(), pending_title) == 0);

    // If this exact song already failed (network error / no lyrics), don't retry.
    // SOAP polls every 300ms for the same song — without this guard, every poll would
    // spawn a new lyrics task, creating an HTTPS retry storm that exhausts C6 SDIO buffers.
    if (strcmp(artist.c_str(), lyrics_failed_artist) == 0 &&
        strcmp(title.c_str(), lyrics_failed_title) == 0) {
        return false;  // Already attempted this track — skip silently
    }

    // New song: clear the failed-song record so it gets a fresh attempt
    if (!sameTrack) {
        lyrics_failed_artist[0] = '\0';
        lyrics_failed_title[0]  = '\0';
    }

    // CRITICAL: If the previous task is still running (lyricsTaskHandle != NULL), do NOT
    // spawn a new task yet. Spawning with the same lyrics_task_stack and lyricsTaskTCB
    // while the old task is alive (e.g. blocked inside http.GET() with up to 10s timeout)
    // causes FreeRTOS to re-initialise the TCB in-place. The old task is zombified: its
    // stack-allocated WiFiClientSecure is never destructed → ~32KB TLS DMA session buffers
    // are permanently leaked. After 2-3 rapid track changes: DMA floor drops ~64-96KB →
    // art pre-GET check fails → no album art loads for any subsequent song.
    //
    // Fix: signal abort + update pending parameters, but return false without spawning.
    // Caller (updateUI) does NOT update lyrics_last_track when we return false, so the
    // condition fires again next frame. Old task exits when its current network call
    // completes or times out (≤ 10s) and sees lyrics_abort_requested → cleans up TLS
    // properly → signals exit via lyrics_task_exit_ms. Next frame: we spawn normally.
    //
    // Reap grace: the task signals exit just before vTaskDelete(NULL), but its STATIC TCB
    // remains on FreeRTOS's termination list until idle0 runs. Only release the handle once
    // that grace period has passed, so xTaskCreateStatic never re-inits a queued-for-delete
    // TCB. Until then we fall into the abort path below and simply retry next frame.
    if (lyricsTaskHandle != NULL && lyrics_task_exit_ms != 0 &&
        millis() - lyrics_task_exit_ms >= LYRICS_TCB_REAP_MS) {
        lyricsTaskHandle    = NULL;
        lyrics_task_exit_ms = 0;
    }

    if (lyricsTaskHandle != NULL) {
        Serial.println("[LYRICS] Previous task still running — aborting, will retry next frame");
        lyrics_abort_requested = true;
        clearLyrics();  // Clear old song lyrics from display immediately
        // NOTE: do NOT write pending_artist/title here — the old task may still be
        // reading them to build its URL (data race on the shared fixed buffers, H-3).
        // The caller does not advance lyrics_last_track on a false return, so it calls
        // again next frame; once the old task exits we copy the CURRENT song fresh in
        // the spawn path below. Skipping the copy here costs nothing and removes the race.
        return false;  // Caller should NOT update lyrics_last_track; retry next frame
    }

    // No previous task running — proceed with spawn.

    // Clear previous lyrics and reset state
    clearLyrics();
    lyrics_abort_requested = false;
    lyrics_retry_count = 0;
    lyrics_status_msg[0] = '\0';
    lyrics_status_active = false;

    // Store parameters for the task (copy to fixed buffers)
    strncpy(pending_artist, artist.c_str(), sizeof(pending_artist) - 1);
    pending_artist[sizeof(pending_artist) - 1] = '\0';
    strncpy(pending_title, title.c_str(), sizeof(pending_title) - 1);
    pending_title[sizeof(pending_title) - 1] = '\0';
    pending_duration = durationSec;
    lyrics_fetching = true;
    updateLyricsStatus();  // Show "fetching" status

    // Spawn one-shot background task with PSRAM stack to save DMA SRAM
    if (!lyrics_task_stack)
        lyrics_task_stack = (StackType_t*)heap_caps_malloc(LYRICS_TASK_STACK, MALLOC_CAP_SPIRAM);
    if (lyrics_task_stack) {
        lyricsTaskHandle = xTaskCreateStaticPinnedToCore(
            lyricsTaskFunc, "lyrics", LYRICS_TASK_STACK / sizeof(StackType_t),
            NULL, LYRICS_TASK_PRIORITY, lyrics_task_stack, &lyricsTaskTCB, 0);
    } else {
        Serial.println("[LYRICS] PSRAM stack alloc failed — using internal SRAM");
        xTaskCreatePinnedToCore(lyricsTaskFunc, "lyrics", LYRICS_TASK_STACK, NULL, LYRICS_TASK_PRIORITY, &lyricsTaskHandle, 0);
    }
    return (lyricsTaskHandle != NULL);
}

#if DEBUG_LEAK_HUNT
// Bench only (leak_hunt.cpp, main task). Fetches the current song's lyrics once
// more through requestLyrics(), so it takes every gate a real fetch takes.
// False while a fetch is running, while the last task's reap grace has not
// passed (requestLyrics() would raise the abort flag), or before any song.
bool lyricsLeakHuntAgain(void) {
    if (!pending_artist[0] || !pending_title[0] || lyrics_fetching) return false;
    if (lyricsTaskHandle != NULL &&
        (lyrics_task_exit_ms == 0 || millis() - lyrics_task_exit_ms < LYRICS_TCB_REAP_MS + 200))
        return false;
    lyrics_failed_artist[0] = '\0';
    lyrics_failed_title[0]  = '\0';
    const String artist = pending_artist;   // copies: requestLyrics() writes the buffers
    const String title  = pending_title;
    return requestLyrics(artist, title, pending_duration);
}
#endif

void clearLyrics() {
    lyrics_ready = false;
    lyric_count = 0;
    current_lyric_index = -1;
    lyrics_gen++;
    setLyricsVisible(false);
    updateLyricsStatus();  // Clear status indicator
}

void createLyricsOverlay(lv_obj_t* parent) {
    // Gradient overlay at bottom of album art — transparent top, semi-opaque black bottom
    lyrics_container = lv_obj_create(parent);
    lv_obj_set_size(lyrics_container, SMIN(420), SY(180));  // width tracks the album art (SMIN(ART_SIZE))
    // Centered in 450px panel (x=15), bottom aligned with art bottom (y=270..450)
    lv_obj_align(lyrics_container, LV_ALIGN_BOTTOM_MID, 0, SY(-30));
    // Vertical gradient: transparent at top, dark semi-opaque at bottom
    lv_obj_set_style_bg_opa(lyrics_container, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(lyrics_container, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_color(lyrics_container, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(lyrics_container, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(lyrics_container, LV_OPA_TRANSP, 0);   // top: transparent
    lv_obj_set_style_bg_grad_opa(lyrics_container, 245, 0);              // bottom: ~96% opaque
    lv_obj_set_style_border_width(lyrics_container, 0, 0);
    lv_obj_set_style_outline_width(lyrics_container, 0, 0);
    lv_obj_set_style_shadow_width(lyrics_container, 0, 0);
    lv_obj_set_style_radius(lyrics_container, 24, 0);     // match album art corner radius
    lv_obj_set_style_clip_corner(lyrics_container, true, 0);
    lv_obj_set_style_pad_top(lyrics_container, SY(24), 0);    // extra top pad — fades into art
    lv_obj_set_style_pad_bottom(lyrics_container, SY(12), 0);
    lv_obj_set_style_pad_left(lyrics_container, SX(12), 0);
    lv_obj_set_style_pad_right(lyrics_container, SX(12), 0);
    lv_obj_set_scrollable(lyrics_container, false);
    lv_obj_set_scrollbar_mode(lyrics_container, LV_SCROLLBAR_MODE_OFF);

    // Flex column layout, centered
    lv_obj_set_flex_flow(lyrics_container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(lyrics_container, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    // Previous line — dimmed
    lbl_lyric_prev = lv_label_create(lyrics_container);
    lv_label_set_text(lbl_lyric_prev, "");
    lv_obj_set_width(lbl_lyric_prev, SMIN(396));
    lv_obj_set_style_text_font(lbl_lyric_prev, &font_text_14, 0);
    lv_obj_set_style_text_color(lbl_lyric_prev, COL_TEXT3, 0);
    lv_obj_set_style_text_align(lbl_lyric_prev, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lbl_lyric_prev, LV_LABEL_LONG_SCROLL_CIRCULAR);

    // Current line — bright, larger
    lbl_lyric_current = lv_label_create(lyrics_container);
    lv_label_set_text(lbl_lyric_current, "");
    lv_obj_set_width(lbl_lyric_current, SMIN(396));
    lv_obj_set_style_text_font(lbl_lyric_current, &font_text_20, 0);
    lv_obj_set_style_text_color(lbl_lyric_current, COL_TEXT, 0);
    lv_obj_set_style_text_align(lbl_lyric_current, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lbl_lyric_current, LV_LABEL_LONG_SCROLL_CIRCULAR);

    // Next line — dimmed
    lbl_lyric_next = lv_label_create(lyrics_container);
    lv_label_set_text(lbl_lyric_next, "");
    lv_obj_set_width(lbl_lyric_next, SMIN(396));
    lv_obj_set_style_text_font(lbl_lyric_next, &font_text_14, 0);
    lv_obj_set_style_text_color(lbl_lyric_next, COL_TEXT3, 0);
    lv_obj_set_style_text_align(lbl_lyric_next, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lbl_lyric_next, LV_LABEL_LONG_SCROLL_CIRCULAR);

    // Start hidden
    lv_obj_set_hidden(lyrics_container, true);
}

static void lyrics_fade_cb(void* var, int32_t v) {
    lv_obj_t* obj = (lv_obj_t*)var;
    if (obj) lv_obj_set_style_opa(obj, (lv_opa_t)v, 0);
}

// Fade-out complete: hide the container
static void lyrics_fadeout_done_cb(lv_anim_t* a) {
    lv_obj_t* obj = (lv_obj_t*)a->var;
    if (obj) lv_obj_set_hidden(obj, true);
}

// Smooth 300ms fade-out then hide
static void lyricsHide() {
    if (!lyrics_container || lv_obj_is_hidden(lyrics_container)) return;
    // A fade-out is already running: let it finish.
    //
    // The HIDDEN flag is set by the COMPLETION callback, so during the fade the
    // container is not hidden yet and the guard above does not catch it.
    // updateLyricsDisplay() calls this on every tick once the track is past its
    // last lyric - ten times a second - and each call restarted the fade with a
    // fresh 300ms timer, so it never completed and HIDDEN was never set. The
    // container then sat at opacity ~0 but un-hidden for ever, which on Amber
    // keeps the NEXT block hidden behind it: the shelf goes blank at the end of
    // every track with lyrics and never comes back.
    if (lv_anim_get(lyrics_container, lyrics_fade_cb)) return;
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, lyrics_container);
    lv_anim_set_values(&anim, lv_obj_get_style_opa(lyrics_container, LV_PART_MAIN), LV_OPA_TRANSP);
    lv_anim_set_duration(&anim, 300);
    lv_anim_set_exec_cb(&anim, lyrics_fade_cb);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_in);
    lv_anim_set_completed_cb(&anim, lyrics_fadeout_done_cb);
    lv_anim_start(&anim);
}

// Instant show — cancel any fade-out, snap to full opacity
static void lyricsShow() {
    if (!lyrics_container) return;
    // Already up and not fading? Do nothing. This is called on every position
    // update, which is now ten times a second rather than once per Sonos event,
    // and lv_obj_set_style_opa() invalidates the container whether or not the
    // value changed — ten full redraws a second of the largest overlay on the
    // screen, for nothing.
    if (!lv_obj_is_hidden(lyrics_container) &&
        lv_obj_get_style_opa(lyrics_container, LV_PART_MAIN) == LV_OPA_COVER &&
        !lv_anim_get(lyrics_container, lyrics_fade_cb)) return;
    lv_anim_delete(lyrics_container, lyrics_fade_cb);
    lv_obj_set_hidden(lyrics_container, false);
    lv_obj_set_style_opa(lyrics_container, LV_OPA_COVER, 0);
}

// Position is in milliseconds — see the declaration in lyrics.h.
void updateLyricsDisplay(int pos_ms) {
    lyrics_pos_ms = pos_ms;
    if (!lyrics_container || !lyric_lines) return;  // Check buffer allocated
    if (!lyrics_ready || !lyrics_enabled || lyric_count == 0) {
        lyricsHide();
        return;
    }

    // Find current line (last line where time_ms <= pos_ms)
    int idx = -1;
    for (int i = 0; i < lyric_count; i++) {
        if (lyric_lines[i].time_ms <= pos_ms) {
            idx = i;
        } else {
            break;
        }
    }

    // No line yet (before first lyric)
    if (idx < 0) {
        lyricsHide();
        return;
    }

    int time_since_current = pos_ms - lyric_lines[idx].time_ms;

    // Past the last lyric — the song's words are done, so let the shelf go.
    if (idx == lyric_count - 1 && time_since_current > LYRIC_END_HOLD_MS) {
        lyricsHide();
        return;
    }

    // A long gap with more lyrics still to come - a bridge or a solo. Hold the
    // line rather than swapping the shelf out and straight back in; see
    // LYRIC_GAP_HOLD_MS for why this is not the same as the rule above.
    if (idx < lyric_count - 1) {
        int time_to_next = lyric_lines[idx + 1].time_ms - pos_ms;
        if (time_since_current >= LYRIC_GAP_HOLD_MS && time_to_next > 0) {
            lyricsHide();
            return;
        }
    }

    // Instant snap-in — cancel any ongoing fade-out
    lyricsShow();

    // Only update text when line changes
    if (idx == current_lyric_index) return;

    current_lyric_index = idx;

    // Snap text instantly (no fade-in on line change)
    lv_label_set_text(lbl_lyric_prev, idx > 0 ? lyric_lines[idx - 1].text : "");
    lv_label_set_text(lbl_lyric_current, lyric_lines[idx].text);
    lv_label_set_text(lbl_lyric_next, idx < lyric_count - 1 ? lyric_lines[idx + 1].text : "");

    // Colour the current line from the artwork — but ONLY for a theme whose
    // accents track the album. This runs on every line change, so for a flat
    // theme it was quietly overwriting the white the builder had set: the lyric
    // came out tinted by the sleeve a second after each line appeared, which is
    // the "it remains ambient" the white was supposed to fix.
    if (!themeUsesArtAccent()) return;

    // Vivid dominant colour: normalise to max=255, then floor at 200
    uint8_t r = (dominant_color >> 16) & 0xFF;
    uint8_t g = (dominant_color >> 8) & 0xFF;
    uint8_t b = dominant_color & 0xFF;
    int max_ch = max({(int)r, (int)g, (int)b});
    if (max_ch > 0) {
        r = (uint8_t)min(255, (int)r * 255 / max_ch);
        g = (uint8_t)min(255, (int)g * 255 / max_ch);
        b = (uint8_t)min(255, (int)b * 255 / max_ch);
    }
    r = max(r, (uint8_t)200);
    g = max(g, (uint8_t)200);
    b = max(b, (uint8_t)200);
    lv_obj_set_style_text_color(lbl_lyric_current, lv_color_make(r, g, b), 0);
}

const char* lyricsCurrentText() {
    if (!lyric_lines || !lyrics_ready) return "";
    if (current_lyric_index < 0 || current_lyric_index >= lyric_count) return "";
    return lyric_lines[current_lyric_index].text;
}

#if AURA_DEV_NAV
// Dev only (`nav lyrics`): a made-up song around the current position, so the
// reel can be watched on a track that has no synced lyrics. A long break after
// the fourth line brings the dots up.
void lyricsDevInject(void) {
    if (!lyric_lines) return;
    static const char* const L[] = {
        "Morning light across the kitchen floor",
        "Coffee cooling where you left it",
        "Radio low, a song I almost know",
        "And the window full of weather",
        "Every room remembers how we sang",
        "Even the quiet ones",
        "Turn it up, turn it up, the house is awake",
        "And the walls are humming back",
        "Hold the last note longer than you should",
        "Let it ring",
    };
    const int n = (int)(sizeof(L) / sizeof(L[0]));
    lyrics_ready = false;
    int t = lyrics_pos_ms + 1500;
    for (int i = 0; i < n; i++) {
        if (i == 4) t += 9000;
        lyric_lines[i].time_ms = t;
        strncpy(lyric_lines[i].text, L[i], MAX_LYRIC_TEXT - 1);
        lyric_lines[i].text[MAX_LYRIC_TEXT - 1] = '\0';
        t += 2600 + (i % 3) * 700;
    }
    lyric_count = n;
    current_lyric_index = -1;
    lyrics_gen++;
    lyrics_ready = true;
}
#endif

const char* lyricsLineText(int i) {
    if (!lyric_lines || !lyrics_ready || i < 0 || i >= lyric_count) return "";
    return lyric_lines[i].text;
}

int lyricsLineTimeMs(int i) {
    if (!lyric_lines || !lyrics_ready || i < 0 || i >= lyric_count) return 0;
    return lyric_lines[i].time_ms;
}

int lyricsPositionMs() {
    return lyrics_pos_ms;
}

void setLyricsVisible(bool show) {
    if (!lyrics_container) return;
    if (show && lyrics_ready && lyric_count > 0) {
        lv_obj_set_hidden(lyrics_container, false);
    } else {
        lv_obj_set_hidden(lyrics_container, true);
    }
}

void updateLyricsStatus() {
    extern lv_obj_t *lbl_lyrics_status;
    extern lv_obj_t *btn_lyrics;
    extern bool lyrics_enabled;

    // The header's LRC chip: lit when this track actually has synced lyrics to
    // show. Driven from here because this already runs every updateUI() tick and
    // is the one place that knows the fetch state.
    if (btn_lyrics && lv_obj_get_child_count(btn_lyrics)) {
        // Turned off in Settings > Appearance means the chip has nothing to report,
        // so it LEAVES rather than sitting there greyed out. It only ever said
        // "this track has synced lyrics", which is not a question worth asking
        // once the feature is off - and a permanently dim chip reads as a broken
        // control rather than an inactive indicator.
        // No early return here: the lbl_lyrics_status handling further down
        // still has to clear itself when disabled.
        lv_obj_set_hidden(btn_lyrics, !lyrics_enabled);

        const bool live = lyrics_enabled && lyrics_ready;
        lv_obj_set_style_text_color(lv_obj_get_child(btn_lyrics, 0),
                                    live ? themeAccentColor() : themeMutedColor(), 0);
        lv_obj_set_style_border_color(btn_lyrics,
                                      live ? themeAccentColor() : themeMutedColor(), 0);
        lv_obj_set_style_border_opa(btn_lyrics, live ? LV_OPA_COVER : LV_OPA_40, 0);
    }

    if (!lbl_lyrics_status) return;
    if (!lyrics_enabled) {
        lv_label_set_text(lbl_lyrics_status, "");  // Hide when disabled
        return;
    }

    if (lyrics_fetching) {
        // Animate dots: cycles "Fetching lyrics." → ".." → "..." every 500ms
        static const char* dot_frames[] = { ".", "..", "..." };
        int frame = (millis() / 500) % 3;
        lv_label_set_text_fmt(lbl_lyrics_status, "%s%s", tr("Fetching lyrics"), dot_frames[frame]);
        lv_obj_set_style_text_color(lbl_lyrics_status, COL_TEXT_FAINT, 0);
    } else if (lyrics_status_msg[0] != '\0' && lyrics_status_active &&
               (millis() - lyrics_status_start_ms) < LYRICS_STATUS_SHOW_MS) {
        // Show result status briefly after fetch completes (5 seconds)
        lv_label_set_text(lbl_lyrics_status, tr(lyrics_status_msg));
        lv_obj_set_style_text_color(lbl_lyrics_status, COL_TEXT_FAINT, 0);
    } else {
        lv_label_set_text(lbl_lyrics_status, "");
    }
}
