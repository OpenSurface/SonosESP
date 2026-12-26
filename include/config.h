/**
 * config.h - Centralized configuration constants
 * All magic numbers and configurable values in one place
 */

#ifndef CONFIG_H
#define CONFIG_H

// =============================================================================
// SERIAL & DEBUG
// =============================================================================
#define SERIAL_BAUD_RATE        115200

// Developer tools (src/dev/): the serial screenshot command, serial
// navigation, the bench commands, the battery simulator and the memory trace
// lines. NOT part of the firmware people install: the normal environments do
// not compile src/dev/ at all (platformio.ini, build_src_filter), and every
// call into it is an empty inline or macro (include/dev_tools.h).
//
// Build one of the dev environments to get them:
//     pio run -e esp32_4inch_dev -t upload
// They set SONOS_DEV_TOOLS=1 and add src/dev/ back. See src/dev/README.md.
#ifndef SONOS_DEV_TOOLS
#define SONOS_DEV_TOOLS         0
#endif

// Serial navigation (src/dev/devnav.cpp). On in every dev-tools build.
#ifndef AURA_DEV_NAV
#define AURA_DEV_NAV            SONOS_DEV_TOOLS
#endif

// Periodic DMA/heap telemetry: [HEAP], [STACK], [SOAP/DMA], [POLL/DMA],
// [QUEUE/DMA]. Every few seconds, forever, on every device.
//
// Off by default because it is not free. Each line is handed to the USB CDC
// driver, whose ISR writes it into the peripheral FIFO a byte at a time
// (usb_serial_jtag_ll_write_txfifo). A user collecting logs for us hit a store
// fault inside that ISR twice in one afternoon - so the diagnostics were
// destabilising the device they were meant to diagnose, and the more we print
// the wider that window gets.
//
// Turn it on when actually chasing a DMA or heap problem; the per-event logs
// (discovery, art, OTA, SOAP errors) are unaffected and stay on.
// Dev-tools builds only: add -DDEBUG_DMA_TELEMETRY=1 to a dev environment,
// e.g. PLATFORMIO_BUILD_FLAGS="-DDEBUG_DMA_TELEMETRY=1" pio run -e esp32_4inch_dev
#ifndef DEBUG_DMA_TELEMETRY
#define DEBUG_DMA_TELEMETRY     0
#endif

// Bench only, dev-tools builds only: -DDEBUG_LEAK_HUNT=1 on a dev environment
// builds the body of src/dev/leak_hunt.cpp, which downloads the
// cover on screen again and fetches the current song's lyrics again, each many
// times in a row, and logs the settled free memory around every repeat
// ([LEAK] lines). It finds which of the two steps of a track change keeps
// memory. 0 compiles all of it out.
#ifndef DEBUG_LEAK_HUNT
#define DEBUG_LEAK_HUNT         0
#endif

#if DEBUG_DMA_TELEMETRY
    #define DMA_LOG(fmt, ...) Serial.printf(fmt, ##__VA_ARGS__)
#else
    #define DMA_LOG(fmt, ...) ((void)0)
#endif


// =============================================================================
// WIFI CONFIGURATION
// =============================================================================
#define WIFI_INIT_DELAY_MS      2000    // Delay for ESP32-C6 SDIO initialization
#define WIFI_CONNECT_TIMEOUT_MS 500     // Per-attempt timeout
#define WIFI_CONNECT_RETRIES    40      // Max connection attempts (40 x 500ms = 20s)

// ── Discovery: room-name probe retries (issue #182) ──────────────────────────
// getRoomName() returns false both when network_mutex was busy (so the request
// was never sent) and when the speaker did not answer with HTTP 200. Either way
// the device keeps its placeholder name and gets dropped by compaction, so a
// single attempt made a real speaker disappear from the list for a transient
// reason. Both causes are worth a retry: the mutex clears once an art download
// finishes, and a battery speaker in WiFi power-save often misses the first
// request and answers the second.
//
// Only paid on failure — a speaker that answers first time costs nothing. The
// watchdog is fed on every attempt.
#define DISCOVERY_ROOMNAME_RETRIES   2      // extra attempts after the first
#define DISCOVERY_ROOMNAME_RETRY_MS  600    // pause between attempts
#define WIFI_CHECK_INTERVAL_MS  10000   // Main loop: WiFi health check interval

// How long the boot screen keeps searching for the saved speaker after setup()
// is done, before it hands over to the player anyway. Counted from the moment
// it used to hand over. Only used when a speaker is cached and Wi-Fi is saved;
// a fast boot (speaker loaded in setup) and a first run never wait.
//
// Sized from the recovery path, which this does not change: checkWiFiReconnect()
// runs every WIFI_CHECK_INTERVAL_MS (10 s), and each pass with Wi-Fi up and no
// speaker spends up to 5 s on the cache GET (tryLoadCachedDevice). The slowest
// 7" boots logged join on the third pass (t = 20 s, the first pass at t = 0 only
// calls reconnect), giving GET attempts at 20, 30 and 40 s. The third can run
// to 45 s and a little past it (selectDevice, startTasks), so a load still in
// flight at the cap is let finish, up to 10 s more (BOOT_WAIT_GRACE_MS in
// main.cpp). A speaker still missing after that is reported by the player's
// "No speakers found", which keeps retrying behind it.
#define BOOT_SPEAKER_WAIT_MS    45000

// =============================================================================
// DISPLAY SETTINGS
// =============================================================================
#define DEFAULT_BRIGHTNESS      100     // Default brightness percentage
#define DEFAULT_BRIGHTNESS_DIM  20      // Default dimmed brightness
#define DEFAULT_AUTODIM_SEC     30      // Default auto-dim timeout (seconds)
#define MIN_BRIGHTNESS          5       // Minimum brightness allowed
#define MAX_BRIGHTNESS          100     // Maximum brightness

// ── Night (issue #172) ───────────────────────────────────────────────────────
// Between these hours the panel rests at NIGHT level instead of the dimmed one,
// and a touch wakes it to NIGHT_TOUCH rather than full brightness. The point is
// a bedside panel that never flashes a dark room: dious38's report is a playlist
// running all night with the clock up, and a screen that kept lighting itself.
//
// Times are minutes past midnight so the window can cross midnight, which is the
// normal case. The window is closed at its end: 21:00-07:00 means 07:00 is day.
#define DEFAULT_NIGHT_ON        0       // off until someone turns it on
#define DEFAULT_NIGHT_FROM      (21 * 60)
#define DEFAULT_NIGHT_TO        (7 * 60)
#define DEFAULT_NIGHT_TOUCH     20      // a touch at night wakes to this
#define NIGHT_TOUCH_MIN         5
#define NIGHT_TOUCH_MAX         50
#define NIGHT_STEP_MIN          30      // the time chips move in half hours
// Fade to the touch level rather than snapping, which is the whole complaint.
#define NIGHT_WAKE_FADE_MS      600
// How long after a wake a tap still counts as "that was the wake" — the clock
// stays up for it, and only the next tap opens the player.
#define NIGHT_WAKE_GRACE_MS     1200

// =============================================================================
// SCREEN VARIANT  (build-time: -DSCREEN_SIZE=4 | 7 ; defaults to 4")
// -----------------------------------------------------------------------------
// To add a screen variant: add an env in platformio.ini with -DSCREEN_SIZE=N,
// add a matching branch below, and port its panel driver under lib/. Keep the
// UI resolution-relative via include/ui_scale.h so no per-size layout is needed.
// See docs/MULTI_SCREEN_SUPPORT.md.
// =============================================================================
#ifndef SCREEN_SIZE
#define SCREEN_SIZE 4                   // default to 4" if no build flag is set
#endif

