/**
 * Sonos Controller - Optimized for ESP32-P4
 * Uses HTTPClient for better connection handling
 */

#include "sonos_controller.h"
#include "battery.h"
#include "sleep_timer.h"      // format/parse under host test (test/test_sleep_timer)
#include "sonos_topology.h"   // parser under host test (test/test_topology)
#include "title_tidy.h"       // displayTrack rules under host test (test/test_title_tidy)
#include "config.h"
#include "ui_network_guard.h"
#include "dev_tools.h"      // DEV_TRACE: dev-tools builds only
#include <HTTPClient.h>
#include <esp_task_wdt.h>   // waitForQueueToFill() feeds the UI task watchdog
#include "lvgl.h"
#include "ui_common.h"
#include <new>  // placement new for PSRAM device array
#include "esp_memory_utils.h"  // esp_ptr_external_ram()
// Note: #include <lwip/sockets.h> removed — SO_LINGER (CONFIG_LWIP_SO_LINGER) is NOT
// compiled into the pioarduino pre-built ESP-IDF framework. sdkconfig.defaults has no
// effect on pre-compiled libs. lwip_setsockopt(fd, SO_LINGER) always returns -1.
// TCP teardowns use FIN → TIME_WAIT (120s, CONFIG_LWIP_TCP_MSL=60000ms, also fixed).
// The 16-slot PCB pool (CONFIG_LWIP_MAX_SOCKETS=16) is managed by tcp_kill_timewait()
// which auto-recycles oldest TIME_WAIT slot when pool is exhausted — no crash.

// Command debounce tracking
static uint32_t lastCommandTime = 0;

// Encode string for XML/SOAP transport
static void encodeXML(String& s) {
    s.replace("&", "&amp;");
    s.replace("<", "&lt;");
    s.replace(">", "&gt;");
    s.replace("\"", "&quot;");
}

SonosController::SonosController() {
    // Keep constructor minimal - global objects are constructed before setup(),
    // before PSRAM is guaranteed initialized. Allocation happens in begin().
    devices = nullptr;
    deviceCount = 0;
    currentDeviceIndex = -1;
    deviceMutex = NULL;
    commandQueue = NULL;
    uiUpdateQueue = NULL;
    networkTaskHandle = NULL;
    pollingTaskHandle = NULL;
    networkTaskStack  = nullptr;
    pollingTaskStack  = nullptr;
}

SonosController::~SonosController() {
    if (networkTaskHandle) vTaskDelete(networkTaskHandle);
    if (pollingTaskHandle) vTaskDelete(pollingTaskHandle);
    if (deviceMutex) vSemaphoreDelete(deviceMutex);
    if (commandQueue) vQueueDelete(commandQueue);
    if (uiUpdateQueue) vQueueDelete(uiUpdateQueue);

    // Explicitly call destructors (frees String heap allocations) then free PSRAM block
    if (devices) {
        for (int i = 0; i < MAX_SONOS_DEVICES; i++) {
            devices[i].~SonosDevice();
        }
        heap_caps_free(devices);
        devices = nullptr;
    }
}

void SonosController::begin() {
    // Allocate devices array in PSRAM here (not in constructor) - PSRAM is
    // guaranteed initialized by the time begin() is called from setup().
    // Keeps ~112KB out of DMA-capable SRAM, preventing SDIO RX buffer exhaustion.
    devices = (SonosDevice*)heap_caps_malloc(
        MAX_SONOS_DEVICES * sizeof(SonosDevice), MALLOC_CAP_SPIRAM);
    if (!devices) {
        // Fallback: DRAM (should never happen with 32MB PSRAM)
        Serial.println("[SONOS] WARNING: PSRAM unavailable, falling back to DRAM for devices");
        devices = (SonosDevice*)heap_caps_malloc(
            MAX_SONOS_DEVICES * sizeof(SonosDevice), MALLOC_CAP_8BIT);
    }
    if (devices) {
        // Placement new: runs constructors on all String members (initialises to empty)
        for (int i = 0; i < MAX_SONOS_DEVICES; i++) {
            new (&devices[i]) SonosDevice();
        }
        Serial.printf("[SONOS] Devices array: %u bytes in %s\n",
            (unsigned)(MAX_SONOS_DEVICES * sizeof(SonosDevice)),
            esp_ptr_external_ram(devices) ? "PSRAM" : "DRAM");
    } else {
        Serial.println("[SONOS] FATAL: Could not allocate devices array - discovery disabled");
    }

    deviceMutex = xSemaphoreCreateMutex();
    commandQueue = xQueueCreate(SONOS_CMD_QUEUE_SIZE, sizeof(CommandRequest_t));
    uiUpdateQueue = xQueueCreate(SONOS_UI_QUEUE_SIZE, sizeof(UIUpdate_t));
    prefs.begin("sonos", false);
    Serial.println("[SONOS] SonosController initialized");
}

void SonosController::startTasks() {
    if (networkTaskHandle == NULL) {
        if (!networkTaskStack)
            networkTaskStack = (StackType_t*)heap_caps_malloc(SONOS_NET_TASK_STACK, MALLOC_CAP_SPIRAM);
        if (networkTaskStack) {
            networkTaskHandle = xTaskCreateStaticPinnedToCore(
                networkTaskFunction, "SonosNet", SONOS_NET_TASK_STACK / sizeof(StackType_t),
                this, SONOS_NET_TASK_PRIORITY, networkTaskStack, &networkTaskTCB, 1);
        } else {
            Serial.println("[SONOS] Net PSRAM stack alloc failed — using internal SRAM");
            xTaskCreatePinnedToCore(networkTaskFunction, "SonosNet", SONOS_NET_TASK_STACK,
                                    this, SONOS_NET_TASK_PRIORITY, &networkTaskHandle, 1);
        }
    }
    if (pollingTaskHandle == NULL) {
        if (!pollingTaskStack)
            pollingTaskStack = (StackType_t*)heap_caps_malloc(SONOS_POLL_TASK_STACK, MALLOC_CAP_SPIRAM);
        if (pollingTaskStack) {
            pollingTaskHandle = xTaskCreateStaticPinnedToCore(
                pollingTaskFunction, "SonosPoll", SONOS_POLL_TASK_STACK / sizeof(StackType_t),
                this, SONOS_POLL_TASK_PRIORITY, pollingTaskStack, &pollingTaskTCB, 1);
        } else {
            Serial.println("[SONOS] Poll PSRAM stack alloc failed — using internal SRAM");
            xTaskCreatePinnedToCore(pollingTaskFunction, "SonosPoll", SONOS_POLL_TASK_STACK,
                                    this, SONOS_POLL_TASK_PRIORITY, &pollingTaskHandle, 1);
        }
    }
    Serial.println("[SONOS] Background tasks started");
}

// ============================================================================
// Discovery - Implemented in sonos_discovery.cpp
// ============================================================================

SonosDevice* SonosController::getDevice(int index) {
    if (index >= 0 && index < deviceCount) return &devices[index];
    return nullptr;
}

SonosDevice* SonosController::getCurrentDevice() {
    // Use local copy to prevent TOCTOU (time-of-check-time-of-use) race
    // Reading int is atomic on 32-bit systems, so no mutex needed for performance
    int index = currentDeviceIndex;
    if (index >= 0 && index < deviceCount) {
        return &devices[index];
    }
    return nullptr;
}

void SonosController::selectDevice(int index) {
    if (index >= 0 && index < deviceCount) {
        currentDeviceIndex = index;
        devices[index].connected = true;
        sleepPollNow = true;   // the sleep timer reading was for the old room (issue #173)
        Serial.printf("[SONOS] Selected: %s\n", devices[index].ip.toString().c_str());

        // Cache the selected device for fast boot next time
        cacheSelectedDevice();
    }
}

// ============================================================================
// SOAP Request - Faster timeout
// ============================================================================
String SonosController::sendSOAP(const char* service, const char* action, const char* args) {
    return sendSOAP(getCurrentDevice(), service, action, args);
}

