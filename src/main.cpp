/**
 * ESP32-P4 Sonos Controller
 * 480x800 MIPI DSI Display with Touch
 * Modern UI matching reference design
 */

#include "ui_common.h"
#include "config.h"
#include "reboot_log.h"
#include <esp_app_desc.h>
#include "lyrics.h"
#include "clock_screen.h"
#include "clock_face.h"
#include "aura.h"
#include "aura_ui.h"
#include "ui_theme.h"
#include "ui_boot_screen.h"
#include <esp_flash.h>
#include <esp_ota_ops.h>    // OTA trial-run validation
#include <esp_core_dump.h>  // stored crash reporting
#include <esp_system.h>   // esp_reset_reason()
#include <hal/efuse_hal.h>  // efuse_hal_chip_revision() - silicon rev log (#203)
#include <esp_task_wdt.h>
#include "ui_fonts.h"
#include "screenshot.h"
#include "scanout_diag.h"
#include "analytics.h"
#include "hosted_rx_stats.h"  // esp-hosted RX drop + pool counters (src/esp_hosted_sdio)
#include "leak_hunt.h"        // bench-only memory leak hunt, compiled out by default
#if SCREEN_SIZE == 7
#include "../lib/jd9165_lcd/jd9165_panels.h"
#endif

static volatile bool sonos_started = false;  // true once Sonos tasks are running (written by deferred task, read by mainAppTask)
static volatile bool deferred_discovery_running = false;  // guards the one-shot deferred discovery task (issue #69)
static TaskHandle_t mainAppTaskHandle = nullptr;
static void mainAppTask(void* param);            // forward declaration — defined after loop()
static void deferredDiscoveryTask(void* param);  // forward declaration — one-shot, runs off mainAppTask

// Read-only, for the manual Search buttons: deferredDiscoveryTask writes the
// device table without setting discovering, so a search started under it
// would be a second writer.
bool sonosDeferredLoadBusy() { return deferred_discovery_running; }

// ============================================================================
// Boot screen: wait for the saved speaker
// ----------------------------------------------------------------------------
// When setup() reaches the hand-off with Wi-Fi saved and a speaker cached but
// not loaded (Wi-Fi missed its 20 s window, or the cache GET missed), the
// speaker is normally 10-25 s away: checkWiFiReconnect() rejoins and spawns
// deferredDiscoveryTask, which loads it. Handing over then put the player's
// "No speakers found" on screen for that whole time.
//
// Instead the boot screen stays up and its rows keep going. setup() leaves
// them waiting and creates bootWaitTick, an lv_timer, so everything below runs
// on mainAppTask inside lv_timer_handler(), the boot screen's own thread from
// then on, and never blocks: it only reads flags and takes deviceMutex with a
// short timeout. The recovery itself is untouched; this only watches it.
//
// It hands over through bootScreenFinish(scr_main), as setup() does, once a
// speaker is running, or after BOOT_SPEAKER_WAIT_MS with the rows landed on
// the same failure texts setup() uses, or at once when the user taps it.
// While the boot screen is up, mainAppTask holds back everything that keys
// off the player being on screen (see bootScreenActive() in its loop).
// ============================================================================
static bool     s_boot_may_wait     = false;  // saved Wi-Fi + cached speaker (setup decides)
static bool     s_boot_wifi_pending = false;  // Wi-Fi row still on "Connecting..."
static String   s_boot_ssid;                  // what the Wi-Fi row says once joined
static uint32_t s_boot_wait_from_ms = 0;
static bool     s_boot_landed       = false;  // rows final; the next tick hands over
static bool     s_boot_hint         = false;  // "Tap to continue" shown
static const uint32_t BOOT_WAIT_POLL_MS = 250;
static const uint32_t BOOT_WAIT_HOLD_MS = 300;  // result on screen before the fade, as setup's delay(300)
static const uint32_t BOOT_WAIT_HINT_MS = 5000; // "Tap to continue" from this far into the wait
// Past BOOT_SPEAKER_WAIT_MS, the longest the wait is stretched for something
// already under way: a cache load still in flight at the cap, or a speaker
// found but its name behind a busy lock.
static const uint32_t BOOT_WAIT_GRACE_MS = 10000;

// The saved network's name, which is the name setup() shows for a join (it is
// the one WiFi.begin() was given). Read from RAM: WiFi.SSID() is an RPC to the
// radio, and this can run while the deferred task is using the link.
static void bootWifiLand(bool ok) {
    s_boot_wifi_pending = false;
    bootScreenCheck(BOOT_CHECK_WIFI, ok ? s_boot_ssid.c_str() : "Not connected", ok);
}

// The Speakers row with no speaker: why, in the words setup() has always used.
static const char* bootSpeakersNone(void) {
    return WiFi.status() != WL_CONNECTED ? "Waiting for network" : "None - scan in Settings";
}

// The rows are final: keep them on screen for BOOT_WAIT_HOLD_MS, then the
// next tick hands over.
static void bootWaitLanded(lv_timer_t* t) {
    bootScreenStatus(nullptr);   // the "Tap to continue" hint has nothing left to skip
    s_boot_landed = true;
    lv_timer_set_period(t, BOOT_WAIT_HOLD_MS);
    lv_timer_reset(t);
}

static void bootWaitHandOver(lv_timer_t* t) {
    lv_timer_delete(t);
    // Auto-dim and the clock count from the player appearing, not from
    // power-on; the wait could otherwise dim the player as it arrives.
    // The two halves of resetScreenTimeout(), written out: that call also ends
    // the quiet restart of an automatic install (otaQuietBootApply), and the
    // speaker turning up is not someone at the panel. On every other boot this
    // is the same call. A tap has already woken the screen by the time it
    // lands here (touch_take_wake_request() in mainAppTask).
    clock_activity_ms = millis();
    screenWake();
    bootScreenFinish(scr_main);
}

static void bootWaitTick(lv_timer_t* t) {
    bootScreenGoLive();   // idempotent; the first tick is the first on LVGL's real clock

    if (s_boot_landed) { bootWaitHandOver(t); return; }

    const uint32_t waited = millis() - s_boot_wait_from_ms;

    // A way out. When the speaker is gone for good (unplugged, replaced, a new
    // IP the cache GET cannot follow) or Wi-Fi will not join, the wait helps
    // nothing, and Settings and Search are on the other side of it. A tap
    // hands over at once, rows as they are; the loop keeps retrying behind
    // the player exactly as it does after the cap.
    if (bootScreenTapped()) {
        Serial.printf("[BOOT] Tapped after %lus - handing over; the loop keeps retrying\n",
                      (unsigned long)(waited / 1000));
        bootWaitHandOver(t);
        return;
    }
    // Offered once the wait is clearly not a quick one, so a speaker that
    // turns up in a few seconds never flashes the line past.
    if (!s_boot_hint && waited >= BOOT_WAIT_HINT_MS) {
        s_boot_hint = true;
        bootScreenStatus("Tap to continue");
    }

    if (s_boot_wifi_pending && WiFi.status() == WL_CONNECTED) bootWifiLand(true);

    // A speaker is up once deferredDiscoveryTask has selected it and started
    // the tasks; sonos_started is set last. That alone decides it was found.
    // The polling task owns the device Strings from then on, so the room NAME
    // is copied under deviceMutex; a busy lock only holds the name back to the
    // next tick (bounded), it never turns a found speaker into a failure.
    SonosDevice* dev = sonos_started ? sonos.getCurrentDevice() : nullptr;
    if (dev) {
        String room;
        if (xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(20))) {
            room = dev->roomName;
            xSemaphoreGive(sonos.getDeviceMutex());
        } else if (waited < BOOT_SPEAKER_WAIT_MS + BOOT_WAIT_GRACE_MS) {
            return;
        }
        bootScreenCheck(BOOT_CHECK_SPEAKERS, room.length() ? room.c_str() : "Ready", true);
        Serial.printf("[BOOT] Speaker found %lus after setup - handing over\n",
                      (unsigned long)(waited / 1000));
        bootWaitLanded(t);
        return;
    }

    if (waited < BOOT_SPEAKER_WAIT_MS) return;
    // At the cap with a cache load still in flight (its GET can run 5 s past
    // the last retry pass): let that attempt finish rather than hand over to
    // "No speakers found" moments before the speaker arrives, with the
    // player's Search ignoring taps until it does. Bounded by the grace.
    if (sonosDeferredLoadBusy() && waited < BOOT_SPEAKER_WAIT_MS + BOOT_WAIT_GRACE_MS) return;

    if (s_boot_wifi_pending) bootWifiLand(false);
    bootScreenCheck(BOOT_CHECK_SPEAKERS, bootSpeakersNone(), false);
    Serial.printf("[BOOT] No speaker after %lus - handing over; the loop keeps retrying\n",
                  (unsigned long)(waited / 1000));
    bootWaitLanded(t);
}

// From setup(), before mainAppTask exists, so creating the timer is safe.
static void bootWaitStart(void) {
    s_boot_wait_from_ms = millis();
    s_boot_landed = false;
    s_boot_hint = false;
    lv_timer_create(bootWaitTick, BOOT_WAIT_POLL_MS, nullptr);
    Serial.printf("[BOOT] No speaker yet - searching on the boot screen for up to %lus\n",
                  (unsigned long)(BOOT_SPEAKER_WAIT_MS / 1000));
}