#if SCREEN_SIZE == 4
    // GUITION JC4880P443C — ST7701 MIPI DSI
    #define DISPLAY_WIDTH       800     // LVGL width (landscape)
    #define DISPLAY_HEIGHT      480     // LVGL height (landscape)
    #define PANEL_WIDTH         480     // Physical panel width (portrait)
    #define PANEL_HEIGHT        800     // Physical panel height (portrait)
    #define DISPLAY_MODEL       "ST7701 4\" (800x480)"
    #define PANEL_SIZE_LABEL    "4\""   // short form for the settings rail / boot footer
    // Lowest "Dimmed brightness" (issue #172). The ST7701 backlight is 10-bit,
    // so 1% is a real step: still lit, and clearly darker than 5% on a
    // JC4880P443C in a dark room.
    #define BRIGHTNESS_DIM_MIN  1
    #define LCD_RST             5       // Reset GPIO for ST7701
    // Backlight PWM line. Must match EXAMPLE_PIN_NUM_BK_LIGHT in
    // lib/st7701_lcd/st7701_lcd.cpp; used here only to hold it dark before
    // display_init() (display_hold_backlight_dark()).
    #define LCD_BACKLIGHT_PIN   23
    #define TOUCH_GT911_SDA     7
    #define TOUCH_GT911_SCL     8
    #define TOUCH_GT911_INT     -1      // Not used
    #define TOUCH_GT911_RST     -1      // Not used
    #define TOUCH_PANEL_WIDTH   480     // Touch panel native width (portrait)
    #define TOUCH_PANEL_HEIGHT  800     // Touch panel native height (portrait)
#elif SCREEN_SIZE == 7
    // GUITION JC1060P470C — JD9165 MIPI DSI, native 1024x600 LANDSCAPE.
    // Unlike the 4" ST7701 (portrait panel rotated 90°), the JD9165 is wired
    // landscape, so the flush path does NOT rotate (PANEL_* == DISPLAY_*).
    // Code-complete from the CoopsInChina fork port; not yet hardware-validated.
    #define DISPLAY_WIDTH       1024    // LVGL width (landscape)
    #define DISPLAY_HEIGHT      600     // LVGL height (landscape)
    #define PANEL_WIDTH         1024    // Physical panel width (no rotation)
    #define PANEL_HEIGHT        600     // Physical panel height (no rotation)
    #define DISPLAY_MODEL       "JD9165 7\" (1024x600)"
    #define PANEL_SIZE_LABEL    "7\""   // short form for the settings rail / boot footer
    // The JD9165 driver lifts any level above 0 to 5% (duty 409 of 8191), so a
    // lower "Dimmed brightness" would only be a number that changes nothing.
    #define BRIGHTNESS_DIM_MIN  5
    #define LCD_RST             23      // Reset GPIO for JD9165 (CoopsInChina fork)
    // Backlight PWM line. Must match BACKLIGHT_PIN in lib/jd9165_lcd/
    // jd9165_lcd.cpp. Yes, the same GPIO as LCD_RST above: the fork drives one
    // line as both. Holding it low keeps the panel dark only UNTIL display_init():
    // the JD9165 reset routine drives this line high, low, high, which lights the
    // backlight through panel init (the 4" likewise starts LEDC at 100% there).
    // So the hold covers a restart's dark gap, not a cold boot's init. Sipquel
    // holds this pin low on the same board, with the same limit.
    #define LCD_BACKLIGHT_PIN   23
    #define TOUCH_GT911_SDA     7
    #define TOUCH_GT911_SCL     8
    #define TOUCH_GT911_INT     11
    #define TOUCH_GT911_RST     22
    #define TOUCH_PANEL_WIDTH   1024    // Touch panel native width (landscape)
    #define TOUCH_PANEL_HEIGHT  600     // Touch panel native height (landscape)
#else
    #error "Unsupported SCREEN_SIZE (use 4 or 7)"
#endif

// =============================================================================
// ALBUM ART
// =============================================================================
// Derived, not a second opinion: this only feeds a boot log line, and when it
// was written independently it kept saying 280KB after MAX_ART_SIZE moved.
// This header deliberately includes nothing, so a translation unit that uses
// this must pull in ui_common.h too - today only main.cpp does, and it fails
// loudly at compile time rather than quietly printing a stale number.
#define ART_MAX_DOWNLOAD_SIZE   MAX_ART_SIZE  // see ui_common.h
#define ART_TASK_STACK_SIZE     20000   // Album art task stack — PNG decode stacks TLS + software
                                        // decoder on same task; 12KB hit stack=0 on HTTPS PNG (BBC R4)
#define ART_TASK_PRIORITY       0       // Album art task priority

// Ceiling on how long art_download_in_progress may be held before the polling
// task breaks it (issue #158).
//
// http.setTimeout() bounds an individual socket read, not the transfer: a
// server that dribbles a byte every couple of seconds never trips it. One did,
// and a single download sat inside HTTPS for 209 SECONDS while the flag
// suppressed every SOAP - so the panel froze on the last track until it was
// power-cycled.
//
// A legitimate cycle is well under this: sdioPreWait, the 800ms inter-download
// cooldown, a ~3s queue re-check and a download capped at 10s. 45s is far
// outside normal and far inside "the user has given up and reached for the
// plug".
#define ART_FLAG_MAX_HOLD_MS    45000   // Max hold before polling forces it false

// The clock photo's equivalent ceiling. NOT ART_FLAG_MAX_HOLD_MS: that 45s is
// sized for the art path above ("a download capped at 10s"), and the photo's
// own worst case is larger - up to 15s connect + 15s header wait
// (setConnectTimeout/setTimeout in ui_clock_screen.cpp) + a 20s read-loop cap
// + TLS teardown, so ~50s. Reusing 45s would have polling force-clear the flag
// MID-PHOTO on a slow connection, reintroducing the very overlap the flag
// exists to prevent, 45 seconds in.
#define CLOCK_PHOTO_FLAG_MAX_HOLD_MS 60000

// The coredump summary and reboot history print this long after boot, from
// mainAppTask, not in setup() (issue #164). Attaching a console resets the chip
// over USB, and boot output written while the CDC link was still settling has
// store-faulted hw_cdc_isr_handler. By this point the host has reconnected.
#define BOOT_REPORT_DELAY_MS    6000

// ── Update notice ────────────────────────────────────────────────────────────
// A toast at the top of the screen when a newer release exists, tapped to open
// Settings > System. Until now nothing checked in the background at all:
// checkForUpdates() ran only from that screen's own button, so the only way to
// learn about a release was to go looking for it.
//
// First check is late on purpose. Boot is the worst moment for an HTTPS session
// on this board — the CDC burst (#164), SDIO still settling, WiFi and the first
// artwork download all competing — and an update notice is never urgent.
#define OTA_BGCHECK_FIRST_MS    (10UL * 60UL * 1000UL)        // 10 min after boot
#define OTA_BGCHECK_INTERVAL_MS (24UL * 60UL * 60UL * 1000UL) // then daily
#define OTA_BGCHECK_RETRY_MS    (5UL * 60UL * 1000UL)         // busy radio: look again in 5 min