// H-7: explicit-target overload. Group ops (joinGroup/leaveGroup/updateGroupInfo) call
// this to address a specific speaker WITHOUT mutating the shared currentDeviceIndex —
// the polling task reads that index concurrently, so a transient swap made it fire SOAPs
// at the wrong speaker. dev->ip and the dev->errorCount/connected bookkeeping below all
// correctly apply to whichever device is targeted.
String SonosController::sendSOAP(SonosDevice* dev, const char* service, const char* action,
                                 const char* args, int* out_code, uint32_t timeout_ms) {
    if (!dev) return "";

    // Validate args size to prevent buffer overflow. The envelope wrapper below is
    // ~285 bytes including the service and action names, so the limit is sized to
    // leave comfortable room inside body[].
    //
    // This was 1600 against a 2048-byte body, which was fine only because the
    // callers with large payloads truncated their own args into a 1024-byte
    // buffer first — they were sending malformed XML and Sonos rejected it. Once
    // playURI() and playContainer() were fixed to build complete args, real
    // payloads turned out to reach ~1900 bytes: a music-service favourite carries
    // its full DIDL, and a local file carries a long NAS path. Both were then
    // refused here instead (issue #125).
    size_t args_len = strlen(args);
    if (args_len > SOAP_MAX_ARGS) {
        Serial.printf("[SONOS] ERROR: SOAP args too large for %s.%s (%u bytes, max %u)\n",
                      service, action, (unsigned)args_len, (unsigned)SOAP_MAX_ARGS);
        return "";
    }

    // PRE-WAIT: general 200ms cooldown only. SOAP is plain HTTP — it does NOT need the
    // HTTPS cooldown (SDIO_HTTPS_COOLDOWN_MS = 3s). That cooldown was preventing SOAPs
    // from firing for 3s after every lyrics fetch → SDIO DMA idled → pkt_rxbuff :928
    // overflow when the next art download started on a cold DMA.
    // mbedTLS DMA buffers from lyrics HTTPS are irrelevant to plain HTTP SOAP traffic.
    // TCP FIN-ACKs from a prior HTTPS session drain within the 200ms general cooldown.
    if (last_network_end_ms > 0) {
        unsigned long elapsed = millis() - last_network_end_ms;
        if (elapsed < SDIO_GENERAL_COOLDOWN_MS) {
            vTaskDelay(pdMS_TO_TICKS(SDIO_GENERAL_COOLDOWN_MS - elapsed));
        }
    }

    // Acquire network_mutex to serialize WiFi access
    if (!xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS))) {
        // Say which of the two this is. A clock photo holding the radio is
        // expected and self-corrects on the next cycle; anything else is not.
        //
        // The polling task checks the suppression flags ONCE per cycle and then
        // issues two SOAPs (GetPositionInfo, then GetTransportInfo). clockBgTask
        // raises clock_photo_in_progress after its cooldown, which can land
        // between those two - so the second one waits out
        // NETWORK_MUTEX_TIMEOUT_MS and lands here. That is why a photo cycle
        // logs one or two of these and never more. Nothing is broken by it:
        // errorCount and connected are deliberately left alone below, so the
        // device is not marked down; one poll cycle is skipped and the next
        // runs 300ms later, while the clock is on screen anyway.
        //
        // Closing it properly means re-checking between the two SOAPs, which is
        // the polling hot path - its own change, not a drive-by here.
        if (clock_photo_in_progress) {
            Serial.println("[SOAP] Deferred - clock photo has the radio (expected)");
        } else {
            // Name the holder: "nothing reacts" is a task sitting on this mutex.
            TaskHandle_t holder = xSemaphoreGetMutexHolder(network_mutex);
            Serial.printf("[SOAP] %s.%s: network mutex busy for %dms (held by %s) - request failed\n",
                          service, action, NETWORK_MUTEX_TIMEOUT_MS,
                          holder ? pcTaskGetName(holder) : "?");
        }
        // Nothing was sent, so say that rather than leaving the last call's code.
        if (out_code) *out_code = SOAP_NOT_SENT;
        return "";
    }

    // POST-MUTEX re-check: another task may have used the network while we waited.
    // General 200ms only — no HTTPS cooldown (see pre-wait comment above).
    {
        unsigned long elapsed = millis() - last_network_end_ms;
        if (last_network_end_ms > 0 && elapsed < SDIO_GENERAL_COOLDOWN_MS) {
            vTaskDelay(pdMS_TO_TICKS(SDIO_GENERAL_COOLDOWN_MS - elapsed));
        }
    }

    // ── Request construction — MUST stay inside the mutex ─────────────────────
    // These buffers are static to avoid ~2.9KB of stack on each of the three task
    // stacks that call sendSOAP(), which makes them SHARED state. sendSOAP() runs
    // concurrently on mainAppTask (browse/groups/play), pollingTask and networkTask,
    // so building them before the mutex allowed one task to overwrite another's body
    // during the cooldown/mutex wait — e.g. a user's Next command being POSTed with a
    // GetPositionInfo body under a Next SOAPAction (command silently lost). Everything
    // below reads these buffers, so it all belongs under the lock.
    static char url[256];
    static char body[SOAP_BODY_SIZE];  // envelope + args; see SOAP_MAX_ARGS
    static char soapAction[256];
    static char soapActionHeader[280];
    static char custom_endpoint[128];
    const char* endpoint;

    // Determine endpoint (no String allocation).
    //
    // EXACT comparison, deliberately not strstr(): "GroupRenderingControl" CONTAINS
    // "RenderingControl", so a substring test silently routed group calls to
    // /MediaRenderer/RenderingControl/Control — the per-speaker endpoint — and the
    // group action then failed for reasons that looked nothing like the cause.
    // Any new service added here must be matched exactly for the same reason.
    if (strcmp(service, "AVTransport") == 0) {
        endpoint = "/MediaRenderer/AVTransport/Control";
    } else if (strcmp(service, "RenderingControl") == 0) {
        endpoint = "/MediaRenderer/RenderingControl/Control";
    } else if (strcmp(service, "GroupRenderingControl") == 0) {
        endpoint = "/MediaRenderer/GroupRenderingControl/Control";
    } else if (strcmp(service, "ContentDirectory") == 0) {
        endpoint = "/MediaServer/ContentDirectory/Control";
    } else if (strcmp(service, "ZoneGroupTopology") == 0) {
        // NOT under /MediaRenderer — the topology service sits at the device root.
        endpoint = "/ZoneGroupTopology/Control";
    } else {
        // Fallback - build endpoint in buffer
        snprintf(custom_endpoint, sizeof(custom_endpoint), "/MediaRenderer/%s/Control", service);
        endpoint = custom_endpoint;
    }

    // Build URL without String concatenation
    snprintf(url, sizeof(url), "http://%s:1400%s", dev->ip.toString().c_str(), endpoint);

    // Build SOAP body without String concatenation
    snprintf(body, sizeof(body),
        "<?xml version=\"1.0\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:%s xmlns:u=\"urn:schemas-upnp-org:service:%s:1\">%s</u:%s>"
        "</s:Body></s:Envelope>",
        action, service, args, action);

    // Build SOAPAction header (quoted form built straight after)
    snprintf(soapAction, sizeof(soapAction), "urn:schemas-upnp-org:service:%s:1#%s", service, action);
    snprintf(soapActionHeader, sizeof(soapActionHeader), "\"%s\"", soapAction);

    // Fresh HTTPClient per request — Sonos's embedded HTTP server does not support
    // HTTP/1.1 keep-alive (persistent connections cause -1 / connection-refused errors).
    HTTPClient http;
    http.begin(url);
    // SOAP_TIMEOUT_MS, or SOAP_TRANSPORT_TIMEOUT_MS for a single user transport
    // command (config.h says why only those). 6s outlasts NETWORK_MUTEX_TIMEOUT_MS
    // (5s), so a poll queued behind a slow Play can give up with "mutex busy";
    // that path leaves errorCount alone and the next poll follows 300ms later,
    // whereas a Play that times out here counts toward the disconnect below.
    http.setTimeout(timeout_ms);
    http.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
    // Tell Sonos to close the connection after the response. Sonos already does this
    // (no keep-alive per comment above), but making it explicit ensures the server
    // sends its FIN immediately after the response body → FIN-wait loop (below) reliably
    // detects CLOSE_WAIT → passive close → zero DMA cost per SOAP.
    http.addHeader("Connection", "close");
    http.addHeader("SOAPAction", soapActionHeader);

    int code = http.POST(body);
    // Recorded before anything can fail: every path below returns an empty String
    // for a failure, so this is the only thing that tells a caller a 500 apart
    // from a timeout we stopped waiting for (issue #169). Per call, written under
    // network_mutex: a shared "last code" member was tried and the polling task
    // overwrote it the instant the mutex was given back (see playContainer()).
    if (out_code) *out_code = code;
    String response = "";  // Keep String for return value (used by callers)

    if (code == 200) {
        response = http.getString();
        dev->errorCount = 0;
        dev->connected = true;
    } else if (code == 500) {
        // Sonos returns 500 during source transitions (e.g. radio switching)
        // This is transient - don't count as error.
        // Read and discard the 500 response body: this lets the server send its FIN
        // alongside/after the body → we reach CLOSE_WAIT → passive close → no TIME_WAIT.
        // The body is the UPnP fault; its <errorCode> says why (701: nothing to play).
        String fault = http.getString();
        last_transient_500_ms = millis();  // arm 3s storm gate in art task pre-wait (unthrottled)
        // Throttle logging to avoid spam (only log first 500 in a burst)
        static unsigned long last_500_log = 0;
        if (millis() - last_500_log > 2000) {  // 2s throttle
            Serial.printf("[SOAP] Transient 500 for %s.%s (UPnP %d) | adlp=%d heap=%u dma=%u\n",
                service, action, (int)extractXML(fault, "errorCode").toInt(),
                (int)art_download_in_progress,
                heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                heap_caps_get_free_size(MALLOC_CAP_DMA));
            last_500_log = millis();
        }
    } else {
        Serial.printf("[SOAP] HTTP error %d for %s.%s\n", code, service, action);
        dev->errorCount++;
        // Only disconnect after multiple consecutive errors
        // This handles temporary network issues during source changes
        if (code == -1) {
            // Connection refused - immediate disconnect
            if (dev->connected) {
                Serial.printf("[SONOS] Device disconnected (connection refused)\n");
            }
            dev->connected = false;
            dev->errorCount = 10;
        } else if (code == -11) {
            // Timeout - might be temporary (source change), need 3 consecutive timeouts
            if (dev->errorCount >= 3) {
                if (dev->connected) {
                    Serial.printf("[SONOS] Device disconnected (repeated timeouts)\n");
                }
                dev->connected = false;
            }
        } else if (dev->errorCount > 5) {
            if (dev->connected) {
                Serial.println("[SONOS] Device disconnected (too many errors)");
            }
            dev->connected = false;
        }
    }

    // Passive close: wait up to 100ms for server's FIN to arrive.
    // With Connection:close header, Sonos sends FIN immediately after response body.
    // stream->connected() = false once lwIP receives FIN → we're in CLOSE_WAIT.
    // http.end() from CLOSE_WAIT → LAST_ACK → CLOSED: server enters TIME_WAIT, not us.
    // Result: zero DMA cost per SOAP. 100ms (was 20ms) gives more margin for Sonos FINs.
    // Fallback: if no FIN in 100ms → active close (TIME_WAIT on our side, ~400B PCB DMA).
    // DMA savings: even 50% passive-close success at 1 SOAP/300ms = ~3KB DMA saved per 300ms.
    if (code == 200 || code == 500) {
        if (WiFiClient* s = http.getStreamPtr()) {
            for (int i = 0; i < 100 && s->connected(); i++)
                vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

    // Measure DMA delta across http.end() to track per-SOAP PCB cost.
    // Passive close (FIN already received → CLOSE_WAIT): delta ≈ 0, no TIME_WAIT.
    // Active close fallback (no FIN in 5ms): delta ~6KB, TIME_WAIT on our side.
    size_t dma_pre_end = heap_caps_get_free_size(MALLOC_CAP_DMA);
    http.end();
    vTaskDelay(pdMS_TO_TICKS(1));  // allow lwIP to process RST/FIN synchronously
    size_t dma_post_end = heap_caps_get_free_size(MALLOC_CAP_DMA);

    // Per-SOAP DMA tracking: detects gradual DMA depletion from TIME_WAIT PCBs.
    // Logs: every SOAP when DMA < 50KB (danger zone), else every 50 SOAPs.
    {
        static size_t session_start_dma = 0;
        static int soap_count = 0;
        if (session_start_dma == 0) session_start_dma = dma_post_end;
        soap_count++;
        int delta_end  = (int)((long)dma_post_end  - (long)dma_pre_end);
        int delta_sess = (int)((long)dma_post_end  - (long)session_start_dma);
        if (dma_post_end < 50000 || delta_end < -2048 || soap_count % 10 == 0) {
            DMA_LOG("[SOAP/DMA] #%d: pre=%uKB post=%uKB delta=%+dB session=%+dKB\n",
                          soap_count,
                          (unsigned)dma_pre_end/1024, (unsigned)dma_post_end/1024,
                          delta_end, delta_sess/1024);
        }
    }

    // Update timestamp before releasing mutex (for SDIO cooldown tracking)
    last_network_end_ms = millis();

    // Release network mutex after HTTP operation completes
    xSemaphoreGive(network_mutex);

    return response;
}

// ============================================================================
// Helpers
// ============================================================================
int SonosController::timeToSeconds(const String& time) {
    if (time.length() == 0) return 0;

    int h = 0, m = 0, s = 0;
    int c1 = time.indexOf(':');
    int c2 = (c1 > 0) ? time.indexOf(':', c1 + 1) : -1;

    if (c1 > 0 && c2 > c1) {
        // Format: H:MM:SS or HH:MM:SS
        h = constrain(time.substring(0, c1).toInt(), 0, 99);
        m = constrain(time.substring(c1 + 1, c2).toInt(), 0, 59);
        s = constrain(time.substring(c2 + 1).toInt(), 0, 59);
    } else if (c1 > 0) {
        // Format: M:SS or MM:SS
        m = constrain(time.substring(0, c1).toInt(), 0, 59);
        s = constrain(time.substring(c1 + 1).toInt(), 0, 59);
    }
    return h * 3600 + m * 60 + s;
}

// Extract XML tag value - searches entire string
String SonosController::extractXML(const String& xml, const char* tag) {
    return extractXMLRange(xml, tag, 0, xml.length());
}

// Extract XML tag value within a range - avoids substring copy for nested searches
String SonosController::extractXMLRange(const String& xml, const char* tag, int rangeStart, int rangeEnd) {
    // Build tags on stack to avoid heap allocations
    char startTag[64], endTag[64], attrTag[64];
    snprintf(startTag, sizeof(startTag), "<%s>", tag);
    snprintf(endTag, sizeof(endTag), "</%s>", tag);
    snprintf(attrTag, sizeof(attrTag), "<%s ", tag);

    // Search only within the specified range
    int start = xml.indexOf(startTag, rangeStart);
    if (start < 0 || start >= rangeEnd) {
        // Try with attributes
        start = xml.indexOf(attrTag, rangeStart);
        if (start < 0 || start >= rangeEnd) return "";
        start = xml.indexOf(">", start);
        if (start < 0 || start >= rangeEnd) return "";
        start++;
    } else {
        start += strlen(startTag);
    }

    int end = xml.indexOf(endTag, start);
    if (end < 0 || end > rangeEnd) return "";

    return xml.substring(start, end);
}

String SonosController::decodeHTML(String text) {
    // Optimized single-pass replacement using lookup table
    // Reserve space to avoid multiple reallocations
    text.reserve(text.length() + 10);

    // Lookup table for replacements (pattern -> replacement)
    static const struct { const char* from; const char* to; } replacements[] = {
        // HTML entities (most common first)
        {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"},

        // URL-encoded
        {"%3a", ":"}, {"%3A", ":"}, {"%2f", "/"}, {"%2F", "/"}, {"%3f", "?"}, {"%3F", "?"},
        {"%3d", "="}, {"%3D", "="}, {"%26", "&"},

        // Numeric HTML entities -> the real UTF-8 character.
        // These used to transliterate accents away (é -> e) because LVGL's built-in
        // Montserrat is ASCII-only and anything else drew a tofu box. The text fonts
        // now carry a Latin-1 / Latin-Ext-A fallback (see ui_fonts.h), so decode
        // properly instead of destroying the spelling — "Beyoncé" not "Beyonce".
        {"&#xe9;", "\xC3\xA9"}, {"&#xE9;", "\xC3\xA9"}, {"&#xe8;", "\xC3\xA8"}, {"&#xE8;", "\xC3\xA8"},
        {"&#xea;", "\xC3\xAA"}, {"&#xEA;", "\xC3\xAA"}, {"&#xe0;", "\xC3\xA0"}, {"&#xE0;", "\xC3\xA0"},
        {"&#xe2;", "\xC3\xA2"}, {"&#xE2;", "\xC3\xA2"}, {"&#xf4;", "\xC3\xB4"}, {"&#xF4;", "\xC3\xB4"},
        {"&#xf9;", "\xC3\xB9"}, {"&#xF9;", "\xC3\xB9"}, {"&#xfb;", "\xC3\xBB"}, {"&#xFB;", "\xC3\xBB"},
        {"&#xee;", "\xC3\xAE"}, {"&#xEE;", "\xC3\xAE"}, {"&#xe7;", "\xC3\xA7"}, {"&#xE7;", "\xC3\xA7"},
        {"&#xf1;", "\xC3\xB1"}, {"&#xF1;", "\xC3\xB1"},

        // Numeric HTML entities (decimal)
        {"&#233;", "\xC3\xA9"}, {"&#232;", "\xC3\xA8"}, {"&#234;", "\xC3\xAA"}, {"&#224;", "\xC3\xA0"},
        {"&#226;", "\xC3\xA2"}, {"&#244;", "\xC3\xB4"}, {"&#249;", "\xC3\xB9"}, {"&#251;", "\xC3\xBB"},
        {"&#238;", "\xC3\xAE"}, {"&#231;", "\xC3\xA7"}, {"&#241;", "\xC3\xB1"},

        // NOTE: raw 2-byte UTF-8 accented characters are deliberately NOT rewritten
        // any more — they pass straight through to the font, which can now draw them.

        // UTF-8 smart punctuation (3-byte). Still folded to ASCII: these live in the
        // General Punctuation block (U+2000-206F), outside the fallback font's range.
        {"\xE2\x80\x98", "'"}, {"\xE2\x80\x99", "'"}, {"\xE2\x80\x9C", "\""},
        {"\xE2\x80\x9D", "\""}, {"\xE2\x80\x93", "-"}, {"\xE2\x80\x94", "--"},
        {"\xE2\x80\xA6", "..."},
        {"\xE2\x80\x9A", "'"},  {"\xE2\x80\x9B", "'"},   // low / reversed single quote
        {"\xE2\x80\x9E", "\""}, {"\xE2\x80\x9F", "\""},  // low / reversed double quote
        {"\xE2\x80\xB2", "'"},  {"\xE2\x80\xB3", "\""},  // prime, double prime
        {"\xE2\x80\x90", "-"},  {"\xE2\x80\x91", "-"},   // hyphen, non-breaking hyphen
        {"\xE2\x80\x92", "-"},  {"\xE2\x80\x95", "-"},   // figure dash, horizontal bar
        {"\xE2\x88\x92", "-"},                            // U+2212 minus sign

        // Special spaces and separators (Apple Music uses these in station names)
        {"\xC2\xA0", " "},       // Non-breaking space (U+00A0)
        {"\xE2\x80\x82", " "},   // En space (U+2002)
        {"\xE2\x80\x83", " "},   // Em space (U+2003)
        {"\xE2\x80\x89", " "},   // Thin space (U+2009)
        {"\xE2\x80\x8B", ""},    // Zero-width space (U+200B) - remove
        {"\xE2\x80\x8C", ""},    // Zero-width non-joiner (U+200C) - remove
        {"\xE2\x80\x8D", ""},    // Zero-width joiner (U+200D) - remove
        {"\xEF\xBB\xBF", ""}     // BOM (U+FEFF) - remove
    };

    // Single pass through replacements
    for (const auto& r : replacements) {
        text.replace(r.from, r.to);
    }

    return text;
}

// ============================================================================
// Playback Commands - With debounce
// ============================================================================
void SonosController::play() {
    CommandRequest_t cmd = { CMD_PLAY, 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::pause() {
    CommandRequest_t cmd = { CMD_PAUSE, 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::next() {
    uint32_t now = millis();
    if (now - lastCommandTime < SONOS_DEBOUNCE_MS) return;
    lastCommandTime = now;
    
    CommandRequest_t cmd = { CMD_NEXT, 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::previous() {
    uint32_t now = millis();
    if (now - lastCommandTime < SONOS_DEBOUNCE_MS) return;
    lastCommandTime = now;
    
    CommandRequest_t cmd = { CMD_PREV, 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::seek(int seconds) {
    CommandRequest_t cmd = { CMD_SEEK, seconds };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::setVolume(int vol) {
    vol = constrain(vol, 0, 100);
    CommandRequest_t cmd = { CMD_SET_VOLUME, vol };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::setDeviceVolume(int deviceIndex, int vol) {
    vol = constrain(vol, 0, 100);
    CommandRequest_t cmd = { CMD_SET_DEVICE_VOLUME, vol, deviceIndex };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::setRoomVolume(int deviceIndex, int vol) {
    vol = constrain(vol, 0, 100);
    CommandRequest_t cmd = { CMD_SET_ROOM_VOLUME, vol, deviceIndex };
    if (xQueueSend(commandQueue, &cmd, 0) != pdTRUE)
        Serial.println("[GVOL] Command queue full - room volume not sent");
}

void SonosController::readRoomVolumes(uint32_t mask, bool forget) {
    if (!deviceMutex || xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        Serial.println("[GVOL] Room volumes not read: device lock busy");
        return;
    }
    uint32_t skipped = 0;
    for (int i = 0; i < MAX_SONOS_DEVICES; i++) {
        if (!(mask & (1UL << i))) continue;
        if (forget) {
            roomVolIp[i] = 0;
            roomVolFailIp[i] = 0;
        } else if (roomVolFailIp[i] != 0 && i < deviceCount &&
                   roomVolFailIp[i] == (uint32_t)devices[i].ip) {
            skipped |= 1UL << i;     // no answer last time: not again until the drawer reopens
        }
    }
    mask &= ~skipped;
    roomVolPending = mask;
    roomVolBatchMs = millis();
    xSemaphoreGive(deviceMutex);
    if (skipped)
        Serial.printf("[GVOL] Skipping %d room(s) that gave no answer last time (rooms 0x%08lx)"
                      " - reopen Rooms to try them again\n",
                      __builtin_popcount(skipped), (unsigned long)skipped);
    if (!mask) return;
    Serial.printf("[GVOL] Reading %d room volume(s), one at a time (rooms 0x%08lx)\n",
                  __builtin_popcount(mask), (unsigned long)mask);
    queueRoomVolumeRead();
}

// At most one CMD_READ_ROOM_VOLUMES waits in the queue, so a 5-room group takes
// one slot of the 10, not five, and a Play tapped meanwhile waits behind one
// GetVolume at most. processCommand() clears the stamp as it takes the command.
void SonosController::queueRoomVolumeRead() {
    const uint32_t q = roomVolQueuedMs;
    if (q != 0 && millis() - q < ROOM_VOL_QUEUED_STALE_MS) return;
    CommandRequest_t cmd = { CMD_READ_ROOM_VOLUMES, 0, 0 };
    if (xQueueSend(commandQueue, &cmd, 0) == pdTRUE) {
        const uint32_t now = millis();
        roomVolQueuedMs = now ? now : 1;
    } else {
        Serial.println("[GVOL] Command queue full - room volumes not read this time");
    }
}

void SonosController::clearQueue() {
    CommandRequest_t cmd = { CMD_CLEAR_QUEUE, 0, 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::setSleepTimer(int seconds) {
    if (seconds < 0) seconds = 0;
    if (seconds > sleep_timer::MAX_SECONDS) seconds = sleep_timer::MAX_SECONDS;
    // Show it straight away. The network task then arms the speaker and reads
    // back what it really holds, which corrects this if the call went nowhere.
    SonosDevice* dev = getCurrentDevice();
    if (dev) {
        sleepSetMs      = millis();
        sleepReadMs     = sleepSetMs;
        sleepLeftAtRead = seconds;
        sleepForIp      = (uint32_t)dev->ip;
    }
    CommandRequest_t cmd = { CMD_SET_SLEEP_TIMER, seconds, 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

int SonosController::sleepTimerRemaining() {
    SonosDevice* dev = getCurrentDevice();
    const int32_t left = sleepLeftAtRead;
    if (!dev || left < 0 || sleepForIp != (uint32_t)dev->ip) return -1;
    const int32_t gone = (int32_t)((millis() - sleepReadMs) / 1000);
    return left > gone ? (int)(left - gone) : 0;
}

void SonosController::setMute(bool mute) {
    // Stamped at the tap, before the command is even queued: a mute reading
    // already on its way back from the speaker describes the state this tap is
    // about to change, and updateMute() has to drop it.
    muteSetMs = millis();
    CommandRequest_t cmd = { CMD_SET_MUTE, mute ? 1 : 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::setShuffle(bool enable) {
    CommandRequest_t cmd = { CMD_SET_SHUFFLE, enable ? 1 : 0 };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::setRepeat(const char* mode) {
    int v = 0;
    if (strcmp(mode, "ONE") == 0) v = 1;
    else if (strcmp(mode, "ALL") == 0) v = 2;
    CommandRequest_t cmd = { CMD_SET_REPEAT, v };
    xQueueSend(commandQueue, &cmd, 0);
}

void SonosController::playQueueItem(int index) {
    // index is 1-based queue position
    CommandRequest_t cmd = { CMD_PLAY_QUEUE_ITEM, index };
    xQueueSend(commandQueue, &cmd, 0);
}

String SonosController::browseContent(const char* objectID, int startIndex, int count) {
    // Use static buffer to avoid String concatenation
    static char args[512];
    snprintf(args, sizeof(args),
        "<ObjectID>%s</ObjectID>"
        "<BrowseFlag>BrowseDirectChildren</BrowseFlag>"
        "<Filter>*</Filter>"
        "<StartingIndex>%d</StartingIndex>"
        "<RequestedCount>%d</RequestedCount>"
        "<SortCriteria></SortCriteria>",
        objectID, startIndex, count);

    String resp = sendSOAP("ContentDirectory", "Browse", args);

    // Extract and decode DIDL. Auto-retry once on empty response (HTTP 500 transient).
    String didl = extractXML(resp, "Result");
    if (didl.length() == 0 && resp.length() == 0) {
        Serial.printf("[BROWSE] Empty response for %s — retrying\n", objectID);
        vTaskDelay(pdMS_TO_TICKS(500));
        resp = sendSOAP("ContentDirectory", "Browse", args);
        didl = extractXML(resp, "Result");
    }
    didl = decodeHTMLEntities(didl);

    return didl;
}

bool SonosController::playURI(const char* uri, const char* metadata) {
    SonosDevice* dev = getCurrentDevice();
    if (!dev || !dev->connected) {
        Serial.println("[PLAY] Device not available");
        return false;
    }

    String metaEncoded = String(metadata);
    encodeXML(metaEncoded);

    // The URI needs escaping as much as the metadata does: service track URIs
    // carry query strings ("...?sid=284&flags=8&sn=2") and a literal & inside
    // <CurrentURI> breaks the SOAP envelope, which the player rejects with
    // UPnP 402. Same bug that stopped containers playing — it reaches any track
    // opened from a music service rather than the local library.
    String uriEncoded = String(uri);
    encodeXML(uriEncoded);

    // String rather than a fixed buffer: URI and metadata together are unbounded,
    // and a truncated SOAP body fails as malformed XML instead of as an error.
    String args = String("<InstanceID>0</InstanceID>")
                + "<CurrentURI>" + uriEncoded + "</CurrentURI>"
                + "<CurrentURIMetaData>" + metaEncoded + "</CurrentURIMetaData>";

    String resp = sendSOAP(transportTarget(), "AVTransport", "SetAVTransportURI", args.c_str());

    if (resp.length() > 0 && resp.indexOf("Fault") < 0) {
        // Auto-play after setting URI
        vTaskDelay(pdMS_TO_TICKS(200));
        play();
        return true;
    }

    return false;
}

// Should a failed AddURIToQueue be sent again? (issue #169)
//
// Retry only what provably never reached the speaker, or what it refused: the
// HTTPClient transport errors -1 to -4, any HTTP status of 400 and up, or a
// SOAP Fault in an otherwise-good response. Everything else - a read timeout,
// a lost connection, some code neither of us has seen yet - may well have been
// carried out, and AddURIToQueue is not idempotent, so it waits on the queue
// instead. Listing what is safe to repeat rather than what is not means a new
// code costs at most a 15s wait, never a playlist enqueued twice.
static bool enqueueShouldRetry(int http_code, const String& resp) {
    if (resp.indexOf("Fault") >= 0)          return true;   // the speaker refused it
    if (http_code >= 400)                    return true;   // 500 and friends
    // The mutex timed out, so this one demonstrably never reached the speaker:
    // repeating it cannot duplicate anything.
    if (http_code == SonosController::SOAP_NOT_SENT) return true;
    return http_code <= -1 && http_code >= -4;              // never left the panel
}

// Did the AddURIToQueue we stopped waiting for actually land? (issue #169)
//
// Both callers empty the queue immediately before enqueuing, so a non-empty
// queue can only be the work of that call. That makes the queue a far better
// answer than a longer HTTP timeout would be: the mutex is released between
// polls, so album art and the polling task keep their turn while the speaker
// finishes expanding the playlist.
//
// Returns the track count as soon as it is non-zero - the question is whether
// the call landed, not how many tracks arrived, and the speaker goes on filling
// the queue while playback starts.
int SonosController::waitForQueueToFill(uint32_t timeout_ms) {
    const uint32_t start = millis();
    while (millis() - start < timeout_ms) {
        // This runs on the UI task from the Browse tap handler, and that task is
        // subscribed to the 30s task watchdog. Nothing else feeds it while we sit
        // here: the whole sequence - the switch-to-queue retries, the clear, the
        // add that timed out, then these checks - can outlast the watchdog on a
        // struggling speaker and reboot the panel. Feed it on every pass.
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(SONOS_ENQUEUE_SETTLE_POLL_MS));

        // Browse Q:0, NOT GetMediaInfo. Both callers carry on even when the
        // switch to the queue transport failed, and NrTracks then describes
        // whatever is actually playing - a radio stream, the previous queue -
        // rather than the queue we just filled. TotalMatches always counts the
        // queue itself, so it cannot answer about the wrong thing. Same call
        // updateQueue() makes; RequestedCount 0 asks for the count alone.
        String resp = sendSOAP(transportTarget(), "ContentDirectory", "Browse",
                               "<ObjectID>Q:0</ObjectID>"
                               "<BrowseFlag>BrowseDirectChildren</BrowseFlag>"
                               "<Filter>dc:title</Filter>"
                               "<StartingIndex>0</StartingIndex>"
                               "<RequestedCount>0</RequestedCount>"
                               "<SortCriteria></SortCriteria>");
        if (resp.length() == 0) continue;   // busy speaker; ask again

        int tracks = extractXML(resp, "TotalMatches").toInt();
        if (tracks > 0) {
            Serial.printf("[QUEUE] %d tracks after %lums - the enqueue landed\n",
                          tracks, (unsigned long)(millis() - start));
            return tracks;
        }
    }
    Serial.printf("[QUEUE] Still empty after %lums - the enqueue really failed\n",
                  (unsigned long)timeout_ms);
    return 0;
}

// Queue length only - no track data. Same Browse that updateQueue() issues,
// with RequestedCount 0, so the speaker returns TotalMatches and no DIDL body.
// That is the whole point: it costs a small fixed response instead of the
// ~20KB parse, which is what makes it affordable on the radio path where the
// full refresh was deliberately skipped to save DMA.
int SonosController::queueTrackCount() {
    String resp = sendSOAP(transportTarget(), "ContentDirectory", "Browse",
                           "<ObjectID>Q:0</ObjectID>"
                           "<BrowseFlag>BrowseDirectChildren</BrowseFlag>"
                           "<Filter>dc:title</Filter>"
                           "<StartingIndex>0</StartingIndex>"
                           "<RequestedCount>0</RequestedCount>"
                           "<SortCriteria></SortCriteria>");
    if (resp.length() == 0) return -1;          // busy or failed - say so
    return extractXML(resp, "TotalMatches").toInt();
}

// The playlist DIDL built by playPlaylist() and enqueuePlaylist(). One buffer for
// both: each copies it into a String straight away, and both are only ever
// called from the UI task (the Library), never at the same time.
static char s_playlist_meta[512];

bool SonosController::playPlaylist(const char* playlistID, const char* title) {
    SonosDevice* dev = getCurrentDevice();
    if (!dev || !dev->connected) {
        Serial.println("[PLAYLIST] Device not available");
        return false;
    }

    Serial.printf("[PLAYLIST] Loading playlist: %s (%s)\n", playlistID, title);

    // Switch transport to queue mode BEFORE clearing/loading.
    // When a radio station is the current transport (x-rincon-mp3radio:// etc),
    // SetAVTransportURI(x-rincon-queue:...) returns HTTP 500 later in the flow
    // because Sonos hasn't released the radio transport yet. Switching to queue
    // mode first makes the subsequent SetAVTransportURI a no-op (already queue)
    // so it always succeeds.
    // Skip pre-switch entirely if already in queue mode — avoids a redundant SOAP
    // that could reset the transport position on devices that are already playing queue.
    {
        // Snapshot under deviceMutex. This runs on mainAppTask (sources-screen tap)
        // while pollingTask reassigns dev->currentURI in updateTrackInfo() under the
        // same lock. Arduino String assignment reallocs and frees the old buffer, so
        // an unlocked indexOf() here can read freed memory — a fault, not just a
        // stale value. On timeout the snapshot stays empty, which falls through to
        // the pre-switch: the same thing the old code did when the URI was unknown.
        String uriNow;
        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
            uriNow = dev->currentURI;
            xSemaphoreGive(deviceMutex);
        }
        bool alreadyQueue = uriNow.indexOf("rincon-queue") >= 0 ||
                            uriNow.indexOf("x-rincon-queue") >= 0;
        if (alreadyQueue) {
            Serial.println("[PLAYLIST] Already in queue transport mode — skipping pre-switch");
        } else {
            static char switchArgs[256];
            String switchURI = transportQueueURI();
            snprintf(switchArgs, sizeof(switchArgs),
                "<InstanceID>0</InstanceID>"
                "<CurrentURI>%s</CurrentURI>"
                "<CurrentURIMetaData></CurrentURIMetaData>",
                switchURI.c_str());
            // 3-attempt retry with increasing delays. Sonos may need up to 2 attempts
            // to release the radio transport before accepting the queue switch.
            // Delays: 200ms, 350ms, 500ms — covers slow/overloaded speakers.
            static const int preDelays[] = {200, 350, 500};
            String preResp;
            for (int a = 0; a < 3; a++) {
                preResp = sendSOAP(transportTarget(), "AVTransport", "SetAVTransportURI", switchArgs);
                if (preResp.length() > 0 && preResp.indexOf("Fault") < 0) break;
                Serial.printf("[PLAYLIST] Pre-switch attempt %d failed — retrying\n", a + 1);
                vTaskDelay(pdMS_TO_TICKS(preDelays[a]));
            }
            if (preResp.length() == 0 || preResp.indexOf("Fault") >= 0) {
                Serial.println("[PLAYLIST] Pre-switch failed after 3 attempts — proceeding anyway");
            }
            // 300ms: Sonos may confirm transport switch (HTTP 200) before fully committing
            // queue mode internally. RemoveAllTracksFromQueue fired too soon can land in
            // the transition window and return 500. 300ms > typical Sonos async settle.
            vTaskDelay(pdMS_TO_TICKS(300));
        }
    }

    sendSOAP(transportTarget(), "AVTransport", "RemoveAllTracksFromQueue", "<InstanceID>0</InstanceID>");
    // 500ms: Sonos enters a brief transient state after RemoveAllTracksFromQueue
    // and returns HTTP 500 for subsequent AddURIToQueue if we fire too quickly.
    vTaskDelay(pdMS_TO_TICKS(500));

    String playlistNum = String(playlistID);
    playlistNum.replace("SQ:", "");

    static char playlistURI[128];
    snprintf(playlistURI, sizeof(playlistURI),
             "file:///jffs/settings/savedqueues.rsq#%s", playlistNum.c_str());

    // Sonos requires DIDL-Lite metadata in EnqueuedURIMetaData for playlist URIs.
    // Without it, AddURIToQueue returns a SOAP Fault and the playlist never loads.
    char (&rawMeta)[512] = s_playlist_meta;
    snprintf(rawMeta, sizeof(rawMeta),
        "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\""
        " xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
        " xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\""
        " xmlns:r=\"urn:schemas-rinconnetworks-com:metadata-1-0/\">"
        "<container id=\"%s\" parentID=\"SQ:\" restricted=\"false\">"
        "<dc:title>%s</dc:title>"
        "<upnp:class>object.container.playlistContainer</upnp:class>"
        "<res protocolInfo=\"x-rincon-playlist:*:*:*\">%s</res>"
        "</container>"
        "</DIDL-Lite>",
        playlistID, title, playlistURI);

    // encodeXML converts < > " & to &lt; &gt; &quot; &amp; so the DIDL
    // can be safely embedded as a SOAP field value.
    String metaEncoded = String(rawMeta);
    encodeXML(metaEncoded);

    static char addArgs[1024];
    snprintf(addArgs, sizeof(addArgs),
        "<InstanceID>0</InstanceID>"
        "<EnqueuedURI>%s</EnqueuedURI>"
        "<EnqueuedURIMetaData>%s</EnqueuedURIMetaData>"
        "<DesiredFirstTrackNumberEnqueued>1</DesiredFirstTrackNumberEnqueued>"
        "<EnqueueAsNext>0</EnqueueAsNext>",
        playlistURI, metaEncoded.c_str());

    Serial.printf("[PLAYLIST] Adding to queue: %s\n", playlistURI);

    // 3-retry loop: Sonos may return HTTP 500 (transient) briefly after
    // RemoveAllTracksFromQueue even with the 500ms delay on slow devices.
    // Same rule as playContainer(): retry a refusal, never a timeout. This
    // function also empties the queue just above, so the same queue check
    // applies (issue #169).
    String resp;
    bool wait_on_queue = false;
    // Per-call code - see the note in playContainer().
    for (int attempt = 0; attempt < 3; attempt++) {
        int soap_code = 0;
        resp = sendSOAP(transportTarget(), "AVTransport", "AddURIToQueue", addArgs, &soap_code);
        if (resp.length() > 0 && resp.indexOf("Fault") < 0) {
            break;
        }
        if (!enqueueShouldRetry(soap_code, resp)) {
            Serial.printf("[PLAYLIST] AddURIToQueue did not answer (%d) - not retrying, "
                          "waiting for the queue instead\n", soap_code);
            wait_on_queue = true;
            break;
        }
        Serial.printf("[PLAYLIST] AddURIToQueue attempt %d failed (%d), retrying\n",
                      attempt + 1, soap_code);
        vTaskDelay(pdMS_TO_TICKS(400));
    }

    // Either the speaker answered, or it went quiet and the queue shows it got
    // there anyway. Both mean the playlist is loaded.
    const bool enqueued = wait_on_queue ? (waitForQueueToFill(SONOS_ENQUEUE_SETTLE_MS) > 0)
                                        : (resp.length() > 0 && resp.indexOf("Fault") < 0);

    if (enqueued) {
        vTaskDelay(pdMS_TO_TICKS(200));

        static char setArgs[256];
        String queueURI = transportQueueURI();   // the coordinator's queue, which the adds above filled
        snprintf(setArgs, sizeof(setArgs),
            "<InstanceID>0</InstanceID>"
            "<CurrentURI>%s</CurrentURI>"
            "<CurrentURIMetaData></CurrentURIMetaData>",
            queueURI.c_str());

        // 3-retry loop: SetAVTransportURI can return HTTP 500 when Sonos is still
        // processing the AddURIToQueue expansion internally (radio → queue transition).
        // Identical pattern to AddURIToQueue retry above.
        String setResp;
        for (int attempt = 0; attempt < 3; attempt++) {
            setResp = sendSOAP(transportTarget(), "AVTransport", "SetAVTransportURI", setArgs);
            if (setResp.length() > 0 && setResp.indexOf("Fault") < 0) {
                break;
            }
            Serial.printf("[PLAYLIST] SetAVTransportURI attempt %d failed, retrying\n", attempt + 1);
            vTaskDelay(pdMS_TO_TICKS(400));
        }
        if (setResp.length() == 0 || setResp.indexOf("Fault") >= 0) {
            Serial.println("[PLAYLIST] Failed to set transport URI");
            return false;
        }

        Serial.println("[PLAYLIST] Playlist loaded and playing");
        vTaskDelay(pdMS_TO_TICKS(100));
        // Seek to track 1 before Play — queue was just rebuilt from scratch so position
        // may be at 0/undefined; without Seek, Sonos may start from a stale position.
        sendSOAP(transportTarget(), "AVTransport", "Seek",
            "<InstanceID>0</InstanceID><Unit>TRACK_NR</Unit><Target>1</Target>");
        vTaskDelay(pdMS_TO_TICKS(100));
        sendSOAP(transportTarget(), "AVTransport", "Play", "<InstanceID>0</InstanceID><Speed>1</Speed>");
        vTaskDelay(pdMS_TO_TICKS(300));
        updateTrackInfo();
        updateQueue();
        return true;
    }

    Serial.println("[PLAYLIST] Failed to add playlist to queue");
    return false;
}

bool SonosController::playContainer(const char* containerURI, const char* metadata) {
    SonosDevice* dev = getCurrentDevice();
    if (!dev || !dev->connected) {
        Serial.println("[CONTAINER] Device not available");
        return false;
    }

    Serial.printf("[CONTAINER] Loading container: %s\n", containerURI);

    String metaDecoded = decodeHTMLEntities(String(metadata));

    String metaEncoded = metaDecoded;
    encodeXML(metaEncoded);

    Serial.printf("[CONTAINER] Metadata: %s\n", metaDecoded.c_str());

    // A container CANNOT be the transport. Setting one directly was tried first
    // here and Sonos rejects it outright — measured against a real player:
    //
    //     SetAVTransportURI(x-rincon-cpcontainer:...) -> HTTP 500, UPnP 714
    //                                                   "Illegal MIME-type"
    //
    // and the rejection left the transport unsettled, so the AddURIToQueue that
    // followed it — single-shot, no retry — hit the settling window and failed
    // too, reporting "both methods failed" for what is really one wrong call.
    // The same AddURIToQueue succeeds first time when it is not preceded by the
    // doomed one.
    //
    // So: no direct-transport attempt. Load the container into the queue and
    // point the transport at the queue, which is exactly what playPlaylist()
    // does and has always worked. The retry/delay constants below are that
    // function's, for the same reason: Sonos returns a transient 500 for a
    // while after each transport operation.

    // Pre-switch to queue mode if something else (radio, line-in) holds the
    // transport, or RemoveAllTracksFromQueue below can land mid-transition.
    {
        // Snapshot under deviceMutex — same cross-task String race as playPlaylist().
        String uriNow;
        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
            uriNow = dev->currentURI;
            xSemaphoreGive(deviceMutex);
        }
        bool alreadyQueue = uriNow.indexOf("rincon-queue") >= 0;
        if (!alreadyQueue) {
            String pre = "<InstanceID>0</InstanceID><CurrentURI>" + transportQueueURI()
                       + "</CurrentURI><CurrentURIMetaData></CurrentURIMetaData>";
            static const int preDelays[] = {200, 350, 500};
            for (int a = 0; a < 3; a++) {
                String r = sendSOAP(transportTarget(), "AVTransport", "SetAVTransportURI", pre.c_str());
                if (r.length() > 0 && r.indexOf("Fault") < 0) break;
                vTaskDelay(pdMS_TO_TICKS(preDelays[a]));
            }
            vTaskDelay(pdMS_TO_TICKS(300));
        }
    }

    // Replace the queue rather than appending: tapping a favourite means "play
    // this now", not "add it after the 500 tracks already queued".
    sendSOAP(transportTarget(), "AVTransport", "RemoveAllTracksFromQueue", "<InstanceID>0</InstanceID>");
    vTaskDelay(pdMS_TO_TICKS(500));

    // String, not a fixed char[]: favourite metadata is unbounded — this one
    // encodes to ~700 bytes and a larger one would have silently truncated
    // against the 1024-byte buffer that used to be here, producing malformed
    // XML rather than an error.
    // The URI must be XML-escaped too, not just the metadata. Service URIs carry
    // query strings — this one is "...?sid=284&flags=72&sn=2" — and a literal &
    // inside <EnqueuedURI> breaks the SOAP envelope. Measured on a real player:
    //     URI raw      -> HTTP 500, UPnP 402 (Invalid Args)
    //     URI escaped  -> HTTP 200
    // Only the metadata was ever escaped here, which is why no container with a
    // query string could be played.
    String uriEncoded = String(containerURI);
    encodeXML(uriEncoded);

    String addArgs = String("<InstanceID>0</InstanceID>")
                   + "<EnqueuedURI>" + uriEncoded + "</EnqueuedURI>"
                   + "<EnqueuedURIMetaData>" + metaEncoded + "</EnqueuedURIMetaData>"
                   + "<DesiredFirstTrackNumberEnqueued>1</DesiredFirstTrackNumberEnqueued>"
                   + "<EnqueueAsNext>0</EnqueueAsNext>";

    // Retries here are for a speaker that REFUSED the request - a transient 500
    // after RemoveAllTracksFromQueue, or a SOAP Fault. A read timeout is not a
    // refusal: the speaker is still expanding the playlist and will finish, so
    // sending it again enqueues everything twice more (issue #169). We stop
    // asking and let waitForQueueToFill() tell us whether it landed.
    String resp;
    bool wait_on_queue = false;
    // soap_code is per call on purpose. A shared "last code" member existed and was
    // removed: the polling task overwrote it the instant sendSOAP() released
    // network_mutex, and a -11 read timeout replaced by the poller's 500 would
    // retry a call that must never be retried. This local is written under the mutex.
    for (int attempt = 0; attempt < 3; attempt++) {
        int soap_code = 0;
        resp = sendSOAP(transportTarget(), "AVTransport", "AddURIToQueue",
                        addArgs.c_str(), &soap_code);
        if (resp.length() > 0 && resp.indexOf("Fault") < 0) break;
        if (!enqueueShouldRetry(soap_code, resp)) {
            Serial.printf("[CONTAINER] AddURIToQueue did not answer (%d) - not retrying, "
                          "waiting for the queue instead\n", soap_code);
            wait_on_queue = true;
            break;
        }
        Serial.printf("[CONTAINER] AddURIToQueue attempt %d failed (%d), retrying\n",
                      attempt + 1, soap_code);
        vTaskDelay(pdMS_TO_TICKS(400));
    }

    if (wait_on_queue) {
        if (waitForQueueToFill(SONOS_ENQUEUE_SETTLE_MS) == 0) {
            Serial.println("[CONTAINER] Failed to add container to queue");
            return false;
        }
    } else if (resp.length() == 0 || resp.indexOf("Fault") >= 0) {
        Serial.println("[CONTAINER] Failed to add container to queue");
        return false;
    }

    vTaskDelay(pdMS_TO_TICKS(200));
    String queueArgs = String("<InstanceID>0</InstanceID><CurrentURI>") + transportQueueURI()
                     + "</CurrentURI><CurrentURIMetaData></CurrentURIMetaData>";
    String setResp;
    for (int attempt = 0; attempt < 3; attempt++) {
        setResp = sendSOAP(transportTarget(), "AVTransport", "SetAVTransportURI", queueArgs.c_str());
        if (setResp.length() > 0 && setResp.indexOf("Fault") < 0) break;
        Serial.printf("[CONTAINER] SetAVTransportURI attempt %d failed, retrying\n", attempt + 1);
        vTaskDelay(pdMS_TO_TICKS(400));
    }
    if (setResp.length() == 0 || setResp.indexOf("Fault") >= 0) {
        Serial.println("[CONTAINER] Failed to point transport at the queue");
        return false;
    }

    // Seek before Play: the queue was just rebuilt, so the position is stale.
    vTaskDelay(pdMS_TO_TICKS(100));
    sendSOAP(transportTarget(), "AVTransport", "Seek",
             "<InstanceID>0</InstanceID><Unit>TRACK_NR</Unit><Target>1</Target>");
    vTaskDelay(pdMS_TO_TICKS(100));
    sendSOAP(transportTarget(), "AVTransport", "Play", "<InstanceID>0</InstanceID><Speed>1</Speed>");
    vTaskDelay(pdMS_TO_TICKS(300));
    updateTrackInfo();
    updateQueue();
    Serial.println("[CONTAINER] Container loaded and playing");
    return true;
}

// Play next / Add to queue. Nothing above is shared with these on purpose: the
// play chains are tuned to the steps around them (pre-switch, clear, settle,
// point the transport, Seek, Play), and none of those steps happens here.
//
// One request. No clear, so no settle delay and no transient 500 to expect;
// no transport change, so what plays keeps playing. And no queue refresh: the
// queue drawer fetches its window every time it opens, and a refresh now would
// only pause the art downloads for a drawer that is closed.
int SonosController::enqueueOne(const String& uri, const String& meta, bool as_next, const char* tag) {
    SonosDevice* dev = getCurrentDevice();
    if (!dev || !dev->connected) {
        Serial.printf("[%s] Device not available\n", tag);
        return ENQUEUE_FAILED;
    }

    // "Play next" goes in at the position after the current track. The number
    // is the polling task's latest GetPositionInfo reading - an int, read
    // lock-free like the other scalars. 0 means no track: nothing to follow.
    int position = 0;   // 0 = the end of the queue
    if (as_next) {
        const int cur = dev->currentTrackNumber;
        if (cur <= 0) {
            Serial.printf("[%s] Play next: no current track in the queue\n", tag);
            return ENQUEUE_FAILED;
        }
        position = cur + 1;
    }

    // A row from Browse carries a bare <item> or <container>, which the play
    // path hands to SetAVTransportURI as it is. Here it goes inside the
    // DIDL-Lite root that declares its dc:/upnp:/r: prefixes, the form every
    // Sonos client queues with. Favourite metadata (r:resMD) and the playlist
    // DIDL are whole documents already and go as they are.
    String didl = meta;
    didl.trim();
    if (didl.length() && !didl.startsWith("<DIDL-Lite")) {
        didl = String("<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\""
                      " xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
                      " xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\""
                      " xmlns:r=\"urn:schemas-rinconnetworks-com:metadata-1-0/\">")
             + didl + "</DIDL-Lite>";
    }

    // Both escaped, as in playContainer(): a service URI carries a query string
    // and a raw & breaks the envelope (UPnP 402).
    String metaEncoded = didl;
    encodeXML(metaEncoded);
    String uriEncoded = uri;
    encodeXML(uriEncoded);

    String args = String("<InstanceID>0</InstanceID>")
                + "<EnqueuedURI>" + uriEncoded + "</EnqueuedURI>"
                + "<EnqueuedURIMetaData>" + metaEncoded + "</EnqueuedURIMetaData>"
                + "<DesiredFirstTrackNumberEnqueued>" + String(position) + "</DesiredFirstTrackNumberEnqueued>"
                + "<EnqueueAsNext>" + (as_next ? "1" : "0") + "</EnqueueAsNext>";
    // sendSOAP() refuses an oversized body without setting a code, which the
    // loop below would read as "may have landed". Say no here instead.
    if (args.length() > SOAP_MAX_ARGS) {
        Serial.printf("[%s] AddURIToQueue too large (%u bytes) - not sent\n", tag, (unsigned)args.length());
        return ENQUEUE_FAILED;
    }

    Serial.printf("[%s] %s: %s\n", tag, as_next ? "Play next" : "Add to queue", uri.c_str());

    // The #169 rule, as in playContainer(): repeat only what the speaker
    // refused or never received, never a timeout - the call is not idempotent.
    // Those callers can then ask the queue whether it landed, because they
    // emptied it first; this one did not, so a timeout is reported as unsure.
    for (int attempt = 0; attempt < 3; attempt++) {
        // UI task: up to three calls plus the mutex waits can approach the 30s
        // watchdog on a struggling speaker, as waitForQueueToFill() notes.
        esp_task_wdt_reset();
        // NOT_SENT until sendSOAP() says otherwise: its early returns (no
        // device) set no code, and nothing sent is safe to send again.
        int soap_code = SOAP_NOT_SENT;
        String resp = sendSOAP(transportTarget(), "AVTransport", "AddURIToQueue", args.c_str(), &soap_code);
        if (resp.length() > 0 && resp.indexOf("Fault") < 0) {
            Serial.printf("[%s] Added (FirstTrackNumberEnqueued %s)\n", tag,
                          extractXML(resp, "FirstTrackNumberEnqueued").c_str());
            return ENQUEUE_DONE;
        }
        if (!enqueueShouldRetry(soap_code, resp)) {
            Serial.printf("[%s] AddURIToQueue did not answer (%d) - not retrying\n", tag, soap_code);
            return ENQUEUE_UNSURE;
        }
        Serial.printf("[%s] AddURIToQueue attempt %d failed (%d)%s\n", tag, attempt + 1, soap_code,
                      attempt < 2 ? ", retrying" : "");
        if (attempt < 2) vTaskDelay(pdMS_TO_TICKS(400));
    }
    return ENQUEUE_FAILED;
}

int SonosController::enqueuePlaylist(const char* playlistID, const char* title, bool as_next) {
    // The URI and DIDL playPlaylist() builds, built the same way.
    String playlistNum = String(playlistID);
    playlistNum.replace("SQ:", "");

    char playlistURI[128];
    snprintf(playlistURI, sizeof(playlistURI),
             "file:///jffs/settings/savedqueues.rsq#%s", playlistNum.c_str());

    // Sonos requires DIDL-Lite metadata in EnqueuedURIMetaData for playlist URIs.
    char (&rawMeta)[512] = s_playlist_meta;
    snprintf(rawMeta, sizeof(rawMeta),
        "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\""
        " xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
        " xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\""
        " xmlns:r=\"urn:schemas-rinconnetworks-com:metadata-1-0/\">"
        "<container id=\"%s\" parentID=\"SQ:\" restricted=\"false\">"
        "<dc:title>%s</dc:title>"
        "<upnp:class>object.container.playlistContainer</upnp:class>"
        "<res protocolInfo=\"x-rincon-playlist:*:*:*\">%s</res>"
        "</container>"
        "</DIDL-Lite>",
        playlistID, title, playlistURI);

    return enqueueOne(String(playlistURI), String(rawMeta), as_next, "PLAYLIST");
}

int SonosController::enqueueContainer(const char* containerURI, const char* metadata, bool as_next) {
    // Takes the metadata still escaped, exactly as playContainer() does.
    return enqueueOne(String(containerURI), decodeHTMLEntities(String(metadata)), as_next, "CONTAINER");
}

int SonosController::enqueueURI(const char* uri, const char* metadata, bool as_next) {
    // Takes the metadata decoded, exactly as playURI() does.
    return enqueueOne(String(uri), String(metadata), as_next, "PLAY");
}

bool SonosController::isQueueTransport() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev || !dev->connected) return false;
    String resp = sendSOAP(transportTarget(), "AVTransport", "GetMediaInfo", "<InstanceID>0</InstanceID>");
    if (resp.length() == 0 || resp.indexOf("Fault") >= 0) return false;
    String cur = decodeHTMLEntities(extractXML(resp, "CurrentURI"));
    Serial.printf("[PLAY] Transport: %s\n", cur.c_str());
    return cur.startsWith("x-rincon-queue:");
}

String SonosController::listMusicServices() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return "";

    char url[128];
    snprintf(url, sizeof(url), "http://%s:1400/MusicServices/Control", dev->ip.toString().c_str());

    const char* body = "<?xml version=\"1.0\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:ListAvailableServices xmlns:u=\"urn:schemas-upnp-org:service:MusicServices:1\">"
        "</u:ListAvailableServices></s:Body></s:Envelope>";

    const char* soapAction = "\"urn:schemas-upnp-org:service:MusicServices:1#ListAvailableServices\"";

    // This was the one network call in this file that bypassed network_mutex and
    // every SDIO cooldown — and its ListAvailableServices response is the largest
    // single SOAP body the project handles (the ~99-service list). Fired
    // concurrently with an art download it is exactly the two-TCP-streams-into-
    // pkt_rxbuff overflow (sdio_push_data_to_queue :928) the rest of this file's
    // architecture exists to prevent, and it also left last_network_end_ms stale
    // so the NEXT SOAP and the next art download would both skip their drain.
    // The function currently has no call sites, so this envelope costs nothing
    // today; it is here so wiring it up for the sources work cannot reintroduce
    // the crash. Mirrors sendSOAP()'s general-cooldown / mutex / stamp envelope.
    if (last_network_end_ms > 0) {
        unsigned long elapsed = millis() - last_network_end_ms;
        if (elapsed < SDIO_GENERAL_COOLDOWN_MS) {
            vTaskDelay(pdMS_TO_TICKS(SDIO_GENERAL_COOLDOWN_MS - elapsed));
        }
    }

    if (!xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS))) {
        Serial.println("[SERVICES] Failed to acquire network mutex - request failed");
        return "";
    }

    HTTPClient http;
    http.begin(url);
    http.setTimeout(3000);
    http.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
    http.addHeader("SOAPAction", soapAction);

    int code = http.POST(body);
    String resp = "";

    if (code == 200) {
        resp = http.getString();
    } else {
        Serial.printf("[SERVICES] HTTP error %d\n", code);
    }

    http.end();
    last_network_end_ms = millis();   // stamp before releasing, as sendSOAP does
    xSemaphoreGive(network_mutex);
    return resp;
}

// ============================================================================
// State Updates
// ============================================================================
void SonosController::notifyUI(UIUpdateType_e type) {
    UIUpdate_t upd = { type, "" };
    xQueueSend(uiUpdateQueue, &upd, 0);
}

// Helper: Detect if URI is a radio station
// Based on research: x-sonosapi-stream:, x-rincon-mp3radio:, x-sonosapi-radio:, hls-radio:
// x-sonosapi-hls: = BBC Sounds live radio (NOT x-sonosapi-hls-static: which is on-demand podcasts)
// NOTE: aac:// is intentionally NOT here — Apple Music tracks also use aac:// URIs when played
// from a queue. Radio detection for aac:// is handled at the call site using queueSize.
static bool isRadioURI(const String& uri) {
    return uri.startsWith("x-sonosapi-stream:") ||
           uri.startsWith("x-rincon-mp3radio:") ||
           uri.startsWith("x-sonosapi-radio:") ||
           uri.startsWith("x-sonosapi-hls:") ||
           uri.startsWith("hls-radio:");
}

// Helper: Parse r:streamContent for current song info
// Formats: "Artist - Title" OR "TYPE=SNG|TITLE xxx|ARTIST xxx|ALBUM xxx"
// Based on research from node-sonos Issue #106 and OpenHAB Issue #13208
static void parseStreamContent(const String& content, String& outArtist, String& outTitle) {
    if (content.length() == 0) return;

    // Format 1: Pipe-delimited (SiriusXM, Apple Music)
    // Example: "BR P|TYPE=SNG|TITLE Talk To Me|ARTIST Kopecky"
    if (content.indexOf("TYPE=") >= 0 && content.indexOf("|") > 0) {
        // Extract TITLE
        int titleIdx = content.indexOf("TITLE ");
        if (titleIdx >= 0) {
            titleIdx += 6; // Skip "TITLE "
            int titleEnd = content.indexOf("|", titleIdx);
            if (titleEnd < 0) titleEnd = content.length();
            outTitle = content.substring(titleIdx, titleEnd);
            outTitle.trim();
        }

        // Extract ARTIST
        int artistIdx = content.indexOf("ARTIST ");
        if (artistIdx >= 0) {
            artistIdx += 7; // Skip "ARTIST "
            int artistEnd = content.indexOf("|", artistIdx);
            if (artistEnd < 0) artistEnd = content.length();
            outArtist = content.substring(artistIdx, artistEnd);
            outArtist.trim();
        }
    }
    // Format 2: Simple "Artist - Title" (TuneIn)
    else if (content.indexOf(" - ") > 0) {
        int sepIdx = content.indexOf(" - ");
        outArtist = content.substring(0, sepIdx);
        outTitle = content.substring(sepIdx + 3);
        outArtist.trim();
        outTitle.trim();
    }
    // Format 3: Plain text - use as title
    else {
        outTitle = content;
        outTitle.trim();
    }
}

bool SonosController::updateTrackInfo() {
    String resp = sendSOAP(transportTarget(), "AVTransport", "GetPositionInfo", "<InstanceID>0</InstanceID>");
    if (resp.length() == 0) return false;
    
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;
    
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
        // Get current track number
        String trackNum = extractXML(resp, "Track");
        if (trackNum.length() > 0) {
            dev->currentTrackNumber = trackNum.toInt();
        }

        dev->relTime = extractXML(resp, "RelTime");
        dev->relTimeSeconds = timeToSeconds(dev->relTime);
        // Stamped on every successful read, not only when the second changes:
        // the UI's position estimate needs "this is a fresh reading" and "it is
        // this old", and an unchanged RelTime still carries both.
        dev->posReadMs = millis();

        dev->trackDuration = extractXML(resp, "TrackDuration");
        dev->durationSeconds = timeToSeconds(dev->trackDuration);

        // Extract TrackURI and detect radio
        String trackURI = extractXML(resp, "TrackURI");
        dev->currentURI = trackURI;
        // aac:// is used by both live AAC radio streams AND Apple Music/streaming service
        // tracks played from a queue. Treat as radio only when the queue is empty.
        dev->isLineIn       = trackURI.startsWith("x-rincon-stream:");
        dev->isTvAudio      = trackURI.startsWith("x-sonos-htastream:");
        dev->isRadioStation = !dev->isLineIn && !dev->isTvAudio && (isRadioURI(trackURI) ||
                              (trackURI.startsWith("aac://") && dev->queueSize == 0));

        // Get metadata and decode HTML entities
        String meta = extractXML(resp, "TrackMetaData");
        meta = decodeHTML(meta);

        // Extract r:streamContent for radio (contains current song info)
        String streamContent = extractXML(meta, "r:streamContent");
        streamContent = decodeHTML(streamContent);
        dev->streamContent = streamContent;

        String newTrack = decodeHTML(extractXML(meta, "dc:title"));
        String newArtist = decodeHTML(extractXML(meta, "dc:creator"));
        String newAlbum = decodeHTML(extractXML(meta, "upnp:album"));

        // For radio: parse streamContent for current song info
        // streamContent overrides dc:title/dc:creator when available
        if (dev->isRadioStation && streamContent.length() > 0) {
            String parsedArtist = "";
            String parsedTitle = "";
            parseStreamContent(streamContent, parsedArtist, parsedTitle);

            // Use parsed info if we got something useful
            if (parsedTitle.length() > 0) {
                newTrack = parsedTitle;
            }
            if (parsedArtist.length() > 0) {
                newArtist = parsedArtist;
            }
        }

        // Extract album art URL
        String art = extractXML(meta, "upnp:albumArtURI");
        art = decodeHTML(art);

        String newArtURL = "";
        if (art.length() > 0) {
            if (art.startsWith("/")) {
                // Local Sonos path - convert to full URL
                newArtURL = "http://" + dev->ip.toString() + ":1400" + art;
            } else {
                newArtURL = art;
            }
        }

        // Check if anything actually changed
        bool changed = (newTrack != dev->currentTrack) ||
                       (newArtist != dev->currentArtist) ||
                       (newAlbum != dev->currentAlbum) ||
                       (newArtURL != dev->albumArtURL);

        // Update values
        dev->currentTrack = newTrack;
        // The title as every screen shows it, worked out here once so the three
        // players and the clock faces agree. Not part of `changed` above: track
        // changes are still judged on the raw title alone. Text work only, no
        // request; with the switch off it is a plain copy of currentTrack.
        {
            const size_t keep = tidyTitles ? title_tidy::tidyLength(newTrack.c_str(), newTrack.length())
                                           : (size_t)newTrack.length();
            // Copy, then shorten in place: reuses displayTrack's buffer, so no
            // new heap block per poll.
            dev->displayTrack = newTrack;
            if (keep < newTrack.length()) dev->displayTrack.remove(keep);
        }
        dev->currentArtist = newArtist;
        dev->currentAlbum = newAlbum;
        dev->albumArtURL = newArtURL;

        xSemaphoreGive(deviceMutex);

        // Only notify UI if something changed
        if (changed) {
            notifyUI(UPDATE_TRACK_INFO);
        }

        return true;
    }
    return false;
}

// Get station name for radio from GetMediaInfo
// For radio: CurrentURIMetaData contains the actual station name
// For music: This returns queue/playlist info (less useful)
bool SonosController::updateMediaInfo() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;

    // Only fetch media info for radio stations
    if (!dev->isRadioStation) {
        // Clear radio station info when not playing radio
        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
            dev->radioStationName = "";
            dev->radioStationArtURL = "";
            xSemaphoreGive(deviceMutex);
        }
        return true;
    }

    String resp = sendSOAP(transportTarget(), "AVTransport", "GetMediaInfo", "<InstanceID>0</InstanceID>");
    if (resp.length() == 0) return false;

    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
        // Extract CurrentURIMetaData
        String meta = extractXML(resp, "CurrentURIMetaData");
        meta = decodeHTML(meta);

        // Extract station name from dc:title
        String stationName = extractXML(meta, "dc:title");
        stationName = decodeHTML(stationName);

        // Extract station logo from upnp:albumArtURI
        String stationArt = extractXML(meta, "upnp:albumArtURI");
        stationArt = decodeHTML(stationArt);
        Serial.printf("[RADIO] Extracted albumArtURI: '%s'\n", stationArt.c_str());

        // Store station name if valid (not URL junk)
        if (stationName.length() > 0) {
            // Filter out URL junk
            bool isJunk = (stationName.indexOf("?") > 0 ||
                          stationName.indexOf(".mp3") > 0 ||
                          stationName.indexOf(".m3u8") > 0 ||
                          stationName.indexOf("accessKey=") > 0);

            if (!isJunk) {
                dev->radioStationName = stationName;
            }
        }

        // Store station logo URL
        if (stationArt.length() > 0) {
            if (stationArt.startsWith("/")) {
                // Local Sonos path - convert to full URL
                dev->radioStationArtURL = "http://" + dev->ip.toString() + ":1400" + stationArt;
            } else {
                dev->radioStationArtURL = stationArt;
            }
            Serial.printf("[RADIO] Set radioStationArtURL: '%s'\n", dev->radioStationArtURL.c_str());
        } else {
            Serial.println("[RADIO] No station art found in metadata");
        }

        xSemaphoreGive(deviceMutex);
        return true;
    }
    return false;
}

bool SonosController::updatePlaybackState() {
    String resp = sendSOAP(transportTarget(), "AVTransport", "GetTransportInfo", "<InstanceID>0</InstanceID>");
    if (resp.length() == 0) return false;
    
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;
    
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
        dev->isPlaying = (resp.indexOf("PLAYING") > 0);
        xSemaphoreGive(deviceMutex);
        notifyUI(UPDATE_PLAYBACK_STATE);
        return true;
    }
    return false;
}

bool SonosController::updateVolume() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;

    // Read back from the same place we wrote to. Without this the slider is set to the
    // group volume and then, on the next poll, snapped back to the coordinator's own
    // per-speaker level — which looks exactly like "the volume control does nothing".
    // No refreshGroupTopology() call here: this runs on the polling task every cycle,
    // and the cached state is refreshed by the volume/mute paths and the Groups screen.
    String resp;
    if (isInMultiSpeakerGroup(dev)) {
        SonosDevice* coord = groupCoordinatorFor(dev);
        resp = sendSOAP(coord, "GroupRenderingControl", "GetGroupVolume",
                        "<InstanceID>0</InstanceID>");
    } else {
        resp = sendSOAP("RenderingControl", "GetVolume",
                        "<InstanceID>0</InstanceID><Channel>Master</Channel>");
    }
    if (resp.length() == 0) return false;

    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
        String vol = extractXML(resp, "CurrentVolume");
        if (vol.length() > 0) dev->volume = vol.toInt();
        xSemaphoreGive(deviceMutex);
        notifyUI(UPDATE_VOLUME);
        return true;
    }
    return false;
}

// CMD_READ_ROOM_VOLUMES: one room's own volume, then the command queues itself
// again while rooms are left, so user commands queued meanwhile go in between.
// RenderingControl::GetVolume is per speaker whether or not it is grouped -
// the same call updateVolume() makes for a room on its own.
void SonosController::readNextRoomVolume() {
    if (roomVolPending == 0) return;     // replaced or emptied since this was queued
    // A search rewrites devices[] and re-indexes it; the drawer asks again after.
    if (discovering) {
        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            roomVolPending = 0;
            xSemaphoreGive(deviceMutex);
        }
        Serial.println("[GVOL] Room volume reads dropped: a search is running");
        return;
    }
    // Stand off as the polling task's optional reads do: not while art or a
    // clock photo has the link, nor inside a 500 storm. Wait a poll interval
    // and go round again, up to ROOM_VOL_READ_GIVEUP_MS.
    const unsigned long last500 = last_transient_500_ms;
    const bool in_500 = last500 > 0 && millis() - last500 < SDIO_STORM_COOLDOWN_MS;
    if (art_download_in_progress || clock_photo_in_progress || in_500) {
        if (millis() - roomVolBatchMs > ROOM_VOL_READ_GIVEUP_MS) {
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                roomVolPending = 0;
                xSemaphoreGive(deviceMutex);
            }
            Serial.printf("[GVOL] Gave up reading room volumes: link busy (art_dl=%d photo=%d 500=%d)"
                          " - rooms not read keep their slider off\n",
                          (int)art_download_in_progress, (int)clock_photo_in_progress, (int)in_500);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_BASE_INTERVAL_MS));
        queueRoomVolumeRead();
        return;
    }

    int idx = -1;
    uint32_t ip = 0;
    char name[40] = "";
    bool more = false;
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
        queueRoomVolumeRead();           // busy for a moment; try again
        return;
    }
    for (int i = 0; i < deviceCount && i < MAX_SONOS_DEVICES; i++) {
        if (roomVolPending & (1UL << i)) { idx = i; break; }
    }
    if (idx >= 0) {
        roomVolPending &= ~(1UL << idx);
        ip = (uint32_t)devices[idx].ip;
        strlcpy(name, devices[idx].roomName.c_str(), sizeof(name));
        more = roomVolPending != 0;
    } else {
        roomVolPending = 0;              // only bits past the end of the list were left
    }
    xSemaphoreGive(deviceMutex);
    if (idx < 0) return;

    int code = 0;
    String resp = sendSOAP(&devices[idx], "RenderingControl", "GetVolume",
                           "<InstanceID>0</InstanceID><Channel>Master</Channel>", &code);
    // Only a plain 0-100. toInt() reads a missing or garbled value as 0, and a
    // made-up 0 would put a slider at silence that the room is not at.
    int vol = -1;
    if (resp.length() > 0) {
        String v = extractXML(resp, "CurrentVolume");
        v.trim();
        bool digits = v.length() > 0 && v.length() <= 3;
        for (unsigned i = 0; digits && i < v.length(); i++) digits = isDigit(v[i]);
        if (digits && v.toInt() <= 100) vol = v.toInt();
    }

    bool stored = false;
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        // Still the same speaker in that slot: a search may have run meanwhile.
        if (idx < deviceCount && (uint32_t)devices[idx].ip == ip) {
            if (vol >= 0) {
                roomVolVal[idx] = (uint8_t)vol;
                roomVolIp[idx]  = ip;
                roomVolFailIp[idx] = 0;
                stored = true;
            } else {
                roomVolIp[idx] = 0;
                // No answer at all (connect refused or timed out, not a 500 or
                // a busy lock): a re-read after the group slider would stall
                // the link again, so leave this room until the drawer reopens.
                if (code < 0 && code != SOAP_NOT_SENT) roomVolFailIp[idx] = ip;
            }
        }
        xSemaphoreGive(deviceMutex);
    }
    if (stored)
        Serial.printf("[GVOL] %s (%s): own volume %d\n", name, IPAddress(ip).toString().c_str(), vol);
    else
        Serial.printf("[GVOL] %s (%s): no reading (HTTP %d) - its slider stays off\n",
                      name, IPAddress(ip).toString().c_str(), code);

    if (more) queueRoomVolumeRead();
}

