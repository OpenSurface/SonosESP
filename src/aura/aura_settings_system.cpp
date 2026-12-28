/**
 * Aura settings - System: software update, channel, restart, recent restarts,
 * the install counter and About. Design: screens/SettingsSys.py.
 *
 * This section's screen IS scr_ota. The update toast and the boot-time install
 * both load scr_ota, and the OTA code in ui_handlers.cpp writes into the
 * lbl_ota_* / bar_ota_progress / btn_*_update globals, so all of them are
 * created here with the types that code expects (bar_ota_progress is an lv_bar,
 * the buttons are plain objects it disables and hides).
 *
 * Two presentations share those globals:
 *   - the Software card on the System page. The data layer writes its status
 *     text, with an MDI glyph and a COL_* local colour, into lbl_ota_status;
 *     the card shows a cleaned-up mirror of it in Aura tones (sysSync).
 *   - the install overlay (design UpdateProgress): a full-screen layer on
 *     scr_ota holding the real lbl_ota_status and bar_ota_progress. The bar has
 *     no styles of its own; a DRAW_MAIN_END callback paints the ring, the
 *     percentage and the Download / Install / Restart steps from its value, so
 *     every lv_bar_set_value() the OTA code makes repaints all three without
 *     any hook into that code. Nothing is modified inside the draw callback.
 */
#include "aura_settings_int.h"
#include "i18n.h"
#include "ui_common.h"
#include "config.h"
#include "reboot_log.h"
#include "display_driver.h"
#include "clock_kit.h"   // ckDateShort
#include <string.h>
#include <time.h>

// One-shot: auraOpenUpdate() sets it so the next scr_ota load keeps a fresh
// check result; otaResetIfStale() below consumes it.
bool ota_skip_load_reset = false;

#define SYS_SYNC_MS      500     // mirror refresh while System is on screen
#define SYS_WEEK_S       (7UL * 24UL * 3600UL)

static lv_obj_t*   s_scr = nullptr;          // == scr_ota
static lv_obj_t*   s_idle = nullptr;         // "SonosESP 2.4.1 / Up to date / Check now"
static lv_obj_t*   s_idle_status = nullptr;
static lv_obj_t*   s_avail = nullptr;        // "Version X is available / Install / Later"
static lv_obj_t*   s_avail_title = nullptr;
static lv_obj_t*   s_avail_sub = nullptr;
static lv_obj_t*   s_avail_status = nullptr;
static lv_obj_t*   s_avail_power = nullptr;  // bolt + "Keep it plugged in"
static lv_obj_t*   s_auto_desc = nullptr;    // the line under "Install updates automatically"
static lv_obj_t*   s_restarts_val = nullptr;
static lv_obj_t*   s_ovl = nullptr;          // install overlay
static lv_obj_t*   s_ovl_title = nullptr;
static lv_timer_t* s_sync_timer = nullptr;
static char        s_last_raw[128];          // lbl_ota_status text last mirrored
static char        s_checked_at[16];         // "18:02" when "latest version" last arrived
static char        s_boot_version[24];       // version of a pending boot install, from NVS
static lv_style_t  s_st_warn_fill;
static bool        s_styles = false;

static lv_obj_t*   s_rs_scr = nullptr;       // Recent restarts
static lv_obj_t*   s_rs_card = nullptr;
static lv_obj_t*   s_rs_running = nullptr;
static lv_obj_t*   s_ab_scr = nullptr;       // About
static lv_obj_t*   s_ab_version = nullptr;
static lv_obj_t*   s_ab_running = nullptr;

static void sysStyles(void) {
    if (s_styles) return;
    s_styles = true;
    lv_style_init(&s_st_warn_fill);
    lv_style_set_bg_color(&s_st_warn_fill, lv_color_hex(AURA_HEX_WARN));
    lv_style_set_bg_opa(&s_st_warn_fill, LV_OPA_COVER);
}

static const char* channelName(void) { return ota_channel == 1 ? "Nightly" : "Stable"; }

// The text after the 4-byte MDI glyph the data layer prefixes (U+F0000 plane).
static const char* stripGlyph(const char* s) {
    if (!s) return "";
    if ((uint8_t)s[0] == 0xF3 && s[1] && s[2] && s[3]) {
        s += 4;
        while (*s == ' ') s++;
    }
    return s;
}

static bool startsWith(const char* s, const char* p) { return strncmp(s, p, strlen(p)) == 0; }

// "2.5.0" from ".../releases/download/v2.5.0/firmware.bin"; "" when the tag is
// not a version (nightly tags), so the title falls back to plain words.
static void versionFromUrl(const char* url, char* out, size_t n) {
    out[0] = 0;
    const char* d = url ? strstr(url, "/download/") : nullptr;
    if (!d) return;
    d += strlen("/download/");
    if (*d == 'v' || *d == 'V') d++;
    if (*d < '0' || *d > '9') return;
    size_t i = 0;
    while (d[i] && d[i] != '/' && i + 1 < n) { out[i] = d[i]; i++; }
    out[i] = 0;
}