// ── Automatic install (Settings > System, off by default) ───────────────────
// With "Install updates automatically" on, a newer Stable release found by the
// daily check above is installed by the panel itself, through the same
// save-the-URL-and-restart path as the Install button, and only when every
// gate in otaAutoInstallTick() (ui_handlers.cpp) holds. No request of its own:
// it acts on what the last check already downloaded.
//
// The window is local time, minutes past midnight, closed at its end like the
// Night hours. It is fixed rather than tied to Night mode, which is off by
// default. The check itself keeps its since-boot schedule, so the result it
// acts on can be most of a day old; OTA_AUTO_INFO_MAX_MS is the limit.
//
// The waiting period is the answer to a build that boots, passes its 60 s
// trial and misbehaves later (the rollback only catches the first minute): a
// release has to have been out for three days before a panel takes it unasked.
//
// #ifndef so a bench build can shorten them (PLATFORMIO_BUILD_FLAGS), the way
// AURA_DEV_NAV is switched on; the values here are what ships.
#ifndef OTA_AUTO_FROM_MIN
#define OTA_AUTO_FROM_MIN       (3 * 60)                      // 03:00
#endif
#ifndef OTA_AUTO_TO_MIN
#define OTA_AUTO_TO_MIN         (5 * 60)                      // 05:00
#endif
#ifndef OTA_AUTO_IDLE_MS
#define OTA_AUTO_IDLE_MS        (10UL * 60UL * 1000UL)        // nobody has touched the panel
#endif
#ifndef OTA_AUTO_MIN_AGE_S
#define OTA_AUTO_MIN_AGE_S      (3UL * 24UL * 3600UL)         // release published this long ago
#endif
#define OTA_AUTO_INFO_MAX_MS    (26UL * 60UL * 60UL * 1000UL) // check result older than this: wait for the next check
#define OTA_AUTO_EVAL_MS        30000                         // how often the gates are looked at
// A panel that was resting dimmed stays at that level through the install's
// restarts (otaQuietBootApply). The player loading the track it finds at boot
// would wake it; this long after boot that wake is held back. A touch always wakes.
#define OTA_QUIET_HOLD_MS       120000
#define OTA_QUIET_BOOTS         3                             // install boot, a DMA re-restart, the new image
#define UPDATE_TOAST_HOLD_MS    14000   // visible before it fades itself out
#define UPDATE_TOAST_FADE_MS    320     // slide + fade, in and out

// Extra settle before the boot banner, on a USB/JTAG reset only (issue #164).
// Those are the resets a host causes by attaching, so the CDC link is still
// being brought up when setup() starts writing. Costs nothing on a power-on,
// and a console that has just attached is not waiting on 800ms.
#define BOOT_CDC_SETTLE_MS      800

// ── Battery (issue #165) ────────────────────────────────────────────────────
// Portables only (Move, Roam). See include/battery.h for why a timeout means
// "stale" and never "no battery".
#define BATTERY_POLL_MS            (5UL * 60UL * 1000UL)  // refresh a speaker known to have one
#define BATTERY_RETRY_MS           (5UL * 60UL * 1000UL)  // re-probe one that has never answered
#define BATTERY_NONE_RECHECK_MS    (60UL * 60UL * 1000UL) // ask a "no battery" speaker again, hourly
#define BATTERY_STALE_MS           (15UL * 60UL * 1000UL) // no good reading for this long: show "--"
#define BATTERY_PROBE_SPACING_MS   10000UL                // at most one battery request per 10 s
#define BATTERY_HTTP_TIMEOUT_MS    2500                   // a sleeping Roam accepts TCP, then never answers
#define BATTERY_BLINK_MS           600                    // low-battery blink, each way

// Sleep timer (issue #173). The speaker holds the countdown; this only paces
// how often the panel asks it - one small SOAP, after the same guards as
// battery. Often enough that a timer set in the Sonos app or by voice shows up
// while you are still looking. 5 min when idle was tried first, and a real test
// read it, fairly, as "the panel does not see timers set in the app".
#define SLEEP_POLL_MS              15000UL
#define SLEEP_SET_SETTLE_MS        3000UL                 // after a set, the network task reads back
#define ART_CHECK_INTERVAL_MS   100     // How often to check for new art requests
#define ART_DECODE_MAX_FAILURES 3       // Give up on URL after N decode failures

// Widest PNG accepted by decodeToRGB565(). SAFETY-CRITICAL: pngDraw()'s static row
// buffer is sized from this, and PNGdec's getLineAsRGB565() takes no length argument —
// it writes iWidth pixels unconditionally. Any PNG wider than this is rejected before
// decode. Keep the buffer (2 bytes/px) and this limit in lock-step.
#define PNG_MAX_DECODE_WIDTH    1024    // 2KB row buffer; Sonos getaa is capped at 600px
#define PNG_MAX_DECODE_HEIGHT   2048    // height is streamed row-by-row — no buffer impact

// =============================================================================
// SONOS CONTROLLER
// =============================================================================
// The device limit is MAX_SONOS_DEVICES in sonos_controller.h - the single
// source of truth, used by ~18 call sites. A SONOS_MAX_DEVICES twin used to
// sit here saying "keep in sync", which was a trap: nothing read it, so
// changing it did nothing while promising otherwise.
#define SONOS_QUEUE_BATCH_SIZE  10      // Items per queue fetch request (was 50).
                                        // 50-item response (~20KB, 14 TCP segs) forced WiFi driver to allocate
                                        // all 32 dynamic RX buffers (~51KB) in one event → permanent 71KB DMA
                                        // floor drop after first periodic queue poll → Song 2 crash-zone.
                                        // 10-item response (~4KB, 3 TCP segs) allocates only 3 WiFi buffers.
                                        // Art download (16KB burst) adds ~11 more buffers. Pool stabilises at
                                        // ~14 total (22KB) instead of 32 (51KB). DMA floor = ~85KB vs ~35KB.
                                        // 10 items is sufficient for the "Next Up" queue display.
// SOAP request sizing. The envelope wrapper sendSOAP() builds is ~285 bytes
// including the service and action names, so SOAP_MAX_ARGS is set well inside
// SOAP_BODY_SIZE and the remainder is slack.
//
// 2048/1600 was too small once playURI() and playContainer() stopped truncating
// their arguments: a music-service favourite carries its full DIDL and a local
// file carries a long NAS path, which measured ~1900 bytes in the field (#125).
// body[] is a single static shared under network_mutex, so this is a one-off
// cost in internal RAM, not per-request.
#define SOAP_BODY_SIZE          4096    // sendSOAP() envelope buffer
#define SOAP_TIMEOUT_MS         2000    // sendSOAP() read timeout, every call by default
// One user tap on the transport: Play, Pause, Next, Previous, Seek from the
// network task's command queue, and nothing else. A grouped stereo pair starting
// a radio stream answered Play after more than 2s, so the request timed out
// although it had worked and the next tap undid it.
//
// NOT for the multi-call chains (playPlaylist, playContainer): they run on the
// UI task from a Browse tap, and that task only feeds the 30s watchdog in its
// loop. Up to nine transport calls at 6s each would reboot the panel on a slow
// speaker, where 2s each stays at the ~13s worst case they always had.
#define SOAP_TRANSPORT_TIMEOUT_MS 6000
#define SOAP_MAX_ARGS           3700    // rejected above this; leaves ~110B slack

#define SONOS_CMD_QUEUE_SIZE    10      // Command queue depth
#define SONOS_UI_QUEUE_SIZE     20      // UI update queue depth