// True for MUTE_SET_SETTLE_MS after the panel's own mute command. The stamp is
// read BEFORE millis(): the UI and network tasks write it, and read the other
// way round a stamp landing in between makes the subtraction wrap to "long ago".
bool SonosController::muteSettling() {
    const uint32_t set = muteSetMs;
    return set != 0 && (uint32_t)millis() - set < MUTE_SET_SETTLE_MS;
}

// Mute, as the speaker has it. Until this existed isMuted was only ever what
// the panel had last SENT, so a mute made in the Sonos app or on the speaker's
// buttons left the icon wrong, and the first tap re-sent the state the speaker
// was already in and looked like it did nothing.
//
// Same single/group split as updateVolume() above, and for the same reason:
// read back from the place CMD_SET_MUTE writes to. No <Channel> on the group
// call. Both replies carry <CurrentMute>.
bool SonosController::updateMute() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;

    // The explicit-target sendSOAP() both ways: the answer is stored on `dev`,
    // so it has to be asked of `dev` even if the room is switched meanwhile.
    String resp;
    const bool group = isInMultiSpeakerGroup(dev);
    if (group) {
        SonosDevice* coord = groupCoordinatorFor(dev);
        resp = sendSOAP(coord, "GroupRenderingControl", "GetGroupMute",
                        "<InstanceID>0</InstanceID>");
    } else {
        resp = sendSOAP(dev, "RenderingControl", "GetMute",
                        "<InstanceID>0</InstanceID><Channel>Master</Channel>");
    }
    // Timeout, 500, mutex busy: sendSOAP() has done the error and storm
    // bookkeeping. Keep what we have; this slot comes round again.
    if (resp.length() == 0) return false;

    // Only a value that is plainly one or the other. A missing tag must not
    // read as "not muted" - toInt() on an empty String is 0.
    String cur = extractXML(resp, "CurrentMute");
    cur.trim();
    bool muted;
    if      (cur == "1" || cur.equalsIgnoreCase("true"))  muted = true;
    else if (cur == "0" || cur.equalsIgnoreCase("false")) muted = false;
    else {
        Serial.printf("[MUTE] Reply not understood (CurrentMute='%s') - keeping %s\n",
                      cur.c_str(), dev->isMuted ? "muted" : "unmuted");
        return false;
    }

    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
        // Checked again here, under the lock, and not only before the request:
        // the tap can land while this reading is in flight. CMD_SET_MUTE stamps
        // before it writes isMuted under this same lock, so a reading that gets
        // here after that write always finds the stamp fresh.
        const bool held    = muteSettling();
        const bool changed = !held && dev->isMuted != muted;
        if (changed) dev->isMuted = muted;
        xSemaphoreGive(deviceMutex);
        if (held) {
            Serial.println("[MUTE] Reading ignored - the panel's own mute is settling");
        } else if (changed) {
            Serial.printf("[MUTE] %s says %s - changed outside the panel\n",
                          group ? "Group" : "Speaker", muted ? "muted" : "unmuted");
            // Amber and Immersive repaint the button from updateUI(), which
            // only runs on an event; Aura's sync reads isMuted on its own.
            notifyUI(UPDATE_VOLUME);
        }
        return true;
    }
    return false;
}

