/**
 * Aura settings - Network: the Wi-Fi connection, its address and signal, and
 * the speaker search. Sub-page: Wi-Fi networks, then the password entry.
 * Design: screens/SettingsNet.py. Semantics: the legacy ev_wifi_scan,
 * ev_wifi_connect and ev_discover handlers (ui_handlers.cpp, removed in 2.5.0).
 *
 * The scan and the connect block the LVGL thread exactly as the legacy ones
 * did, repainting with lv_refr_now() (a nested lv_timer_handler() would be a
 * no-op inside an event callback).
 */
#include "aura_settings_int.h"
#include "i18n.h"
#include "ui_common.h"
#include "config.h"
#include <esp_task_wdt.h>
#include <esp_wifi.h>   // esp_wifi_scan_stop() on a scan that never finished
#include <string.h>

#define NET_SIGNAL_MS     5000   // IP / signal refresh while Network is on screen
#define NET_MAX           20     // wifiNetworks[] capacity
#define RSSI_GOOD         (-60)
#define RSSI_FAIR         (-75)

static lv_obj_t*   s_scr = nullptr;
static lv_obj_t*   s_wifi_name = nullptr;
static lv_obj_t*   s_wifi_state = nullptr;
static lv_obj_t*   s_wifi_icon = nullptr;
static lv_obj_t*   s_ip = nullptr;
static lv_obj_t*   s_signal = nullptr;
static lv_obj_t*   s_spk_btn = nullptr;
static lv_obj_t*   s_spk_desc = nullptr;
static lv_timer_t* s_timer = nullptr;

static lv_obj_t*   s_wl_scr = nullptr;         // Wi-Fi networks
static lv_obj_t*   s_wl_card = nullptr;
static lv_obj_t*   s_wl_scan = nullptr;
static lv_obj_t*   s_wl_status = nullptr;
static int32_t     s_rssi[NET_MAX];
static uint8_t     s_auth[NET_MAX];
// The list was opened from the player's "no Wi-Fi" layer (auraOpenWifiSetup),
// not from Change: a join made on this visit goes on to the speaker search.
// Ends with that join, or as soon as the Network page is shown.
static bool        s_first_run = false;

// ── Network page ────────────────────────────────────────────────────────────
static const char* signalLine(int32_t rssi) {
    return rssi > RSSI_GOOD ? tr("Connected \xC2\xB7 good signal")
         : rssi > RSSI_FAIR ? tr("Connected \xC2\xB7 fair signal")
                            : tr("Connected \xC2\xB7 weak signal");
}

static void netRefresh(void) {
    const bool up = WiFi.status() == WL_CONNECTED;
    String ssid = up ? WiFi.SSID() : wifiPrefs.getString(NVS_KEY_SSID, "");
    lv_label_set_text(s_wifi_name, ssid.length() ? ssid.c_str() : "Wi-Fi");
    if (up) {
        const int32_t rssi = WiFi.RSSI();
        lv_label_set_text(s_wifi_state, signalLine(rssi));
        asSetTone(s_wifi_state, AS_TONE_OK);
        auraSetInk(s_wifi_icon, AU_ACCENT);
        lv_label_set_text(s_wifi_icon, AU_IC_WIFI);
        String ip = WiFi.localIP().toString();
        lv_label_set_text(s_ip, ip.c_str());
        lv_label_set_text_fmt(s_signal, "%d dBm", (int)rssi);
    } else {
        lv_label_set_text(s_wifi_state, ssid.length() ? tr("Not connected") : tr("No network set up"));
        asSetTone(s_wifi_state, AS_TONE_BAD);
        auraSetInk(s_wifi_icon, AU_TEXT3);
        lv_label_set_text(s_wifi_icon, AU_IC_WIFI_OFF);
        lv_label_set_text(s_ip, "-");
        lv_label_set_text(s_signal, "-");
    }
}

static void speakersDesc(void) {
    const int n = sonos.getDeviceCount();
    lv_label_set_text_fmt(s_spk_desc, tr("%d found on this network"), n);
    asSetTone(s_spk_desc, AS_TONE_TEXT3);
}

static void netTick(lv_timer_t*) {
    if (lv_screen_active() == s_scr) netRefresh();
}

static void netLoaded(lv_event_t*) {
    s_first_run = false;   // on the Network page the owner is in Settings, not the first run
    netRefresh();
    speakersDesc();
    if (!s_timer) s_timer = lv_timer_create(netTick, NET_SIGNAL_MS, nullptr);
}

