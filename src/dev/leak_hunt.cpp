/**
 * Bench-only memory leak hunt. Dev-tools builds only, and only when the build also sets
 * -DDEBUG_LEAK_HUNT=1 (PLATFORMIO_BUILD_FLAGS="-DDEBUG_LEAK_HUNT=1" pio run -e esp32_4inch_dev).
 *
 * A track change does two network jobs: the cover download and the lyrics
 * fetch. A three-hour soak showed about 0.8 KB of internal memory gone per
 * track change, but one sample before and one after a job cannot tell the two
 * apart: free memory moves by a few KB all the time with the speaker polling.
 *
 * So this runs each job alone, many times in a row, through the firmware's own
 * request paths (every gate, cooldown and mutex a real track change goes
 * through), and measures the SETTLED free memory around each repeat: the
 * highest free figure seen over a window of a few seconds, which is what is
 * left once nothing is in flight. A job that keeps memory shows a steady
 * slope; one that gives it back stays flat.
 *
 * Plan: cover x N, lyrics x N, cover x N, lyrics x N, then one settled figure
 * every 20 s for as long as it runs, so real track changes can be read too.
 * Music must be playing, with a cover on screen, when it starts.
 */
#include "leak_hunt.h"

#if DEBUG_LEAK_HUNT
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "ui_common.h"
#include "lyrics.h"

namespace {

const uint32_t START_AFTER_MS     = 120000;  // boot, first cover and first lyrics are done by then
const int      REPS               = 25;
const uint32_t WINDOW_MS          = 6000;    // settled figure = highest free seen over this long
const uint32_t COOL_MS            = 2500;    // sockets close before the window opens
const uint32_t TRIGGER_TIMEOUT_MS = 30000;
const uint32_t RUN_TIMEOUT_MS     = 45000;
const uint32_t IDLE_LOG_MS        = 20000;

enum Kind { K_ART = 0, K_LYR = 1 };
const Kind PLAN[] = {K_ART, K_LYR, K_ART, K_LYR};
const int  PLAN_N = sizeof(PLAN) / sizeof(PLAN[0]);
const char* kindName(Kind k) { return k == K_ART ? "cover" : "lyrics"; }

struct Peak {
    size_t dma = 0, internal = 0, psram = 0;
    void reset() { dma = internal = psram = 0; }
    void sample() {
        const size_t d = heap_caps_get_free_size(MALLOC_CAP_DMA);
        const size_t i = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        const size_t p = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        if (d > dma) dma = d;
        if (i > internal) internal = i;
        if (p > psram) psram = p;
    }
};

enum Step { ST_WAIT, ST_BASE, ST_TRIGGER, ST_RUN, ST_COOL, ST_MEASURE, ST_DONE };

Step     s_step = ST_WAIT;
int      s_series = 0;
int      s_rep = 0;
int      s_skipped = 0;
uint32_t s_t0 = 0;
uint32_t s_took = 0;
bool     s_ran = false;             // this repeat's job really started
unsigned long s_tc_mark = 0;        // last_track_change_ms when the repeat began
Peak     s_peak, s_before, s_first;

bool busy(Kind k) {
    return k == K_ART ? (isAlbumArtPending() || art_download_in_progress) : (bool)lyrics_fetching;
}

void nextRepeat(uint32_t now) {
    s_rep++;
    if (s_rep > REPS) {
        const long total = (long)s_before.dma - (long)s_first.dma;
        const int done = REPS - s_skipped;
        Serial.printf("[LEAK] series %d %s done: %d repeats (%d skipped) | settled dma first=%u last=%u total=%+ld B"
                      " per repeat=%+ld B | internal %+ld B | psram %+ld B\n",
                      s_series + 1, kindName(PLAN[s_series]), done, s_skipped,
                      (unsigned)s_first.dma, (unsigned)s_before.dma, total, done > 0 ? total / done : 0L,
                      (long)s_before.internal - (long)s_first.internal,
                      (long)s_before.psram - (long)s_first.psram);
        s_series++;
        if (s_series >= PLAN_N) {
            Serial.println("[LEAK] plan finished - one settled figure every 20 s from here");
            s_peak.reset();
            s_t0 = now;
            s_step = ST_DONE;
            return;
        }
        s_rep = 1;
        s_skipped = 0;
        s_first = s_before;
        Serial.printf("[LEAK] series %d starts: %s x %d\n", s_series + 1, kindName(PLAN[s_series]), REPS);
    }
    s_t0 = now;
    s_step = ST_TRIGGER;
}

} // namespace