// Why the chip started. Printed on every boot because the console is USB CDC:
// the peripheral belongs to the chip, so a reset tears the port down and anything
// the panic handler printed on the way out is lost before it reaches the host. The
// serial log of a spontaneous reboot therefore shows a clean run, a dropped port,
// and a fresh boot - with no indication of what happened. This survives the reset
// and says which it was.
// ============================================================================
// OTA trial run
// ----------------------------------------------------------------------------
// The bootloader has rollback enabled (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE),
// so a freshly flashed image boots in PENDING_VERIFY and reverts to the previous
// build unless something confirms it. The Arduino core confirms it inside
// initArduino() - before setup(), before WiFi, before the display. That only
// protects against an image too broken to reach Arduino init at all. An image
// that boots, confirms itself, and then dies in setup() is a brick that needs a
// USB cable, which is the worst outcome available to a fleet this size.
//
// verifyRollbackLater() is a weak symbol in cores/esp32/esp32-hal-misc.c.
// Overriding it to return true stops the core confirming, and hands the decision
// to loop() below.
//
// extern "C" is REQUIRED, not stylistic: the default is defined in a .c file, so
// a C++-mangled symbol would not override it. The build would link, the core
// would keep confirming during init, and this whole mechanism would be silently
// inert. Verified after building by checking firmware.map resolves the symbol to
// main.cpp.o rather than esp32-hal-misc.c.o.
// ============================================================================
static const uint32_t OTA_TRIAL_MS = 60000;   // healthy runtime before confirming

static bool s_ota_on_trial   = false;
static bool s_ota_confirmed  = false;
static uint32_t s_ota_next_try_ms = 0;

extern "C" bool verifyRollbackLater() {
    return true;   // defer to loop(); see the block comment above
}

static void beginOtaTrial() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    const bool known = running && esp_ota_get_state_partition(running, &st) == ESP_OK;

    // Arm unless we positively know this image is NOT on trial.
    //
    // The two failure directions are not symmetric. Confirming an image that was
    // already valid is a no-op - the call just restates that the app works. NOT
    // confirming an image that was on trial reverts a build that may be perfectly
    // fine, on every device that took the update. So an unreadable OTA state must
    // fall through to confirming, never to silence.
    if (known && st != ESP_OTA_IMG_PENDING_VERIFY) {
        return;   // definitively a normal boot, nothing on trial
    }
    if (!known) {
        Serial.println("[OTA] OTA state unreadable - arming the trial anyway (fail-safe).");
    }

    s_ota_on_trial = true;
    Serial.printf("[OTA] Image on trial from '%s'.\n",
                  running ? running->label : "unknown");
    Serial.printf("[OTA] Confirming after %us of healthy runtime; a crash or hang\n",
                  (unsigned)(OTA_TRIAL_MS / 1000));
    Serial.println("[OTA] before then rolls back to the previous build automatically.");
}

// Called from loop(). Retries on failure rather than giving up: leaving the image
// unconfirmed would roll back a build that is actually fine.
static void confirmOtaIfDue() {
    if (!s_ota_on_trial || s_ota_confirmed) return;
    uint32_t now = millis();
    if (now < OTA_TRIAL_MS || now < s_ota_next_try_ms) return;

    esp_err_t e = esp_ota_mark_app_valid_cancel_rollback();
    if (e == ESP_OK) {
        s_ota_confirmed = true;
        Serial.println("[OTA] Image confirmed good - rollback cancelled.");
    } else {
        s_ota_next_try_ms = now + 10000;    // back off, but keep trying
        Serial.printf("[OTA] Could not confirm image (%s) - retrying in 10s\n",
                      esp_err_to_name(e));
    }
}

// setup() could not start the display or the touch input. Does not return.
//
// It used to stop here for good - `while(1) delay(1000)`, before the watchdog
// is configured - and on a confirmed image it still does, exactly as before.
// None of the ways those two fail is one a restart clears (no frame buffer, no
// memory for LVGL's display or input device, the touch task not starting), so
// restarting a confirmed image would only loop.
//
// On an image still on trial, stopping defeated the rollback above. The
// bootloader reverts at the next reset, nothing here ever resets, and loop() -
// the only place the image is confirmed - is never reached. An update that
// could not start its screen therefore sat dark until someone pulled the plug.
// So restart: the bootloader finds the image unconfirmed and boots the previous
// build.
//
// Decided on the partition state itself, not on s_ota_on_trial. That flag is
// also armed when the state cannot be read - the right way round for
// confirming, the wrong one for restarting. Only PENDING_VERIFY is a promise
// that the next boot is a different image, which is what makes this one
// restart per bad update and never a loop.
static void bootInitFailed() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (running && esp_ota_get_state_partition(running, &st) == ESP_OK &&
        st == ESP_OTA_IMG_PENDING_VERIFY) {
        Serial.println("[OTA] Start-up failed on a trial image - restarting so the previous build comes back.");
        rebootNoteCause(reboot_log::CAUSE_OTA_ROLLBACK);
        delay(1000);
        display_prepare_for_restart();
        ESP.restart();
    }
    while (1) delay(1000);
}

// ============================================================================
// Stored crash reporting
// ----------------------------------------------------------------------------
// Core dumps have been enabled to flash this whole time
// (CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH, ELF format, CRC32, 64KB partition), and
// nothing has ever read one back. Every panic the firmware has taken was written
// down and then ignored.
//
// The dump is NOT erased here. It stays until the next panic overwrites it, so it
// can still be pulled off the device in full afterwards; this only surfaces its
// existence and the headline facts, which is what turns "it rebooted, no idea
// why" into something actionable from a pasted log.
// ============================================================================
static void reportStoredCoreDump() {
    size_t addr = 0, size = 0;
    if (esp_core_dump_image_get(&addr, &size) != ESP_OK) {
        return;   // ESP_ERR_NOT_FOUND: no dump stored, which is the normal case
    }

    Serial.println("[COREDUMP] *** A CRASH FROM A PREVIOUS RUN IS STORED ON THIS DEVICE ***");
    Serial.printf("[COREDUMP] %u bytes at flash offset 0x%06X\n",
                  (unsigned)size, (unsigned)addr);

    if (esp_core_dump_image_check() != ESP_OK) {
        Serial.println("[COREDUMP] Stored image fails its checksum - cannot summarise it.");
        return;
    }

    // ~1KB of stack dump inside; heap it rather than spend that on loopTask.
    esp_core_dump_summary_t* sum =
        (esp_core_dump_summary_t*)malloc(sizeof(esp_core_dump_summary_t));
    if (!sum) {
        Serial.println("[COREDUMP] Not enough heap to summarise; raw dump is still readable.");
        return;
    }

    if (esp_core_dump_get_summary(sum) == ESP_OK) {
        Serial.printf("[COREDUMP]   task   : %.16s\n", sum->exc_task);
        Serial.printf("[COREDUMP]   PC     : 0x%08X\n", (unsigned)sum->exc_pc);
        Serial.printf("[COREDUMP]   mcause : 0x%08X   mtval : 0x%08X\n",
                      (unsigned)sum->ex_info.mcause, (unsigned)sum->ex_info.mtval);
        Serial.printf("[COREDUMP]   ra     : 0x%08X   sp    : 0x%08X\n",
                      (unsigned)sum->ex_info.ra, (unsigned)sum->ex_info.sp);

        // Which firmware crashed. The dump is never erased, so without this a
        // crash stored weeks ago reads exactly like one from this morning.
        char running[APP_ELF_SHA256_SZ] = {0};
        esp_app_get_elf_sha256(running, sizeof(running));
        const bool same = strncmp((const char*)sum->app_elf_sha256, running,
                                  sizeof(running)) == 0;
        Serial.printf("[COREDUMP]   build  : %.*s - %s\n", (int)(sizeof(running) - 1),
                      (const char*)sum->app_elf_sha256,
                      same ? "this firmware" : "a DIFFERENT firmware, not this version");
    } else {
        Serial.println("[COREDUMP] Summary unavailable; the raw dump is still readable.");
    }
    free(sum);

    Serial.println("[COREDUMP] Full backtrace: read the partition and decode it against");
    Serial.println("[COREDUMP]   .pio/build/<env>/firmware.elf  (see docs/COREDUMP.md)");
}

static void logResetReason() {
    esp_reset_reason_t r = esp_reset_reason();
    const char* why;
    const char* note = "";
    switch (r) {
        case ESP_RST_POWERON:  why = "POWERON";   note = " - power applied, or the reset button"; break;
        case ESP_RST_SW:       why = "SW";        note = " - deliberate esp_restart() (OTA, settings)"; break;
        case ESP_RST_PANIC:    why = "PANIC";     note = " - CRASH: exception or assert"; break;
        case ESP_RST_INT_WDT:  why = "INT_WDT";   note = " - interrupt watchdog: ISR or critical section ran too long"; break;
        case ESP_RST_TASK_WDT: why = "TASK_WDT";  note = " - task watchdog: a subscribed task stopped feeding it"; break;
        case ESP_RST_WDT:      why = "OTHER_WDT"; note = " - another watchdog"; break;
        case ESP_RST_BROWNOUT: why = "BROWNOUT";  note = " - SUPPLY DIPPED: cable, PSU or USB port"; break;
        case ESP_RST_DEEPSLEEP: why = "DEEPSLEEP"; break;
        case ESP_RST_EXT:      why = "EXT";       note = " - external reset pin"; break;
        case ESP_RST_SDIO:     why = "SDIO";      break;
        // The table used to stop at SDIO, so everything below printed as
        // "UNKNOWN (11)" and then tripped the ABNORMALLY banner. USB is the
        // one that matters in practice: attaching the web debug console
        // resets the board through the USB-Serial-JTAG peripheral, which is
        // exactly what it is meant to do. Reporting a normal console
        // connection as a crash sent someone hunting a fault that was not
        // there (issue #140).
        case ESP_RST_USB:      why = "USB";       note = " - USB peripheral reset the chip; normal when a serial console or flasher attaches"; break;
        case ESP_RST_JTAG:     why = "JTAG";      note = " - debugger reset"; break;
        case ESP_RST_EFUSE:    why = "EFUSE";     note = " - efuse error"; break;
        case ESP_RST_PWR_GLITCH: why = "PWR_GLITCH"; note = " - SUPPLY GLITCH: cable, PSU or USB port"; break;
        case ESP_RST_CPU_LOCKUP: why = "CPU_LOCKUP"; note = " - CRASH: double exception"; break;
        default:               why = "UNKNOWN";   break;
    }
    Serial.printf("[BOOT] Reset reason: %s (%d)%s\n", why, (int)r, note);

    // Anything other than a power-on, a reset we asked for, or a host tool
    // attaching over USB/JTAG is a fault worth calling out, so it is
    // greppable in a user's pasted log.
    if (r != ESP_RST_POWERON && r != ESP_RST_SW && r != ESP_RST_EXT &&
        r != ESP_RST_USB && r != ESP_RST_JTAG) {
        Serial.println("[BOOT] *** PREVIOUS RUN ENDED ABNORMALLY ***");
    }
}