// Task configuration (stack sizes in BYTES — ESP-IDF xTaskCreate takes bytes, not words)
// High water marks (before fix) showed Poll=684 bytes free / 3000 total = DANGER.
// sendSOAP chain can push 600-800 more bytes → overflow on deeper paths (queue, media info).
// Net=1504 bytes free / 3500 total — also tight. Both doubled for safety.
#define SONOS_NET_TASK_STACK    6000    // Network task stack size (was 3500; actual free was ~1.5KB)
#define SONOS_POLL_TASK_STACK   6000    // Polling task stack size (was 3000; actual free was ~684 bytes!)
#define SONOS_NET_TASK_PRIORITY 2       // Network task priority
#define SONOS_POLL_TASK_PRIORITY 3      // Polling task priority
#define LYRICS_TASK_STACK       8192    // Lyrics task stack size (4096 overflowed on HTTPS fetch — WiFiClientSecure + URL[512] needs ~6KB)
#define LYRICS_TASK_PRIORITY    1       // Lyrics task priority
// Arduino loopTask stack is hard-coded to 8KB in pre-compiled framework (sdkconfig.h) — cannot
// be overridden with -D flags. mainAppTask runs the actual UI loop with a proper stack.
// loopTask becomes idle (vTaskDelay only). Watchdog transfers to mainAppTask.
// MUST be internal SRAM: NVS writes call spi_flash_disable_interrupts_caches_and_other_cpu()
// which asserts (esp_task_stack_is_sane_cache_disabled) if the calling task's stack is in PSRAM.
// 8KB is safe — HWM shows < 5KB used. Art task in PSRAM already frees 20KB DMA SRAM headroom.
// Smaller than 16KB saves 8KB of DMA, giving OTA TLS handshake more room (~106KB peak).
#if defined(SCREEN_SIZE) && SCREEN_SIZE == 7
// The 7" overflowed 8KB: Rooms > Search runs discoverDevices() (1KB packet
// buffer) inside the tap handler and repaints with lv_refr_now() from in
// there, and the 1024x600 render nested that deep plus an interrupt frame did
// not fit. Panicked as a stack protection fault in _interrupt_handler, task
// "Main" (#225 follow-up). The 4" keeps 8KB: no overflow seen there.
#define MAIN_APP_TASK_STACK     16384   // mainAppTask stack — internal SRAM (flash/NVS safe)
#else
#define MAIN_APP_TASK_STACK     8192    // mainAppTask stack — internal SRAM (flash/NVS safe)
#endif
#define MAIN_APP_TASK_PRIORITY  1       // Same priority as loopTask; Sonos (2/3) preempts as before

// AddURIToQueue on a music-service container is the one SOAP call that does real
// work before answering: the speaker resolves every track with the service and
// writes them into the queue. A large playlist takes longer than the timeout
// above, and the call is NOT idempotent - retrying it enqueues the tracks again
// (issue #169, a 337-track playlist became 1011).
//
// Rather than hold network_mutex for a long timeout with the link idle, the
// caller empties the queue right before the call, so after a timeout the QUEUE
// answers the question: tracks there means the speaker completed the work.
// Polled with the mutex released between calls, so art and polling still run.
#define SONOS_ENQUEUE_SETTLE_MS      15000  // give up waiting for the queue to fill
#define SONOS_ENQUEUE_SETTLE_POLL_MS  1000  // one Browse Q:0 per second while waiting
#define SONOS_DEBOUNCE_MS       400     // Command debounce time
// A swipe on the cover skips through next()/previous(), so the debounce above
// applies to it as well. On top of that, at most one swipe skip per this long:
// every skip starts a new cover download, and a swipe is easier to make by
// accident than a button tap. The buttons are not affected.
#define COVER_SWIPE_MIN_MS      1500

// Polling tick modulos (base interval = 300ms, so N ticks = N * 300ms)
#define POLL_VOLUME_MODULO      5       // Volume every 1.5s (5 * 300ms)
#define POLL_TRANSPORT_MODULO   10      // 3s slot, ONE request: transport settings and mute take turns (6s each)
#define POLL_QUEUE_MODULO       200     // Queue every 60s (was 100/30s — halved to reduce DMA pressure)
#define POLL_MEDIA_INFO_MODULO  50      // Radio station info every 15s
#define POLL_BASE_INTERVAL_MS   300     // Base polling interval

// Mute is read from the speaker, so a mute made in the Sonos app or on the
// speaker's own buttons shows on the panel. It has no poll slot of its own:
// it takes every other turn of the POLL_TRANSPORT_MODULO slot, so the number
// of requests is what it was before the panel read mute at all.
//
// After the panel's own mute command, a polled value is ignored for this long.
// The reading may have left the speaker before the command reached it, and a
// group takes a moment to mute every member; either one would flip the icon
// back under the finger that just tapped it. Same length as SLEEP_SET_SETTLE_MS.
#define MUTE_SET_SETTLE_MS      3000UL

// Each room's own volume inside a group (the Rooms drawer). Not polled: read
// once per room when the drawer opens, the group changes or the group slider
// is let go. A read waits while art, a clock photo or a 500 storm has the
// link, as the polling task's optional reads do; past this long since it was
// asked for, the rest are dropped and those rooms keep their slider off.
#define ROOM_VOL_READ_GIVEUP_MS  15000UL
// A queued read that has not started within this long is taken as lost (the
// network task was deleted for an update) and the next request queues another.
#define ROOM_VOL_QUEUED_STALE_MS 20000UL

// Progress bar and lyric timing (include/position_estimate.h).
//
// The bar's value range. At 0-100 it could only move once every hundredth of
// the track - 2.4 seconds on a four-minute song, in a jump of several pixels -
// so the position could be as smooth as it liked and the bar would still climb
// a staircase. 10000 puts a step well under a pixel on both panels.
#define PROGRESS_SLIDER_MAX     10000

// How often the player redraws the bar, the two time labels and the lyric line
// from the interpolated position. Deliberately independent of the network: this
// is what keeps the bar moving while polling is held off for art or an SDIO
// cooldown. 10Hz is far more than the eye needs for a bar that takes minutes to
// cross the screen, and the labels are only rewritten when their second
// actually changes, so the cost is one slider value per tick.
#define PROGRESS_TICK_MS        100

// Album art fades up instead of cutting. The cover arrives seconds after the
// track changed - it has to be downloaded and decoded first - so swapping the
// pixels between two frames read as a glitch rather than as the artwork
// landing. The clock screen already cross-fades at 300ms; this is a shade
// quicker because it happens on every track.
#define ART_FADE_MS             260

// The volume bar glides when the level changes from somewhere else (the Sonos
// app, another controller, a voice command). A drag is never animated - that
// path is gated on !dragging_vol - so this only smooths remote changes.
#define VOL_GLIDE_MS            200

// Synced lyrics: when the shelf stops showing a line and hands itself back to
// Next-up. Only the Amber player shares one shelf between the two, but the
// timing is the same everywhere.
//
// END - the last lyric has been up this long with none left to come, so the
// song's words are finished.
#define LYRIC_END_HOLD_MS      3000

// GAP - one line has been the newest for this long while ANOTHER is still
// coming: an instrumental bridge, a solo, a long intro.
//
// This was 10s, which was far too eager. A twenty-second bridge flipped the
// shelf to Next-up at ten seconds and then snapped back to lyrics the moment
// singing resumed - twice in a single song, with nothing the listener did to
// cause it. 30s rides out a normal bridge and gives the shelf up only on a
// silence long enough that a stale line would look stuck.
#define LYRIC_GAP_HOLD_MS     30000