bool SonosController::updateTransportSettings() {
    String resp = sendSOAP(transportTarget(), "AVTransport", "GetTransportSettings", "<InstanceID>0</InstanceID>");
    if (resp.length() == 0) return false;
    
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;
    
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
        // PlayMode is ONE field encoding BOTH axes, and its six values do not
        // decompose by substring:
        //
        //   NORMAL              no shuffle, no repeat
        //   REPEAT_ALL          no shuffle, repeat all
        //   REPEAT_ONE          no shuffle, repeat one
        //   SHUFFLE_NOREPEAT    shuffle,    no repeat
        //   SHUFFLE             shuffle,    repeat ALL   <- not "shuffle only"
        //   SHUFFLE_REPEAT_ONE  shuffle,    repeat one
        //
        // The old test asked indexOf("REPEAT"), which is TRUE for
        // "SHUFFLE_NOREPEAT" - the word sits inside "NOREPEAT". So turning shuffle
        // on in the Sonos app lit repeat-all here too. The mirror mistake: bare
        // "SHUFFLE" scored no repeat, when it actually means repeat all.
        //
        // Exact match, no substrings.
        String mode = extractXML(resp, "PlayMode");
        if      (mode == "SHUFFLE_REPEAT_ONE") { dev->shuffleMode = true;  dev->repeatMode = "ONE";  }
        else if (mode == "SHUFFLE_NOREPEAT")   { dev->shuffleMode = true;  dev->repeatMode = "NONE"; }
        else if (mode == "SHUFFLE")            { dev->shuffleMode = true;  dev->repeatMode = "ALL";  }
        else if (mode == "REPEAT_ONE")         { dev->shuffleMode = false; dev->repeatMode = "ONE";  }
        else if (mode == "REPEAT_ALL")         { dev->shuffleMode = false; dev->repeatMode = "ALL";  }
        else                                   { dev->shuffleMode = false; dev->repeatMode = "NONE"; }
        
        xSemaphoreGive(deviceMutex);
        notifyUI(UPDATE_TRANSPORT);
        return true;
    }
    return false;
}

