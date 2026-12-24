# Dev tools

Bench and investigation code. None of it is in the firmware people install:
the normal environments (`esp32_4inch`, `esp32_7inch` and their `_r3`
variants) leave this folder out of the build, and CI and the release workflows
build those environments by name.

The firmware people install does not read the serial port at all. Nothing typed
into it does anything.

## Building a dev build

```
pio run -e esp32_4inch_dev -t upload
pio run -e esp32_7inch_dev -t upload
```

A dev environment is the normal one plus this folder, with `SONOS_DEV_TOOLS=1`
and `AURA_DEV_NAV=1`. It reports the same version as the normal build, so a
panel on the Nightly channel offers to update away from it. Do not hand a dev
build to a user as a release.

For rev3 silicon, copy one of the two environments in `platformio.ini` and add
`board = esp32-p4_r3`.

## What is in a dev build

| Tool | File | Use |
|---|---|---|
| Serial command line | `dev_serial.cpp` | Reads one line at a time on the main task and hands it to the tool that owns it |
| Screenshot | `screenshot.cpp` | `screenshot` dumps the frame on screen as base64 for `tools/screenshot.py`. See `docs/SCREENSHOT.md` |
| Navigation | `devnav.cpp` | `nav ...` opens any screen, taps and scrolls, for captures. Command list in `docs/SCREENSHOT.md` |
| Battery simulator | `battery_sim.cpp` | `bat <0-100>`, `bat chg`, `bat stale`, `bat demo`, `bat off`, `bat status`: a made-up battery on the selected speaker, to check the battery display without a portable speaker |
| Scanout bench | `scanout_bench.cpp` | `scanout` prints the display counters; `scanout nvs` and `scanout erase` run a flash write or erase burst and report underruns. See `lib/sonos_scanout/README.md` |
| Cover test addresses | `art_test.cpp` | `arttest 1`, `arttest 2`: swap the speaker's cover for a Telmore Musik track's, to run that service's cover path without an account. `arttest 3`: a server that redirects to https, which must end in the placeholder. `arttest 0`: off |
| Memory traces | `mem_trace.cpp` | The memory map at boot, and per-step heap and Wi-Fi link figures around each cover download (`[ART/...] MEM` and `SDIO` lines) |

The dev build also prints the lines the normal build drops through `DEV_TRACE`:
`[ART/mutex]`, `[ART/flag-set]`, `[ART/burst]`, the `[LYRICS]` step-by-step
lines (`PRE`, `Mutex acquired`, `HTTPS open`, `HTTPS closed`, `Mutex
releasing`), `[POLL] Skip` and the memory figures after a queue tap.

## Extra switches

These go on top of a dev environment. `config.h` stops the build if one is set
on a normal environment.

```
PLATFORMIO_BUILD_FLAGS="-DDEBUG_DMA_TELEMETRY=1" pio run -e esp32_4inch_dev -t upload
```

| Switch | What it adds |
|---|---|
| `DEBUG_DMA_TELEMETRY` | A heap and task-stack line every 60 seconds and the `DMA_LOG` figures at each network step. For a memory soak |
| `DEBUG_LEAK_HUNT` | `leak_hunt.cpp`: downloads the cover and fetches the lyrics again many times in a row and logs the settled free memory around each (`[LEAK]` lines). Music must be playing |
| `DISPLAY_PERF_TRACE` | Render and push time per frame from the display driver, printed every 5 seconds while something is animating |

## What stays outside this folder

A few hooks need private state of the file they live in, so they stay there
behind `#if AURA_DEV_NAV`, `#if DEBUG_LEAK_HUNT` or `#if SONOS_DEV_TOOLS` and
compile to nothing in a normal build: the navigation hooks in the Aura
drawers, Settings and the clock screen, the leak-hunt hooks in the cover and
lyrics tasks, and the battery status printer in `battery.cpp`.

The rest of the firmware reaches this folder through `include/dev_tools.h`,
plus four older headers that declare one tool each: `battery.h` (the
simulator), `scanout_diag.h` (the bench command), `aura_devnav.h` and
`leak_hunt.h`. In a normal build every function they declare for this folder
is an empty inline or is not declared at all, and `DEV_TRACE` expands to
nothing, so call sites need no `#if`.

The normal build still logs what a user's report needs: the restart history
and crash summary at boot, the scanout line, the Wi-Fi link line when it drops
a packet, low-memory warnings, and one line per event (track change, cover,
lyrics, update, reconnect).

## The USB timeout

The screenshot dump raises the USB write timeout to 1 second while it sends the
frame and puts it back to 100 ms, the Arduino core's default, when it ends. It
must never be set to 0: in the pinned core, 0 makes the retry counter in
`HWCDC::write` wrap around, so the next log line waits forever when a computer
is plugged in and nothing is reading the port. Until 2.6.1 the dump ended with
0, and a panel left plugged in with the port closed after a screenshot froze at
its next burst of log lines and was restarted by the watchdog.