// ── Display performance trace ───────────────────────────────────────────────
// 0 for release. Set to 1 to re-measure; the driver then prints the achieved
// flush rate and the rotate/transfer split every 5 seconds.
//
// What it found, kept here because the numbers are the reason the PPA path is
// enabled and the reason it is not enabled harder: the software transpose cost
// 17,755us per flush against 638us to reach the panel. Aligning the buffers took
// the transfer to 94us; moving the rotate onto the PPA took it only to 15,354us.
// Hardware is no faster because the limit is not the CPU - 800x480 RGB565 is
// 1.5MB of PSRAM traffic per frame and a transposed write gets ~102MB/s out of a
// ~400MB/s bus. The next real win is partial rendering: move less, not faster.
//
// The 4" panel is physically portrait (480x800) and the UI is drawn landscape
// (800x480), so every flush rotates the whole frame on the CPU. Nobody has ever
// measured what that costs: PPA hardware rotation is switched off (see
// USE_PPA_ACCELERATION, "causes glitches", from the initial commit and never
// revisited) and LV_USE_PERF_MONITOR is off for production.
//
// With this at 1 the driver prints, every 5 seconds: achieved flush rate, and
// the average/worst cost of the rotate and of the panel transfer SEPARATELY -
// because which of those two dominates decides the fix. If the rotate
// dominates, PPA is the answer. If the transfer dominates, PPA changes nothing
// and partial render mode is the answer.
// Both panels: the 7" reports path=full/direct, and since it draws the whole
// screen every frame its render figure is the one to watch there.
#ifndef DISPLAY_PERF_TRACE
#define DISPLAY_PERF_TRACE      0
#endif

// ── Partial render (4" only) ────────────────────────────────────────────────
// 1: LVGL redraws only what changed (DIRECT mode, one landscape buffer) and the
//    PPA rotates each changed area straight into the panel's frame buffer.
// 0: the previous path - full 800x480 redraw, full-frame rotate into a staging
//    buffer, then a DMA2D copy of all 750KB to the panel, every frame.
// The full-frame path moved 1.5MB of PSRAM per frame whatever changed (see the
// trace note above); this moves only the changed pixels. The 7" panel is
// native landscape and is unaffected.
//
// Measured on the bench (DISPLAY_PERF_TRACE=1), scrolling a service list:
//   full frame : 50ms/frame (render 35 + rotate/push 15), 384,000 px, 14fps
//   partial    : 20ms/frame (render 13 + rotate/push 7.5), ~165,000 px, 30fps
// and on the idle player (progress bar, lyric line) 60ms -> 2.5ms per frame.
// The 30fps also needs LVGL on real time - see lv_tick_set_cb in main.cpp.
#ifndef DISPLAY_PARTIAL_RENDER
#define DISPLAY_PARTIAL_RENDER  1
#endif


// =============================================================================
// OTA UPDATES
// =============================================================================
#define OTA_BUFFER_SIZE         2048    // Download buffer (static in main loop — not FreeRTOS stack)
#define OTA_READ_SIZE           2048    // Max bytes per read. 2KB: same adaptive delay, 2× throughput.
                                        // Critical zone (DMA<4KB): 2KB+80ms = 25KB/s vs old 12.5KB/s
                                        // → ~40s download instead of ~68s for 2MB firmware
#define OTA_MAX_FIRMWARE_SIZE   (10 * 1024 * 1024)  // 10MB max firmware
#define OTA_DOWNLOAD_TIMEOUT_MS 300000  // 5 minutes max for entire download
#define OTA_STALL_TIMEOUT_MS    30000   // 30 seconds max with no data received
#define OTA_PROGRESS_LOG_INTERVAL 10    // Log every N percent
#define OTA_DMA_CHECK_INTERVAL  4       // Check DMA pressure every N chunks (~4KB)
#define OTA_DMA_CRITICAL        4096    // DMA critical threshold (80ms delay)
#define OTA_DMA_LOW             8192    // DMA low threshold (30ms delay)
#define OTA_BASE_DELAY_MS       15      // Base per-chunk delay (~65KB/s, ~25s for 1.5MB)
#define OTA_TLS_MAX_RETRIES     6             // Retry connect+download. Each attempt RESUMES via HTTP
                                              // Range, so retries make forward progress — 6 is cheap.
#define OTA_TLS_RETRY_DELAY_MS  5000          // Wait between retry attempts (ms per attempt)
#define OTA_TOTAL_BUDGET_MS     600000        // 10 min wall-clock across ALL attempts. OTA_DOWNLOAD_
                                              // TIMEOUT_MS is per-attempt, so without this the retry
                                              // ladder (6 attempts + backoff) is unbounded in time.
#define OTA_MIN_DMA_AFTER_TLS   (8 * 1024)   // Min total free DMA after TLS GET completes.
                                              // < 8KB → SDIO RX pool starved → assert crash.
                                              // Normal full handshake leaves ~17-21KB (safe).
                                              // heap_caps_get_largest_free_block(MALLOC_CAP_DMA)
                                              // always returns 0 on ESP32-P4, so total only.
#define OTA_TARGET_FREE_DMA     (88 * 1024)  // Min free DMA before attempting the OTA TLS handshake.
                                              // Lowered 112→88KB: mainAppTask moved to internal SRAM (not PSRAM)
                                              // reduces available DMA from ~113KB to ~105KB on new platform
                                              // (55.03.37 / ESP-IDF v5.5.2). 88KB lets OTA proceed to TLS.
                                              // The post-TLS check (OTA_MIN_DMA_AFTER_TLS=8KB) is the real
                                              // SDIO safety gate. Watch "[OTA] Post-TLS DMA" log to tune.
#define OTA_HTTPS_COOLDOWN_MS   2000    // Wait for previous HTTPS cleanup
#define OTA_CHECK_DEBOUNCE_MS   5000    // Min delay between update checks
// HTTP timeout for the version check. 8s, not 15s: this runs on mainAppTask,
// the thread that drives lv_timer_handler(), so every second it blocks is a
// second of dead touchscreen. Two 15s stalls (headers, then body) plus the
// connect and the retry also put the worst case well past the 30s watchdog —
// the background check brackets itself out of the WDT for that reason, but
// capping the stall keeps the UI freeze short as well.
#define OTA_CHECK_TIMEOUT_MS     8000
#define OTA_CHECK_CLEANUP_MS    500     // Delay after version check TLS cleanup
#define OTA_DMA_POLL_MS         15000   // Max wait for TIME_WAIT sockets to expire
                                        // lwIP TIME_WAIT = 2×MSL ≈ 12s; 15s gives 3s margin
#define OTA_DMA_PLATEAU_COUNT   3       // Consecutive seconds with no DMA growth → reboot early

// =============================================================================
// NVS PREFERENCES
// =============================================================================
// 7" PANEL VARIANT
// -----------------------------------------------------------------------------
// GUITION ship TWO different LCD panels under the same JC1060P470C_I_W_Y SKU -
// their own demo package has separate "New_Panel" and "Old_Panel" projects with
// different init sequences AND different DSI timings. Nothing in the firmware
// can tell them apart: same JD9165 controller, same 1024x600, same chip ID. So
// the boot wizard asks the user. Newer stock is the New panel.
// =============================================================================
#define PANEL_VARIANT_DEFAULT  0     // index into JD9165_PANELS[] (jd9165_panels.h)

// Boot wizard: how long to wait for the user to confirm the picture is good
// before moving on to the next panel variant and restarting.
#define PANEL_WIZARD_TIMEOUT_MS  20000