// Sleep timer (issue #173): ask the speaker what is left. The group's
// coordinator owns the timer, like every AVTransport call (transportTarget()) -
// a member answers for itself, not for the group that is actually playing.
bool SonosController::updateSleepTimer() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;
    const uint32_t forIp = (uint32_t)dev->ip;
    const int32_t before = (sleepForIp == forIp) ? sleepLeftAtRead : -1;
    sleepPolledMs = millis();
    String resp = sendSOAP(transportTarget(), "AVTransport", "GetRemainingSleepTimerDuration",
                           "<InstanceID>0</InstanceID>");
    if (resp.length() == 0) return false;   // keep the last reading; the cadence retries
    const int left = sleep_timer::parseRemaining(
        extractXML(resp, "RemainingSleepTimerDuration").c_str());
    if (left < 0) return false;
    sleepReadMs     = millis();
    sleepLeftAtRead = left;
    sleepForIp      = forIp;
    // Changes only - while a timer runs this is read every 30 s. Catches one set
    // or cancelled by voice or in the Sonos app, and the moment one runs out.
    if (before < 0 || (before > 0) != (left > 0)) {
        if (left > 0) Serial.printf("[SLEEP] Timer running on %s: %d s left\n", dev->roomName.c_str(), left);
        else          Serial.printf("[SLEEP] No timer on %s\n", dev->roomName.c_str());
    }
    return true;
}

// When the polling task should ask again: every SLEEP_POLL_MS whether or not a
// timer runs - one set, extended or cancelled in the Sonos app or by voice has
// to show up either way - and straight away after boot, a room change or the
// sheet opening. Not for a few seconds after a set: the network task reads back
// itself, and a poll racing it would flash the timer the set just replaced.
bool SonosController::sleepPollDue() {
    const uint32_t now = millis();
    if (sleepSetMs != 0 && now - sleepSetMs < SLEEP_SET_SETTLE_MS) return false;
    return sleepPollNow || now - sleepPolledMs >= SLEEP_POLL_MS;
}

bool SonosController::updateQueue(int startIndex) {
    // SONOS_QUEUE_BATCH_SIZE=10 → ~4KB response, ~3 WiFi RX buffers.
    // Was 50 items → ~20KB, 14 TCP segs, all 32 WiFi RX buffers (~51KB DMA) — never released.
    // startIndex: 0-based offset into queue. For a window centred on currentTrackNumber:
    //   startIndex = max(0, currentTrackNumber - SONOS_QUEUE_BATCH_SIZE/2)
    // so the view shows ~5 tracks before and ~5 after the currently playing track.
    if (startIndex < 0) startIndex = 0;

    String queueArgs =
        "<ObjectID>Q:0</ObjectID>"
        "<BrowseFlag>BrowseDirectChildren</BrowseFlag>"
        "<Filter>*</Filter>"
        "<StartingIndex>" + String(startIndex) + "</StartingIndex>"
        "<RequestedCount>" + String(SONOS_QUEUE_BATCH_SIZE) + "</RequestedCount>"
        "<SortCriteria></SortCriteria>";

    size_t dma_pre_q = heap_caps_get_free_size(MALLOC_CAP_DMA);
    // Q:0 of the coordinator: a grouped member's own Q:0 is not what the group
    // plays (same target as getQueueLength()/the count Browse above).
    String resp = sendSOAP(transportTarget(), "ContentDirectory", "Browse", queueArgs.c_str());
    size_t dma_post_q = heap_caps_get_free_size(MALLOC_CAP_DMA);

    // Stamp IMMEDIATELY after sendSOAP returns, before any XML parsing.
    // The art task reads last_queue_fetch_time in sdioPreWait and may be scheduled
    // between the sendSOAP return and the stamp — leaving a window where art sees
    // a stale timestamp and fires a download concurrent with the SOAP residue.
    // Stamping here closes that window to the minimum possible (a few instructions).
    // Also stamps on empty response: even a failed SOAP leaves TCP residue in SDIO.
    last_queue_fetch_time = millis();

    DMA_LOG("[QUEUE/DMA] pre=%uKB post=%uKB delta=%+dB start=%d batch=%d\n",
                  (unsigned)(dma_pre_q / 1024), (unsigned)(dma_post_q / 1024),
                  (int)((long)dma_post_q - (long)dma_pre_q), startIndex, SONOS_QUEUE_BATCH_SIZE);

    if (resp.length() == 0) {
        Serial.printf("[SONOS] Queue response empty\n");
        return false;
    }

    SonosDevice* dev = getCurrentDevice();
    if (!dev) return false;
    
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100))) {
        String total = extractXML(resp, "TotalMatches");
        if (total.length() > 0) {
            dev->totalTracks = total.toInt();
        }
        
        String numReturned = extractXML(resp, "NumberReturned");
        Serial.printf("[SONOS] Queue: total=%d, returned=%s\n", dev->totalTracks, numReturned.c_str());
        
        // Get the Result which contains DIDL-Lite
        String result = extractXML(resp, "Result");
        result = decodeHTML(result);
        
        dev->queueSize = 0;
        int pos = 0;
        
        while (dev->queueSize < QUEUE_ITEMS_MAX && pos < (int)result.length()) {
            int itemStart = result.indexOf("<item", pos);
            if (itemStart < 0) break;

            int itemEnd = result.indexOf("</item>", itemStart);
            if (itemEnd < 0) break;

            // Use range-based extraction to avoid creating substring copy
            dev->queue[dev->queueSize].title = decodeHTML(extractXMLRange(result, "dc:title", itemStart, itemEnd));
            dev->queue[dev->queueSize].artist = decodeHTML(extractXMLRange(result, "dc:creator", itemStart, itemEnd));
            dev->queue[dev->queueSize].album = decodeHTML(extractXMLRange(result, "upnp:album", itemStart, itemEnd));
            dev->queue[dev->queueSize].albumArtURL = decodeHTML(extractXMLRange(result, "upnp:albumArtURI", itemStart, itemEnd));
            dev->queue[dev->queueSize].trackNumber = startIndex + dev->queueSize + 1;  // 1-based absolute position

            // Duration lives as an ATTRIBUTE on <res>, not as its own element, so
            // extractXMLRange() cannot reach it — which is why this field was
            // declared but never filled, and why the queue's duration column had
            // nothing to render. Sonos emits duration="H:MM:SS"; the hours are
            // dropped when zero so a normal track reads "3:47".
            dev->queue[dev->queueSize].duration = "";
            int resPos = result.indexOf("<res ", itemStart);
            if (resPos > 0 && resPos < itemEnd) {
                int dPos = result.indexOf("duration=\"", resPos);
                if (dPos > 0 && dPos < itemEnd) {
                    dPos += 10;
                    int dEnd = result.indexOf('"', dPos);
                    if (dEnd > dPos) {
                        String dur = result.substring(dPos, dEnd);
                        if (dur.startsWith("0:")) dur = dur.substring(2);
                        dev->queue[dev->queueSize].duration = dur;
                    }
                }
            }
            dev->queueSize++;

            pos = itemEnd + 7;
        }
        
        Serial.printf("[SONOS] Parsed %d queue items\n", dev->queueSize);

        xSemaphoreGive(deviceMutex);
        notifyUI(UPDATE_QUEUE);
        return true;
    }
    return false;
}

// ============================================================================
// Command Processing
// ============================================================================
// Both axes -> the single PlayMode value Sonos accepts. See the decode table in
// updateTransportSettings(); the asymmetry worth remembering is that bare
// "SHUFFLE" means shuffle PLUS repeat-all, and shuffle with no repeat is the
// longer "SHUFFLE_NOREPEAT".
static const char* composePlayMode(bool shuffle, const String& repeat) {
    if (shuffle) {
        if (repeat == "ONE") return "SHUFFLE_REPEAT_ONE";
        if (repeat == "ALL") return "SHUFFLE";
        return "SHUFFLE_NOREPEAT";
    }
    if (repeat == "ONE") return "REPEAT_ONE";
    if (repeat == "ALL") return "REPEAT_ALL";
    return "NORMAL";
}