void setup() {
    // First, before the 500 ms serial settle: nothing drives the backlight line
    // until display_init(), and after a warm restart it can come up lit over a
    // panel with no picture. display_init() takes the pin over for PWM.
    display_hold_backlight_dark();

    Serial.begin(SERIAL_BAUD_RATE);
    delay(500);

    // Issue #164. Attaching a serial console resets the chip through the
    // USB-Serial-JTAG peripheral, and the firmware then answers by pushing its
    // whole boot banner into a CDC link the host is still bringing up. That has
    // store-faulted hw_cdc_isr_handler writing USB_SERIAL_JTAG.ep1.
    //
    // v2.0.6 moved the two LONG reports (coredump summary, reboot history) out to
    // mainAppTask at BOOT_REPORT_DELAY_MS, which removed the largest burst. What
    // is left is still nine back-to-back writes and ~600 bytes -- banner, reset
    // reason, reboot line, heap, flash ID, the two NVS settings lines, backlight
    // note -- and the first real pause in setup() is WIFI_INIT_DELAY_MS, which
    // comes after all of it and exists for SDIO timing, not for the console.
    //
    // The race is in the Arduino core's ISR and cannot be closed from here (the
    // upstream fix, arduino-esp32 #12606, is not in our pinned 3.3.8, and the
    // platform pin is blocked on the P4 linker regression). What we control is
    // how hard we hit it, so on a USB or JTAG reset -- the case where a host is
    // demonstrably mid-handshake -- give it longer to settle first. Every other
    // reset reason is unaffected, including the ordinary power-on path.
    const esp_reset_reason_t boot_reason = esp_reset_reason();
    if (boot_reason == ESP_RST_USB || boot_reason == ESP_RST_JTAG) {
        delay(BOOT_CDC_SETTLE_MS);
    }

    Serial.println("\n=== SONOS CONTROLLER ===");
    logResetReason();
    rebootLogBoot();   // why the last run ended - see reboot_log.h
    beginOtaTrial();
    Serial.printf("Free heap: %d, PSRAM: %d\n", esp_get_free_heap_size(), heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    // Detect flash chip - auto-suspend only works with specific chips
    uint32_t flash_id = 0;
    esp_err_t ret = esp_flash_read_id(esp_flash_default_chip, &flash_id);

    if (ret == ESP_OK) {
        uint8_t mfg_id = (flash_id >> 16) & 0xFF;
        uint8_t capacity_id = flash_id & 0xFF;
        int flash_size_mb = (1 << capacity_id) / (1024 * 1024);

        const char* mfg_name;
        switch(mfg_id) {
            case 0x68: mfg_name = "Boya BY25Q"; break;
            case 0xC8: mfg_name = "GigaDevice GD25"; break;
            case 0x20: mfg_name = "XMC XM25"; break;
            case 0xEF: mfg_name = "Winbond W25"; break;
            case 0x1C: mfg_name = "EON EN25"; break;
            case 0xA1: mfg_name = "Fudan FM25"; break;
            default:   mfg_name = "Unknown"; break;
        }

        // Check if flash supports auto-suspend (ESP-IDF: GD25QxxE, XM25QxxC, FM25Q32)
        bool suspend_ok = (mfg_id == 0xC8 || mfg_id == 0x20 || mfg_id == 0xA1);
        Serial.printf("[FLASH] %s %dMB (0x%06X) - Auto-suspend: %s\n",
                      mfg_name, flash_size_mb, flash_id, suspend_ok ? "YES" : "NO");
    }

    // Silicon revision, and which revision THIS image was built for (#203).
    //
    // Logged because the failure it guards against was nearly silent: up to
    // v2.4.0 every header we built declared chip revisions 0..65535, so the
    // bootloader accepted a pre-rev3 image on rev3 silicon, and the image then
    // died in the app, built for the other revision's ROM addresses, memory map
    // and register layouts - often before this line, leaving a dark panel and a
    // log with nothing of ours in it. Printing both numbers means any future log
    // answers "is this board/image pair even compatible" on its first line,
    // instead of someone losing an evening to it as in #203.
    //
    // The CONFIG_* values come from the board's chip_variant: esp32-p4 ->
    // esp32p4_es (declares v0.1..v1.99), esp32-p4_r3 -> esp32p4 (v3.1..v3.99).
    // scripts/stamp_chip_window.py now writes the same window into the image
    // header, so OTA, the bootloader and esptool refuse a mismatch outright.
    {
        const unsigned rev = efuse_hal_chip_revision();
        Serial.printf("[CHIP] ESP32-P4 rev v%u.%u - image built for v%u.%u..v%u.%u (%s)\n",
                      rev / 100, rev % 100,
                      (unsigned)CONFIG_ESP32P4_REV_MIN_FULL / 100,
                      (unsigned)CONFIG_ESP32P4_REV_MIN_FULL % 100,
                      (unsigned)CONFIG_ESP32P4_REV_MAX_FULL / 100,
                      (unsigned)CONFIG_ESP32P4_REV_MAX_FULL % 100,
#if CONFIG_ESP32P4_SELECTS_REV_LESS_V3
                      "pre-rev3 build");
#else
                      "rev3 build");
#endif
    }

    // Create network mutex to serialize WiFi access (prevents SDIO buffer overflow)
    network_mutex = xSemaphoreCreateMutex();

    // Create OTA progress mutex to protect OTA state and UI updates
    ota_progress_mutex = xSemaphoreCreateMutex();

    // Initialize preferences with debug logging
    wifiPrefs.begin(NVS_NAMESPACE, false);
    String ssid = wifiPrefs.getString(NVS_KEY_SSID, DEFAULT_WIFI_SSID);
    String pass = wifiPrefs.getString(NVS_KEY_PASSWORD, DEFAULT_WIFI_PASSWORD);

    // Debug: Log what was loaded from NVS
    if (ssid.length() > 0) {
        Serial.printf("[WIFI] Loaded from NVS: SSID='%s' (pass length: %d)\n", ssid.c_str(), pass.length());
    } else {
        Serial.println("[WIFI] No saved credentials found in NVS, using defaults");
    }

    // Load display settings from NVS
    brightness_level = wifiPrefs.getInt(NVS_KEY_BRIGHTNESS, DEFAULT_BRIGHTNESS);
    brightness_dimmed = wifiPrefs.getInt(NVS_KEY_BRIGHTNESS_DIM, DEFAULT_BRIGHTNESS_DIM);
    autodim_timeout = wifiPrefs.getInt(NVS_KEY_AUTODIM, DEFAULT_AUTODIM_SEC);
    night_enabled      = wifiPrefs.getBool(NVS_KEY_NIGHT_ON,    (bool)DEFAULT_NIGHT_ON);
    night_from_min     = wifiPrefs.getInt(NVS_KEY_NIGHT_FROM,   DEFAULT_NIGHT_FROM);
    night_to_min       = wifiPrefs.getInt(NVS_KEY_NIGHT_TO,     DEFAULT_NIGHT_TO);
    night_level        = wifiPrefs.getInt(NVS_KEY_NIGHT_LEVEL,  BRIGHTNESS_DIM_MIN);
    night_touch_level  = wifiPrefs.getInt(NVS_KEY_NIGHT_TOUCH,  DEFAULT_NIGHT_TOUCH);
    lyrics_enabled = wifiPrefs.getBool(NVS_KEY_LYRICS, true);
    sonos.setTidyTitles(wifiPrefs.getBool(NVS_KEY_TIDY_TITLES, true));   // just a flag: no task runs yet
    amber_shelf_clock = wifiPrefs.getBool(NVS_KEY_SHELF_CLOCK, false);
    analytics_enabled = wifiPrefs.getBool(NVS_KEY_ANALYTICS, ANALYTICS_ENABLED);
    analyticsNoteRollback();   // needs analytics_enabled; no network, see analytics.h
    blur_bg_enabled = wifiPrefs.getBool(NVS_KEY_BLUR_BG, true);   // #49, defaults on
    // 7" panel variant. MUST be loaded before display_init() — it selects the
    // panel init sequence and DSI timings.
    panel_variant = wifiPrefs.getInt(NVS_KEY_PANEL_VAR, PANEL_VARIANT_DEFAULT);
#if SCREEN_SIZE == 7
    panel_variant = jd9165PanelClamp(panel_variant);   // survives a shrunk registry
#else
    panel_variant = PANEL_VARIANT_DEFAULT;
#endif
    Serial.printf("[DISPLAY] Loaded settings from NVS: brightness=%d%%, dimmed=%d%%, autodim=%dsec, lyrics=%s\n",
                  brightness_level, brightness_dimmed, autodim_timeout, lyrics_enabled ? "on" : "off");

    // Load clock settings from NVS
    clock_timeout_min    = wifiPrefs.getInt(NVS_KEY_CLOCK_TIMEOUT,  CLOCK_DEFAULT_TIMEOUT);
    clock_tz_idx         = wifiPrefs.getInt(NVS_KEY_CLOCK_TZ,       CLOCK_DEFAULT_TZ_IDX);
    clock_refresh_min    = wifiPrefs.getInt(NVS_KEY_CLOCK_REFRESH,  CLOCK_DEFAULT_REFRESH);
    clock_bg_kw_idx      = wifiPrefs.getInt(NVS_KEY_CLOCK_KW,       CLOCK_DEFAULT_KW_IDX);
    clock_12h            = wifiPrefs.getBool(NVS_KEY_CLOCK_12H,     (bool)CLOCK_DEFAULT_12H);
    // Appearance > Home screen (bool "au_home", v2.5.0-v2.5.2) is gone.
    // "Clock with player" is the clock after 1 min (the slider's minimum; the
    // home clock was 15 s) that stays when music starts: On inactivity + Keep
    // the clock in v2.6.0's keys (written too, so a downgrade to 2.6.0 keeps it),
    // which the migration below turns into Always. Runs once: key removed.
    if (wifiPrefs.isKey("au_home")) {
        if (wifiPrefs.getBool("au_home", false)) {
            clock_timeout_min = 1;
            wifiPrefs.putInt(NVS_KEY_CLOCK_MODE, CLOCK_MODE_INACTIVITY);
            wifiPrefs.putInt(NVS_KEY_CLOCK_TIMEOUT, clock_timeout_min);
            wifiPrefs.putBool(NVS_KEY_CLOCK_RETURN_PLAY, false);
            // And the new key, in case clk_show already exists (2.6.1 -> 2.5.x
            // -> 2.6.1): the migration below would not run again.
            wifiPrefs.putInt(NVS_KEY_CLOCK_SHOW, CLOCK_SHOW_ALWAYS);
            Serial.println("[CLOCK] Migrated Home screen: Clock -> Always, 1 min");
        }
        wifiPrefs.remove("au_home");
    }
    // v2.6.0's two rows (Show the clock: Never / On inactivity / When paused /
    // When stopped, and When music starts: Keep the clock / Show the player)
    // become one, Show the clock: Never / When music stops / Always. Runs once,
    // when "clk_show" does not exist yet. The old keys are left as they are, so
    // a downgrade to 2.6.0 finds its own settings.
    //   Never                          -> Never
    //   On inactivity + Keep the clock -> Always (the same thing)
    //   anything else                  -> When music stops: On inactivity +
    //     Show the player behaves the same by day (at night the clock no longer
    //     comes over playing music), and When paused / When stopped already
    //     meant "the clock when the music stops"; with Keep the clock, music
    //     starting now hands back to the player by day. Release-noted.
    if (!wifiPrefs.isKey(NVS_KEY_CLOCK_SHOW)) {
        const int  old_mode = wifiPrefs.getInt(NVS_KEY_CLOCK_MODE, CLOCK_MODE_DISABLED);
        const bool old_ret  = wifiPrefs.getBool(NVS_KEY_CLOCK_RETURN_PLAY, false);
        int show = CLOCK_SHOW_NEVER;
        if (old_mode == CLOCK_MODE_INACTIVITY && !old_ret) show = CLOCK_SHOW_ALWAYS;
        else if (old_mode >= CLOCK_MODE_INACTIVITY && old_mode <= CLOCK_MODE_NOTHING) show = CLOCK_SHOW_MUSIC_STOPS;
        wifiPrefs.putInt(NVS_KEY_CLOCK_SHOW, show);
        if (wifiPrefs.isKey(NVS_KEY_CLOCK_MODE))
            Serial.printf("[CLOCK] Migrated clk_mode=%d ret=%d -> clk_show=%d\n", old_mode, (int)old_ret, show);
    }
    clock_show = wifiPrefs.getInt(NVS_KEY_CLOCK_SHOW, CLOCK_DEFAULT_SHOW);
    if (clock_show < CLOCK_SHOW_NEVER || clock_show > CLOCK_SHOW_ALWAYS) clock_show = CLOCK_DEFAULT_SHOW;
    clock_style          = wifiPrefs.getInt(NVS_KEY_CLOCK_STYLE,   CLOCK_DEFAULT_STYLE);
    clockFaceMigrate();      // rewrite older face indices; the photo switch becomes a face option
    clockFaceClampStyle();   // registry-driven: survives a face being removed by a downgrade
    clockFaceLoadOpts();     // every face's option byte, NVS -> RAM (clockBgTask reads RAM only)
    // Clamp indices in case lists changed between firmware versions
    if (clock_tz_idx    < 0 || clock_tz_idx    >= CLOCK_ZONES_COUNT)   clock_tz_idx    = 0;
    clockTzLoad();   // Time zone: Automatic + its last zone (needs clock_tz_idx, migration inside)
    // The photo list changed from 25 keywords to 13 regions when the source moved
    // from loremflickr to Bing, so an existing device very likely holds an index
    // past the end of the new list. This clamp is what catches that.
    if (clock_bg_kw_idx < 0 || clock_bg_kw_idx >= CLOCK_BG_REGION_COUNT) clock_bg_kw_idx = 0;
    clock_weather_enabled  = wifiPrefs.getBool(NVS_KEY_CLOCK_WEATHER_EN,   (bool)CLOCK_DEFAULT_WEATHER_EN);
    clock_weather_city_idx = wifiPrefs.getInt(NVS_KEY_CLOCK_WEATHER_CITY,  CLOCK_DEFAULT_WEATHER_CITY);
    // Index range: 0..CLOCK_CITY_COUNT-1 = predefined cities (0 = Auto); CLOCK_CITY_COUNT = Custom (issue #74).
    if (clock_weather_city_idx < 0 || clock_weather_city_idx > CLOCK_LOC_CUSTOM_IDX) clock_weather_city_idx = 0;
    clock_wx_fahrenheit    = wifiPrefs.getBool(NVS_KEY_CLOCK_WEATHER_FAHR, (bool)CLOCK_DEFAULT_WEATHER_FAHR);
    // Custom location override (#74) — load as String from NVS (text form, full precision),
    // then parse into the atomic float globals the bg task reads. 0.0f = unset.
    {
        String lat_s  = wifiPrefs.getString(NVS_KEY_CLOCK_WX_CUSTOM_LAT,  "");
        String lon_s  = wifiPrefs.getString(NVS_KEY_CLOCK_WX_CUSTOM_LON,  "");
        String name_s = wifiPrefs.getString(NVS_KEY_CLOCK_WX_CUSTOM_NAME, "");
        clock_custom_lat = (lat_s.length() > 0) ? lat_s.toFloat() : 0.0f;
        clock_custom_lon = (lon_s.length() > 0) ? lon_s.toFloat() : 0.0f;
        strlcpy(clock_custom_name, name_s.c_str(), sizeof(clock_custom_name));
    }
    {
        const ClockFaceOpts fo = clockFaceOpts(clock_style);
        Serial.printf("[CLOCK] face=%s player=%d weather=%d photo=%d low=%d\n", clockFaceCurrent()->id,
                      (int)fo.player, (int)fo.weather, (int)fo.photo, (int)fo.low_light);
    }
    Serial.printf("[CLOCK] show=%d timeout=%dmin tz=%s%s refresh=%dmin region=%s 12h=%s weather=%s city=%s\n",
                  clock_show, clock_timeout_min,
                  clock_tz_auto ? "auto:" : "", clockTzName(),
                  clock_refresh_min,
                  CLOCK_BG_REGIONS[clock_bg_kw_idx].label,
                  clock_12h ? "yes" : "no",
                  clock_weather_enabled ? "on" : "off",
                  // Custom is a sentinel index one PAST the array, so it must not
                  // be dereferenced. Every other consumer special-cases it; this
                  // boot log did not, and it runs before display_init() — so the
                  // fault would present as a black screen with no diagnostic.
                  clock_weather_city_idx == CLOCK_LOC_CUSTOM_IDX
                      ? (clock_custom_name[0] ? clock_custom_name : "Custom")
                      : CLOCK_CITIES[clock_weather_city_idx].label);

    // Brightness will be set after display_init() is called
    Serial.println("[DISPLAY] ESP32-P4 uses ST7701 backlight control (no PWM needed)");

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);  // keep C6 radio always active — no modem sleep on mains-powered device

    // Mesh networks: join the STRONGEST node, not the first one heard (#196).
    //
    // arduino-esp32 defaults to WIFI_FAST_SCAN, which stops at the first AP
    // matching the SSID while walking the channels. On a mesh — several APs
    // sharing one SSID, which is the whole point of a mesh — that is whichever
    // node answers first, not the best one. A panel in a far room can sit on a
    // distant node with a weak link while a strong one is in the next room.
    // WIFI_CONNECT_AP_BY_SIGNAL has no effect at all under FAST_SCAN.
    //
    // Set ONCE, here, rather than before each WiFi.begin(). STAClass keeps
    // these as members and applies them inside connect() (STA.cpp: conf.sta.
    // scan_method / sort_method), so they are sticky and cover all five
    // begin() sites — three retry paths in this file, the OTA stall retry, and
    // the Wi-Fi setup screen. Per-call-site would mean the next begin() added
    // silently gets the old behaviour.
    //
    // Costs about a second on connect: a full scan of every channel instead of
    // stopping at the first hit. Paid once at boot, and on a reconnect that was
    // already going to be slow.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    // ESP32-C6 WiFi initialization delay - fixes ESP-Hosted SDIO timing issues
    vTaskDelay(pdMS_TO_TICKS(WIFI_INIT_DELAY_MS));
    WiFi.begin(ssid.c_str(), pass.c_str());
    // No network saved (a new panel): the core refuses an empty name at once,
    // so there is nothing to wait for, and the 20 s below was a dark screen
    // before the first-run layer could say so. The radio is started exactly as
    // before (the delay and the begin() above still run); only the wait is
    // skipped. With a saved network this is the same loop as ever.
    const bool wifi_saved = ssid.length() > 0;
    if (wifi_saved) Serial.printf("[WIFI] Connecting to '%s'", ssid.c_str());
    else            Serial.print("[WIFI] No network saved - not waiting for a connection");
    int tries = 0;
    while (wifi_saved && WiFi.status() != WL_CONNECTED && tries++ < WIFI_CONNECT_RETRIES) {
        vTaskDelay(pdMS_TO_TICKS(WIFI_CONNECT_TIMEOUT_MS));
        Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\n[WIFI] Connected - IP: %s\n", WiFi.localIP().toString().c_str());
        // Start NTP sync (SNTP daemon — no HTTPS, tiny UDP packets)
        configTime(0, 0, "pool.ntp.org", "time.nist.gov");
        // Apply user-selected timezone via POSIX TZ string
        clockTzApply();
        Serial.printf("[NTP] Sync started, TZ=%s\n", clockTzName());
    } else {
        Serial.println("\n[WIFI] Connection failed - will retry from settings");
    }

    // === Memory map logged once at boot (post-WiFi, pre-LVGL) ===
    // Used to diagnose DMA depletion: compare to runtime [ART/*/MEM] logs.
    // DMA SRAM is the crash-critical pool — WiFi/TCP/JPEG all draw from it.
    {
        size_t dma_free    = heap_caps_get_free_size(MALLOC_CAP_DMA);
        size_t dma_total   = heap_caps_get_total_size(MALLOC_CAP_DMA);
        size_t psram_free  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
        size_t int_free    = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        size_t int_total   = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
        size_t wifi_used   = dma_total > dma_free ? dma_total - dma_free : 0;
        Serial.println("\n=== MEMORY MAP (post-WiFi, pre-LVGL) ===");
        Serial.printf("  DMA SRAM:   %4uKB free / %4uKB total  (WiFi permanent: %uKB)\n",
                      dma_free/1024, dma_total/1024, wifi_used/1024);
        Serial.printf("  PSRAM:      %4uKB free / %4uKB total\n",
                      psram_free/1024, psram_total/1024);
        Serial.printf("  IRAM/DRAM:  %4uKB free / %4uKB total\n",
                      int_free/1024, int_total/1024);
        Serial.println("  --- DMA SRAM consumer estimates ---");
        Serial.printf("  WiFi/SDIO permanent:     ~%uKB (hosted RX pool, DMA descs, HMAC, LMAC)\n",
                      wifi_used/1024);
        Serial.printf("  lwIP TIME_WAIT PCBs:     0-??KB (variable; use [SOAP/DMA] logs)\n");
        Serial.printf("  Art TCP SO_RCVBUF=%uKB:   ~9KB  (during art HTTP download only)\n",
                      ART_TCP_RCVBUF/1024);
        Serial.printf("  JPEG HW decode output:   ~??KB (log [ART/pre-decode vs post-decode] MEM)\n");
        Serial.printf("  mbedTLS HTTPS session:   ~5KB  (during lyrics/clock HTTPS only)\n");
        // ART_MIN_DMA_PRE_BURST is the gate a download must actually clear.
        // ART_MIN_FREE_DMA (8KB) was printed here for years and is not a gate at
        // all -- config.h says so in as many words -- which understated the real
        // floor sevenfold to anyone diagnosing DMA depletion from a pasted log.
        Serial.printf("  Download gate:           ~%uKB (ART_MIN_DMA_PRE_BURST)\n",
                      ART_MIN_DMA_PRE_BURST/1024);
        Serial.printf("  Abort floor:             ~%uKB (ART_TCP_RCVBUF_DL_SAFETY)\n",
                      ART_TCP_RCVBUF_DL_SAFETY/1024);
        Serial.println("  --- PSRAM consumer estimates ---");
        // The 7" is native landscape and allocates two. The 4" allocates ONE with
        // partial render (DIRECT mode, areas rotated straight into the panel FB),
        // and three without it: buf1, buf2 and rotate_buf for the full-frame path.
#if SCREEN_SIZE == 7
        const unsigned fb_count = 2;
#elif DISPLAY_PARTIAL_RENDER
        const unsigned fb_count = 1;
#else
        const unsigned fb_count = 3;
#endif
        Serial.printf("  LVGL frame bufs: ~%uKB (%u x %ux%ux2)\n",
                      fb_count*DISPLAY_WIDTH*DISPLAY_HEIGHT*2/1024,
                      fb_count, DISPLAY_WIDTH, DISPLAY_HEIGHT);
        // Derived, not remembered: this said "~230KB (2 slots x 240x240x2)" while
        // art is decoded at ART_PX -- 420 on the 4", 525 on the 7" -- so the true
        // figure was three to four times larger.
        Serial.printf("  Art LRU cache:   ~%uKB (2 slots x %ux%ux2)\n",
                      2*ART_PX*ART_PX*2/1024, ART_PX, ART_PX);
        Serial.printf("  Art task stack:    %uKB\n", ART_TASK_STACK_SIZE/1024);
        Serial.printf("  Art download buf:  %uKB max (alloc+free per download)\n",
                      ART_MAX_DOWNLOAD_SIZE/1024);
        // mainAppTask is the ONLY task on an internal stack, and deliberately so:
        // NVS writes assert if the calling task's stack is in cache-mapped PSRAM.
        // The other four are static PSRAM allocations, which is the whole reason
        // there is DMA SRAM headroom for SDIO at all. Listing them under "Internal
        // SRAM" implied five tasks competing for the crash-critical pool, which is
        // the opposite of the truth.
        Serial.println("  --- Task stacks ---");
        Serial.printf("  mainAppTask: %uKB (internal SRAM — NVS-write safe)\n",
                      MAIN_APP_TASK_STACK/1024);
        Serial.printf("  PSRAM stacks: SonosPoll %uKB  SonosNet %uKB  Lyrics %uKB  ClockBG %uKB\n",
                      SONOS_POLL_TASK_STACK/1024, SONOS_NET_TASK_STACK/1024,
                      LYRICS_TASK_STACK/1024, CLOCK_BG_TASK_STACK/1024);
        Serial.println("=========================================\n");
    }

    // Wire the Latin-1 / Latin-Ext-A fallbacks onto the text fonts. Must run before
    // any screen is built, since builders capture &font_text_* at creation time —
    // and before lv_init(), because LV_FONT_DEFAULT now points at font_text_16 and
    // the default theme captures that pointer while initialising.
    uiFontsInit();
    lv_init();
    if (!display_init()) { Serial.println("Display FAIL"); bootInitFailed(); }
    scanoutLogBoot();   // did the panel's scan-out interrupts come up cache-safe?
    if (!touch_init()) { Serial.println("Touch FAIL"); bootInitFailed(); }

    // Initialize hardware watchdog timer - auto-reboot if system hangs
    esp_task_wdt_config_t wdt_config = {
        .timeout_ms = WATCHDOG_TIMEOUT_SEC * 1000,
        .idle_core_mask = 0,  // Don't watch idle tasks
        .trigger_panic = true // Reboot on timeout
    };
    esp_task_wdt_reconfigure(&wdt_config);
    // mainAppTask registers itself with the watchdog on startup (not loopTask — it becomes idle)
    Serial.printf("[WDT] Watchdog configured: %d sec timeout\n", WATCHDOG_TIMEOUT_SEC);

    // Panel confirmation. After touch (I2C, so it works regardless of what the
    // LCD is doing - that is what makes a blind confirmation possible) and after
    // the watchdog is configured, since this can block setup() for ~20s. Runs
    // before the UI is built.
    runPanelWizard();

    // Set initial brightness
    setBrightness(brightness_level);
    Serial.printf("[DISPLAY] Initial brightness: %d%%\n", brightness_level);
    // Only on the restarts of an automatic overnight install: back to the dimmed
    // level the panel was resting at. One NVS key lookup on every other boot.
    otaQuietBootApply();

    // Aura start-up screen (design board "Boot"): wordmark and the three
    // subsystem checks; see ui_boot_screen.h.
    bootScreenCreate();
    bootScreenProgress(10);  // Initial display

    // The display is up by definition — this is the first thing drawn on it.
    bootScreenCheck(BOOT_CHECK_DISPLAY, "Ready");

    // Whether the boot screen may stay up after setup() to wait for the saved
    // speaker (see bootWaitStart). Only with saved Wi-Fi AND a cached speaker:
    // those are the boots the loop's reconnect + deferred cache load can rescue.
    // A first run (nothing cached) or no Wi-Fi saved behave exactly as before.
    s_boot_may_wait = ssid.length() > 0 && SonosController::hasCachedDevice();
    s_boot_ssid = ssid;

    // Wi-Fi resolved before the panel existed, so its line can land straight
    // away, carrying the SSID and signal it actually got rather than a tick.
    //
    // Except when it is down and the boot screen may wait: then the join is
    // still being retried, so the row stays on "Connecting..." and lands once
    // the outcome is known (at the hand-off below, or during the wait).
    {
        char wifi_val[80];
        const bool wifi_ok = (WiFi.status() == WL_CONNECTED);
        if (wifi_ok)
            snprintf(wifi_val, sizeof(wifi_val), "%s", WiFi.SSID().c_str());
        else
            snprintf(wifi_val, sizeof(wifi_val), "%s",
                     ssid.length() ? "Not connected" : "Not configured");
        if (wifi_ok || !s_boot_may_wait) bootScreenCheck(BOOT_CHECK_WIFI, wifi_val, wifi_ok);
        else                             s_boot_wifi_pending = true;
    }

    // (A display LV_EVENT_PRESSED callback for screen wake used to live here. LVGL 9
    //  never sends PRESSED to a display, so it could not fire; touch wake is
    //  touch_take_wake_request() in mainAppTask's loop, below.)

    bootScreenProgress(20);  // Callbacks ready

    // Initialize lyrics PSRAM buffer before creating screens
    initLyrics();

    // Resolve the saved player theme BEFORE the first build — createMainScreen()
    // dispatches to the active theme's builder. Clamps stale/invalid indices.
    themeMigrate();   // rewrite pre-1.16 indices (Ambient was removed)
    themeLoad();
    // Aura's shared palette styles must exist before ANY screen is built: the
    // drawers, Library and Settings use them under every theme, not just Aura.
    auraInit();
    auraPrefsLoad();

    createMainScreen();
    playbackPositionInit();   // the timer that keeps the progress bar moving
    bootScreenProgress(35);

    // All six Settings sections, scr_ota (System) among them. Before the
    // boot-install block below: it loads scr_ota.
    createAuraSettings();
    bootScreenProgress(80);

    // =========================================================================
    // BOOT OTA FAST PATH — before any background tasks start
    // =========================================================================
    // If ev_install_update() saved a URL to NVS and restarted, run the OTA
    // download RIGHT HERE, before art/Sonos/lyrics tasks are created.
    //
    // Why this matters (DMA budget):
    //   With tasks running: ~105KB DMA free → TLS uses ~71KB → ~34KB post-TLS
    //     → SDIO RX pool + AES alignment + Update.begin() all fight over 34KB → crash
    //   At this boot point: ~125KB DMA free → TLS uses ~71KB → ~54KB post-TLS
    //     → plenty of headroom for SDIO (~16KB) + AES + Update.begin() (~6KB)
    //
    // PSRAM is irrelevant: flash writes and TLS buffers use DMA SRAM only.
    // wifiPrefs is already open (read-write) from setup() — no new handle needed.
    //
    // If OTA is pending but the initial WiFi connect timed out, wait up to 30 extra seconds.
    // Some routers/channels take 30–40s to assign an IP — the 20s initial window can be too short.
    // We must NOT call triggerPendingOTA() without WiFi — it would silently fail and clear the URL.
    if (wifiPrefs.getBool(NVS_KEY_OTA_PENDING, false) && WiFi.status() != WL_CONNECTED) {
        Serial.println("[OTA] Boot OTA pending — waiting for WiFi...");
        char ota_msg[96];
        snprintf(ota_msg, sizeof(ota_msg), "Waiting for WiFi: %s ...", ssid.c_str());
        bootScreenStatus(ota_msg);
        int ota_wifi_tries = 0;
        while (WiFi.status() != WL_CONNECTED && ota_wifi_tries++ < 120) {  // up to 60s extra
            vTaskDelay(pdMS_TO_TICKS(500));
            // At 15s: if still not connected, disconnect and retry WiFi.begin()
            // Handles SDIO/C6 re-init stall after OTA firmware flash + restart
            if (ota_wifi_tries == 30) {
                Serial.println("[OTA] WiFi stalled — retrying WiFi.begin()");
                snprintf(ota_msg, sizeof(ota_msg), "Retrying WiFi: %s ...", ssid.c_str());
                bootScreenStatus(ota_msg);
                WiFi.disconnect();
                vTaskDelay(pdMS_TO_TICKS(WIFI_INIT_DELAY_MS));
                WiFi.begin(ssid.c_str(), pass.c_str());
            }
        }
        if (WiFi.status() == WL_CONNECTED) {
            Serial.printf("[OTA] WiFi connected — IP: %s\n", WiFi.localIP().toString().c_str());
            configTime(0, 0, "pool.ntp.org", "time.nist.gov");
            clockTzApply();
        } else {
            Serial.println("[OTA] WiFi still not connected after 60s — skipping boot OTA");
            wifiPrefs.putBool(NVS_KEY_OTA_PENDING, false);  // clear flag to avoid infinite reboot loop
        }
        bootScreenStatus(nullptr);
    }
    if (WiFi.status() == WL_CONNECTED && wifiPrefs.getBool(NVS_KEY_OTA_PENDING, false)) {
        wifiPrefs.putBool(NVS_KEY_OTA_PENDING, false);  // clear immediately — prevent reboot loops
        Serial.printf("[OTA] Boot OTA: %d bytes DMA free (pre-task)\n",
                      heap_caps_get_free_size(MALLOC_CAP_DMA));
        esp_task_wdt_add(NULL);  // subscribe loopTask — performOTAUpdate() calls esp_task_wdt_reset()
                                 // which spams "task not found" errors if the calling task isn't subscribed
        triggerPendingOTA();  // loads saved URL → performOTAUpdate() → ESP.restart() on success
        // If we reach here, all download retries failed (otaRecovery() was called).
        // Restart to return to normal operation; NVS_KEY_OTA_PENDING is already false.
        rebootNoteCause(reboot_log::CAUSE_OTA_FAILED);
        vTaskDelay(pdMS_TO_TICKS(5000));  // let user read the error message
        display_prepare_for_restart();    // after the 5 s, so the message stays readable
        ESP.restart();
    }

    createAuraLibrary();
    bootScreenProgress(83);

    createClockScreen();
    bootScreenProgress(85);

    art_mutex = xSemaphoreCreateMutex();
    createArtTask();  // PSRAM stack — frees 20KB internal SRAM for SDIO/WiFi DMA
    bootScreenProgress(90);

    sonos.begin();
    bootScreenProgress(95);

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[SONOS] WiFi not connected at boot - deferring discovery");
    } else {
        // Try to load cached device first for fast boot (~2s vs ~15s)
        bool loadedFromCache = sonos.tryLoadCachedDevice();
        if (loadedFromCache) {
            sonos.selectDevice(0);
            sonos.startTasks();
            sonos_started = true;
        } else {
            // Cache miss or unreachable - no SSDP at boot (the speaker may not be
            // up yet). Not final: checkWiFiReconnect() retries the cache load on
            // its own every WIFI_CHECK_INTERVAL_MS while no speaker is running.
            Serial.println("[SONOS] Cached device unreachable at boot - will retry automatically");
        }
    }

    // The Wi-Fi row, if it was left waiting above: Wi-Fi may have joined while
    // the screens were being built.
    if (s_boot_wifi_pending && WiFi.status() == WL_CONNECTED) bootWifiLand(true);

    if (s_boot_may_wait && !sonos_started) {
        // No speaker yet, but one is cached and the loop will retry it: keep
        // the boot screen up and searching, rather than hand over to a player
        // that says "No speakers found" for the 10-25 s the retry takes. The
        // rows stay on "Connecting..." / "Searching..."; bootWaitTick() lands
        // them and hands over from mainAppTask.
        bootScreenProgress(100);
        bootWaitStart();
    } else {
        if (s_boot_wifi_pending) bootWifiLand(false);   // not reached in practice; never leave it spinning

        // Name the rooms that actually answered, or say why none did. The check
        // lines are the boot log the user can see, so "no speakers" has to be as
        // legible here as a successful discovery.
        {
            char spk[96];
            SonosDevice* dev = sonos_started ? sonos.getCurrentDevice() : nullptr;

            // Snapshot under deviceMutex: startTasks() has already run by here on the
            // cached-boot path, so the polling task is alive and roomName is a String
            // another task can reassign underneath this read.
            String room;
            if (dev && xSemaphoreTake(sonos.getDeviceMutex(), pdMS_TO_TICKS(100))) {
                room = dev->roomName;
                xSemaphoreGive(sonos.getDeviceMutex());
            }

            const bool spk_ok = room.length() > 0;
            if (spk_ok)
                snprintf(spk, sizeof(spk), "%s", room.c_str());
            else
                snprintf(spk, sizeof(spk), "%s", bootSpeakersNone());
            bootScreenCheck(BOOT_CHECK_SPEAKERS, spk, spk_ok);
        }

        bootScreenProgress(100);  // Complete!
        delay(300);  // Show 100% briefly

        // The clock's After wait counts from the player appearing, as on the
        // bootWaitHandOver() path. Not resetScreenTimeout(): set directly, the
        // LVGL task is not running yet.
        clock_activity_ms = millis();
        bootScreenFinish(scr_main);   // cross-fade to the player, then free the boot screen
    }
    Serial.println("Ready!");

    // Launch mainAppTask in internal SRAM (NOT PSRAM).
    // NVS writes (OTA settings, brightness, etc.) call spi_flash_disable_interrupts_caches_and_other_cpu()
    // which asserts esp_task_stack_is_sane_cache_disabled() if the calling task's stack is in
    // cache-mapped PSRAM. Art task (PSRAM, 20KB) already freed the critical DMA SRAM headroom,
    // so 16KB here no longer triggers SDIO DMA boot crashes. HWM shows < 5KB actually used.
    xTaskCreatePinnedToCore(mainAppTask, "Main", MAIN_APP_TASK_STACK, NULL,
                            MAIN_APP_TASK_PRIORITY, &mainAppTaskHandle, 1);

}