// =============================================================================
#define NVS_NAMESPACE           "sonos_wifi"
#define NVS_KEY_SSID            "ssid"
#define NVS_KEY_PASSWORD        "pass"
#define NVS_KEY_BRIGHTNESS      "brightness"
// NOTE: NVS keys are limited to 15 characters. A longer key makes nvs_set_* fail with
// ESP_ERR_NVS_KEY_TOO_LONG, and Arduino's Preferences only reports that via log_e() —
// which is compiled out by CORE_DEBUG_LEVEL=0, so the write fails SILENTLY.
// "brightness_dimmed" was 17 chars, so dimmed brightness never persisted across reboots.
// (No migration needed: the old key could never be written, so there is nothing to read.)
#define NVS_KEY_BRIGHTNESS_DIM  "bright_dim"
#define NVS_KEY_PANEL_VAR       "panel_var"      // 7" LCD panel variant index (<=15 chars)
#define NVS_KEY_PANEL_OK        "panel_ok"       // 1 = user confirmed the picture
#define NVS_KEY_AUTODIM         "autodim_sec"
// Night (issue #172). All <=15 chars — see the note above.
#define NVS_KEY_NIGHT_ON        "night_on"
#define NVS_KEY_NIGHT_FROM      "night_from"
#define NVS_KEY_NIGHT_TO        "night_to"
#define NVS_KEY_NIGHT_LEVEL     "night_lvl"
#define NVS_KEY_NIGHT_TOUCH     "night_touch"
#define NVS_KEY_REBOOT_LOG      "reboot_log"     // restart history blob, reboot_log.h (<=15 chars)
#define NVS_KEY_UI_LANG         "ui_lang"       // System > Language: "nl", "fr"... (i18n.h); absent = English
#define NVS_KEY_THEME           "theme"         // player theme index (see ui_theme.h)
#define NVS_KEY_THEME_VER       "theme_v"       // theme-index schema version (<=15 chars)
// Index into THEMES[] (ui_theme.cpp): 0 Aura (replaced SonosESP in place), 1 Immersive, 2 Amber.
//
// ONLY applies to a device with no saved choice — themeLoad() passes this as the
// getInt() fallback, so anyone who has ever picked a theme keeps it. A fresh
// flash does not erase NVS either, so this changes what NEW installs look like,
// not what existing users wake up to.
#define DEFAULT_THEME           0               // Aura
#define NVS_KEY_OTA_CHANNEL     "ota_channel"
#define NVS_KEY_LYRICS          "lyrics"
#define NVS_KEY_TIDY_TITLES     "tidy_titles"    // Appearance > Tidy song titles; absent = on
#define NVS_KEY_SHELF_CLOCK     "shelf_clock"    // Amber: clock in the player shelf (#199)
#define NVS_KEY_FAV_PINS        "fav_pins"       // Library: pinned favourites, "id<TAB>name" lines; absent = none
#define NVS_KEY_ANALYTICS       "stats_on"     // anonymous install counter
#define NVS_KEY_STATS_RB        "stats_rb"     // rolled-back image already reported (analytics.h)
#define NVS_KEY_STATS_RBVER     "stats_rbver"  // "<elf sha16>:<version>" of the last OTA install (analytics.h)
#define NVS_KEY_BLUR_BG         "blur_bg"        // Blurred album-art backdrop (#49)
#define NVS_KEY_OTA_PENDING     "ota_pending"    // Auto-reboot OTA flag
#define NVS_KEY_OTA_URL         "ota_url"        // Saved firmware URL for auto-reboot OTA
#define NVS_KEY_OTA_SHA256      "ota_sha256"     // Its release-asset SHA-256 (hex), "" if none
#define NVS_KEY_OTA_AUTO        "ota_auto"       // Install updates automatically (bool); absent = off
#define NVS_KEY_OTA_AUTO_VER    "ota_auto_ver"   // version the last automatic install tried: one try each
#define NVS_KEY_OTA_QUIET       "ota_quiet"      // boots left * 1000 + backlight %, see otaQuietBootApply()

// Response-body caps. HTTPClient::getString() reserves from Content-Length, so an
// oversized (hostile or simply broken) response would allocate that much internal
// DRAM — the scarcest memory on this board. Both bodies are JSON and are orders of
// magnitude smaller than these caps in normal operation.
// How long a GetZoneGroupState result is treated as current. Grouping changes are
// rare and a stale read only costs one wrong-target volume call, so this is set for
// SDIO quiet rather than freshness. Volume gestures refresh through it, so a slider
// drag cannot fire a SOAP per movement.
#define GROUP_TOPOLOGY_TTL_MS   30000

#define LYRICS_MAX_BODY_BYTES   (64  * 1024)   // lrclib.net is a third-party service
#define OTA_MAX_JSON_BYTES      (256 * 1024)   // GitHub releases API

// UI colours live in ONE place: the COL_* set in ui_globals.cpp, declared in
// ui_common.h. A second COLOR_* palette used to sit here with zero references
// and values that disagreed with the live one (COLOR_ERROR 0xFF0000 vs
// COL_ERROR 0xFF6B6B, COLOR_SUCCESS 0x00FF00 vs COL_OK 0x4ECB71) — a trap for
// anyone who reached for the wrong prefix. Removed; use COL_*.

// =============================================================================
// CLOCK / SCREENSAVER
// =============================================================================
// Settings > Clock > Show the clock (v2.6.1+, NVS "clk_show"). One row picks
// both when the clock comes up and whether music hands back to the player.
#define CLOCK_SHOW_NEVER       0  // The player stays on screen
#define CLOCK_SHOW_MUSIC_STOPS 1  // The player while music plays, the clock After min after it stops
#define CLOCK_SHOW_ALWAYS      2  // The clock After min after the last touch, playing or not

// The v2.6.0 and older two-row settings ("clk_mode" + "clk_ret_play"). Read once
// by the migration in main.cpp, then left untouched so a downgrade finds them.
#define CLOCK_MODE_DISABLED    0  // Never
#define CLOCK_MODE_INACTIVITY  1  // On inactivity
#define CLOCK_MODE_PAUSED      2  // When paused
#define CLOCK_MODE_NOTHING     3  // When stopped

// Clock face style (independent of CLOCK_SHOW_*, which controls WHEN it appears)
// Face indices. These are persisted in NVS, so the order is fixed — see the
// CLOCK_FACE_SCHEMA migration in clock_face.cpp, which maps every older
// numbering (pre-1.11 Classic, StandBy/Orbit/Monolith/Horizon, then the 2.x
// Aura/Duo/Dial/Quiet/Amber) onto these. One face per file: src/aura/clock_face_<id>.cpp.
#define CLOCK_STYLE_AURA       0  // heavy hour, light minute, the cover's colour
#define CLOCK_STYLE_SLEEVE     1  // the cover is half the screen (was Duo)
#define CLOCK_STYLE_ALMANAC    2  // the day as a sun arc, forecast on it
#define CLOCK_STYLE_TUNER      3  // warm hi-fi bands with a needle (was Amber)
#define CLOCK_STYLE_ORBIT      4  // hands inside a ring that is the track (was Dial)
#define CLOCK_STYLE_HAIRLINE   5  // light time and one thin line (was Quiet)
// The face of a NEW device, and the clamp target for an index a downgrade left
// behind. A device upgraded from 2.x that never chose a face was on Duo and is
// migrated to Sleeve instead (clockFaceMigrate).
#define CLOCK_DEFAULT_STYLE    CLOCK_STYLE_AURA
// Per-face options, one byte each (CK_OPT_* in clock_face.h): "clk_o_<id>".
#define NVS_KEY_CLOCK_FACE_OPT_PREFIX "clk_o_"
// The face is deleted when the clock is left, once the fade back to the player
// has unloaded the clock screen; this is the fallback if that event never comes.
#define CLOCK_FACE_FREE_TIMEOUT_MS 1500
// Inside night hours a touch shows the day state for this long (SYSTEM 6).
#define CK_NIGHT_PEEK_MS       10000