void SonosController::processCommand(CommandRequest_t* cmd) {
    // Taken off the queue: before the early return below, so a read dropped
    // there does not leave queueRoomVolumeRead() thinking one still waits.
    if (cmd->type == CMD_READ_ROOM_VOLUMES) roomVolQueuedMs = 0;
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return;

    // Static buffer to avoid heap allocation for each command
    static char args[256];

    switch (cmd->type) {
        case CMD_PLAY:
            sendSOAP(transportTarget(), "AVTransport", "Play", "<InstanceID>0</InstanceID><Speed>1</Speed>",
                     nullptr, SOAP_TRANSPORT_TIMEOUT_MS);
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                dev->isPlaying = true;
                xSemaphoreGive(deviceMutex);
            }
            notifyUI(UPDATE_PLAYBACK_STATE);
            break;

        case CMD_PAUSE:
            sendSOAP(transportTarget(), "AVTransport", "Pause", "<InstanceID>0</InstanceID>",
                     nullptr, SOAP_TRANSPORT_TIMEOUT_MS);
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                dev->isPlaying = false;
                xSemaphoreGive(deviceMutex);
            }
            notifyUI(UPDATE_PLAYBACK_STATE);
            break;

        case CMD_NEXT:
            // Suppress pollingTask before the SOAP fires: art_download_in_progress=true blocks
            // the early-exit guard. Without this, pollingTask races through during the 200ms
            // vTaskDelay and fires GetPositionInfo concurrently with the Next SOAP + subsequent
            // updateTrackInfo SOAP — 3 simultaneous TCP teardowns exhaust the esp-hosted RX
            // packet pool (P4 internal DMA, not a C6 buffer) → :928.
            art_download_in_progress = true;
            sendSOAP(transportTarget(), "AVTransport", "Next", "<InstanceID>0</InstanceID>",
                     nullptr, SOAP_TRANSPORT_TIMEOUT_MS);
            vTaskDelay(pdMS_TO_TICKS(200));
            updateTrackInfo();  // sets pending_art_url → requestAlbumArt() keeps flag true
            break;

        case CMD_PREV:
            art_download_in_progress = true;  // same race fix as CMD_NEXT
            sendSOAP(transportTarget(), "AVTransport", "Previous", "<InstanceID>0</InstanceID>",
                     nullptr, SOAP_TRANSPORT_TIMEOUT_MS);
            vTaskDelay(pdMS_TO_TICKS(200));
            updateTrackInfo();
            break;

        case CMD_SET_VOLUME:
            // RenderingControl::SetVolume is PER-SPEAKER. Sent to a group's coordinator
            // it moves only that speaker, which is issue #140 ("volume only affects the
            // main speaker of the group"). Groups are controlled through a different
            // service, addressed to the coordinator, and with NO <Channel> argument —
            // including one returns a UPnP error.
            refreshGroupTopology();                       // throttled; usually a no-op
            if (isInMultiSpeakerGroup(dev)) {
                SonosDevice* coord = groupCoordinatorFor(dev);
                snprintf(args, sizeof(args),
                    "<InstanceID>0</InstanceID><DesiredVolume>%d</DesiredVolume>",
                    cmd->value);
                sendSOAP(coord, "GroupRenderingControl", "SetGroupVolume", args);
            } else {
                snprintf(args, sizeof(args),
                    "<InstanceID>0</InstanceID><Channel>Master</Channel><DesiredVolume>%d</DesiredVolume>",
                    cmd->value);
                sendSOAP("RenderingControl", "SetVolume", args);
            }
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                dev->volume = cmd->value;
                xSemaphoreGive(deviceMutex);
            }
            break;

        case CMD_SET_DEVICE_VOLUME: {
            // Same group split as CMD_SET_VOLUME above (issue #140): a speaker in
            // a multi-speaker group is moved via the coordinator's
            // GroupRenderingControl with NO <Channel>, otherwise via its own
            // RenderingControl. The only difference here is the target — an
            // arbitrary device rather than the selected one.
            SonosDevice* target = getDevice(cmd->value2);
            if (!target) break;
            refreshGroupTopology();
            if (isInMultiSpeakerGroup(target)) {
                SonosDevice* coord = groupCoordinatorFor(target);
                snprintf(args, sizeof(args),
                    "<InstanceID>0</InstanceID><DesiredVolume>%d</DesiredVolume>",
                    cmd->value);
                sendSOAP(coord, "GroupRenderingControl", "SetGroupVolume", args);
            } else {
                snprintf(args, sizeof(args),
                    "<InstanceID>0</InstanceID><Channel>Master</Channel><DesiredVolume>%d</DesiredVolume>",
                    cmd->value);
                sendSOAP(target, "RenderingControl", "SetVolume", args);
            }
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                target->volume = cmd->value;
                xSemaphoreGive(deviceMutex);
            }
            break;
        }

        case CMD_SET_ROOM_VOLUME: {
            // One room on its own, grouped or not: its own RenderingControl,
            // with <Channel> - the call CMD_SET_DEVICE_VOLUME above makes for a
            // room that stands alone. No refreshGroupTopology(): nothing here
            // depends on the group. target->volume is left alone: for the
            // selected room it holds the GROUP level while grouped, and the
            // volume poll reads the group's new level within POLL_VOLUME_MODULO.
            const int idx = cmd->value2;
            SonosDevice* target = getDevice(idx);
            if (!target || idx >= MAX_SONOS_DEVICES) break;
            const uint32_t ip = (uint32_t)target->ip;
            char name[40] = "";
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                strlcpy(name, target->roomName.c_str(), sizeof(name));
                xSemaphoreGive(deviceMutex);
            }
            snprintf(args, sizeof(args),
                "<InstanceID>0</InstanceID><Channel>Master</Channel><DesiredVolume>%d</DesiredVolume>",
                (int)cmd->value);
            int code = 0;
            sendSOAP(target, "RenderingControl", "SetVolume", args, &code);
            const bool ok = (code == 200);
            // No answer at all: reading it back would wait out the same
            // connect timeout again, so its slider just goes off.
            const bool gone = !ok && code < 0 && code != SOAP_NOT_SENT;
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                if (idx < deviceCount && (uint32_t)devices[idx].ip == ip) {
                    if (ok) {
                        roomVolVal[idx] = (uint8_t)cmd->value;
                        roomVolIp[idx]  = ip;
                    } else if (gone) {
                        roomVolIp[idx] = 0;
                        roomVolFailIp[idx] = ip;
                    } else {
                        // Not known what it holds now: read it back, so its
                        // slider shows the truth or goes.
                        roomVolPending |= (1UL << idx);
                        roomVolBatchMs = millis();
                    }
                }
                xSemaphoreGive(deviceMutex);
            }
            if (ok) {
                Serial.printf("[GVOL] Set %s (%s) to %d on its own\n",
                              name, IPAddress(ip).toString().c_str(), (int)cmd->value);
            } else if (gone) {
                Serial.printf("[GVOL] Set %s (%s) to %d failed (HTTP %d) - no answer, slider off"
                              " until Rooms is reopened\n",
                              name, IPAddress(ip).toString().c_str(), (int)cmd->value, code);
            } else {
                Serial.printf("[GVOL] Set %s (%s) to %d failed (HTTP %d) - reading it back\n",
                              name, IPAddress(ip).toString().c_str(), (int)cmd->value, code);
                queueRoomVolumeRead();
            }
            break;
        }

        case CMD_READ_ROOM_VOLUMES:
            readNextRoomVolume();
            break;

        case CMD_CLEAR_QUEUE:
            sendSOAP(transportTarget(), "AVTransport", "RemoveAllTracksFromQueue", "<InstanceID>0</InstanceID>");
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                dev->queueSize = 0;
                dev->totalTracks = 0;
                xSemaphoreGive(deviceMutex);
            }
            // Every other queue-mutating command notifies; without this the list
            // still showed the tracks it had just deleted.
            notifyUI(UPDATE_QUEUE);
            break;

        case CMD_SET_MUTE:
            // Same split as SetVolume above — muting a group needs SetGroupMute on the
            // coordinator, again with no <Channel>. This is the second half of #140:
            // "even muting doesn't do anything".
            //
            // The polling task now reads mute back (updateMute()), and must not
            // undo this with a reading taken before the speaker had it. Stamped
            // twice: here, in case the command sat in the queue past the stamp
            // setMute() made at the tap, and again once the call has returned,
            // so the hold-off runs from when the speaker actually has the value.
            muteSetMs = millis();
            refreshGroupTopology();
            if (isInMultiSpeakerGroup(dev)) {
                SonosDevice* coord = groupCoordinatorFor(dev);
                snprintf(args, sizeof(args),
                    "<InstanceID>0</InstanceID><DesiredMute>%d</DesiredMute>",
                    cmd->value);
                sendSOAP(coord, "GroupRenderingControl", "SetGroupMute", args);
            } else {
                snprintf(args, sizeof(args),
                    "<InstanceID>0</InstanceID><Channel>Master</Channel><DesiredMute>%d</DesiredMute>",
                    cmd->value);
                sendSOAP("RenderingControl", "SetMute", args);
            }
            // BEFORE the write below, not after it: updateMute() tests the stamp
            // under deviceMutex, so whatever it does after this write, it does
            // with the stamp already fresh.
            muteSetMs = millis();
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                dev->isMuted = (cmd->value == 1);
                xSemaphoreGive(deviceMutex);
            }
            break;

        // Both setters compose the COMBINED value, because that is what
        // SetPlayMode takes. Sending bare "SHUFFLE" to turn shuffle on also
        // turned repeat-all on, and sending "REPEAT_ALL" to change repeat
        // silently turned shuffle off — each control was wiping the other axis.
        case CMD_SET_SHUFFLE: {
            snprintf(args, sizeof(args),
                "<InstanceID>0</InstanceID><NewPlayMode>%s</NewPlayMode>",
                composePlayMode(cmd->value == 1, dev->repeatMode));
            sendSOAP(transportTarget(), "AVTransport", "SetPlayMode", args);
            updateTransportSettings();
            break;
        }

        case CMD_SET_REPEAT: {
            const char* rp = "NONE";
            if (cmd->value == 1) rp = "ONE";
            else if (cmd->value == 2) rp = "ALL";
            snprintf(args, sizeof(args),
                "<InstanceID>0</InstanceID><NewPlayMode>%s</NewPlayMode>",
                composePlayMode(dev->shuffleMode, rp));
            sendSOAP(transportTarget(), "AVTransport", "SetPlayMode", args);
            updateTransportSettings();
            break;
        }

        case CMD_SEEK: {
            int h = cmd->value / 3600;
            int m = (cmd->value % 3600) / 60;
            int s = cmd->value % 60;
            snprintf(args, sizeof(args),
                "<InstanceID>0</InstanceID><Unit>REL_TIME</Unit><Target>%02d:%02d:%02d</Target>",
                h, m, s);
            sendSOAP(transportTarget(), "AVTransport", "Seek", args, nullptr, SOAP_TRANSPORT_TIMEOUT_MS);
            break;
        }

        case CMD_PLAY_QUEUE_ITEM: {
            Serial.printf("[CMD] PLAY_QUEUE_ITEM: track=%d\n", cmd->value);
            DEV_TRACE("[CMD] PLAY_QUEUE_ITEM MEM: heap=%u dma=%u\n",
                heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                heap_caps_get_free_size(MALLOC_CAP_DMA));
            art_download_in_progress = true;  // same race fix: suppress polling during Seek+Play+settle
            snprintf(args, sizeof(args),
                "<InstanceID>0</InstanceID><Unit>TRACK_NR</Unit><Target>%d</Target>",
                cmd->value);
            sendSOAP(transportTarget(), "AVTransport", "Seek", args);
            vTaskDelay(pdMS_TO_TICKS(100));
            sendSOAP(transportTarget(), "AVTransport", "Play", "<InstanceID>0</InstanceID><Speed>1</Speed>");
            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50))) {
                dev->isPlaying = true;
                xSemaphoreGive(deviceMutex);
            }
            vTaskDelay(pdMS_TO_TICKS(200));
            updateTrackInfo();
            break;
        }

        case CMD_SET_SLEEP_TIMER: {
            // The countdown lives in the speaker - the group's coordinator, like
            // every AVTransport call. An empty duration turns it off. Then read
            // back what it holds, so a refused or lost call does not leave the
            // panel showing a timer that is not there (issue #173).
            char dur[12];
            sleep_timer::formatDuration(dur, sizeof(dur), cmd->value);
            snprintf(args, sizeof(args),
                "<InstanceID>0</InstanceID><NewSleepTimerDuration>%s</NewSleepTimerDuration>", dur);
            sendSOAP(transportTarget(), "AVTransport", "ConfigureSleepTimer", args);
            vTaskDelay(pdMS_TO_TICKS(200));
            if (updateSleepTimer())
                Serial.printf("[SLEEP] Set %s - speaker now holds %d s\n",
                              dur[0] ? dur : "off", (int)sleepLeftAtRead);
            else
                Serial.printf("[SLEEP] Set %s - could not read it back\n", dur[0] ? dur : "off");
            break;
        }

        default:
            break;
    }
}