// WiFi auto-reconnection check (runs every WIFI_CHECK_INTERVAL_MS when disconnected)
static unsigned long lastWifiCheck = 0;

void checkWiFiReconnect() {
    if (millis() - lastWifiCheck < WIFI_CHECK_INTERVAL_MS) return;
    lastWifiCheck = millis();

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[WIFI] Connection lost, attempting reconnect...");
        WiFi.reconnect();
        return;
    }

    // Issue #85: a flaky radio can associate AFTER the WiFi-setup dialog's connect loop
    // has timed out, so the dialog's "save on WL_CONNECTED" never fired and the creds were
    // lost on reboot. Now that the link is genuinely up, persist any pending creds. We only
    // ever reach here when truly connected, so a wrong password is never persisted.
    // Runs on mainAppTask (SRAM stack) → NVS-write-safe.
    if (wifi_creds_need_save && pending_wifi_ssid.length() > 0) {
        wifiPrefs.putString(NVS_KEY_SSID, pending_wifi_ssid);
        wifiPrefs.putString(NVS_KEY_PASSWORD, pending_wifi_pass);
        wifi_creds_need_save = false;
        Serial.println("[WIFI] Pending credentials persisted after async connect (issue #85)");
    }

    if (!sonos_started && !deferred_discovery_running) {
        // WiFi connected but Sonos not yet started (WiFi was down at boot).
        // tryLoadCachedDevice() does a blocking HTTP reachability GET (up to 5s). Running it
        // here — on mainAppTask, the same thread as lv_timer_handler() — froze LVGL and blocked
        // touch for the full timeout (issue #69). Hand it to a one-shot background task so the
        // UI thread stays responsive. The 10s lastWifiCheck throttle + the guard flag ensure
        // only one task is ever in flight; it retries on the next tick if discovery fails.
        deferred_discovery_running = true;
        xTaskCreatePinnedToCore(deferredDiscoveryTask, "DefDisc", 8192, NULL, 1, NULL, 1);
    }
}