static void netUnloaded(lv_event_t*) {
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = nullptr;
    }
}

// Legacy ev_discover(), with the result written to the row's description.
static void speakersSearch(lv_event_t*) {
    if (lv_obj_has_state(s_spk_btn, LV_STATE_DISABLED)) return;
    if (sonosDeferredLoadBusy()) return;   // the deferred cache load writes devices[] too
    Serial.println("[SCAN] Scan button pressed");
    asPillBusy(s_spk_btn, true);
    lv_label_set_text(s_spk_desc, tr("Searching for speakers..."));
    asSetTone(s_spk_desc, AS_TONE_ACCENT);
    auraBusyPill(s_spk_btn);
    lv_refr_now(NULL);

    const int cnt = sonos.discoverDevices();

    auraBusyPill(nullptr);
    asPillBusy(s_spk_btn, false);
    if (cnt == 0) {
        lv_label_set_text(s_spk_desc, tr("No speakers found on this network"));
        asSetTone(s_spk_desc, AS_TONE_BAD);
        return;
    }
    if (cnt < 0) {
        lv_label_set_text(s_spk_desc, tr("Search failed. Check the network"));
        asSetTone(s_spk_desc, AS_TONE_BAD);
        return;
    }
    lv_label_set_text_fmt(s_spk_desc, tr("%d found on this network"), cnt);
    asSetTone(s_spk_desc, AS_TONE_OK);
    // The legacy list let you pick one; now the Rooms drawer does.
    if (!sonos.getCurrentDevice()) auraShowRooms();
}

static void openWifiList(lv_event_t*) { asLoad(s_wl_scr); }

// ── Wi-Fi networks ──────────────────────────────────────────────────────────
static const char* authName(uint8_t a) {
    switch (a) {
        case WIFI_AUTH_OPEN:          return tr("Open");
        case WIFI_AUTH_WEP:           return "WEP";
        case WIFI_AUTH_WPA_PSK:       return "WPA";
        case WIFI_AUTH_WPA2_PSK:      return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK:  return "WPA/WPA2";
        case WIFI_AUTH_WPA3_PSK:      return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
        default:                      return tr("Secured");
    }
}

static void wlStatus(const char* text, AsTone tone) {
    lv_label_set_text(s_wl_status, text);
    asSetTone(s_wl_status, tone);
}

static void wifiRowClick(lv_event_t* e);