// ============================================================================
// Background Tasks - Faster polling
// ============================================================================
void SonosController::networkTaskFunction(void* param) {
    SonosController* ctrl = (SonosController*)param;
    CommandRequest_t cmd;

    Serial.printf("[SONOS] Network task started\n");

    while (1) {
        // Check if shutdown requested (for OTA update)
        if (sonos_tasks_shutdown_requested) {
            Serial.println("[SONOS] Network task shutdown requested - exiting");
            ctrl->networkTaskHandle = NULL;
            vTaskDelete(NULL);
            return;
        }

        if (xQueueReceive(ctrl->commandQueue, &cmd, pdMS_TO_TICKS(20))) {
            ctrl->processCommand(&cmd);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void SonosController::pollingTaskFunction(void* param) {
    SonosController* ctrl = (SonosController*)param;
    uint32_t tick = 0;
    uint32_t reconnectTick = 0;

    Serial.printf("[SONOS] Polling task started\n");

    // Initial queue load
    vTaskDelay(pdMS_TO_TICKS(1000));
    ctrl->updateQueue();

    // Track previous URI to detect station changes
    static String previousURI = "";

    while (1) {
        // Check if shutdown requested (for OTA update)
        if (sonos_tasks_shutdown_requested) {
            Serial.println("[SONOS] Polling task shutdown requested - exiting");
            ctrl->pollingTaskHandle = NULL;
            vTaskDelete(NULL);
            return;
        }

        SonosDevice* dev = ctrl->getCurrentDevice();

        // Auto-reconnect when disconnected
        if (dev && !dev->connected) {
            reconnectTick++;
            // Try to reconnect every 2 seconds (7 * 300ms)
            if (reconnectTick % 7 == 0) {
                Serial.println("[SONOS] Attempting to reconnect...");
                dev->errorCount = 0;  // Reset error count
                ctrl->updateTrackInfo();  // Try to fetch data
                if (dev->connected) {
                    Serial.println("[SONOS] Reconnected successfully!");
                    ctrl->updateQueue();  // Refresh queue on reconnect
                }
            }
        } else {
            reconnectTick = 0;
        }

        if (dev && dev->connected) {
            // ── Per-cycle DMA snapshot ────────────────────────────────────────────
            // Log DMA at the START of every poll cycle (before any SOAP fires).
            // This pinpoints exactly when/where the mystery 68KB drop occurs.
            {
                static size_t cycle_session_start = 0;
                static uint32_t cycle_count = 0;
                size_t dma_cycle = heap_caps_get_free_size(MALLOC_CAP_DMA);
                if (cycle_session_start == 0) cycle_session_start = dma_cycle;
                cycle_count++;
                int cycle_delta = (int)((long)dma_cycle - (long)cycle_session_start);
                // Log: every cycle when DMA < 60KB (danger zone), else every 20 cycles
                if (dma_cycle < 60000 || cycle_count % 20 == 0) {
                    DMA_LOG("[POLL/DMA] cycle=%u dma=%uKB session=%+dKB art_dl=%d\n",
                                  (unsigned)cycle_count,
                                  (unsigned)(dma_cycle / 1024),
                                  cycle_delta / 1024,
                                  (int)art_download_in_progress);
                }
            }
            // ── SDIO early-exit guard ─────────────────────────────────────────────
            // 500-storm early-exit was removed (caused SDIO idle → DMA clock-gate);
            // 500 protection is handled by the inside-mutex 200ms post-500 drain in art,
            // art_download_in_progress suppression during downloads, and the post-SOAP-1
            // (in_500_now) guard skipping updatePlaybackState below.
            // Watchdog on art_download_in_progress (issue #158).
            //
            // The art task sets that flag around a download and the branch below
            // skips ALL SOAPs while it is true. If a download hangs, nothing
            // clears it: the only clears live at the top of the art task's next
            // loop iteration, which a hung task never reaches. One user's log
            // showed 338 consecutive "[POLL] Skip: art_dl=1 post_dl=0
            // settling=0" lines over nine minutes with no [ART] line after the
            // flag was set - the UI frozen on the last track until they pulled
            // the plug.
            //
            // Timed here rather than at the set sites so the art task keeps its
            // SDIO/DMA timing exactly as the crash-defence layers expect. The
            // consumer notices it has been starved and takes its own poll back.
            // Art may still be mid-flight; a stale cover is a far smaller price
            // than a panel that needs a power cycle.
            {
                // Function-level statics, so they survive the polling task being
                // destroyed and recreated (OTA suspend/resume). If that happened
                // while the flag was true, a timestamp from the previous session
                // would look ancient and clear the flag on the very first check -
                // letting polling run during a genuine download, the exact thing
                // the flag exists to prevent. Re-arming whenever the gap since the
                // last check exceeds the ceiling catches it: the task was not
                // running, so it has no standing to judge how long this has held.
                static unsigned long art_flag_since = 0;
                static unsigned long art_flag_last_seen = 0;
                const unsigned long now_ms = millis();

                if (art_flag_last_seen != 0 &&
                    now_ms - art_flag_last_seen > ART_FLAG_MAX_HOLD_MS) {
                    art_flag_since = 0;          // we were not watching; start over
                }
                art_flag_last_seen = now_ms;

                if (!art_download_in_progress) {
                    art_flag_since = 0;
                } else if (art_flag_since == 0) {
                    art_flag_since = now_ms;
                } else if (now_ms - art_flag_since > ART_FLAG_MAX_HOLD_MS) {
                    Serial.printf("[POLL] art_dl held %lums (> %dms) - art task is "
                                  "stuck; resuming polling (issue #158)\n",
                                  now_ms - art_flag_since, ART_FLAG_MAX_HOLD_MS);
                    art_download_in_progress = false;
                    art_flag_since = 0;
                }
            }

            // The same watchdog for the clock photo's flag, kept SEPARATE on
            // purpose. Merging them into one timer would break both: if art
            // clears while the photo is still set, a shared art_flag_since
            // never resets and the timer then measures the wrong interval.
            // Two timers tick on the same poll cycles, so the combined ceiling
            // is max(45s, 60s), not the sum.
            {
                static unsigned long photo_flag_since = 0;
                static unsigned long photo_flag_last_seen = 0;
                const unsigned long now_ms = millis();

                // Same re-arm as above: these are function statics, so they
                // survive the polling task being destroyed and recreated across
                // OTA. A timestamp from the previous session would look ancient
                // and clear the flag on the first check, letting polling run
                // during a genuine photo download.
                if (photo_flag_last_seen != 0 &&
                    now_ms - photo_flag_last_seen > CLOCK_PHOTO_FLAG_MAX_HOLD_MS) {
                    photo_flag_since = 0;
                }
                photo_flag_last_seen = now_ms;

                if (!clock_photo_in_progress) {
                    photo_flag_since = 0;
                } else if (photo_flag_since == 0) {
                    photo_flag_since = now_ms;
                } else if (now_ms - photo_flag_since > CLOCK_PHOTO_FLAG_MAX_HOLD_MS) {
                    Serial.printf("[POLL] clock photo flag held %lums (> %dms) - "
                                  "clockBgTask is stuck; resuming polling\n",
                                  now_ms - photo_flag_since, CLOCK_PHOTO_FLAG_MAX_HOLD_MS);
                    clock_photo_in_progress = false;
                    photo_flag_since = 0;
                }
            }

            {
                bool post_download  = last_art_download_end_ms > 0 &&
                                      millis() - last_art_download_end_ms < SDIO_INTER_DOWNLOAD_MS;
                bool track_settling = last_track_change_ms > 0 &&
                                      millis() - last_track_change_ms < SDIO_TRACK_CHANGE_SETTLE_MS;

                // Art downloading (or post-download residue): skip ALL SOAPs, short sleep.
                if (art_download_in_progress || clock_photo_in_progress ||
                    post_download || track_settling) {
#if SONOS_DEV_TOOLS
                    static unsigned long last_poll_skip_log = 0;
                    if (millis() - last_poll_skip_log > 2000) {
                        // photo= is in this log deliberately: the last two
                        // suppression bugs were diagnosed from this line, and
                        // without it a bench log cannot say which flag is
                        // holding polling down.
                        DEV_TRACE("[POLL] Skip: art_dl=%d photo=%d post_dl=%d settling=%d\n",
                            (int)art_download_in_progress, (int)clock_photo_in_progress,
                            (int)post_download, (int)track_settling);
                        last_poll_skip_log = millis();
                    }
#endif
                    vTaskDelay(pdMS_TO_TICKS(track_settling ? 1000 : POLL_BASE_INTERVAL_MS));
                    continue;
                }
            }
            // ─────────────────────────────────────────────────────────────────────

            // Track info every cycle for instant updates when changing sources
            ctrl->updateTrackInfo();

            // ── Post-SOAP-1 guard ─────────────────────────────────────────────────
            // updateTrackInfo() calls onSonosUpdate() which may set pending_art_url
            // synchronously (same task). If a track just changed, skip GetTransportInfo
            // this cycle — its SOAP response + UPnP NOTIFY burst overlap in pkt_rxbuff.
            // Guard uses pending != last (not just isEmpty) so it clears once the art
            // task downloads and syncs them. isEmpty() never cleared → d->isPlaying stuck.
            // in_500_now: also skip GetTransportInfo when GetPositionInfo just returned
            // 500 — both SOAP responses + Sonos NOTIFYs in same cycle overflow pkt_rxbuff.
            // Timeout (10s): if art permanently fails (DMA floor), guard would fire forever
            // → updatePlaybackState() never runs → progress bar freezes. After 10s we give
            // up waiting and let GetTransportInfo through so playback state stays live.
            {
                bool in_500_now = last_transient_500_ms > 0 &&
                                  millis() - last_transient_500_ms < SDIO_STORM_COOLDOWN_MS;
                bool art_still_pending = isAlbumArtPending() &&
                                         last_track_change_ms > 0 &&
                                         millis() - last_track_change_ms < 10000;
                if (art_still_pending || in_500_now) {
                    tick++;
                    vTaskDelay(pdMS_TO_TICKS(POLL_BASE_INTERVAL_MS));
                    continue;
                }
            }

            ctrl->updatePlaybackState();

            // ── On-demand queue window fetch ──────────────────────────────────────
            // Placed here (after both mandatory SOAPs, BEFORE mid-cycle guard) so
            // it executes even during stable playback when pending==last_art_url.
            // Two triggers:
            //   (a) User opens queue screen / taps refresh → ev_queue() sets flag
            //   (b) Track number changed → auto-set below so Next Up stays current
            {
                static int lastQueuedTrackNum = -1;
                // Auto-trigger when track number changes (keeps Next Up populated)
                if (!dev->isRadioStation && dev->currentTrackNumber > 0 &&
                    dev->currentTrackNumber != lastQueuedTrackNum) {
                    int half  = SONOS_QUEUE_BATCH_SIZE / 2;
                    int start = dev->currentTrackNumber - half;
                    if (start < 0) start = 0;
                    if (dev->totalTracks > 0 && start + SONOS_QUEUE_BATCH_SIZE > dev->totalTracks)
                        start = dev->totalTracks - SONOS_QUEUE_BATCH_SIZE;
                    if (start < 0) start = 0;
                    queue_fetch_start_index = start;
                    queue_fetch_requested   = true;
                    lastQueuedTrackNum = dev->currentTrackNumber;
                }

                if (queue_fetch_requested) {
                    queue_fetch_requested = false;
                    size_t dma_now = heap_caps_get_free_size(MALLOC_CAP_DMA);
                    if (dma_now >= ART_MIN_DMA_PRE_BURST) {
                        ctrl->updateQueue(queue_fetch_start_index);
                        vTaskDelay(pdMS_TO_TICKS(SDIO_POST_QUEUE_DRAIN_MS));
                    } else {
                        // Throttled to once per 2s, like the [POLL] Skip: line above.
                        // The flag re-arms unconditionally, so once it is set with DMA
                        // below the gate this printed on EVERY 300ms cycle for the rest
                        // of the session — and free DMA sits at 38-42KB from song two
                        // onwards by design, i.e. below ART_MIN_DMA_PRE_BURST (56KB).
                        // So the steady state was ~3.3 lines/s into the USB CDC forever.
                        // The retry behaviour below is unchanged; only the log is gated.
                        static uint32_t last_defer_log_ms = 0;
                        if (millis() - last_defer_log_ms >= 2000) {
                            last_defer_log_ms = millis();
                            Serial.printf("[POLL] Queue fetch deferred: DMA too low (%uKB)\n",
                                          (unsigned)(dma_now / 1024));
                        }
                        queue_fetch_requested = true;  // retry next cycle
                    }
                }
            }

            // ── Mid-cycle guard ───────────────────────────────────────────────────
            // Skip optional SOAPs while a new track's art is still pending download.
            // Guard clears once the art task downloads and syncs pending_art_url=last_art_url.
            // Uses != last_art_url (NOT !isEmpty()): isEmpty() is true for any stream with
            // art → would block volume/transport/queue polling forever during stable playback.
            // The vTaskDelay is OUTSIDE the connected-device block (bottom of the while
            // loop), so `continue` here skips it entirely — this guard must delay itself
            // or it spins the optional-SOAP section with zero inter-cycle pause (the exact
            // SOAP storm the rest of this architecture exists to prevent). The sibling
            // guards above both delay before continuing.
            // Bounded by the same 10s window as the guard above: art abort paths leave
            // art_download_in_progress set deliberately, and isAlbumArtPending() also
            // returns true on art_mutex timeout — without a bound, either one stalls
            // volume/transport/queue polling forever.
            if ((art_download_in_progress || clock_photo_in_progress || isAlbumArtPending()) &&
                last_track_change_ms > 0 && millis() - last_track_change_ms < 10000) {
                tick++;
                vTaskDelay(pdMS_TO_TICKS(POLL_BASE_INTERVAL_MS));
                continue;
            }
            // ─────────────────────────────────────────────────────────────────────

            // ── Battery (issue #165) ─────────────────────────────────────────────
            // After the mid-cycle guard, so never alongside an art download. At most
            // one small GET per BATTERY_PROBE_SPACING_MS, and only when a speaker is
            // due: a system without portables is probed once per speaker, then never.
            if (batteryPollStep()) {
                vTaskDelay(pdMS_TO_TICKS(200));  // let the network settle, as after GetMediaInfo
            }

            // ── Sleep timer (issue #173) ─────────────────────────────────────────
            // Same slot and the same reasoning as battery: one small SOAP, never
            // alongside an art download. See sleepPollDue() for the cadence.
            if (ctrl->sleepPollDue()) {
                ctrl->sleepPollNow = false;
                ctrl->updateSleepTimer();
                vTaskDelay(pdMS_TO_TICKS(200));
            }

            // Detect station change and fetch station name immediately
            if (dev->isRadioStation && dev->currentURI != previousURI) {
                Serial.printf("[RADIO] Station changed - fetching station name immediately\n");
                ctrl->updateMediaInfo();
                previousURI = dev->currentURI;
                vTaskDelay(pdMS_TO_TICKS(200));  // Allow network to recover after GetMediaInfo
            }

            // Media info for radio (station name) periodic refresh
            if (tick % POLL_MEDIA_INFO_MODULO == 0 && dev->isRadioStation) {
                ctrl->updateMediaInfo();
                vTaskDelay(pdMS_TO_TICKS(200));
            }

            // Clear previous URI when not on radio
            if (!dev->isRadioStation && previousURI.length() > 0) {
                previousURI = "";
            }

            // Volume polling
            if (tick % POLL_VOLUME_MODULO == 0) {
                ctrl->updateVolume();
            }

            // Transport settings and mute polling: ONE request per slot, taking
            // turns, so reading mute adds no SOAP to the cycle - each of the two
            // is read every other slot instead. Shuffle and repeat changed in the
            // Sonos app therefore show up a slot later than they used to; the
            // panel's own shuffle/repeat taps read back at once in
            // processCommand() and are not affected.
            //
            // A flag moved on each slot actually reached, not tick parity: the
            // guards above skip slots, and parity could then starve one of the two.
            // While the panel's own mute command is settling the reading would
            // be thrown away, so that slot goes to the transport settings rather
            // than to a request whose answer nobody uses, and mute keeps its
            // turn for the first slot after the hold-off. Never both in one slot.
            if (tick % POLL_TRANSPORT_MODULO == 0) {
                static bool mute_turn = false;
                if (mute_turn && !ctrl->muteSettling()) {
                    ctrl->updateMute();
                    mute_turn = false;
                } else {
                    ctrl->updateTransportSettings();
                    mute_turn = true;
                }
            }

            // Background queue refresh every POLL_QUEUE_MODULO cycles (60s).
            // Uses windowed fetch centred on currentTrackNumber — same window as on-demand.
            //
            // Radio no longer skips this outright (issue #198). It used to, to
            // save the ~20KB DIDL parse when there is no next-track to show -
            // but the QUEUE still exists while radio plays, and the player's
            // Next-up panel still renders from the cached copy. Clear the queue
            // in the Sonos app with a station playing and nothing ever re-read
            // it: the stale "next" sat there until the user opened the Queue
            // screen, whose refresh button sets queue_fetch_requested by hand. That
            // is exactly what the reporter described, including the workaround.
            //
            // So on radio we ask only for the COUNT, and do the expensive fetch
            // only when it actually moved. Costs one small SOAP a minute on a
            // path that was doing none, and keeps the DMA saving the guard was
            // added for in the usual case where nothing changed.
            if (tick % POLL_QUEUE_MODULO == 0) {
                size_t dma_now = heap_caps_get_free_size(MALLOC_CAP_DMA);
                bool   do_full = !dev->isRadioStation;

                if (dev->isRadioStation && dma_now >= ART_MIN_DMA_PRE_BURST) {
                    const int n = ctrl->queueTrackCount();
                    // -1 is "the speaker did not answer", NOT "zero tracks" -
                    // treating a busy speaker as an emptied queue would wipe a
                    // perfectly good Next-up on one dropped SOAP.
                    if (n >= 0 && n != dev->totalTracks) {
                        Serial.printf("[POLL] Queue changed under radio: %d -> %d\n",
                                      dev->totalTracks, n);
                        do_full = true;
                    }
                    vTaskDelay(pdMS_TO_TICKS(SDIO_POST_QUEUE_DRAIN_MS));
                }

                if (do_full && dma_now >= ART_MIN_DMA_PRE_BURST) {
                    int half  = SONOS_QUEUE_BATCH_SIZE / 2;
                    int start = (dev->currentTrackNumber > 0) ? (dev->currentTrackNumber - half) : 0;
                    if (start < 0) start = 0;
                    if (dev->totalTracks > 0 && start + SONOS_QUEUE_BATCH_SIZE > dev->totalTracks)
                        start = dev->totalTracks - SONOS_QUEUE_BATCH_SIZE;
                    if (start < 0) start = 0;
                    ctrl->updateQueue(start);
                    vTaskDelay(pdMS_TO_TICKS(SDIO_POST_QUEUE_DRAIN_MS));
                } else {
                    Serial.printf("[POLL] Queue poll skipped: DMA too low (%uKB < %uKB)\n",
                                  (unsigned)(dma_now / 1024), (unsigned)(ART_MIN_DMA_PRE_BURST / 1024));
                }
            }

            tick++;
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_BASE_INTERVAL_MS));
    }
}

void SonosController::suspendTasks() {
    // Request clean shutdown and WAIT for tasks to exit
    // This ensures HTTPClient destructors run and SDIO buffers are freed properly
    Serial.println("[SONOS] Requesting background tasks to stop...");
    sonos_tasks_shutdown_requested = true;

    // Wait up to 5 seconds for tasks to exit cleanly
    int wait_count = 0;
    while ((pollingTaskHandle != NULL || networkTaskHandle != NULL) && wait_count < 50) {
        vTaskDelay(pdMS_TO_TICKS(100));
        wait_count++;
    }

    // Force-delete any tasks that didn't exit in time
    bool forced = false;
    if (pollingTaskHandle != NULL) {
        Serial.println("[SONOS] WARNING: Force-deleting polling task (didn't exit in time)");
        vTaskDelete(pollingTaskHandle);
        pollingTaskHandle = NULL;
        forced = true;
    }
    if (networkTaskHandle != NULL) {
        Serial.println("[SONOS] WARNING: Force-deleting network task (didn't exit in time)");
        vTaskDelete(networkTaskHandle);
        networkTaskHandle = NULL;
        forced = true;
    }

    // H-5: a force-deleted task may have died mid-sendSOAP/updateTrackInfo holding
    // deviceMutex, poisoning it (all SonosDevice access would deadlock after resumeTasks).
    // Both background tasks are now gone and no other task takes deviceMutex during the
    // OTA shutdown window, so recreate it from a clean state. (network_mutex is recreated
    // unconditionally by the OTA caller, which also covers the force-killed clock-bg task.)
    if (forced && deviceMutex != NULL) {
        vSemaphoreDelete(deviceMutex);
        deviceMutex = xSemaphoreCreateMutex();
        Serial.println("[SONOS] deviceMutex recreated after force-delete (clean state)");
    }

    Serial.println("[SONOS] ✓ Background tasks stopped, WiFi buffers freed");
}

void SonosController::resumeTasks() {
    // Recreate tasks after failed OTA (successful OTA reboots device)
    Serial.println("[SONOS] Recreating background tasks");
    sonos_tasks_shutdown_requested = false;  // Reset shutdown flag
    startTasks();  // This will recreate polling and network tasks
    Serial.println("[SONOS] ✓ Background tasks recreated");
}

// ============================================================================
// Group Management
// ============================================================================

bool SonosController::joinGroup(int deviceIndex, int coordinatorIndex) {
    if (deviceIndex < 0 || deviceIndex >= deviceCount) return false;
    if (coordinatorIndex < 0 || coordinatorIndex >= deviceCount) return false;
    if (deviceIndex == coordinatorIndex) return false;  // Can't join self

    SonosDevice* device = &devices[deviceIndex];
    SonosDevice* coordinator = &devices[coordinatorIndex];

    if (coordinator->rinconID.length() == 0) {
        Serial.println("[GROUP] Coordinator has no RINCON ID");
        return false;
    }

    // Build the x-rincon URI to join the coordinator
    char uri[128];
    snprintf(uri, sizeof(uri), "x-rincon:%s", coordinator->rinconID.c_str());

    // Send SetAVTransportURI to the device we want to join
    // This tells it to follow the coordinator's playback
    char args[256];
    snprintf(args, sizeof(args),
        "<InstanceID>0</InstanceID>"
        "<CurrentURI>%s</CurrentURI>"
        "<CurrentURIMetaData></CurrentURIMetaData>",
        uri);

    // Send to the device being joined, addressed explicitly (H-7 — no index swap).
    String resp = sendSOAP(device, "AVTransport", "SetAVTransportURI", args);

    bool success = (resp.length() > 0 && resp.indexOf("Fault") < 0);

    if (success) {
        Serial.printf("[GROUP] %s joined group with coordinator %s\n",
            device->roomName.c_str(), coordinator->roomName.c_str());

        // Update group info
        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100))) {
            device->groupCoordinatorUUID = coordinator->rinconID;
            device->isGroupCoordinator = false;
            coordinator->isGroupCoordinator = true;
            xSemaphoreGive(deviceMutex);
        }

        notifyUI(UPDATE_GROUPS);
    } else {
        Serial.printf("[GROUP] Failed to join %s to group\n", device->roomName.c_str());
    }

    return success;
}

// Move a speaker into another group, taking its own group members along.
//
// The Groups screen used to offer only standalone speakers as join targets, so this case
// could not arise from the UI. Now that a speaker already in another group can be picked,
// joining just that one speaker would strand the rest of its group behind a coordinator
// that is no longer theirs. Sonos would eventually elect a replacement, but the user
// asked for the group to move, so move it.
int SonosController::joinGroupCascade(int deviceIndex, int coordinatorIndex) {
    if (deviceIndex < 0 || deviceIndex >= deviceCount) return 0;
    if (coordinatorIndex < 0 || coordinatorIndex >= deviceCount) return 0;
    if (deviceIndex == coordinatorIndex) return 0;

    // Snapshot the followers BEFORE the first join — joinGroup() rewrites the very
    // membership fields this loop reads.
    int followers[MAX_SONOS_DEVICES];
    int followerCount = 0;
    if (devices[deviceIndex].isGroupCoordinator) {
        String lead = devices[deviceIndex].rinconID;
        for (int i = 0; i < deviceCount && followerCount < MAX_SONOS_DEVICES; i++) {
            if (i == deviceIndex || i == coordinatorIndex) continue;
            if (uuidEquals(devices[i].groupCoordinatorUUID, lead)) followers[followerCount++] = i;
        }
    }

    int moved = 0;
    if (joinGroup(deviceIndex, coordinatorIndex)) moved++;

    for (int i = 0; i < followerCount; i++) {
        vTaskDelay(pdMS_TO_TICKS(150));      // same spacing as the other group SOAP loops
        if (joinGroup(followers[i], coordinatorIndex)) moved++;
    }

    if (followerCount > 0) {
        Serial.printf("[GROUP] Cascaded %d of %d speaker(s) into %s\n",
                      moved, followerCount + 1, devices[coordinatorIndex].roomName.c_str());
    }
    return moved;
}

bool SonosController::leaveGroup(int deviceIndex) {
    if (deviceIndex < 0 || deviceIndex >= deviceCount) return false;

    SonosDevice* device = &devices[deviceIndex];

    // BecomeCoordinatorOfStandaloneGroup makes the device leave its group
    // and become a standalone player. Addressed explicitly (H-7 — no index swap).
    String resp = sendSOAP(device, "AVTransport", "BecomeCoordinatorOfStandaloneGroup",
        "<InstanceID>0</InstanceID>");

    bool success = (resp.length() > 0 && resp.indexOf("Fault") < 0);

    if (success) {
        Serial.printf("[GROUP] %s left group (now standalone)\n", device->roomName.c_str());

        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100))) {
            device->groupCoordinatorUUID = "";
            device->isGroupCoordinator = true;  // Standalone = coordinator of self
            device->groupMemberCount = 1;
            xSemaphoreGive(deviceMutex);
        }

        notifyUI(UPDATE_GROUPS);
    } else {
        Serial.printf("[GROUP] Failed to remove %s from group\n", device->roomName.c_str());
    }

    return success;
}

void SonosController::updateGroupInfo() {
    // Prefer the single-call topology read: one SOAP instead of one per device, and it
    // reports membership directly rather than inferring it from transport URIs. force=true
    // because the caller is an explicit user action (opening Groups, or just after a
    // join/leave) and must not be served stale data.
    if (refreshGroupTopology(/*force=*/true)) {
        notifyUI(UPDATE_GROUPS);
        return;
    }
    // Topology unavailable (older firmware, or the call failed) — fall back to the
    // original per-device inference below.
    Serial.println("[GROUP] Topology unavailable — falling back to per-device GetMediaInfo");

    // Query each device for its group coordinator
    for (int i = 0; i < deviceCount; i++) {
        SonosDevice* dev = &devices[i];

        // GetMediaInfo contains the current transport URI which tells us about grouping.
        // Addressed explicitly (H-7 — no currentDeviceIndex swap that polling could read).
        String resp = sendSOAP(dev, "AVTransport", "GetMediaInfo", "<InstanceID>0</InstanceID>");

        if (resp.length() > 0) {
            String currentURI = extractXML(resp, "CurrentURI");

            if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100))) {
                // Check if this device is following another (x-rincon:RINCON_xxx format)
                if (currentURI.startsWith("x-rincon:")) {
                    // Extract coordinator RINCON from URI
                    // Canonicalised for the same reason as the topology path.
                    dev->groupCoordinatorUUID = canonicalUuid(currentURI.substring(9));
                    dev->isGroupCoordinator = false;
                } else {
                    // Not following anyone - either standalone or is a coordinator
                    dev->groupCoordinatorUUID = dev->rinconID;  // Self
                    dev->isGroupCoordinator = true;
                }
                xSemaphoreGive(deviceMutex);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(50));  // Small delay between queries
    }

    // Now count members for each coordinator
    for (int i = 0; i < deviceCount; i++) {
        if (devices[i].isGroupCoordinator) {
            int count = 1;  // Count self
            for (int j = 0; j < deviceCount; j++) {
                if (i != j && uuidEquals(devices[j].groupCoordinatorUUID, devices[i].rinconID)) {
                    count++;
                }
            }
            devices[i].groupMemberCount = count;
        } else {
            devices[i].groupMemberCount = 0;  // Non-coordinators don't have members
        }
    }

    notifyUI(UPDATE_GROUPS);
}

// ============================================================================
// RINCON UUID comparison — read this before touching group membership
// ----------------------------------------------------------------------------
// rinconID is stored exactly as the speaker's device description spells it
// (<UDN>uuid:RINCON_B8E937...</UDN> — uppercase). But we learn the SAME id from other
// sources that do not agree on case:
//
//   - refreshGroupTopology() lowercases its whole GetZoneGroupState response before
//     parsing, because RINCON case varies between firmwares;
//   - fetchZoneTopology() in sonos_discovery.cpp lowercases too;
//   - the x-rincon: transport URI carries whatever the speaker felt like sending.
//
// Eight places across the controller and the UI decided membership with a plain
// case-sensitive String ==, e.g.
//
//     member->groupCoordinatorUUID == dev->rinconID          (ui_groups_screen.cpp)
//
// In v1.15.1 refreshGroupTopology() started storing its lowercase UUIDs directly, and
// all eight silently returned false: the group row rendered "Standalone", its member
// list came up empty, and so did "Add speakers" — the follow-up report on issue #140,
// "12 speakers, 1 group" with nothing under it.
//
// Two layers, because fixing only one leaves the trap armed:
//
//   uuidEquals()   — every membership comparison goes through it, so a future writer
//                    storing an odd casing cannot break the screens again. This is the
//                    layer that matters. Never write `a == b` on a RINCON id.
//   canonicalUuid() — normalises on the way IN, so what is stored is tidy and any code
//                    that formats a UUID into a URI gets the spelling Sonos expects.
// ============================================================================
bool SonosController::uuidEquals(const String& a, const String& b) {
    return sonos_topology::uuidEquals(a.c_str(), a.length(), b.c_str(), b.length());
}

String SonosController::canonicalUuid(const String& uuid) {
    if (uuid.length() == 0) return uuid;
    for (int i = 0; i < deviceCount; i++) {
        if (uuidEquals(devices[i].rinconID, uuid)) return devices[i].rinconID;
    }
    return uuid;   // a speaker we never discovered — keep what the topology said
}