// One-shot deferred Sonos init — runs off mainAppTask to avoid freezing touch (issue #69).
// Pinned to internal SRAM (default xTaskCreate): tryLoadCachedDevice() reads NVS and
// startTasks() may touch flash, both of which assert if the calling stack is in PSRAM.
// Self-deletes when done; deferred_discovery_running gates re-entry.
static void deferredDiscoveryTask(void* /*param*/) {
    // Start NTP sync now that we have connectivity: once per boot, not on every
    // run. This task is spawned again every WIFI_CHECK_INTERVAL_MS for as long
    // as no speaker is loaded (speaker off, unreachable, or no room chosen
    // yet), and each configTime() + clockTzApply() pair leaves a TZ string
    // behind: configTime() sets "UTC0DST0", clockTzApply() then sets the real
    // zone, and newlib's setenv() allocates a new block whenever the new value
    // is longer than the one in place and never frees the old one. That was a
    // few dozen bytes of internal RAM every 10 s, with no end. SNTP keeps
    // polling by itself once started, so starting it again bought nothing.
    static bool ntp_started = false;
    if (!ntp_started) {
        ntp_started = true;
        configTime(0, 0, "pool.ntp.org", "time.nist.gov");
        clockTzApply();
    }
    // A room picked in Rooms on this boot (the first-run flow, or a search after
    // Wi-Fi was down at boot) has already selected a speaker and started the
    // Sonos tasks, but only this task ever set sonos_started. Loading the cache
    // now would cut the room list back to one and rewrite devices[0] under the
    // running tasks without the device lock. The speaker is chosen: stand down.
    if (sonos.getNetworkTaskHandle() != NULL) {
        sonos_started = true;
        Serial.println("[SONOS] A speaker was already chosen on this boot - cached load not needed");
        deferred_discovery_running = false;
        vTaskDelete(NULL);
    }
    Serial.println("[SONOS] WiFi now connected - attempting deferred discovery from cache");
    bool loadedFromCache = sonos.tryLoadCachedDevice();
    if (loadedFromCache) {
        sonos.selectDevice(0);
        sonos.startTasks();
        sonos_started = true;
        Serial.println("[SONOS] Deferred discovery succeeded from cache");
    } else {
        // No cache, or the speaker did not answer the GET. Not final either:
        // the next checkWiFiReconnect() pass spawns this task again.
        Serial.println("[SONOS] Deferred load failed (no cache or speaker unreachable) - will retry automatically");
    }
    deferred_discovery_running = false;
    vTaskDelete(NULL);
}

