/**
 * Battery simulator. Dev-tools builds only.
 *
 * There is no battery on a mains speaker, so this is how the badge, the levels
 * and the low-battery blink get tested at all (issue #165). It stands in for
 * the SELECTED speaker only: batteryViewFor() in src/battery.cpp asks
 * batterySimView() first, and in the normal firmware that is an inline `false`.
 *
 *   bat <0-100> | bat chg | bat stale | bat demo | bat off | bat status
 */
#include "battery.h"

#if SONOS_DEV_TOOLS
#include <Arduino.h>
#include <string.h>
#include <stdlib.h>

namespace {
bool s_sim          = false;
bool s_sim_demo     = false;
int  s_sim_level    = 50;
bool s_sim_charging = false;
bool s_sim_stale    = false;
int  s_sim_phase    = 0;
int  s_sim_hold     = 0;
}  // namespace

bool batterySimView(battery::View* out) {
    if (!s_sim) return false;
    out->present  = true;
    out->level    = s_sim_level;
    out->charging = s_sim_charging;
    out->stale    = s_sim_stale;
    return true;
}

// Demo: 100% down to 0 in 5% steps a second apart - through three bars, two,
// one, the red blink under 20% and the warning glyph at 10% - then charging
// back up, then three seconds asleep, and round again. About 35 s a loop.
void batterySimTick() {
    if (!s_sim || !s_sim_demo) return;
    switch (s_sim_phase) {
        case 0:   // draining
            s_sim_charging = false;
            s_sim_stale = false;
            s_sim_level -= 5;
            if (s_sim_level <= 0) { s_sim_level = 0; s_sim_phase = 1; }
            break;
        case 1:   // charging
            s_sim_charging = true;
            s_sim_level += 10;
            if (s_sim_level >= 100) { s_sim_level = 100; s_sim_phase = 2; s_sim_hold = 3; }
            break;
        default:  // asleep
            s_sim_charging = false;
            s_sim_stale = true;
            if (--s_sim_hold <= 0) { s_sim_stale = false; s_sim_phase = 0; }
            break;
    }
}

// Type into the serial monitor. There is no battery on a mains speaker, so this
// is how the badge, the levels and the low-battery blink get tested at all.
bool batterySerialCommand(const char* cmd) {
    if (strncmp(cmd, "bat", 3) != 0 || (cmd[3] != '\0' && cmd[3] != ' ')) return false;
    const char* arg = cmd + 3;
    while (*arg == ' ') arg++;

    if (*arg == '\0' || strcmp(arg, "help") == 0) {
        Serial.println("[BATT] bat <0-100> | bat chg | bat stale | bat demo | bat off | bat status");
        Serial.println("[BATT]   Simulates a battery on the SELECTED speaker, to test the UI.");
        return true;
    }
    if (strcmp(arg, "off") == 0) {
        s_sim = s_sim_demo = false;
        Serial.println("[BATT] Simulator off");
        return true;
    }
    if (strcmp(arg, "demo") == 0) {
        s_sim = s_sim_demo = true;
        s_sim_level = 100;
        s_sim_phase = 0;
        s_sim_charging = s_sim_stale = false;
        Serial.println("[BATT] Demo: draining, charging, asleep, repeat - 'bat off' to stop");
        return true;
    }
    if (strcmp(arg, "chg") == 0) {
        s_sim = true;
        s_sim_demo = false;
        s_sim_charging = !s_sim_charging;
        Serial.printf("[BATT] Simulated charging %s\n", s_sim_charging ? "on" : "off");
        return true;
    }
    if (strcmp(arg, "stale") == 0) {
        s_sim = true;
        s_sim_demo = false;
        s_sim_stale = !s_sim_stale;
        Serial.printf("[BATT] Simulated asleep %s\n", s_sim_stale ? "on" : "off");
        return true;
    }
    if (strcmp(arg, "status") == 0) {
        batteryDevPrintStatus();
        Serial.printf("[BATT]   simulator %s\n", s_sim ? (s_sim_demo ? "demo" : "on") : "off");
        return true;
    }

    char* end = nullptr;
    const long v = strtol(arg, &end, 10);
    if (end != arg && *end == '\0' && v >= 0 && v <= 100) {
        s_sim = true;
        s_sim_demo = false;
        s_sim_level = (int)v;
        s_sim_stale = false;
        Serial.printf("[BATT] Simulated level %ld%%\n", v);
        return true;
    }
    Serial.printf("[BATT] Unknown: '%s' - try 'bat help'\n", arg);
    return true;
}

#endif // SONOS_DEV_TOOLS