// ============================================================================
// Group topology — one call, authoritative
// ----------------------------------------------------------------------------
// updateGroupInfo() infers grouping from each device's transport URI: one
// GetMediaInfo per device, 50ms apart, so N SOAPs for N speakers. It is also only
// ever called from the Groups screen, which means a group created in the Sonos app
// stays invisible to us until the user happens to open that screen — and the volume
// slider lives on the main screen.
//
// GetZoneGroupState returns the whole topology in a single response:
//
//   <ZoneGroup Coordinator="RINCON_A" ID="RINCON_A:1">
//     <ZoneGroupMember UUID="RINCON_A" ZoneName="Kitchen" .../>
//     <ZoneGroupMember UUID="RINCON_B" ZoneName="Lounge"  .../>
//   </ZoneGroup>
//
// so coordinator, membership and member count all come from one SOAP.
//
// Rooms from the same reply
// ----------------------------------------------------------------------------
// Every <ZoneGroupMember> also carries ZoneName and Location: the room's name
// and where it lives. A fast boot knows only the remembered speaker, and the
// others used to appear only after a ~20 s broadcast search that blocks the
// screen. This reply is already in hand, so a member that is not in devices[]
// is appended to it here - no extra request - and the Rooms list is whole the
// first time it is opened.
//
// What is not a room is left out on the same signals discovery uses (#211):
//   - <Satellite> children (sub, Sub Mini, surrounds) are never members at all;
//   - a member with Invisible="1" is the second speaker of a stereo pair, a sub
//     bonded to a non-theatre speaker, or a Boost / Bridge;
//   - a member whose room name or address a known room already has is that
//     room again - discovery's room-name dedup.
// Stricter than discovery in ONE place, on purpose. Discovery never hides an id
// the topology calls a coordinator, because a room wrongly hidden there is a
// room nobody can pick. Here a room wrongly skipped still has "Find my other
// speakers", while one wrongly added would turn up unasked in every household
// with a Boost, which is exactly an invisible coordinator.
//
// devices[] is only ever APPENDED to. UI rows hold slot indexes, so nothing is
// reordered or removed, and nothing is added while a search rebuilds the list.
//
// A learned room has no line-in answer. That comes from its device description,
// which is deliberately not fetched here: hasLineIn stays at its safe default
// (false) and lineInUnknownMask records that nobody asked.
//
// Nor a battery reading, for the same reason. batteryPollStep() walks devices[],
// so without a gate every learned room would get its own GET from then on; it
// skips a learned room (isRoomUnprobed) until that room is selected or a search
// is run. Until then a learned Roam or Move shows no battery badge in Rooms.
// ============================================================================
namespace {

// What refreshGroupTopology() made of one <ZoneGroupMember>. Kept per member so
// the log lines can be written AFTER deviceMutex is given back.
enum : uint8_t {
    TOPO_KNOWN = 0,       // already in devices[], matched by RINCON
    TOPO_LEARNED,         // appended to devices[] by this pass
    TOPO_HIDDEN,          // Invisible="1" - not a room
    TOPO_SAME_ROOM,       // a known room already has this name
    TOPO_SAME_ADDRESS,    // a known room already has this address
    TOPO_UNUSABLE,        // no id, no name or no IPv4 address to reach it at
    TOPO_LIST_FULL,       // devices[] is at MAX_SONOS_DEVICES
    TOPO_SCAN_RUNNING,    // discoverDevices() is rebuilding devices[]
};

const char* topoNoteText(uint8_t note) {
    switch (note) {
        case TOPO_SAME_ROOM:    return "a known room already has this name";
        case TOPO_SAME_ADDRESS: return "a known room already has this address";
        case TOPO_UNUSABLE:     return "no usable name or address in the topology";
        case TOPO_LIST_FULL:    return "the room list is full";
        case TOPO_SCAN_RUNNING: return "a speaker search is running";
        default:                return "not placed";
    }
}

// The parse output for one call. ~2.2KB, so it is taken from PSRAM for the
// length of the call rather than kept as statics: the member record grew from a
// bare UUID to UUID + name + address, and that much more .bss would come out of
// the DMA-capable internal RAM the SDIO link lives on. Being per call it is
// also private to the call - two tasks run this function - which is what lets
// the logging happen outside deviceMutex.
struct TopologyScratch {
    sonos_topology::Group  groups[MAX_SONOS_DEVICES];
    sonos_topology::Member members[MAX_SONOS_DEVICES * 2];
    uint8_t                note[MAX_SONOS_DEVICES * 2];
};

}  // namespace

static_assert(MAX_SONOS_DEVICES <= 32, "lineInUnknownMask holds one bit per devices[] slot");

// CALLER HOLDS deviceMutex. Appends, never rewrites: an existing slot is not
// touched whatever the topology says about it.
uint8_t SonosController::learnRoomFromTopology(const sonos_topology::Member& m) {
    if (m.invisible) return TOPO_HIDDEN;

    // discoverDevices() empties devices[] and refills it by index from the UI
    // task. It sets this before it touches the list, so a slot appended now
    // would land in the middle of its scan.
    if (discovering) return TOPO_SCAN_RUNNING;

    // Bounded copies: the slices point into the response and are not
    // null-terminated. A name or id too long for its buffer is refused whole
    // rather than stored cut - a cut can land inside an entity or a UTF-8
    // character.
    uint8_t oct[4];
    char    ubuf[64];
    char    nbuf[96];
    if (m.uuid.len == 0 || m.uuid.len >= sizeof(ubuf) ||
        m.zoneName.len == 0 || m.zoneName.len >= sizeof(nbuf) ||
        !sonos_topology::parseIPv4(m.host.ptr, m.host.len, oct) ||
        (oct[0] | oct[1] | oct[2] | oct[3]) == 0) {
        return TOPO_UNUSABLE;
    }
    memcpy(ubuf, m.uuid.ptr, m.uuid.len);
    ubuf[m.uuid.len] = '\0';
    memcpy(nbuf, m.zoneName.ptr, m.zoneName.len);
    nbuf[m.zoneName.len] = '\0';

    // The name is still entity-encoded once (a document inside a document).
    // decodeHTML() is what getRoomName() runs on the description's <roomName>,
    // so a room reads the same whichever way the panel learned it - which the
    // name comparison below depends on.
    String room = decodeHTML(String(nbuf));
    if (sonos_topology::roomNameEquals(room.c_str(), room.length(), "", 0)) return TOPO_UNUSABLE;
    const IPAddress ip(oct[0], oct[1], oct[2], oct[3]);

    for (int i = 0; i < deviceCount; i++) {
        // The same address under another id: a remembered speaker whose cached
        // RINCON is empty or out of date, or the twin a search folded into its
        // room and kept only as pairIP.
        if (devices[i].ip == ip || devices[i].pairIP == ip) return TOPO_SAME_ADDRESS;
        // The same room name: discovery keeps one entry per room name, and a
        // second row called "Kitchen" is the leak #211 was about.
        if (sonos_topology::roomNameEquals(devices[i].roomName.c_str(), devices[i].roomName.length(),
                                           room.c_str(), room.length())) {
            return TOPO_SAME_ROOM;
        }
    }
    if (deviceCount >= MAX_SONOS_DEVICES) return TOPO_LIST_FULL;

    // The slot may have held another speaker before a search shrank the list,
    // so everything a row or the player can show is set, not just the identity.
    // Filled completely BEFORE deviceCount moves: readers bound themselves by
    // deviceCount, and not all of them take the lock to read it.
    SonosDevice& d = devices[deviceCount];
    d.ip = ip;
    d.pairIP = IPAddress();
    d.roomName = room;
    d.rinconID = ubuf;                  // the speaker's own spelling: the reply is not lowercased
    d.isPlaying = false;
    d.volume = 50;                      // placeholder, as discovery; only the selected room is polled
    d.isMuted = false;
    d.shuffleMode = false;
    d.repeatMode = "NONE";
    d.currentTrack = "";
    d.displayTrack = "";
    d.currentArtist = "";
    d.currentAlbum = "";
    d.albumArtURL = "";
    d.relTime = "";
    d.trackDuration = "";
    d.relTimeSeconds = 0;
    d.durationSeconds = 0;
    d.posReadMs = 0;
    d.isRadioStation = false;
    d.isLineIn = false;
    d.hasLineIn = false;                // unknown, so the safe default: never offer a dead Line-In row
    d.isTvAudio = false;
    d.currentURI = "";
    d.radioStationName = "";
    d.radioStationArtURL = "";
    d.streamContent = "";
    d.currentTrackNumber = 0;
    d.totalTracks = 0;
    d.queueSize = 0;
    d.connected = false;
    d.errorCount = 0;
    d.groupCoordinatorUUID = "";
    d.isGroupCoordinator = true;        // standalone until the caller says otherwise
    d.groupMemberCount = 1;

    lineInUnknownMask |= (1UL << deviceCount);
    deviceCount++;
    return TOPO_LEARNED;
}

bool SonosController::refreshGroupTopology(bool force) {
    if (!devices || deviceCount == 0) return false;

    // Throttle: topology changes are rare and a stale read is harmless, but this can
    // be called from UI paths that fire repeatedly (slider drags, screen loads).
    static unsigned long last_refresh_ms = 0;
    if (!force && last_refresh_ms != 0 &&
        (millis() - last_refresh_ms) < GROUP_TOPOLOGY_TTL_MS) {
        return true;   // cached state is still fresh enough
    }

    // Parse output, not stack: this runs on the network task (SONOS_NET_TASK_STACK)
    // and the UI task, and this project has a history of stack-pressure faults.
    // See TopologyScratch for why it is no longer static. Taken BEFORE the request,
    // so running out of memory costs no network traffic.
    TopologyScratch* sc = (TopologyScratch*)heap_caps_malloc(
        sizeof(TopologyScratch), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!sc) {
        // As begin() does for devices[]: should never happen with 32MB of PSRAM.
        sc = (TopologyScratch*)heap_caps_malloc(sizeof(TopologyScratch), MALLOC_CAP_8BIT);
    }
    if (!sc) {
        Serial.println("[GROUP] Topology skipped - no memory for the member table");
        return false;
    }
    // Freed on every return below, including the early ones.
    struct ScratchFree {
        TopologyScratch* p;
        ~ScratchFree() { heap_caps_free(p); }
    } scratch_free{sc};
    memset(sc->note, TOPO_KNOWN, sizeof(sc->note));

    // Goes through sendSOAP so it inherits network_mutex and the SDIO cooldowns.
    // (fetchZoneTopology() in sonos_discovery.cpp issues its own raw HTTPClient
    // request so it can stream the body; it takes network_mutex by hand.)
    String resp = sendSOAP("ZoneGroupTopology", "GetZoneGroupState", "");
    if (resp.length() == 0) return false;

    // Decode + parse through sonos_topology.h, which is framework-free and covered
    // by host tests (test/test_topology). Both defects fixed in v1.15.2 lived in
    // this parsing - the case-sensitive comparison and the satellite miscount - so
    // it is the part that most needed to become testable off-device.
    //
    // decodeInPlace() resolves the entity encoding in ONE pass. The four
    // String::replace() calls it replaces were order-dependent: &amp; had to
    // run last or "&amp;lt;" double-decoded into a tag the payload never contained.
    //
    // NOT lowercased any more: a room name read out of this buffer has to keep the
    // spelling the user gave it. Nothing below depends on case - the parser matches
    // element and attribute names ignoring it, and every id goes through uuidEquals().
    size_t declen = sonos_topology::decodeInPlace(&resp[0], resp.length(), /*lowercase=*/false);

    // Reset before parsing: a speaker that has left a group must not keep stale
    // membership from the previous scan.
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(200)) != pdTRUE) return false;
    for (int i = 0; i < deviceCount; i++) {
        devices[i].isGroupCoordinator  = true;          // standalone until proven otherwise
        devices[i].groupCoordinatorUUID = devices[i].rinconID;
        devices[i].groupMemberCount    = 1;
    }

    int learned = 0;
    int hidden = 0;
    int unmatched = 0;
    int groups = sonos_topology::parseZoneGroups(
        resp.c_str(), declen,
        sc->groups,  MAX_SONOS_DEVICES,
        sc->members, MAX_SONOS_DEVICES * 2);

    for (int g = 0; g < groups; g++) {
        const sonos_topology::Slice& coord = sc->groups[g].coordinator;

        // Canonical spelling to STORE; the parsed slice is whatever the payload
        // sent and is only ever used for matching. See canonicalUuid() for why
        // that matters.
        //
        // Copied through a bounded buffer, NOT String(coord.ptr): the slice points
        // into the response and is not null-terminated, so that would read to the
        // end of the whole payload and allocate it before trimming.
        char cbuf[64];
        size_t clen = coord.len < sizeof(cbuf) - 1 ? coord.len : sizeof(cbuf) - 1;
        memcpy(cbuf, coord.ptr, clen);
        cbuf[clen] = '\0';
        String coordUuid = canonicalUuid(String(cbuf));

        for (int m = 0; m < sc->groups[g].memberCount; m++) {
            const int mi = sc->groups[g].firstMember + m;
            const sonos_topology::Member& mem = sc->members[mi];
            const bool memIsCoord =
                sonos_topology::uuidEquals(mem.uuid.ptr, mem.uuid.len, coord.ptr, coord.len);
            bool matched = false;
            for (int i = 0; i < deviceCount; i++) {
                if (sonos_topology::uuidEquals(devices[i].rinconID.c_str(),
                                               devices[i].rinconID.length(),
                                               mem.uuid.ptr, mem.uuid.len)) {
                    devices[i].groupCoordinatorUUID = coordUuid;
                    devices[i].isGroupCoordinator = memIsCoord;
                    matched = true;
                    break;
                }
            }
            if (matched) continue;

            // A member that is not in devices[]: a room the panel has not met
            // (learned here), a bonded half (left out), or one that could not be
            // placed. The last kind stays standalone by the reset above, so a
            // real group would render as N standalone speakers with nothing in
            // the log to say why - it is logged as "Unmatched member" below,
            // once the lock is given back.
            //
            // That line was added while chasing #140, which turned out NOT to be
            // this - the user had made a Sonos *saved group*, which is a preset
            // and does not group anything until it is applied, so the panel was
            // right to show them separate. Kept because ruling this out took a
            // day and a half of log-reading that one line would have ended: it
            // says outright whether the speaker was never discovered, or whether
            // its RINCON is spelled differently from the one topology reports.
            const uint8_t note = learnRoomFromTopology(mem);
            sc->note[mi] = note;
            if (note == TOPO_LEARNED) {
                // Its group, the same two fields the match above writes.
                SonosDevice& nd = devices[deviceCount - 1];
                nd.groupCoordinatorUUID = coordUuid;
                nd.isGroupCoordinator   = memIsCoord;
                learned++;
            } else if (note == TOPO_HIDDEN) {
                hidden++;
            } else {
                unmatched++;
            }
        }

        // Member count belongs on the coordinator - that is what the volume path reads.
        for (int i = 0; i < deviceCount; i++) {
            if (sonos_topology::uuidEquals(devices[i].rinconID.c_str(),
                                           devices[i].rinconID.length(),
                                           coord.ptr, coord.len)) {
                devices[i].groupMemberCount = sc->groups[g].memberCount;
                break;
            }
        }
    }
    const int listed = deviceCount;
    xSemaphoreGive(deviceMutex);

    last_refresh_ms = millis();

    // The per-member lines, outside the lock: they read only this call's scratch
    // and response, and a serial write must not be what a 30 ms UI lock wait
    // times out on. Names print as the payload spells them (entities and all).
    //
    // A learned room and an unmatched member always get a line. Bonded halves
    // and satellites repeat on every read, so they are listed only when a user
    // action asked for this read (force) or when it learned something - which is
    // when someone is looking: open Rooms and the whole household is in the log.
    const bool verbose = force || learned > 0;
    for (int g = 0; g < groups; g++) {
        const sonos_topology::Slice& coord = sc->groups[g].coordinator;
        for (int m = 0; m < sc->groups[g].memberCount; m++) {
            const int mi = sc->groups[g].firstMember + m;
            const sonos_topology::Member& mem = sc->members[mi];
            switch (sc->note[mi]) {
                case TOPO_KNOWN:
                    break;
                case TOPO_LEARNED:
                    Serial.printf("[GROUP] Learned room '%.*s' at %.*s (%.*s, coordinator %.*s)\n",
                                  (int)mem.zoneName.len, mem.zoneName.ptr,
                                  (int)mem.host.len, mem.host.ptr,
                                  (int)mem.uuid.len, mem.uuid.ptr,
                                  (int)coord.len, coord.ptr);
                    break;
                case TOPO_HIDDEN:
                    if (verbose) {
                        Serial.printf("[GROUP] Not a room: '%.*s' at %.*s (%.*s) is marked Invisible - "
                                      "stereo half, bonded sub or bridge\n",
                                      (int)mem.zoneName.len, mem.zoneName.ptr,
                                      (int)mem.host.len, mem.host.ptr,
                                      (int)mem.uuid.len, mem.uuid.ptr);
                    }
                    break;
                default:
                    Serial.printf("[GROUP] Unmatched member %.*s '%.*s' (coordinator %.*s) - "
                                  "not in our %d known device(s): %s\n",
                                  (int)mem.uuid.len, mem.uuid.ptr,
                                  (int)mem.zoneName.len, mem.zoneName.ptr,
                                  (int)coord.len, coord.ptr,
                                  listed, topoNoteText(sc->note[mi]));
                    break;
            }
            if (verbose && mem.satellites > 0) {
                Serial.printf("[GROUP] '%.*s' has %d bonded satellite(s) (sub, surrounds) - "
                              "not listed as rooms\n",
                              (int)mem.zoneName.len, mem.zoneName.ptr, (int)mem.satellites);
            }
        }
    }

    Serial.printf("[GROUP] Topology refreshed: %d group(s) across %d known device(s)%s\n",
                  groups, listed,
                  unmatched ? " - SOME MEMBERS UNMATCHED, see above" : "");
    if (verbose) {
        Serial.printf("[GROUP] Rooms from topology: %d learned, %d hidden, %d unmatched - "
                      "%d room(s) in the list\n",
                      learned, hidden, unmatched, listed);
    }
    notifyUI(UPDATE_GROUPS);
    return groups > 0;
}

SonosDevice* SonosController::transportTarget() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) return nullptr;
    // Same cached-topology read the volume path uses; no refresh here, because
    // this is called from the polling task on every cycle.
    return isInMultiSpeakerGroup(dev) ? groupCoordinatorFor(dev) : dev;
}

String SonosController::transportQueueURI() {
    SonosDevice* tgt = transportTarget();
    if (!tgt) return String();
    // rinconID is written by discovery under deviceMutex (sonos_discovery.cpp),
    // so read it under the same lock. On timeout fall back to the unlocked read:
    // rinconID only changes when a speaker is first parsed, and an empty queue
    // URI would make every caller fail outright.
    String rincon;
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        rincon = tgt->rinconID;
        xSemaphoreGive(deviceMutex);
    } else {
        rincon = tgt->rinconID;
    }
    return String("x-rincon-queue:") + rincon + "#0";
}

SonosDevice* SonosController::groupCoordinatorFor(SonosDevice* dev) {
    if (!dev) return nullptr;
    if (dev->isGroupCoordinator) return dev;

    // Snapshot under deviceMutex: refreshGroupTopology() reassigns this String from a
    // different task, and an Arduino String assignment reallocs — so an unlocked read
    // here can touch a freed buffer, not merely a stale one. Same class as the
    // dev->currentURI race fixed in playPlaylist()/playContainer().
    String want;
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        want = dev->groupCoordinatorUUID;
        xSemaphoreGive(deviceMutex);
    }
    if (want.length() == 0) return dev;
    for (int i = 0; i < deviceCount; i++) {
        if (uuidEquals(devices[i].rinconID, want)) return &devices[i];
    }
    // Coordinator is a speaker we never discovered (deduped away as a stereo-pair
    // slave, or off-network). Falling back to dev keeps today's behaviour rather
    // than dropping the command.
    return dev;
}

bool SonosController::isInMultiSpeakerGroup(SonosDevice* dev) {
    if (!dev) return false;
    if (!dev->isGroupCoordinator) return true;          // we follow someone => grouped
    return dev->groupMemberCount > 1;                   // we lead others => grouped
}