static void wlFill(void) {
    lv_obj_clean(s_wl_card);
    lv_obj_set_hidden(s_wl_card, wifiNetworkCount <= 0);
    const bool up = WiFi.status() == WL_CONNECTED;
    String cur = up ? WiFi.SSID() : String("");
    for (int i = 0; i < wifiNetworkCount; i++) {
        const bool here = up && wifiNetworks[i] == cur;
        lv_obj_t* row = auraTap(s_wl_card, -1, -1, AS_CW, 64, AU_FILL_NONE, 0, wifiRowClick, (void*)(intptr_t)i);
        if (i) auraHair(row, AS_PAD, 0, AS_CW - 2 * AS_PAD);
        lv_obj_t* ic = auraIcon(row, &font_aura_24, here ? AU_ACCENT : (s_rssi[i] > RSSI_FAIR ? AU_TEXT2 : AU_TEXT3),
                                AU_IC_WIFI);
        asPos(ic, AS_PAD, 20);
        lv_obj_t* name = auraLabel(row, &font_text_16, here ? AU_ACCENT : AU_TEXT, wifiNetworks[i].c_str(), 280);
        asPos(name, AS_PAD + 40, here ? 12 : 22);
        if (here) {
            lv_obj_t* sub = auraLabel(row, &font_text_14, AU_TEXT3, tr("Connected"), 280);
            asPos(sub, AS_PAD + 40, 34);
        }
        char dbm[16];
        snprintf(dbm, sizeof(dbm), "%d dBm", (int)s_rssi[i]);
        lv_obj_t* d = auraLabel(row, &font_text_14, AU_TEXT3, dbm, 80);
        lv_obj_set_style_text_align(d, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        asPos(d, AS_CW - AS_PAD - 24 - 12 - 16 - 12 - 80, 23);
        if (s_auth[i] != WIFI_AUTH_OPEN) {
            lv_obj_t* lk = auraIcon(row, &font_aura_16, AU_TEXT3, AU_IC_LOCK);
            asPos(lk, AS_CW - AS_PAD - 24 - 12 - 16, 24);
        }
        lv_obj_t* ch = auraIcon(row, &font_aura_24, here ? AU_ACCENT : AU_TEXT3, here ? AU_IC_CHECK : AU_IC_CHEV_R);
        asPos(ch, AS_CW - AS_PAD - 24, 20);
    }
}

// A scan of every channel takes 2-4 s here; the bar is paced on the upper end
// and holds at 95% until the scan says it is done.
#define WL_SCAN_EST_MS     4000
#define WL_SCAN_TIMEOUT_MS 15000

// Starts the scan in the background and waits for it here, flushing the screen
// so the pill's bar moves (the old blocking scan froze it for seconds). Falls
// back to the blocking scan if the background one will not start.
static int wifiScanWithBar(void) {
    int n = WiFi.scanNetworks(true);
    if (n == WIFI_SCAN_FAILED) return WiFi.scanNetworks();
    const uint32_t t0 = millis();
    while ((n = WiFi.scanComplete()) == WIFI_SCAN_RUNNING && millis() - t0 < WL_SCAN_TIMEOUT_MS) {
        vTaskDelay(pdMS_TO_TICKS(30));
        const uint32_t pct = (millis() - t0) * 100UL / WL_SCAN_EST_MS;
        auraPillProgress(s_wl_scan, pct > 95 ? 95 : (int)pct);
        lv_refr_now(NULL);
    }
    if (n == WIFI_SCAN_RUNNING) {   // never finished
        // scanDelete() only clears Arduino's state; the driver's scan would
        // keep running and make the next Scan tap fail. Stop it first (a no-op
        // when nothing is scanning).
        esp_wifi_scan_stop();
        WiFi.scanDelete();
        n = WIFI_SCAN_FAILED;
    }
    return n;
}

// Legacy ev_wifi_scan(): disconnect first, scan, keep the strongest of each
// SSID (mesh networks), at most 20, then free the scan results.
static void wifiScan(lv_event_t*) {
    if (lv_obj_has_state(s_wl_scan, LV_STATE_DISABLED)) return;
    asPillBusy(s_wl_scan, true);
    lv_label_set_text(asPillLabel(s_wl_scan), tr("Scanning"));
    wlStatus(tr("Scanning for networks..."), AS_TONE_ACCENT);
    wifiNetworkCount = 0;
    lv_obj_clean(s_wl_card);
    lv_obj_set_hidden(s_wl_card, true);
    lv_obj_update_layout(s_wl_scan);
    auraPillProgress(s_wl_scan, 0);
    lv_refr_now(NULL);

    WiFi.disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
    const int n = wifiScanWithBar();
    int count = n < NET_MAX ? n : NET_MAX;

    auraPillProgress(s_wl_scan, -1);
    asPillBusy(s_wl_scan, false);
    lv_label_set_text(asPillLabel(s_wl_scan), tr("Scan"));

    if (n == 0) { wlStatus(tr("No networks found"), AS_TONE_BAD); return; }
    if (n < 0) { wlStatus(tr("Scan failed. Try again"), AS_TONE_BAD); return; }

    int uniq[NET_MAX];
    int u = 0;
    for (int i = 0; i < count; i++) {
        String ssid = WiFi.SSID(i);
        const int32_t rssi = WiFi.RSSI(i);
        bool found = false;
        for (int k = 0; k < u; k++) {
            if (WiFi.SSID(uniq[k]) == ssid) {
                if (rssi > WiFi.RSSI(uniq[k])) uniq[k] = i;   // keep the stronger AP
                found = true;
                break;
            }
        }
        if (!found && u < NET_MAX) uniq[u++] = i;
    }
    wifiNetworkCount = u;
    for (int k = 0; k < u; k++) {
        wifiNetworks[k] = WiFi.SSID(uniq[k]);
        s_rssi[k] = WiFi.RSSI(uniq[k]);
        s_auth[k] = (uint8_t)WiFi.encryptionType(uniq[k]);
    }
    WiFi.scanDelete();

    char msg[80];
    snprintf(msg, sizeof(msg), n == 1 ? tr("Found %d network. Tap it to connect.")
                                       : tr("Found %d networks. Tap one to connect."), n);
    wlStatus(msg, AS_TONE_TEXT3);
    wlFill();
}

static void wlBack(lv_event_t*) { asLoad(s_scr); }
static void pwBack(lv_event_t*) { asLoad(s_wl_scr); }

// Legacy ev_wifi_connect(), on the text entry's Connect.
static void wifiConnect(const char* pwd_in, void*) {
    if (selectedSSID.length() == 0) {
        asTextEntryHelper(AU_IC_ALERT, tr("Pick a network first."), AS_TONE_BAD);
        return;
    }
    String pwd = pwd_in ? pwd_in : "";
    lv_obj_t* go = asTextEntryAction();
    asPillBusy(go, true);
    char line[96];
    snprintf(line, sizeof(line), tr("Connecting to %s%s"), selectedSSID.c_str(), "...");
    asTextEntryHelper(AU_IC_REFRESH, line, AS_TONE_TEXT3);
    lv_refr_now(NULL);

    WiFi.disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
    WiFi.begin(selectedSSID.c_str(), pwd.c_str());

    // #85: persisted later by checkWiFiReconnect() if it associates after the loop.
    pending_wifi_ssid = selectedSSID;
    pending_wifi_pass = pwd;
    wifi_creds_need_save = true;

    // Up to 45 s, with one WiFi.begin() retry at 15 s, as the boot reconnect in
    // main.cpp does: mesh routers (Orbi) often miss the first association and
    // answer a second at once. 30 s with no retry showed "Timed out" on an Orbi
    // while the background reconnect joined seconds later (#228).
    int tries = 0;
    bool begin_retried = false;
    while (WiFi.status() != WL_CONNECTED && tries++ < 90) {
        esp_task_wdt_reset();   // up to 45 s on the WDT-subscribed mainAppTask
        vTaskDelay(pdMS_TO_TICKS(500));
        if (!begin_retried && tries >= 30 && WiFi.status() != WL_CONNECTED) {
            begin_retried = true;
            Serial.println("[WIFI] Not connected at 15s - retrying WiFi.begin()");
            WiFi.begin(selectedSSID.c_str(), pwd.c_str());
        }
        snprintf(line, sizeof(line), tr("Connecting to %s%s"), selectedSSID.c_str(),
                 tries % 4 == 0 ? "..." : tries % 4 == 1 ? ".  " : tries % 4 == 2 ? ".. " : " ..");
        asTextEntryHelper(AU_IC_REFRESH, line, AS_TONE_TEXT3);
        lv_refr_now(NULL);
    }
    esp_task_wdt_reset();
    asPillBusy(go, false);

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[WIFI] Saving credentials to NVS: SSID='%s'\n", selectedSSID.c_str());
        wifiPrefs.putString(NVS_KEY_SSID, selectedSSID);
        wifiPrefs.putString(NVS_KEY_PASSWORD, pwd);
        wifi_creds_need_save = false;
        if (wifiPrefs.getString(NVS_KEY_SSID, "") == selectedSSID && wifiPrefs.getString(NVS_KEY_PASSWORD, "") == pwd)
            Serial.println("[WIFI] Credentials successfully saved and verified in NVS");
        else
            Serial.println("[WIFI] WARNING: NVS verification failed! Credentials may not persist.");
        asTextEntryClear();
        wlStatus(tr("Connected."), AS_TONE_OK);
        // First run: straight on to the speaker search, on the player's own
        // NoSpeakers layer. False = not what this panel needs (a speaker is
        // chosen or cached), and the join ends where it always has.
        const bool first_run = s_first_run;
        s_first_run = false;
        if (first_run && auraPlayerFirstRunSearch()) return;
        asLoad(s_scr);
        return;
    }
    const wl_status_t st = WiFi.status();
    const char* reason = tr("Could not connect. Try again.");
    if (st == WL_CONNECT_FAILED) reason = tr("Authentication failed. Check the password and try again.");
    else if (st == WL_NO_SSID_AVAIL) reason = tr("Network not found. Move closer or scan again.");
    else if (st == WL_CONNECTION_LOST) reason = tr("Connection lost. Try again.");
    else if (st == WL_DISCONNECTED || st == WL_IDLE_STATUS) {
        // Not a refusal: the join may still be running, and checkWiFiReconnect()
        // saves the password when it lands (#85). A wrong password can also end
        // here, so the text covers both rather than a flat "Timed out".
        asTextEntryHelper(AU_IC_REFRESH, tr("Still trying in the background. If it does not join in a minute, check the password."),
                          AS_TONE_TEXT3);
        return;
    }
    asTextEntryHelper(AU_IC_ALERT, reason, AS_TONE_BAD);
}

