/**
 * The serial command line of a dev-tools build.
 *
 * The firmware people install does not read the serial port at all: nothing
 * typed into it does anything. A dev-tools build reads one line at a time here,
 * on the main task, and hands it to whichever tool owns it:
 *
 *   screenshot | shotline <hex> | shotfree      screenshot.cpp
 *   bat ...                                     battery_sim.cpp
 *   scanout | scanout nvs | scanout erase       scanout_bench.cpp
 *   nav ...                                     devnav.cpp
 *   arttest 0|1|2|3                             art_test.cpp
 *
 * See README.md in this folder.
 */
#include "dev_tools.h"

#if SONOS_DEV_TOOLS
#include "dev_internal.h"
#include "battery.h"         // batterySerialCommand
#include "scanout_diag.h"    // scanoutSerialCommand
#include "aura_devnav.h"     // auraDevNavCommand

static void dispatch(const char* cmd) {
    if (devScreenshotCommand(cmd)) return;
    if (devArtTestCommand(cmd)) return;
    if (batterySerialCommand(cmd)) return;
    if (scanoutSerialCommand(cmd)) return;
#if AURA_DEV_NAV
    if (auraDevNavCommand(cmd)) return;
#endif
    // Anything else is ignored, as it always was: a terminal that sends its
    // own chatter on connect must not get an error line for each byte of it.
}

void devToolsPoll(void) {
    // A frame captured on a previous pass goes out before any new command.
    if (devScreenshotService()) return;

    static char cmd[32];
    static uint8_t n = 0;

    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\n' || c == '\r') {
            cmd[n] = 0;
            if (n) dispatch(cmd);
            n = 0;
        } else if (n < sizeof(cmd) - 1) {
            cmd[n++] = c;
        } else {
            n = 0;   // overlong garbage: resync on the next newline
        }
    }
}

#endif // SONOS_DEV_TOOLS
