#ifndef ANALYTICS_H
#define ANALYTICS_H

// ============================================================================
// Anonymous install counter
// ----------------------------------------------------------------------------
// One HTTPS GET, once per boot (plus a one-off report after an update rolls
// back, described below), so the project can answer "how many panels are
// actually out there". Release download counts measure installs; this measures
// devices that are switched on.
//
// WHAT IS SENT, in full — this is the entire payload:
//
//     GET https://<site>.goatcounter.com/count?p=/boot/<version>/<4|7>in
//     User-Agent: SonosESP/<version> (esp32-p4)
//
// The firmware version and the panel size. Nothing else.
//
// One exception, and only after an update has rolled back. If the bootloader
// reverted the last update (the new build crashed or hung inside its 60s
// trial, see main.cpp OTA_TRIAL_MS), ONE further request follows the boot
// ping, once per failed image:
//
//     GET https://<site>.goatcounter.com/count?p=/rolledback/<failed version>/<4|7>in
//     User-Agent: SonosESP/<running version> (esp32-p4)
//
// The version that failed and the panel size: the same kind of facts as the
// boot ping. It is the only signal the project gets that a release is
// reverting on real panels - from the outside a rollback looks like a panel
// that simply stayed on the old version. Which image was reported is kept in
// NVS (NVS_KEY_STATS_RB) on the panel, so it is sent once, not on every boot.
// <failed version> comes from NVS_KEY_STATS_RBVER, written at install time by
// analyticsNoteInstall(), or is "unknown" without a matching record. Neither
// record ever leaves the device.
//
// Specifically NOT sent, by either request:
//
//   * No MAC address. A MAC is a permanent hardware identifier and counts as
//     personal data under GDPR, and it buys nothing a counter needs.
//   * No UUID or install id. GoatCounter deduplicates with its own rotating
//     session hash, so daily-active devices work with no identifier at all.
//   * No location. GoatCounter derives country from the request IP server-side
//     and does not store the IP, so sending coordinates would be a worse
//     version of data that already arrives for free.
//   * No room names, speaker names, network details, or anything about what is
//     playing.
//
// Off is a first-class state: ANALYTICS_ENABLED below is the build default and
// Settings > General carries a switch that persists to NVS. When it is off this
// code makes no network call at all, and a rollback seen while it is off is
// recorded as handled rather than saved up: switching it back on later does
// not send it.
//
// The call is deliberately unremarkable: it goes through sdioPreWait() and
// network_mutex like every other network path in this firmware (see
// sdio-defence), it runs once, it never retries, and every failure is silent.
// It must never be a reason the panel misbehaves.
// ============================================================================

// Build default for the toggle. The user's stored NVS preference wins once set.
#ifndef ANALYTICS_ENABLED
#define ANALYTICS_ENABLED 1
#endif

// Where the ping goes. Host only, no scheme and no path.
#define ANALYTICS_HOST "pizza.goatcounter.com"

// How long after boot to send it. Well clear of BOOT_REPORT_DELAY_MS so it
// cannot land in the CDC burst (#164), and long enough that WiFi, SDIO and the
// first artwork download have all settled.
#define ANALYTICS_BOOT_DELAY_MS 90000

// Retry budget for transient skips (radio busy, DMA under the gate). Sized as a
// window, not a burst: a panel playing music sits below ART_MIN_DMA_PRE_BURST
// for most of a session, so a four-minute window would miss exactly the devices
// worth counting. 5 min x 12 covers the first hour. The DMA-gate retry costs
// nothing — that check runs before anything blocks — and the mutex path uses a
// deliberately short timeout, so widening the window is close to free.
#define ANALYTICS_MAX_TRIES     12
#define ANALYTICS_RETRY_MS      300000UL

// The ping is the least urgent network user on the device. It waits a fraction
// of NETWORK_MUTEX_TIMEOUT_MS and gives up, because this runs on mainAppTask
// and every millisecond it blocks is a millisecond lv_timer_handler() does not
// run and the touchscreen is dead.
#define ANALYTICS_MUTEX_WAIT_MS 500

// Gap between the boot ping and a rollback report on the same boot. The radio
// gates in analyticsTick() would defer an immediate second attempt anyway (the
// HTTPS cooldown the first one just stamped); waiting this long first means the
// follow-up spends none of its retry budget on that.
#define ANALYTICS_FOLLOWUP_MS   30000UL

// Called once per mainAppTask iteration. Cheap no-op until it has fired.
void analyticsTick();

// Called once from setup(), after analytics_enabled has been loaded from NVS.
// Asks the OTA data whether the bootloader rolled an update back and, if that
// image has not been reported yet, queues the /rolledback ping for
// analyticsTick(). No network, and no NVS write unless a new rollback is found.
void analyticsNoteRollback();

// Called by the OTA install once Update.end() has succeeded, before the
// restart. Records in NVS which release the new image is (parsed from the
// asset URL) against the image's ELF SHA-256 prefix, because the image itself
// cannot say: its app descriptor carries the Arduino core's build id, not
// FIRMWARE_VERSION. That record is where the <failed version> above comes
// from. No network; one small NVS write per install.
void analyticsNoteInstall(const char* download_url);

#endif // ANALYTICS_H