#define CLOCK_DEFAULT_SHOW       CLOCK_SHOW_NEVER   // off until the user picks one
#define CLOCK_DEFAULT_TIMEOUT    5    // 5 minutes inactivity before clock
#define CLOCK_DEFAULT_TZ_IDX     0    // Index 0 = UTC
#define CLOCK_DEFAULT_REFRESH    10   // Refresh background every 10 minutes
#define CLOCK_DEFAULT_KW_IDX     0    // Index 0 = Random (no keyword)
#define CLOCK_DEFAULT_12H        0    // 0 = 24h, 1 = 12h
// Music (or radio) off for at least this long ends a listening session: HLS
// track changes report not-playing for ~300-500 ms, which must not count.
#define CLOCK_RETURN_QUIET_MS    2000
// Music must be on this long before When music stops hands the clock back, so
// a one-poll blip (a theme switch, an optimistic play) is not a start.
#define CLOCK_MUSIC_HOLD_MS      1000
// When music stops only brings the clock up once music has been off at least
// this long (and After has passed). Longer than the session gap, so a radio
// rebuffer is not a stop.
#define CLOCK_ENTER_QUIET_MS     10000
// A speaker unreachable for less than this freezes the music state; longer, and
// it counts as nothing playing.
#define CLOCK_DISCONNECT_GRACE_MS 30000
// Music that played during night hours never hands the clock back; that
// memory survives gaps shorter than this (track changes, rebuffers, reconnects).
#define CLOCK_NIGHT_FORGET_MS    60000
// When music stops never hands back within this long of a touch: Play on a
// face sets the play state before the speaker answers, and a failed Play (HTTP
// 500) holds off the next state read for SDIO_STORM_COOLDOWN_MS (3 s).
#define CLOCK_TOUCH_HOLD_MS      6000
#define CLOCK_DEFAULT_WEATHER_EN   1  // Weather widget enabled by default
#define CLOCK_DEFAULT_WEATHER_CITY 0  // 0 = Auto-detect from IP
#define CLOCK_WX_REFRESH_MIN      15  // Re-fetch weather every 15 min (independent of photo rate)
#define CLOCK_DEFAULT_WEATHER_FAHR 0  // 0 = Celsius, 1 = Fahrenheit

// Max background JPEG download buffer. Generous now: Bing's fixed-size variants
// are ~61KB at 800x480 and ~74KB at 1024x768, against loremflickr's 100-250KB.
#define CLOCK_BG_MAX_DL_SIZE  (512 * 1024)
// Clock background photo size. MUST track the panel: these drive the decode
// target (CLOCK_BG_BING_SIZE picks the matching Bing variant),
// the PSRAM decode buffer, its stride, and the size of the image +
// dark overlay widgets. Hardcoded 800x480 meant the 7" (1024x600) asked for a
// 4"-sized photo AND left a 224x120 L-shaped strip of the screen uncovered by the
// image and its readability veil. Identity on the 4" — no change there.
#define CLOCK_BG_WIDTH        DISPLAY_WIDTH   // Clock background pixel width
#define CLOCK_BG_HEIGHT       DISPLAY_HEIGHT  // Clock background pixel height
#define CLOCK_BG_TASK_STACK   8192          // clockBgTask stack size
#define CLOCK_ENTER_TIMEOUT_MS 3000         // Max wait for the lyrics task to exit
#define CLOCK_EXIT_COOLDOWN_MS 30000        // Prevent re-trigger for 30s after exit

#define NVS_KEY_CLOCK_MODE      "clk_mode"
#define NVS_KEY_CLOCK_TIMEOUT   "clk_timeout"
#define NVS_KEY_CLOCK_TZ        "clk_tz"         // the zone picked by hand (Automatic leaves it alone)
// Time zone: Automatic. The switch, and the zone the weather reply last named
// for Where I am (IANA name + its UTC offset in seconds, for a name that is not
// in CLOCK_ZONES[] or whose rule there is out of date). Written only when the
// user picks, or when that zone changes.
#define NVS_KEY_CLOCK_TZ_AUTO   "clk_tz_auto"
#define NVS_KEY_CLOCK_TZ_ANAME  "clk_tz_aname"
#define NVS_KEY_CLOCK_TZ_AOFF   "clk_tz_aoff"
#define NVS_KEY_CLOCK_TZ_AFIX   "clk_tz_afix"    // true: use aoff as a fixed zone (the table's rule was out of date)
#define NVS_KEY_CLOCK_PICSUM_LEGACY "clk_picsum"   // the old global photo switch: read once by the
                                                    // schema-3 face migration, then left for a rollback
#define NVS_KEY_CLOCK_REFRESH   "clk_refresh"
#define NVS_KEY_CLOCK_KW        "clk_kw"
#define NVS_KEY_CLOCK_12H       "clk_12h"
#define NVS_KEY_CLOCK_RETURN_PLAY "clk_ret_play"   // v2.6.0 #229: migration read only
#define NVS_KEY_CLOCK_SHOW      "clk_show"       // CLOCK_SHOW_* (v2.6.1+)
#define NVS_KEY_CLOCK_STYLE     "clk_style"
#define NVS_KEY_CLOCK_FACE_VER  "clk_face_v"   // face-index schema version (<=15 chars)
#define NVS_KEY_CLOCK_WEATHER_EN   "clk_wx_en"
#define NVS_KEY_CLOCK_WEATHER_CITY "clk_wx_city"
#define NVS_KEY_CLOCK_WEATHER_FAHR "clk_wx_fahr"
// Custom location override (issue #74) — used when city_idx == CLOCK_LOC_CUSTOM_IDX
#define NVS_KEY_CLOCK_WX_CUSTOM_LAT  "clk_wx_clat"
#define NVS_KEY_CLOCK_WX_CUSTOM_LON  "clk_wx_clon"
#define NVS_KEY_CLOCK_WX_CUSTOM_NAME "clk_wx_cnam"  // optional display name for the clock saver screen

// =============================================================================
// SDIO CRASH DEFENCE (ESP32-P4 + ESP32-C6 SDIO architecture)
// =============================================================================
// The C6 WiFi chip connects to the P4 host via SDIO. "pkt_rxbuff" is NOT a
// fixed C6 buffer, as this comment used to say: it is the P4's own per-packet
// RX buffer in esp-hosted's host driver, taken from a grow-only pool that
// mallocs internal DMA RAM whenever its free list is empty. Concurrent TCP
// traffic (HTTP response residue + SOAP responses + UPnP NOTIFY events)
// arriving while DMA RAM is exhausted made that malloc fail, and esp-hosted
// 2.12.3 then did `assert(pkt_rxbuff)` at sdio_push_data_to_queue
// sdio_drv.c:928: the P4 aborted and rebooted, nothing on the C6 side.
//
// src/esp_hosted_sdio/ now drops that one packet instead (as upstream 2.12.13
// does) and counts it in the [HOSTED] log line. A drop is not free: TCP has to
// retransmit it, and a dropped RPC fragment makes the waiting esp_wifi_* call
// time out. So the spacing below still matters; it just no longer decides
// between working and rebooting.
// All values below are calibrated for this hardware. Do NOT reduce without testing.
#define SDIO_GENERAL_COOLDOWN_MS      200   // Min gap between any two network operations
#define SDIO_HTTPS_COOLDOWN_MS       3000   // TLS teardown residue — 2000ms insufficient (DMA AES alloc failure)
#define SDIO_STORM_COOLDOWN_MS       3000   // HTTP-500 storm settle (HLS source transition)
#define SDIO_TRACK_CHANGE_SETTLE_MS     0   // Disabled: Sonos lib is pure SOAP-polling (no UPnP subscriptions,
                                            // no WiFiServer, no NOTIFY events). Long idle → C6 power-save → crash.