// Periodic heap monitoring for debugging memory issues
static unsigned long lastHeapLog = 0;

void logHeapStatus() {
    if (millis() - lastHeapLog < HEAP_LOG_INTERVAL_MS) return;
    lastHeapLog = millis();

    size_t free_heap = esp_get_free_heap_size();
    size_t min_heap = esp_get_minimum_free_heap_size();
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t free_dma = heap_caps_get_free_size(MALLOC_CAP_DMA);

    DMA_LOG("[HEAP] Free: %dKB | Min: %dKB | PSRAM: %dKB | DMA: %dKB\n",
                  free_heap / 1024, min_heap / 1024, free_psram / 1024, free_dma / 1024);

    // Log task stack high water marks — minimum free bytes ever observed.
    // On ESP-IDF 5.x (ESP32-P4 RISC-V), uxTaskGetStackHighWaterMark returns bytes directly.
    // Lower number = more stack used, closer to overflow. 0 = already overflowed.
    DMA_LOG("[STACK] Main:%d ", uxTaskGetStackHighWaterMark(NULL));  // NULL = mainAppTask
    DMA_LOG("Art:%d ", albumArtTaskHandle ? uxTaskGetStackHighWaterMark(albumArtTaskHandle) : 0);
    DMA_LOG("Net:%d ", sonos.getNetworkTaskHandle() ? uxTaskGetStackHighWaterMark(sonos.getNetworkTaskHandle()) : 0);
    DMA_LOG("Poll:%d ", sonos.getPollingTaskHandle() ? uxTaskGetStackHighWaterMark(sonos.getPollingTaskHandle()) : 0);
    DMA_LOG("ClkBg:%d ", clockBgTaskHandle ? uxTaskGetStackHighWaterMark(clockBgTaskHandle) : 0);
    DMA_LOG("Lyrics:%d bytes free\n", lyricsTaskHandle ? uxTaskGetStackHighWaterMark(lyricsTaskHandle) : 0);

    // esp-hosted RX: packets dropped where sdio_drv.c:928 used to assert, and
    // the size of its grow-only packet pool in internal DMA RAM. Read here, on
    // mainAppTask, never from the RX task that writes them.
    //
    // Always printed, but only when something moved: a drop, or the pool
    // growing (it only ever grows, a few times early on). On a healthy device
    // that is a handful of lines per boot, not a line a minute, which keeps it
    // clear of the USB CDC cost described at DEBUG_DMA_TELEMETRY. Without this
    // line a drop leaves no trace at all: esp-hosted's own logs are compiled
    // out (CONFIG_LOG_MAXIMUM_LEVEL=1).
    {
        static uint32_t last_drops = 0, last_tx = 0, last_errs = 0, last_blocks = 0;
        hosted_rx_stats_t hs;
        hosted_rx_stats_get(&hs);
        const uint32_t blocks = hs.pool_in_use + hs.pool_free;
        const bool moved = hs.rx_drop_pkts != last_drops ||
                           hs.tx_drop_pkts != last_tx ||
                           hs.rx_stream_errors != last_errs ||
                           (hs.pool_valid && blocks > last_blocks);
        if (moved) {
            Serial.printf("[HOSTED] RX dropped %lu pkts (+%lu, %lu B, %lu RPC), TX dropped %lu, "
                          "%lu stream errs | pool %lu blocks (%lu in use) = %luKB DMA\n",
                          (unsigned long)hs.rx_drop_pkts,
                          (unsigned long)(hs.rx_drop_pkts - last_drops),
                          (unsigned long)hs.rx_drop_bytes,
                          (unsigned long)hs.rx_drop_serial,
                          (unsigned long)hs.tx_drop_pkts,
                          (unsigned long)hs.rx_stream_errors,
                          (unsigned long)blocks, (unsigned long)hs.pool_in_use,
                          (unsigned long)(blocks * hs.pool_block_bytes / 1024));
        } else {
            DMA_LOG("[HOSTED] RX dropped %lu | pool %lu blocks (%lu in use)\n",
                    (unsigned long)hs.rx_drop_pkts, (unsigned long)blocks,
                    (unsigned long)hs.pool_in_use);
        }
        last_drops = hs.rx_drop_pkts;
        last_tx    = hs.tx_drop_pkts;
        last_errs  = hs.rx_stream_errors;
        // A transport restart destroys the pool and starts a new one, so the
        // high-water follows the live pool rather than the boot.
        if (hs.pool_valid) last_blocks = blocks;
    }
    scanoutCheck();   // display underruns: one line if any happened, silent otherwise

    // Warn if heap or DMA is getting low
    if (free_heap < 50000) {
        Serial.println("[HEAP] WARNING: Low memory!");
    }
    // Threshold is the genuinely abnormal floor, not the working one.
    //
    // This used to warn below ART_MIN_DMA_PRE_BURST (56KB), which is the gate a
    // download must clear, not a danger line. Free DMA sits at 38-42KB from song
    // two onwards by design -- config.h records those exact numbers -- so the
    // "DMA depleting" banner was the steady state, printing ~190 characters into
    // the USB CDC every 60 seconds for the life of the device and crying wolf at
    // anyone reading a log. ART_TCP_RCVBUF_DL_SAFETY is where things actually
    // start failing.
    if (free_dma < ART_TCP_RCVBUF_DL_SAFETY) {
        static uint32_t last_dma_warn_ms = 0;
        if (last_dma_warn_ms == 0 || millis() - last_dma_warn_ms >= 600000) {
            last_dma_warn_ms = millis();
            Serial.printf("[DMA] WARNING: DMA critically low (%dKB) — art/lyrics will abort. "
                          "WiFi reconnect fires at 3 consecutive aborts.\n",
                          (int)(free_dma / 1024));
        }
    }
}