static void wifiRowClick(lv_event_t* e) {
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= wifiNetworkCount) return;
    selectedSSID = wifiNetworks[i];
    char helper[48];
    snprintf(helper, sizeof(helper), "%s \xC2\xB7 %d dBm", authName(s_auth[i]), (int)s_rssi[i]);
    asTextEntryOpen(tr("Wi-Fi password"), selectedSSID.c_str(), tr("Connect"), "", 63, helper, wifiConnect, nullptr,
                    pwBack);
}

static void buildWifiList(void) {
    s_wl_scr = asScreen(AURA_SET_NETWORK, tr("Wi-Fi networks"), true, wlBack);
    s_wl_scan = asPill(s_wl_scr, 672, 17, 112, 48, tr("Scan"), false, AU_IC_REFRESH, &font_text_16, wifiScan, nullptr);
    lv_obj_t* list = asList(s_wl_scr);
    s_wl_card = asCard(list);
    lv_obj_set_hidden(s_wl_card, true);
    s_wl_status = auraLabel(list, &font_text_14, AU_TEXT3, "", 0);
    lv_obj_set_width(s_wl_status, SX(AS_CW - 8));
    lv_label_set_long_mode(s_wl_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_margin_left(s_wl_status, SX(4), LV_PART_MAIN);
    // Scanning is never automatic: like the legacy screen, it drops the
    // connection for a few seconds, so it only happens when asked.
    wlStatus(tr("Tap Scan to look for networks. Wi-Fi drops for a few seconds while it looks."), AS_TONE_TEXT3);
}

// ── build ───────────────────────────────────────────────────────────────────
void asBuildNetwork(void) {
    s_scr = asScreen(AURA_SET_NETWORK, tr("Network"), false, nullptr);
    lv_obj_t* list = asList(s_scr);

    lv_obj_t* card = asCard(list);
    lv_obj_t* head = asRow(card, 80);
    lv_obj_t* disc = auraBox(head, AS_PAD, 16, 48, 48, AU_FILL_RAISED, 999);
    lv_obj_set_size(disc, SMIN(48), SMIN(48));
    s_wifi_icon = auraIcon(disc, &font_aura_24, AU_ACCENT, AU_IC_WIFI);
    lv_obj_center(s_wifi_icon);
    s_wifi_name = auraLabel(head, &font_text_20, AU_TEXT, "", 300);
    asPos(s_wifi_name, AS_PAD + 64, 17);
    s_wifi_state = auraLabel(head, &font_text_14, AU_TEXT3, "", 300);
    asPos(s_wifi_state, AS_PAD + 64, 45);
    asPill(head, AS_CW - AS_PAD - 104, 20, 104, 40, tr("Change"), false, nullptr, &font_text_14, openWifiList, nullptr);
    s_ip = asInfo(card, tr("IP address"), "-");
    s_signal = asInfo(card, tr("Signal"), "-");

    lv_obj_t* spk = asCard(list);
    s_spk_btn = asAction(spk, tr("Speakers"), "", tr("Search again"), false, speakersSearch, &s_spk_desc);

    lv_obj_add_event_cb(s_scr, netLoaded, LV_EVENT_SCREEN_LOADED, nullptr);
    lv_obj_add_event_cb(s_scr, netUnloaded, LV_EVENT_SCREEN_UNLOADED, nullptr);
    asRegisterSection(AURA_SET_NETWORK, s_scr);

    buildWifiList();
}

// The main pill of the player's NoSpeakers layer while Wi-Fi is not connected
// (aura_ui.h): the list itself, without the detour through Network > Change.
void auraOpenWifiSetup(void) {
    asLoad(s_wl_scr);
    s_first_run = true;
    // A scan drops the connection, so it starts by itself only when there is
    // none to drop: not connected, no network saved, and no join still being
    // tried in the background (#85). Everyone else taps Scan, as before.
    if (WiFi.status() == WL_CONNECTED || wifi_creds_need_save) return;
    if (wifiPrefs.getString(NVS_KEY_SSID, "").length() > 0) return;
    Serial.println("[WIFI] First run: no network saved - scanning");
    lv_refr_now(NULL);
    wifiScan(nullptr);
}

#if AURA_DEV_NAV
// `nav do wifiscan` (src/dev/devnav.cpp): open Wi-Fi networks and run a real scan,
// so the bar can be checked on the bench without a finger.
void auraNetDevScan(void) {
    asLoad(s_wl_scr);
    lv_refr_now(NULL);
    wifiScan(nullptr);
}
#endif
