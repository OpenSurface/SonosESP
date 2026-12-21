// Bench-only memory leak hunt (src/leak_hunt.cpp). Off unless -DDEBUG_LEAK_HUNT=1.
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
