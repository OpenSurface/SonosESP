// Bench-only memory leak hunt (src/dev/leak_hunt.cpp). Off unless a dev-tools
// build also sets -DDEBUG_LEAK_HUNT=1 (config.h).
#ifndef LEAK_HUNT_H
#define LEAK_HUNT_H

#include "config.h"

#if DEBUG_LEAK_HUNT
void leakHuntTick(void);          // main loop, every pass
bool artLeakHuntAgain(void);      // ui_album_art.cpp: download the cover on screen again
bool lyricsLeakHuntAgain(void);   // lyrics.cpp: fetch the current song's lyrics again
#else
static inline void leakHuntTick(void) {}
#endif

#endif // LEAK_HUNT_H