// Main application task — runs all LVGL and UI logic with a 16KB internal SRAM stack.
// The Arduino loopTask (fixed 8KB) becomes idle below; it was regularly hitting
// only ~976 bytes free, causing Store access fault crashes via LVGL buffer corruption.
static uint32_t lvglRealTick(void) { return millis(); }

static void mainAppTask(void* param) {
    esp_task_wdt_add(NULL);  // Register this task with watchdog (not loopTask)

    // From here on LVGL runs on real time. Until now its clock only moved where
    // code called lv_tick_inc() by hand - which setup() and the boot screen
    // still rely on (see ui_boot_screen.cpp) - and this loop added a flat 3ms
    // per pass. A pass that renders a frame takes ~20ms, so LVGL saw a sixth of
    // the time that had passed: the 16ms refresh timer needed several more
    // passes to come due, capping scrolling at ~24fps, and every animation and
    // scroll throw ran slow exactly when the screen was busiest.
    lv_tick_set_cb(lvglRealTick);

    for (;;) {
        esp_task_wdt_reset();

        rebootLogTick();   // RTC breadcrumb, at most once a second

        // The long boot reports, once, after the boot burst has drained (#164).
        static bool boot_reports_done = false;
        if (!boot_reports_done && millis() > BOOT_REPORT_DELAY_MS) {
            boot_reports_done = true;
            reportStoredCoreDump();
            rebootLogReport();
        }

        // Anonymous install counter — one HTTPS GET, once, 90s in. No-op until
        // then, and a no-op forever after it has fired. See include/analytics.h
        // for exactly what is sent (firmware version and panel size, nothing else).
        analyticsTick();

        // The boot screen can still be up here, searching for the saved speaker
        // (bootWaitTick). Until it hands over, nothing that belongs to the
        // player runs: no update toast on lv_layer_top() over it, no player
        // sync, no auto-dim, no clock - exactly as while setup() held it.
        const bool booting = bootScreenActive();

        // "A newer version is available" toast. No-op until its interval is due,
        // and the check itself is gated on WiFi, DMA and the radio being idle.
        if (!booting) otaBackgroundCheckTick();

        // Opt-in automatic install of what that check found (Settings > System,
        // off by default). Two bool tests while it is off; never any network.
        if (!booting) otaAutoInstallTick();

        // Skip LVGL timer during OTA to prevent PSRAM access during flash writes
        bool skip_updates = false;
        if (xSemaphoreTake(ota_progress_mutex, pdMS_TO_TICKS(10))) {
            skip_updates = ota_in_progress;
            xSemaphoreGive(ota_progress_mutex);
        }

        if (!skip_updates) {
            // Screen wake on behalf of the touch sampler, which runs on core 0 and
            // must not touch LVGL's animation list while we walk it here.
            if (touch_take_wake_request()) resetScreenTimeout();

            lv_timer_handler();
            if (!booting) {
                processUpdates();
                checkAutoDim();
                checkClockTrigger();
            }
            checkWiFiReconnect();
            logHeapStatus();  // Periodic memory monitoring
            if (!booting) leakHuntTick();  // bench only; an empty inline unless -DDEBUG_LEAK_HUNT=1
            screenshotPoll();  // serial "screenshot" command — no-op otherwise

            // ── DMA recovery handler ─────────────────────────────────────────────
            // Art task (PSRAM stack) cannot call esp_restart() or Preferences.begin()
            // directly — both call spi_flash_disable_interrupts_caches_and_other_cpu()
            // which asserts esp_task_stack_is_sane_cache_disabled() → cache_utils.c:127.
            // mainAppTask has an internal SRAM stack so both are safe here.
            if (art_dma_recovery_requested) {
                // Set flag BEFORE disconnect: pollingTask must not fire any SOAPs during the
                // entire recovery window (disconnect + reconnect + stabilise = ~47s).
                // Without this, pollingTask fires ~11 SOAPs during the 30s reconnect wait,
                // creating ~44KB of TIME_WAIT PCBs.  Those PCBs survive WiFi stop (lwIP runs
                // independently) and are still live when WiFi reconnects, consuming extra DMA.
                // With flag set here, no new PCBs form; existing ones expire during the ~47s
                // window → DMA after reconnect ≈ 117KB - 49KB (WiFi RX pool) = 68KB > 64KB ✓.
                art_download_in_progress = true;
                Serial.println("[MAIN] DMA recovery: stopping WiFi to release dynamic RX pool");
                WiFi.disconnect(true);   // esp_wifi_stop() releases ~51KB WiFi dynamic RX buffers
                esp_task_wdt_reset();
                // Keep UI responsive during WiFi stop drain (2s) — pump LVGL in 5ms ticks
                { unsigned long t_drain = millis();
                  while (millis() - t_drain < 2000) {
                      lv_tick_inc(5); lv_timer_handler();
                      esp_task_wdt_reset();
                      vTaskDelay(pdMS_TO_TICKS(5));
                  }
                }

                size_t dma_after = heap_caps_get_free_size(MALLOC_CAP_DMA);
                Serial.printf("[MAIN] DMA after WiFi stop: %u (need >%u)\n",
                              (unsigned)dma_after, (unsigned)ART_MIN_DMA_PRE_BURST);

                if (dma_after > ART_MIN_DMA_PRE_BURST) {
                    // DMA recovered — reconnect using saved credentials (NVS safe from SRAM stack)
                    Preferences prefs;
                    prefs.begin(NVS_NAMESPACE, true);
                    String ssid = prefs.getString(NVS_KEY_SSID, "");
                    String pass = prefs.getString(NVS_KEY_PASSWORD, "");
                    prefs.end();
                    Serial.printf("[MAIN] Reconnecting WiFi to '%s'\n", ssid.c_str());
                    WiFi.begin(ssid.c_str(), pass.c_str());
                    // Keep UI responsive during reconnect (up to 30s) — pump LVGL in 5ms ticks.
                    // Retry WiFi.begin() at 15s: mesh routers (ORBI95 etc.) sometimes miss the
                    // first scan but respond immediately to a second attempt.
                    unsigned long t = millis();
                    // Latch, not a time window: the old "elapsed >= 15000 && < 15100"
                    // test stayed true for ~10-20 iterations of this ~5ms loop, firing
                    // that many WiFi.begin() calls back-to-back at the C6 over SDIO —
                    // during a DMA-depleted recovery, which is the worst possible moment.
                    bool begin_retried = false;
                    while (WiFi.status() != WL_CONNECTED && millis() - t < 30000) {
                        lv_tick_inc(5); lv_timer_handler();
                        esp_task_wdt_reset();
                        vTaskDelay(pdMS_TO_TICKS(5));
                        if (!begin_retried && WiFi.status() != WL_CONNECTED && millis() - t >= 15000) {
                            begin_retried = true;
                            Serial.println("[MAIN] WiFi still not connected at 15s — retrying WiFi.begin()");
                            WiFi.begin(ssid.c_str(), pass.c_str());
                        }
                    }
                    if (WiFi.status() == WL_CONNECTED) {
                        Serial.printf("[MAIN] WiFi reconnected — DMA=%uKB, stabilising...\n",
                                      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DMA) / 1024));
                        // Wait for DMA to stabilise: with no new PCBs forming (flag set early),
                        // existing TIME_WAIT PCBs (TCP_MSL*2=12s) expire during this window.
                        // Expected DMA after PCB expiry: ~112KB (117KB WiFi-off - 49KB RX pool
                        // + 44KB recovered PCBs). Early-exit once above comfort threshold.
                        {
                            unsigned long t_stab = millis();
                            const size_t kComfortDMA = ART_MIN_DMA_PRE_BURST + 4000;   // 68KB — reachable ceiling with WiFi connected
                            while (millis() - t_stab < 15000) {
                                lv_tick_inc(5); lv_timer_handler();
                                esp_task_wdt_reset();
                                vTaskDelay(pdMS_TO_TICKS(5));
                                if (heap_caps_get_free_size(MALLOC_CAP_DMA) > kComfortDMA) break;
                            }
                            Serial.printf("[MAIN] Post-reconnect DMA: %uKB (stabilised in %lums)\n",
                                          (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DMA) / 1024),
                                          millis() - t_stab);
                        }
                        // If DMA is still below the art-download threshold after the full
                        // stabilisation window, the heap is permanently fragmented — the WiFi
                        // RX pool plus residual PCBs consume more DMA than the system has
                        // available.  Releasing the art task here would cause it to abort
                        // immediately and request another recovery cycle, looping indefinitely.
                        // A full restart is the only path that frees everything cleanly.
                        {
                            size_t dma_post = heap_caps_get_free_size(MALLOC_CAP_DMA);
                            if (dma_post < ART_MIN_DMA_PRE_BURST) {
                                Serial.printf("[MAIN] DMA still insufficient after stabilisation "
                                              "(%uKB < %uKB) — restarting\n",
                                              (unsigned)(dma_post / 1024),
                                              (unsigned)(ART_MIN_DMA_PRE_BURST / 1024));
                                rebootNoteCause(reboot_log::CAUSE_DMA_RECONNECT);
                                esp_task_wdt_reset();
                                vTaskDelay(pdMS_TO_TICKS(1000));
                                display_prepare_for_restart();
                                esp_restart();
                            }
                        }
                        // Stamp network timestamps before releasing the art task.
                        // Both last_art_download_end_ms and last_queue_fetch_time are stale
                        // (from before the ~40s reconnect window), so all sdioPreWait
                        // cooldowns would be near-zero and art would fire immediately —
                        // concurrent with the polling task's first updateQueue() (which
                        // queued up during reconnect). Two bursts at once on a DMA heap
                        // that has only just recovered is what exhausted esp-hosted's
                        // RX packet buffers: the sdio_drv.c:928 assert until
                        // src/esp_hosted_sdio/ turned it into dropped packets.
                        // Setting them to now enforces the full inter-download (1s) and
                        // queue-poll (3s) cooldowns on the first post-reconnect download.
                        last_art_download_end_ms = millis();
                        last_queue_fetch_time    = millis();
                        // Release polling suppression before signalling art task.
                        // Art task re-sets the flag itself after sdioPreWait on its next iteration.
                        art_download_in_progress = false;
                        art_dma_recovery_requested = false;  // signal art task: retry download
                    } else {
                        Serial.println("[MAIN] WiFi reconnect timed out — restarting");
                        rebootNoteCause(reboot_log::CAUSE_WIFI_TIMEOUT);
                        esp_task_wdt_reset();
                        vTaskDelay(pdMS_TO_TICKS(1000));
                        display_prepare_for_restart();
                        esp_restart();
                    }
                } else {
                    // WiFi.stop() didn't help — DMA permanently fragmented, restart required
                    Serial.printf("[MAIN] DMA still low after WiFi stop (%u) — restarting\n",
                                  (unsigned)dma_after);
                    rebootNoteCause(reboot_log::CAUSE_DMA_WIFI_STOP);
                    esp_task_wdt_reset();
                    vTaskDelay(pdMS_TO_TICKS(1000));
                    display_prepare_for_restart();
                    esp_restart();
                }
            }
            // ────────────────────────────────────────────────────────────────────
        }

        vTaskDelay(pdMS_TO_TICKS(3));
    }
}

void loop() {
    // Idle — all UI/LVGL work is done in mainAppTask (32KB stack).
    // loopTask hard-coded 8KB stack cannot be changed via build flags.
    //
    // The one thing that does run here: confirming a freshly OTA'd image once it
    // has survived OTA_TRIAL_MS. This task existing and ticking IS the health
    // signal - if the firmware panics or hangs before then, loop() stops running,
    // nothing confirms, and the bootloader reverts on the next boot.
    confirmOtaIfDue();
    vTaskDelay(pdMS_TO_TICKS(100));
}
