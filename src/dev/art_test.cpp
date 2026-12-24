/**
 * Cover test addresses - dev-tools builds only.
 *
 * Some covers can only be checked with an account the bench does not have.
 * This swaps the cover the speaker reports for a fixed test address, so the
 * whole real path runs on a panel: address rules, download, redirect, decode,
 * display.
 *
 *   arttest 1    a Telmore Musik track, as the art task receives it (#219)
 *   arttest 2    the same track, exactly as the speaker writes it
 *   arttest 3    a server that redirects to https (must end in the placeholder)
 *   arttest 0    off: the speaker's own cover is used again from the next track
 *
 * While a test address is set, every cover request is replaced by it. Music
 * should be playing so the player is on screen.
 */
#include "dev_tools.h"

#if SONOS_DEV_TOOLS
#include "dev_internal.h"
#include "ui_common.h"      // requestAlbumArt

static const char* const kTests[] = {
    nullptr,
    // 1: one layer undone by SonosController::decodeHTML(), as the UI passes it on
    "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%253atrack%2540%257ecatalog%252f1387"
    "%252ftracks%252f76657302.mp4?sid=175&flags=8224&sn=3",
    // 2: as GetPositionInfo reports it
    "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http%3acatalog%253atrack%2540%257ecatalog%252f1387"
    "%252ftracks%252f168649451.mp4%3fsid%3d175%26flags%3d8224%26sn%3d3",
    // 3: answers 301 to https://, which the art task must not follow
    "http://github.com/favicon.ico",
};

static const char* s_test = nullptr;

const char* devArtTestURL(void) { return s_test; }

bool devArtTestCommand(const char* cmd) {
    if (strncmp(cmd, "arttest", 7) != 0) return false;
    const char* arg = cmd + 7;
    while (*arg == ' ') arg++;
    const int n = (*arg >= '0' && *arg <= '9') ? (*arg - '0') : -1;
    if (n < 0 || n >= (int)(sizeof(kTests) / sizeof(kTests[0]))) {
        Serial.println("[ARTTEST] arttest 0|1|2|3");
        return true;
    }
    s_test = kTests[n];
    if (s_test) {
        Serial.printf("[ARTTEST] %d: every cover request is now %s\n", n, s_test);
        requestAlbumArt(String(s_test));
    } else {
        Serial.println("[ARTTEST] off: the speaker's cover is used again from the next track");
    }
    return true;
}

#endif // SONOS_DEV_TOOLS