static void setTextIfChanged(lv_obj_t* l, const char* t) {
    if (l && strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

// ── install overlay ─────────────────────────────────────────────────────────
static void ovlTitle(void) {
    char ver[24];
    if (latest_version.length()) strlcpy(ver, latest_version.c_str(), sizeof(ver));
    else versionFromUrl(download_url.c_str(), ver, sizeof(ver));
    if (!ver[0]) strlcpy(ver, s_boot_version, sizeof(ver));
    char t[64];
    if (ver[0]) snprintf(t, sizeof(t), tr("Installing version %s"), ver);
    else strlcpy(t, tr("Installing the update"), sizeof(t));
    setTextIfChanged(s_ovl_title, t);
}

static void ovlShow(bool on) {
    if (!s_ovl) return;
    if (on) ovlTitle();
    lv_obj_set_hidden(s_ovl, !on);
    if (on) lv_obj_move_foreground(s_ovl);
}

static int32_t textWidth(const char* t, const lv_font_t* f) {
    lv_point_t p;
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

static void drawText(lv_layer_t* layer, const char* t, const lv_font_t* f, uint32_t rgb, int32_t x, int32_t y,
                     int32_t w, lv_text_align_t align) {
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = lv_color_hex(rgb);
    d.text = t;
    d.text_local = 1;
    d.align = align;
    lv_area_t a = { x, y, x + w - 1, y + lv_font_get_line_height(f) - 1 };
    lv_draw_label(layer, &d, &a);
}

typedef enum { STEP_TODO = 0, STEP_NOW, STEP_DONE } StepState;

static int32_t stepWidth(const char* label) {
    return SMIN(28) + SX(10) + textWidth(label, &font_text_16);
}

static void drawStep(lv_layer_t* layer, int32_t x, int32_t cy, const char* label, StepState st) {
    const int32_t m = SMIN(28);
    lv_area_t a = { x, cy - m / 2, x + m - 1, cy - m / 2 + m - 1 };
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.radius = LV_RADIUS_CIRCLE;
    uint32_t ink = aura_pal.text3;
    if (st == STEP_DONE) {
        r.bg_color = lv_color_hex(aura_pal.raised);
        r.bg_opa = LV_OPA_COVER;
        lv_draw_rect(layer, &r, &a);
        const int32_t lh = lv_font_get_line_height(&font_aura_16);
        drawText(layer, AU_IC_CHECK, &font_aura_16, AURA_HEX_OK, a.x1, cy - lh / 2, m, LV_TEXT_ALIGN_CENTER);
        ink = aura_pal.text2;
    } else if (st == STEP_NOW) {
        r.bg_color = lv_color_hex(aura_pal.accent);
        r.bg_opa = LV_OPA_COVER;
        lv_draw_rect(layer, &r, &a);
        const int32_t d = SMIN(10);
        lv_area_t dot = { x + (m - d) / 2, cy - d / 2, x + (m - d) / 2 + d - 1, cy - d / 2 + d - 1 };
        r.bg_color = lv_color_hex(aura_pal.on_accent);
        lv_draw_rect(layer, &r, &dot);
        ink = aura_pal.text;
    } else {
        r.bg_opa = LV_OPA_TRANSP;
        r.border_width = 2;
        r.border_color = lv_color_hex(aura_pal.line);
        r.border_opa = LV_OPA_COVER;
        lv_draw_rect(layer, &r, &a);
    }
    const int32_t lh = lv_font_get_line_height(&font_text_16);
    drawText(layer, label, &font_text_16, ink, x + m + SX(10), cy - lh / 2, textWidth(label, &font_text_16) + 2,
             LV_TEXT_ALIGN_LEFT);
}

// Paints the bar: ring + percentage + steps (design UpdateProgress). Reads only.
static void ovlDraw(lv_event_t* e) {
    lv_obj_t* bar = (lv_obj_t*)lv_event_get_current_target(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    const int32_t v = lv_bar_get_value(bar);
    const int32_t cx = SX(400), cy = SY(156);

    lv_draw_arc_dsc_t a;
    lv_draw_arc_dsc_init(&a);
    a.center.x = cx;
    a.center.y = cy;
    a.radius = SMIN(84);
    a.width = SMIN(10);
    a.color = lv_color_hex(aura_pal.raised);
    a.start_angle = 0;
    a.end_angle = 360;
    lv_draw_arc(layer, &a);
    if (v > 0) {
        a.color = lv_color_hex(aura_pal.accent);
        if (v >= 100) {
            a.start_angle = 0;
            a.end_angle = 360;
        } else {
            a.rounded = 1;
            a.start_angle = 270;
            int32_t end = 270 + (v * 360) / 100;
            a.end_angle = end >= 360 ? end - 360 : end;
        }
        lv_draw_arc(layer, &a);
    }

    char pct[8];
    snprintf(pct, sizeof(pct), "%d%%", (int)v);
    const int32_t lh = lv_font_get_line_height(&font_text_48);
    drawText(layer, pct, &font_text_48, aura_pal.text, cx - SX(100), cy - lh / 2, SX(200), LV_TEXT_ALIGN_CENTER);

    // Install begins when the OTA code writes "Installing & verifying..." and
    // restarts the bar from 0; until then everything is the download.
    const char* status = lbl_ota_status ? lv_label_get_text(lbl_ota_status) : "";
    // "Update installed, restarting" is the last thing it writes before the reset.
    const bool restarting = strstr(status, "Update installed") != nullptr;
    const bool installing = restarting || strstr(status, "Installing") != nullptr;
    const char* names[3] = { tr("Download"), tr("Install"), tr("Restart") };
    const StepState st[3] = { installing ? STEP_DONE : STEP_NOW,
                              restarting ? STEP_DONE : (installing ? STEP_NOW : STEP_TODO),
                              restarting ? STEP_NOW : STEP_TODO };
    const int32_t link = SX(40), gap = SX(16);
    int32_t total = 2 * (link + 2 * gap);
    for (int i = 0; i < 3; i++) total += stepWidth(names[i]);
    int32_t x = cx - total / 2;
    const int32_t sy = SY(402);
    for (int i = 0; i < 3; i++) {
        drawStep(layer, x, sy, names[i], st[i]);
        x += stepWidth(names[i]);
        if (i < 2) {
            lv_draw_rect_dsc_t r;
            lv_draw_rect_dsc_init(&r);
            r.bg_color = lv_color_hex(aura_pal.line);
            r.bg_opa = LV_OPA_COVER;
            lv_area_t ln = { x + gap, sy - 1, x + gap + link - 1, sy };
            lv_draw_rect(layer, &r, &ln);
            x += link + 2 * gap;
        }
    }
}

static void buildOverlay(lv_obj_t* scr) {
    s_ovl = auraBox(scr, 0, 0, 800, 480, AU_FILL_BG, 0);
    lv_obj_set_clickable(s_ovl, true);   // nothing under it is reachable mid-install

    // The ring, percentage and steps region. lv_bar so the OTA code's
    // lv_bar_set_value() works unchanged; styles removed, ovlDraw paints it.
    bar_ota_progress = lv_bar_create(s_ovl);
    lv_obj_remove_style_all(bar_ota_progress);
    asPos(bar_ota_progress, 80, 60);   // wide enough for the three steps in every language
    lv_obj_set_size(bar_ota_progress, SX(640), SY(370));
    lv_bar_set_range(bar_ota_progress, 0, 100);
    lv_bar_set_value(bar_ota_progress, 0, LV_ANIM_OFF);
    lv_obj_add_event_cb(bar_ota_progress, ovlDraw, LV_EVENT_DRAW_MAIN_END, nullptr);
    lv_obj_set_hidden(bar_ota_progress, true);

    s_ovl_title = auraLabel(s_ovl, &font_text_24, AU_TEXT, tr("Installing the update"), 760);
    lv_obj_set_style_text_align(s_ovl_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    asPos(s_ovl_title, 20, 276);
    lv_obj_t* sub = auraLabel(s_ovl, &font_text_16, AU_TEXT2,
                              tr("Keep the panel powered. It restarts by itself when it is done."), 760);
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    asPos(sub, 20, 316);

    // The live line the OTA code writes. font_aura_16 chains to the MDI glyphs
    // it prefixes, then to the text face. Its COL_* local colours are accepted
    // here: no Aura timer runs during an install to restyle it.
    lbl_ota_status = auraLabel(s_ovl, &font_aura_16, AU_TEXT3, "", 760);
    lv_obj_set_style_text_align(lbl_ota_status, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    asPos(lbl_ota_status, 20, 440);

    // Written by the OTA code, shown nowhere: the ring carries the percentage
    // and the Software card the version.
    lbl_ota_progress = auraLabel(s_ovl, &font_text_14, AU_TEXT3, "", 0);
    lv_obj_set_hidden(lbl_ota_progress, true);
    lbl_latest_version = auraLabel(s_ovl, &font_text_14, AU_TEXT3, "--", 0);
    lv_obj_set_hidden(lbl_latest_version, true);

    lv_obj_set_hidden(s_ovl, true);
}

// ── the Software card mirror ────────────────────────────────────────────────
static AsTone statusTone(void) {
    if (!lbl_ota_status) return AS_TONE_TEXT3;
    const lv_color_t c = lv_obj_get_style_text_color(lbl_ota_status, LV_PART_MAIN);
    if (lv_color_eq(c, COL_ERROR)) return AS_TONE_BAD;
    if (lv_color_eq(c, COL_WARN)) return AS_TONE_WARN;
    return AS_TONE_TEXT3;
}

// The line under "Install updates automatically". With the switch on and no
// time zone known, the panel cannot tell the night window and never installs
// by itself: say so here, where the switch is, instead of staying silent.
#define SYS_AUTO_DESC    tr("Overnight, when nothing is playing. Stable only.")
#define SYS_AUTO_NEED_TZ tr("Needs a time zone: Settings > Clock > Time zone")
static void sysAutoHint(void) {
    if (!s_auto_desc) return;
    const bool need = ota_auto_install && otaAutoNeedsTimeZone();
    const char* want = need ? SYS_AUTO_NEED_TZ : SYS_AUTO_DESC;
    if (strcmp(lv_label_get_text(s_auto_desc), want) == 0) return;
    lv_label_set_text(s_auto_desc, want);
    asSetTone(s_auto_desc, need ? AS_TONE_WARN : AS_TONE_TEXT3);
}

static void sysSync(void) {
    sysAutoHint();
    if (!s_idle || !lbl_ota_status) return;
    const bool avail = btn_install_update && !lv_obj_has_flag(btn_install_update, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_hidden(s_idle, avail);
    lv_obj_set_hidden(s_avail, !avail);

    const char* raw = lv_label_get_text(lbl_ota_status);
    const bool changed = strcmp(raw, s_last_raw) != 0;
    if (changed) strlcpy(s_last_raw, raw, sizeof(s_last_raw));
    const char* t = stripGlyph(raw);

    char line[128];
    if (startsWith(t, "You're on the latest")) {
        if (changed) {
            struct tm now;
            s_checked_at[0] = 0;
            if (auraNow(&now)) {
                char ampm[4];
                char hhmm[8];
                auraTimeText(&now, hhmm, sizeof(hhmm), ampm, sizeof(ampm));
                snprintf(s_checked_at, sizeof(s_checked_at), "%s%s%s", hhmm, ampm[0] ? " " : "", ampm);
            }
        }
        if (s_checked_at[0]) snprintf(line, sizeof(line), tr("Up to date \xC2\xB7 checked today at %s"), s_checked_at);
        else strlcpy(line, tr("Up to date"), sizeof(line));
    } else if (startsWith(t, "Update available: v")) {
        snprintf(line, sizeof(line), tr("Version %s is available"), t + strlen("Update available: v"));
    } else {
        strlcpy(line, tr(t), sizeof(line));
    }
    const AsTone tone = statusTone();

    if (avail) {
        char title[64];
        snprintf(title, sizeof(title), tr("Version %s is available"),
                 latest_version.length() ? latest_version.c_str() : "?");
        setTextIfChanged(s_avail_title, title);
        char sub[64];
        snprintf(sub, sizeof(sub), tr("You have %s \xC2\xB7 %s channel"), FIRMWARE_VERSION, channelName());
        setTextIfChanged(s_avail_sub, sub);
        // The availability itself is the title; only a refusal needs a line.
        const bool quiet = startsWith(t, "Update available") || tone == AS_TONE_TEXT3;
        setTextIfChanged(s_avail_status, quiet ? "" : line);
        asSetTone(s_avail_status, tone);
        lv_obj_set_hidden(s_avail_status, quiet);
        lv_obj_set_hidden(s_avail_power, !quiet);
        asPillBusy(btn_install_update, lv_obj_has_state(btn_install_update, LV_STATE_DISABLED));
    } else {
        setTextIfChanged(s_idle_status, line);
        asSetTone(s_idle_status, tone);
    }
    if (btn_check_update) asPillBusy(btn_check_update, lv_obj_has_state(btn_check_update, LV_STATE_DISABLED));
}

static void syncTick(lv_timer_t*) {
    if (lv_screen_active() == s_scr) sysSync();
}

// ── handlers ────────────────────────────────────────────────────────────────
static void sysCheck(lv_event_t* e) {
    if (lv_obj_has_state(btn_check_update, LV_STATE_DISABLED)) return;
    // checkForUpdates() blocks for seconds; say so on the card before it does.
    setTextIfChanged(s_idle_status, tr("Checking for updates..."));
    asSetTone(s_idle_status, AS_TONE_TEXT3);
    asPillBusy(btn_check_update, true);
    auraBusyPill(btn_check_update);
    lv_refr_now(NULL);
    ev_check_update(e);
    auraBusyPill(nullptr);
    sysSync();
}

static void sysInstall(lv_event_t* e) {
    if (lv_obj_has_state(btn_install_update, LV_STATE_DISABLED)) return;
    // ev_install_update() saves the URL and restarts into the boot install;
    // show the install page for the moment it takes. It returns only when it
    // refused (no URL, or this build is still on its trial run).
    ovlShow(true);
    ev_install_update(e);
    ovlShow(false);
    sysSync();
}

static void sysLater(lv_event_t*) {
    // The legacy screen had no Later: the result stays (download_url is kept),
    // the card just goes back to its quiet layout until the next check.
    if (btn_install_update) lv_obj_set_hidden(btn_install_update, true);
    sysSync();
}

static void sysChannel(lv_event_t* e) {
    ota_channel = auraSegGet((lv_obj_t*)lv_event_get_current_target(e));
    wifiPrefs.putInt(NVS_KEY_OTA_CHANNEL, ota_channel);
    Serial.printf("[OTA] Channel changed to: %s\n", channelName());
}

static void sysAutoInstall(lv_event_t* e) {
    ota_auto_install = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_OTA_AUTO, ota_auto_install);
    Serial.printf("[OTA] Install updates automatically: %s\n", ota_auto_install ? "on" : "off");
    sysAutoHint();
}

static void restartNow(lv_event_t* e) {
    lv_obj_t* pill = (lv_obj_t*)lv_event_get_current_target(e);
    lv_label_set_text(asPillLabel(pill), tr("Restarting..."));
    asPillBusy(pill, true);
    lv_refr_now(NULL);
    // Exactly the legacy General > Restart sequence.
    rebootNoteCause(reboot_log::CAUSE_USER);
    otaConfirmBeforeUserRestart();   // or a restart soon after an update undoes it
    sonos.suspendTasks();
    display_prepare_for_restart();
    ESP.restart();
}

// "Sprog / Language": the English word stays, so the row can be found again by
// someone who does not read the language the panel is in.
static const char* languageLabel(void) {
    if (i18nLang() == 0) return tr("Language");
    static char s[40];
    snprintf(s, sizeof(s), "%s / Language", tr("Language"));
    return s;
}

static void sysRestart(lv_event_t*) {
    asConfirmDialog(tr("Restart the panel?"), tr("Wi-Fi and speaker settings are kept. Your speakers keep playing."),
                    tr("Restart"), restartNow);
}

// ── language ────────────────────────────────────────────────────────────────
// Nearly every screen is built once at boot, so a new language takes a restart.
static int s_lang_pick = 0;

static void langRestart(lv_event_t* e) {
    wifiPrefs.putString(NVS_KEY_UI_LANG, i18nCode(s_lang_pick));
    Serial.printf("[UI] Language: %s\n", i18nCode(s_lang_pick));
    restartNow(e);
}

static void langText(int i, char* buf, size_t n) { strlcpy(buf, i18nName(i), n); }

static void langPicked(int i, void*) {
    if (i == i18nLang()) return;
    s_lang_pick = i;
    char body[160];
    snprintf(body, sizeof(body), tr("The panel restarts in %s. Your speakers keep playing."), i18nName(i));
    asConfirmDialog(tr("Change the language?"), body, tr("Restart"), langRestart);
}

static void openLanguage(lv_event_t*) {
    asOptionDialog(languageLabel(), nullptr, i18nCount(), i18nLang(), langText, langPicked, nullptr);
}

static void sysAnalytics(lv_event_t* e) {
    analytics_enabled = lv_obj_has_state((lv_obj_t*)lv_event_get_current_target(e), LV_STATE_CHECKED);
    wifiPrefs.putBool(NVS_KEY_ANALYTICS, analytics_enabled);
}

static void openRestarts(lv_event_t*) { asLoad(s_rs_scr); }
static void openAbout(lv_event_t*) { asLoad(s_ab_scr); }
static void backToSystem(lv_event_t*) { asLoad(s_scr); }

// ── restart history ─────────────────────────────────────────────────────────
static void runningFor(char* out, size_t n) {
    char up[16];
    reboot_log::formatUptime(up, sizeof(up), (uint32_t)(millis() / 1000UL));
    snprintf(out, n, tr("Running for %s"), up);
}

static int restartsThisWeek(bool* time_known) {
    const reboot_log::Log& log = rebootLogHistory();
    const time_t now = time(nullptr);
    *time_known = (uint32_t)now >= reboot_log::EPOCH_VALID_MIN;
    int n = 0;
    for (int i = 0; i < log.count; i++) {
        const reboot_log::Entry* en = reboot_log::at(log, i);
        if (!en) break;
        if (!*time_known) { n++; continue; }
        if (en->epoch != reboot_log::EPOCH_UNKNOWN && (uint32_t)now - en->epoch < SYS_WEEK_S) n++;
    }
    return n;
}

static void restartsValue(void) {
    bool known = false;
    const int n = restartsThisWeek(&known);
    char v[32];
    if (rebootLogHistory().count == 0) strlcpy(v, tr("None yet"), sizeof(v));
    else if (known) snprintf(v, sizeof(v), tr("%d this week"), n);
    else snprintf(v, sizeof(v), tr("%d recorded"), n);
    setTextIfChanged(s_restarts_val, v);
}

static void whenText(uint32_t epoch, char* out, size_t n) {
    if (epoch == reboot_log::EPOCH_UNKNOWN) { strlcpy(out, tr("Time unknown"), n); return; }
    time_t t = (time_t)epoch;
    struct tm tm;
    localtime_r(&t, &tm);
    char hhmm[8], ampm[4];
    auraTimeText(&tm, hhmm, sizeof(hhmm), ampm, sizeof(ampm));
    char clock[16];
    snprintf(clock, sizeof(clock), "%s%s%s", hhmm, ampm[0] ? " " : "", ampm);
    struct tm today;
    if (auraNow(&today) && today.tm_year == tm.tm_year && today.tm_yday == tm.tm_yday) {
        snprintf(out, n, tr("Today %s"), clock);
        return;
    }
    char day[32];
    ckDateShort(&tm, day, sizeof(day));
    snprintf(out, n, "%s %s", day, clock);
}

static void fillRestarts(lv_event_t*) {
    char run[32];
    runningFor(run, sizeof(run));
    setTextIfChanged(s_rs_running, run);
    lv_obj_clean(s_rs_card);
    const reboot_log::Log& log = rebootLogHistory();
    if (log.count == 0) {
        lv_obj_t* row = asRow(s_rs_card, 64);
        asRowText(row, 64, tr("Nothing recorded yet."), nullptr, 0, nullptr);
        return;
    }
    for (int i = 0; i < log.count; i++) {
        const reboot_log::Entry* en = reboot_log::at(log, i);
        if (!en) break;
        const bool flag = reboot_log::unexpected(*en);
        lv_obj_t* row = asRow(s_rs_card, 60);
        lv_obj_t* dot = auraBox(row, AS_PAD + 2, 25, 10, 10, flag ? AU_FILL_NONE : AU_FILL_LINE, 999);
        lv_obj_set_size(dot, SMIN(10), SMIN(10));
        if (flag) lv_obj_add_style(dot, &s_st_warn_fill, LV_PART_MAIN);
        lv_obj_t* t = auraLabel(row, &font_text_16, AU_TEXT, tr(reboot_log::label(*en)), flag ? 320 : 480);
        asPos(t, AS_PAD + 28, 10);
        if (flag) asSetTone(t, AS_TONE_WARN);
        char when[48], up[16], sub[80];
        whenText(en->epoch, when, sizeof(when));
        if (en->uptime_s != reboot_log::UPTIME_UNKNOWN) {
            reboot_log::formatUptime(up, sizeof(up), en->uptime_s);
            snprintf(sub, sizeof(sub), tr("%s \xC2\xB7 up %s"), when, up);
        } else {
            strlcpy(sub, when, sizeof(sub));
        }
        lv_obj_t* s = auraLabel(row, &font_text_14, AU_TEXT3, sub, flag ? 320 : 480);
        asPos(s, AS_PAD + 28, 32);
        if (flag) {
            lv_obj_t* w = auraLabel(row, &font_text_14, AU_TEXT, tr("Worth reporting"), 160);
            lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
            asSetTone(w, AS_TONE_WARN);
            asPos(w, AS_CW - AS_PAD - 160, 21);
        }
    }
}

static void buildRestarts(void) {
    s_rs_scr = asScreen(AURA_SET_SYSTEM, tr("Recent restarts"), true, backToSystem);
    s_rs_running = auraLabel(s_rs_scr, &font_text_14, AU_TEXT3, "", 200);
    lv_obj_set_style_text_align(s_rs_running, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    asPos(s_rs_running, 584, 30);
    lv_obj_t* list = asList(s_rs_scr);
    lv_obj_t* note = auraLabel(list, &font_text_14, AU_TEXT3, tr("Newest first. The amber ones are worth reporting."),
                               AS_CW - 4);
    lv_obj_set_style_margin_left(note, SX(4), LV_PART_MAIN);
    s_rs_card = asCard(list);
    // Filled on every visit, not at build: the history grows while it runs.
    lv_obj_add_event_cb(s_rs_scr, fillRestarts, LV_EVENT_SCREEN_LOAD_START, nullptr);
}

// ── About ───────────────────────────────────────────────────────────────────
static void fillAbout(lv_event_t*) {
    char v[48];
    snprintf(v, sizeof(v), "%s \xC2\xB7 %s", FIRMWARE_VERSION, channelName());
    setTextIfChanged(s_ab_version, v);
    char up[16];
    reboot_log::formatUptime(up, sizeof(up), (uint32_t)(millis() / 1000UL));
    setTextIfChanged(s_ab_running, up);
}

static void buildAbout(void) {
    s_ab_scr = asScreen(AURA_SET_SYSTEM, tr("About"), true, backToSystem);
    lv_obj_t* list = asList(s_ab_scr);
    lv_obj_t* card = asCard(list);
    s_ab_version = asInfo(card, tr("Version"), "");
    char panel[40];
    snprintf(panel, sizeof(panel), "%d inch \xC2\xB7 %d x %d", (int)SCREEN_SIZE, (int)DISPLAY_WIDTH,
             (int)DISPLAY_HEIGHT);
    asInfo(card, tr("Panel"), panel);
    asInfo(card, tr("Processor"), "ESP32-P4");
    asInfo(card, tr("Wi-Fi radio"), "ESP32-C6");
    char mem[48];
    snprintf(mem, sizeof(mem), "%u MB flash \xC2\xB7 %u MB PSRAM", (unsigned)(ESP.getFlashChipSize() >> 20),
             (unsigned)(ESP.getPsramSize() >> 20));
    asInfo(card, tr("Memory"), mem);
    s_ab_running = asInfo(card, tr("Running for"), "");

    // The GPL's "Appropriate Legal Notices" (section 0), and the place the
    // attribution in NOTICE (section 7(b)) asks a fork to keep.
    lv_obj_t* lic = asCard(list);
    asInfo(lic, tr("Made by"), "SonosESP by OpenSurface");
    asInfo(lic, tr("License"), tr("GPL-3.0, no warranty"));
    asInfo(lic, tr("Source"), "github.com/OpenSurface/SonosESP");
    lv_obj_add_event_cb(s_ab_scr, fillAbout, LV_EVENT_SCREEN_LOAD_START, nullptr);
}

// ── scr_ota load / unload ───────────────────────────────────────────────────
// The legacy reset, verbatim in effect (ui_ota_screen.cpp, deleted in 2.5.0):
// a stale result is never shown as current, except once after the toast
// (ota_skip_load_reset).
static void otaResetIfStale(void) {
    if (ota_in_progress) return;
    if (ota_skip_load_reset) { ota_skip_load_reset = false; return; }
    latest_version = "";
    download_url = "";
    download_sha256 = "";
    if (lbl_latest_version) lv_label_set_text(lbl_latest_version, "--");
    if (lbl_ota_progress) lv_label_set_text(lbl_ota_progress, "");
    if (bar_ota_progress) lv_obj_set_hidden(bar_ota_progress, true);
    if (btn_install_update) lv_obj_set_hidden(btn_install_update, true);
    if (lbl_ota_status) {
        lv_label_set_text(lbl_ota_status, "Tap Check now to look for a new version");
        asSetTone(lbl_ota_status, AS_TONE_TEXT3);
    }
}

static void otaLoaded(lv_event_t*) {
    otaResetIfStale();
    // Before sonos.begin() the only thing that loads scr_ota is the boot-time
    // install (triggerPendingOTA): show the install page, and run no timers.
    if (!sonos.getDeviceMutex()) {
        ovlShow(true);
        return;
    }
    ovlShow(false);
    restartsValue();
    sysSync();
    if (!s_sync_timer) s_sync_timer = lv_timer_create(syncTick, SYS_SYNC_MS, nullptr);
}

static void otaUnloaded(lv_event_t*) {
    if (s_sync_timer) {
        lv_timer_delete(s_sync_timer);
        s_sync_timer = nullptr;
    }
}

// ── build ───────────────────────────────────────────────────────────────────
static void buildSoftwareCard(lv_obj_t* list) {
    lv_obj_t* card = asCard(list);

    // Quiet layout (design SettingsSystem).
    s_idle = asRow(card, 80);
    char ver[40];
    snprintf(ver, sizeof(ver), "SonosESP %s", FIRMWARE_VERSION);
    lbl_current_version = auraLabel(s_idle, &font_text_20, AU_TEXT, ver, 300);
    asPos(lbl_current_version, AS_PAD, 17);
    s_idle_status = auraLabel(s_idle, &font_text_14, AU_TEXT3, "", 340);
    asPos(s_idle_status, AS_PAD, 45);
    btn_check_update = asPill(s_idle, AS_CW - AS_PAD - 124, 20, 124, 40, tr("Check now"), false, nullptr,
                              &font_text_14, sysCheck, nullptr);

    // Update-available layout (design UpdateAvailable, without the release
    // notes: the release API response is not kept, so there is nothing to list).
    s_avail = auraBox(card, -1, -1, AS_CW, 200, AU_FILL_NONE, 0);
    lv_obj_t* badge = auraBox(s_avail, AS_PAD, 20, 52, 22, AU_FILL_ACCENT, 11);
    lv_obj_t* nw = auraLabel(badge, &font_text_12, AU_ON_ACCENT, tr("NEW"), 0);
    lv_obj_set_style_text_letter_space(nw, 1, LV_PART_MAIN);
    lv_obj_center(nw);
    s_avail_title = auraLabel(s_avail, &font_text_20, AU_TEXT, "", 500);
    asPos(s_avail_title, AS_PAD, 52);
    s_avail_sub = auraLabel(s_avail, &font_text_14, AU_TEXT3, "", 500);
    asPos(s_avail_sub, AS_PAD, 82);
    btn_install_update = asPill(s_avail, AS_PAD, 120, 200, 48, tr("Install update"), true, nullptr, &font_text_16,
                                sysInstall, nullptr);
    asPill(s_avail, AS_PAD + 212, 120, 100, 48, tr("Later"), false, nullptr, &font_text_16, sysLater, nullptr);
    s_avail_power = auraBox(s_avail, AS_PAD + 332, 132, 190, 24, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(s_avail_power, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_avail_power, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_avail_power, SX(6), LV_PART_MAIN);
    auraIcon(s_avail_power, &font_aura_24, AU_TEXT3, AU_IC_BOLT);
    auraLabel(s_avail_power, &font_text_14, AU_TEXT3, tr("Keep it plugged in"), 0);
    s_avail_status = auraLabel(s_avail, &font_text_14, AU_TEXT3, "", AS_CW - 2 * AS_PAD);
    asPos(s_avail_status, AS_PAD, 176);
    lv_obj_set_hidden(btn_install_update, true);
    lv_obj_set_hidden(s_avail, true);

    asPick(card, tr("Channel"), tr("Nightly carries the latest test builds"), "Stable\nNightly", ota_channel, 200,
           sysChannel);
    // Off by default. What it waits for is in otaAutoInstallTick() (ui_handlers.cpp).
    asToggle(card, tr("Install updates automatically"), SYS_AUTO_DESC, ota_auto_install, sysAutoInstall,
             &s_auto_desc);
    sysAutoHint();
}

static void buildPanelCard(lv_obj_t* list) {
    lv_obj_t* card = asCard(list);
    asChoice(card, languageLabel(), tr("The panel restarts to change it"), i18nName(i18nLang()), openLanguage,
             nullptr, nullptr, nullptr);
    asAction(card, tr("Restart"), tr("Wi-Fi and speaker settings are kept"), tr("Restart"), false, sysRestart, nullptr);
    s_restarts_val = asChoice(card, tr("Recent restarts"), nullptr, "", openRestarts, nullptr, nullptr, nullptr);
    asToggle(card, tr("Count this panel"), tr("Sends version and screen size at startup. No ID."), analytics_enabled,
             sysAnalytics, nullptr);
    char about[40];
    snprintf(about, sizeof(about), "ESP32-P4 \xC2\xB7 %d inch", (int)SCREEN_SIZE);
    asChoice(card, tr("About"), nullptr, about, openAbout, nullptr, nullptr, nullptr);
}

void asBuildSystem(void) {
    sysStyles();
    // The legacy OTA screen loaded this at build; the boot install and the
    // background check both read it, so it must be set before either runs.
    ota_channel = wifiPrefs.getInt(NVS_KEY_OTA_CHANNEL, 0);
    if (ota_channel < 0 || ota_channel > 1) ota_channel = 0;
    ota_auto_install = wifiPrefs.getBool(NVS_KEY_OTA_AUTO, false);   // absent = off
    // triggerPendingOTA() removes the saved URL before it loads scr_ota, so the
    // version for the install title is read now, while it is still there.
    s_boot_version[0] = 0;
    if (wifiPrefs.getBool(NVS_KEY_OTA_PENDING, false)) {
        String url = wifiPrefs.getString(NVS_KEY_OTA_URL, "");
        versionFromUrl(url.c_str(), s_boot_version, sizeof(s_boot_version));
    }

    s_scr = asScreen(AURA_SET_SYSTEM, tr("System"), false, nullptr);
    scr_ota = s_scr;
    lv_obj_t* list = asList(s_scr);
    buildSoftwareCard(list);
    buildPanelCard(list);
    buildOverlay(s_scr);

    lv_obj_add_event_cb(s_scr, otaLoaded, LV_EVENT_SCREEN_LOADED, nullptr);
    lv_obj_add_event_cb(s_scr, otaUnloaded, LV_EVENT_SCREEN_UNLOADED, nullptr);
    asRegisterSection(AURA_SET_SYSTEM, s_scr);

    // The status starts as the reset would leave it, so the first visit reads right.
    lv_label_set_text(lbl_ota_status, "Tap Check now to look for a new version");

    buildRestarts();
    buildAbout();
}

void auraOpenUpdate(void) {
    // Same one-shot as the toast: only when the load will really happen, or
    // nothing consumes the flag and it suppresses a later, wanted reset.
    if (scr_ota && lv_screen_active() != scr_ota) {
        ota_skip_load_reset = true;
        asLoad(scr_ota);
    }
}

#if AURA_DEV_NAV
// `nav do check` (src/dev/devnav.cpp): the Check now button, pressed from serial.
void auraSysDevCheck(void) {
    if (lv_screen_active() != s_scr) asLoad(s_scr);
    lv_refr_now(NULL);
    sysCheck(nullptr);
}

// `nav about` (src/dev/devnav.cpp): System > About, for a capture.
void auraSysDevAbout(void) {
    asLoad(s_ab_scr);
}
#endif