void leakHuntTick(void) {
    const uint32_t now = millis();

    static uint32_t last_sample = 0;
    if (now - last_sample >= 10) {
        last_sample = now;
        s_peak.sample();
    }

    // The state checks take a mutex for a moment; a few times a second is plenty.
    static uint32_t last_step = 0;
    if (now - last_step < 100) return;
    last_step = now;

    const Kind kind = PLAN[s_series < PLAN_N ? s_series : PLAN_N - 1];

    switch (s_step) {
    case ST_WAIT:
        if (now < START_AFTER_MS) return;
        if (busy(K_ART) || busy(K_LYR)) return;
        Serial.printf("[LEAK] plan: %d series of %d repeats, window %lu ms | series 1 starts: %s\n",
                      PLAN_N, REPS, (unsigned long)WINDOW_MS, kindName(PLAN[0]));
        s_peak.reset();
        s_t0 = now;
        s_step = ST_BASE;
        break;

    case ST_BASE:
        if (now - s_t0 < WINDOW_MS) return;
        s_before = s_peak;
        s_first = s_peak;
        Serial.printf("[LEAK] baseline settled dma=%u internal=%u psram=%u\n",
                      (unsigned)s_before.dma, (unsigned)s_before.internal, (unsigned)s_before.psram);
        s_rep = 1;
        s_skipped = 0;
        s_t0 = now;
        s_step = ST_TRIGGER;
        break;

    case ST_TRIGGER: {
        // Not while the other job (or a real track change) is still at work.
        const bool clear = !busy(K_ART) && !busy(K_LYR);
        const bool ok = clear && (kind == K_ART ? artLeakHuntAgain() : lyricsLeakHuntAgain());
        if (ok) {
            s_tc_mark = last_track_change_ms;
            s_ran = true;
            s_t0 = now;
            s_step = ST_RUN;
        } else if (now - s_t0 > TRIGGER_TIMEOUT_MS) {
            Serial.printf("[LEAK] %s #%d/%d (series %d) could not start - skipped\n",
                          kindName(kind), s_rep, REPS, s_series + 1);
            s_ran = false;
            s_skipped++;
            s_took = 0;
            s_t0 = now;
            s_step = ST_COOL;
        }
        break;
    }

    case ST_RUN:
        if (!busy(kind) && now - s_t0 > 500) {
            s_took = now - s_t0;
            s_t0 = now;
            s_step = ST_COOL;
        } else if (now - s_t0 > RUN_TIMEOUT_MS) {
            Serial.printf("[LEAK] %s #%d/%d (series %d) still busy after %lu ms - measuring anyway\n",
                          kindName(kind), s_rep, REPS, s_series + 1, (unsigned long)RUN_TIMEOUT_MS);
            s_took = now - s_t0;
            s_t0 = now;
            s_step = ST_COOL;
        }
        break;

    case ST_COOL:
        if (now - s_t0 < COOL_MS) return;
        s_peak.reset();
        s_t0 = now;
        s_step = ST_MEASURE;
        break;

    case ST_MEASURE: {
        if (now - s_t0 < WINDOW_MS) return;
        const Peak after = s_peak;
        if (s_ran) {
            // dirty=1: a real track change landed inside this repeat, so its
            // figure holds that track change's cost too.
            Serial.printf("[LEAK] %s #%d/%d (series %d) settled dma before=%u after=%u delta=%+ld B"
                          " | internal %+ld B | psram %+ld B | took %lu ms dirty=%d\n",
                          kindName(kind), s_rep, REPS, s_series + 1,
                          (unsigned)s_before.dma, (unsigned)after.dma, (long)after.dma - (long)s_before.dma,
                          (long)after.internal - (long)s_before.internal,
                          (long)after.psram - (long)s_before.psram,
                          (unsigned long)s_took, (int)(last_track_change_ms != s_tc_mark));
        }
        s_before = after;
        nextRepeat(now);
        break;
    }

    case ST_DONE:
        if (now - s_t0 < IDLE_LOG_MS) return;
        Serial.printf("[LEAK] idle settled dma=%u internal=%u psram=%u\n",
                      (unsigned)s_peak.dma, (unsigned)s_peak.internal, (unsigned)s_peak.psram);
        s_peak.reset();
        s_t0 = now;
        break;
    }
}

#endif // DEBUG_LEAK_HUNT