#define SDIO_POST_STORM_SETTLE_MS       0   // Disabled: storm gate (3000ms) + any settle = too much idle → C6 SDIO
                                            // DMA clock-gates → wake burst exhausts the P4's esp-hosted RX
                                            // packet pool (internal DMA, see above). Even 1000ms settle
                                            // (total 4000ms idle) crashes. Kept at 0 for the record: this comment
                                            // is the only place that finding is written down. Nothing reads it.
#define SDIO_TCP_CLOSE_MS             200   // TCP FIN-ACK drain after http.end() (non-TLS)
#define SDIO_HTTPS_TCP_CLOSE_MS       500   // TCP FIN-ACK drain after http.end() (TLS)
#define SDIO_INTER_DOWNLOAD_MS       1000   // Min gap between consecutive art/BG downloads
#define ART_TCP_RCVBUF               4096   // TCP SO_RCVBUF for art HTTP socket. Controls app-layer recv
                                            // buffer size (conn->recv_bufsize). Does NOT directly control
                                            // TCP window advertisement (pcb->rcv_wnd). The TCP window
                                            // (65534) is baked into the pre-compiled liblwip.a and cannot
                                            // be changed at runtime. SO_RCVBUF gradually constrains the
                                            // advertised window as the app buffer fills, preventing runaway
                                            // server bursts during multi-segment downloads.
#define ART_TCP_RCVBUF_DL_SAFETY    16000   // Abort if DMA < this AT dl-start (AFTER http.GET() burst absorbed).
                                            // CONFIRMED CRASH: dl-start=22364 → WiFi alloc ~15KB during read → :928.
                                            // Belt-and-suspenders: ART_DMA_MID_READ_MIN catches further drops during
                                            // the read loop itself. 16KB catches catastrophically-low dl-start values
                                            // (burst >> expected) without blocking healthy Song 2+ downloads.
                                            // Song 2+ DMA floor 38-42KB: burst 16KB → dl-start 22-26KB >> 16KB ✓
                                            // Crash scenario: dl-start 22KB > 16KB passes → mid-read check at 8KB
                                            // catches the WiFi-alloc drop → aborts before :928.
#define ART_MIN_DMA_PRE_BURST       56000   // Min DMA before http.GET() (BEFORE burst arrives).
                                            // Observed burst: 13-22KB (server TCP cwnd limited; SO_RCVBUF does NOT
                                            // limit initial burst on ESP32-P4/lwIP). Post-burst floor = 56-22 = 34KB >>
                                            // ART_TCP_RCVBUF_DL_SAFETY (16KB). WiFi-connected DMA ceiling ≈ 68KB →
                                            // post-reconnect DMA ~56-63KB ≥ 56KB → art proceeds after reconnect.
                                            // Was 48000: too low — at depleted DMA 50-53KB + 500 storm, art proceeded
                                            // and crashed :928 (log5: dma=53KB → :928 at 13:18:51; dma=51KB → :928 at
                                            // 08:15:21). 56KB = above 500-storm DMA floor (~53KB) but ≤ post-reconnect
                                            // DMA floor (~56-63KB) → still breaks the lyrics-TLS loop.
                                            // Was 64000: set against 45KB pre-SO_RCVBUF burst. Lowered when burst
                                            // dropped to 13-22KB, but 48KB was too aggressive.
                                            // NOTE: art abort path also checks network_mutex holder — if mutex held
                                            // (lyrics TLS active), abort is skipped and task waits for release instead
                                            // of triggering WiFi stop. See ui_album_art.cpp DMA abort block.
#define LYRICS_MIN_FREE_DMA         55000   // Min DMA before lyrics HTTPS fetch. mbedTLS AES fragmentation failure
                                            // confirmed at 44-48KB total free (contiguous alloc fails even with enough
                                            // total DMA). 55KB = 48KB crash floor + 7KB margin.
                                            // When lyrics fires at 55-70KB DMA, TLS consumes ~44KB → DMA dips to
                                            // 11-26KB temporarily. Art task detects mutex held and waits for release
                                            // (see ART_MIN_DMA_PRE_BURST note) rather than triggering WiFi stop.
                                            // Was hardcoded 30000 in lyrics.cpp: too low (AES fails at 44-48KB).
#define ART_DMA_MID_READ_MIN         8000   // Abort if DMA < this DURING the chunk read loop. Belt-and-suspenders:
                                            // if WiFi dynamic RX buffers allocate ~15KB after dl-start passes, this
                                            // catches the resulting DMA drop before it hits the crash floor (~6-7KB).
                                            // Confirmed crash floor: 6744 bytes. 8KB = 6744 + ~1.3KB safety margin.
#define ART_READ_STALL_MS            8000   // Abort an art download that delivers nothing for this long
                                            // while the peer keeps the socket open (it holds network_mutex)
#define SDIO_QUEUE_POLL_COOLDOWN_MS  3000   // After updateQueue() 20KB Browse response residue (was 2000, too short)
#define SDIO_POST_QUEUE_DRAIN_MS     1000   // Polling task: drain Browse response before next cycle

// Lyrics-specific
#define LYRICS_ART_WAIT_TIMEOUT_MS  15000   // Max wait for art_download_in_progress to clear (storm cooldown 3000ms + download ~2000ms + margin)
#define LYRICS_RETRY_DELAY_MS        2000   // Between lyrics HTTPS fetch retry attempts
#define LYRICS_TCB_REAP_MS            100   // Grace before reusing the static TCB (idle0 reap)
#define CLOCK_BG_MIN_DMA            64000   // Skip clockBgTask photo download if DMA below this.
                                            // TX crash confirmed at 57KB (log16) — 64KB = 7KB margin above crash floor.
                                            // Photo is non-critical (clock still shows, weather still fetches).
                                            // Unlike ART_MIN_DMA_PRE_BURST, NOT lowered: clockBgTask photo HTTP has
                                            // larger burst (no SO_RCVBUF pre-connect path) so higher floor warranted.

// Bing wallpaper API reply. Eight entries is ~3KB; the cap refuses anything
// larger rather than letting getString() grow an unbounded Arduino String in
// internal DRAM from a third-party response. The document is small because a
// filter keeps only images[].urlbase — see bingFilter() in ui_clock_screen.cpp.
#define CLOCK_BG_API_MAX_BYTES      16384
#define CLOCK_BG_API_JSON_DOC        2048

// =============================================================================
// WATCHDOG & RELIABILITY
// =============================================================================
#define WATCHDOG_TIMEOUT_SEC    30          // Watchdog timeout (device reboots if stuck)
#define HEAP_LOG_INTERVAL_MS    60000       // Log heap status every 60 seconds

// Every investigation switch needs a dev-tools build. This stops a stray -D on
// a normal environment from putting bench code, or a command that listens on
// the serial port, into firmware that could be released.
#if !SONOS_DEV_TOOLS && (AURA_DEV_NAV || DEBUG_DMA_TELEMETRY || DEBUG_LEAK_HUNT || DISPLAY_PERF_TRACE)
#error "AURA_DEV_NAV, DEBUG_DMA_TELEMETRY, DEBUG_LEAK_HUNT and DISPLAY_PERF_TRACE need a dev-tools build: use esp32_4inch_dev or esp32_7inch_dev (see src/dev/README.md)"
#endif

#endif // CONFIG_H
