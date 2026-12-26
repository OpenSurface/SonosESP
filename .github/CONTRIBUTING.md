# Contributing to SonosESP

Thanks for thinking about helping out. SonosESP is a small open-source project,
and it gets better through bug reports from real panels, photos of real builds,
fixes to the docs and the occasional pull request. All of those count, and none
of them need you to be an embedded developer.

## Your first contribution

Pick whichever of these suits you:

- **Report a bug.** Open an issue with the
  [bug report template](https://github.com/OpenSurface/SonosESP/issues/new?template=bug_report.md).
  It asks for the handful of details that actually get bugs fixed: your firmware
  version, panel size, which build you installed, and ideally a serial log.
- **Suggest an idea.** Use the
  [feature request template](https://github.com/OpenSurface/SonosESP/issues/new?template=feature_request.md),
  or start a thread in
  [Discussions → Ideas](https://github.com/OpenSurface/SonosESP/discussions/categories/ideas)
  if it is still half-formed.
- **Show off your build.** A photo of your panel in its spot helps other people
  picture theirs. Use the
  [showcase template](https://github.com/OpenSurface/SonosESP/issues/new?template=showcase.yml).
- **Fix the docs.** Pages on the [docs site](https://opensurface.github.io/SonosESP/)
  have an "Edit this page on GitHub" link at the bottom.
  Typos, unclear steps and out-of-date menu paths are all fair game, and you do
  not need a board to fix them.
- **Write some code.** Issues labelled
  [`good first issue`](https://github.com/OpenSurface/SonosESP/labels/good%20first%20issue)
  or [`help wanted`](https://github.com/OpenSurface/SonosESP/labels/help%20wanted)
  are a good place to start. If you are planning something bigger, open an issue
  or a discussion first so we can agree the shape of it before you spend your
  evenings on it.

## Where to ask

- **Questions and "is this normal?"**: [Discussions → Q&A](https://github.com/OpenSurface/SonosESP/discussions/categories/q-a).
- **Something is broken**: an issue, using the bug report template.
- **Something is not working after install**: check
  [docs/TROUBLESHOOTING.md](../docs/TROUBLESHOOTING.md) first. It covers the
  common ones (USB not detected, Wi-Fi, no speakers found, black screen on newer
  chips) and explains how to grab a serial log.

Please search existing issues and discussions before posting. Someone may
already have hit the same thing.

## Pull requests

1. **Fork** the repository.
2. **Create a branch** from `main`, e.g. `fix/ota-crash` or `docs/install-typo`.
3. **Make your change**, following the guidelines below.
4. **Run the checks** in [Before you open a PR](#before-you-open-a-pr).
5. **Test on a real panel** if the change touches firmware. Compiling is not
   enough on this board; see [Testing](#testing).
6. **Open the pull request** and fill in the template: what changed, why, which
   panel you tested on, and a serial log if it is relevant.

When you link an issue that someone else reported, please write
"Addresses #123" rather than "Fixes #123". "Fixes" closes the issue
automatically on merge, and the person who reported it is the only one who can
confirm the fix works on their panel.

## Setting up to build

- **Platform:** `pioarduino` (not the official espressif32 platform). It is
  pinned in `platformio.ini`; PlatformIO downloads it on the first build.
- **Framework:** Arduino.
- **Editor:** VS Code with the PlatformIO extension is what the project uses,
  but any editor plus the PlatformIO CLI works.

There are four build environments: two panels, each built for two generations
of ESP32-P4 silicon.

| Env | Board | Notes |
|---|---|---|
| `esp32_4inch` | GUITION JC4880P443C (4-inch) | The default env. ST7701 MIPI-DSI panel, natively 480x800 portrait, rotated in software to an 800x480 landscape UI. |
| `esp32_4inch_r3` | same, ESP32-P4 rev 3.x | Same code; different silicon target, linker script and bootloader. |
| `esp32_7inch` | GUITION JC1060P470C (7-inch) | JD9165 MIPI-DSI panel, native 1024x600 landscape, so the flush path does not rotate. The LCD changed mid-production under the same SKU; a first-boot wizard and a panel registry handle both. |
| `esp32_7inch_r3` | same, ESP32-P4 rev 3.x | Same code, rev 3.x target. Not yet run on a rev 3.x 7-inch. |

Every board pairs the ESP32-P4 with an ESP32-C6 that provides Wi-Fi over SDIO,
and has 32 MB of OPI PSRAM at 200 MHz. You need a Sonos system on the same
network for any meaningful testing.

To get the code, build and flash the 4-inch, then watch the serial log:

```bash
git clone https://github.com/OpenSurface/SonosESP.git
cd SonosESP
pio run -e esp32_4inch -t upload      # pick the environment for your board
pio device monitor -b 115200          # serial log
```

The firmware people install does not read the serial port. The screenshot
command and the other bench commands are only in two development builds,
`esp32_4inch_dev` and `esp32_7inch_dev`, which are never released. See
[src/dev/README.md](../src/dev/README.md) and
[docs/SCREENSHOT.md](../docs/SCREENSHOT.md).

How the firmware is put together is in the "How it works" section of the
[README](../README.md#under-the-hood); the release process is in
[RELEASE.md](../RELEASE.md).

## Before you open a PR

CI runs these on every pull request that touches code (the four builds and the
ISR check run on every PR, whatever it changes), so running them first saves a
round trip:

```bash
pio run -e esp32_4inch          # 4-inch build (the default env)
pio run -e esp32_4inch_r3       # 4-inch, ESP32-P4 rev 3.x
pio run -e esp32_7inch          # 7-inch build
pio run -e esp32_7inch_r3       # 7-inch, ESP32-P4 rev 3.x
python tools/ui_lint.py --strict                  # UI consistency: palette, geometry, fonts
python tools/check_isr_placement.py -e esp32_4inch  # after a build; repeat per env
pio test -e native              # host unit tests, no hardware needed
```

A few notes on those:

- **Build the environments one after another, not in parallel.** They share a
  framework package directory and will collide.
- **At minimum, build `esp32_4inch` and `esp32_7inch`.** All four share every
  line of code, so a break in one usually shows up in its pair, but CI builds
  all four and will catch the rest.
- **`check_isr_placement.py`** reads the linked `firmware.elf` and proves the
  display's scan-out interrupt path stays in internal RAM. It finds the RISC-V
  `objdump` in PlatformIO's toolchain package by itself.
- **If your change is something a user would notice**, add one line for the
  website's [What's new](https://opensurface.github.io/SonosESP/changelog) page:
  `python scripts/changelog.py add <new|better|fix> "Lead." "One or two plain sentences."`
  It goes into the "Next release" entry of
  `docs/.vitepress/theme/changelog.json`; the version bump turns that entry
  into the release. `python scripts/changelog.py check` validates the file.
- **`pio test -e native`** compiles the tests for your computer, so it needs a
  host C/C++ compiler (`gcc`/`g++`) on your PATH. Without one every suite fails
  to build, which is not a regression. If you do not have one, CI runs the tests
  on any PR that touches code.

## Development guidelines

### Code style

**General:**
- Use 4 spaces for indentation (not tabs).
- Keep lines under 120 characters where possible.
- Use descriptive variable names (e.g. `album_art_url`, not `url`).

**Comments:**
- Add comments for complex logic.
- Use `// CRITICAL:` for critical sections (SDIO, mutex, memory).
- Document hardware limitations and workarounds next to the code that works
  around them.

**Memory management:**
- Always check `malloc`/`heap_caps_malloc` return values.
- Free resources in reverse order of allocation.
- Use PSRAM for large buffers (>4KB).
- Watch the DMA-capable heap around SDIO operations; it is the scarce resource
  on this board.

**SDIO-specific (critical):**
```cpp
// GOOD: HTTP with proper cleanup
if (xSemaphoreTake(network_mutex, pdMS_TO_TICKS(5000))) {
    // Wait for cooldowns...

    HTTPClient http;
    http.begin(client, url);
    int code = http.GET();

    // Process response...

    // CRITICAL: cleanup INSIDE mutex, BEFORE xSemaphoreGive
    http.end();
    if (use_https) secure_client.stop();
    vTaskDelay(pdMS_TO_TICKS(use_https ? 200 : 50));

    xSemaphoreGive(network_mutex);
}

// BAD: cleanup after releasing mutex (causes SDIO crashes)
xSemaphoreGive(network_mutex);
http.end();  // WRONG - overlaps with next network op
```

**Mutex usage:**
```cpp
// GOOD: Always check return value
if (xSemaphoreTake(my_mutex, pdMS_TO_TICKS(1000))) {
    // Critical section
    xSemaphoreGive(my_mutex);
} else {
    // Handle timeout
}

// BAD: No timeout, can deadlock
xSemaphoreTake(my_mutex, portMAX_DELAY);  // WRONG
```

**LVGL UI updates:**
```cpp
// GOOD: UI updates in main thread
void updateUI() {
    if (lbl_status) {
        lv_label_set_text(lbl_status, "Updated");
    }
}

// BAD: LVGL calls from background thread
void backgroundTask(void* param) {
    lv_label_set_text(lbl_status, "Updated");  // WRONG - crashes
}
```

### Testing

Firmware changes need testing on a real panel. If you only have one size, test
on that and say so in the PR; CI covers the build for the others.

1. **Basic functionality**
   - Speaker discovery (Search again in Settings → Network, and Find my other
     speakers / Search again in Rooms and Settings → Speakers)
   - Playback control (play/pause/skip)
   - Volume control
   - Album art loading (Spotify, Deezer, TuneIn, local library)

2. **Edge cases**
   - Source switching (music → radio → TV)
   - Wi-Fi reconnection
   - Rapid track skipping
   - Long playback sessions (more than an hour)

3. **Memory and stability**
   - Watch the serial output for crashes
   - Check for leaks by watching free heap
   - Test an OTA update if you touched network code

4. **Logs**
   - Include serial logs showing your change working
   - Include error cases if they apply

If the panel crashes while you are testing, [docs/COREDUMP.md](../docs/COREDUMP.md)
explains how to get a full backtrace off the device.

### Known hardware constraints

- **SDIO buffer overflow:** the ESP32-C6's SDIO Wi-Fi link can fall over under
  rapid HTTPS. Use HTTP for public CDNs and keep the cooldowns between network
  operations.
- **Display scan-out during flash writes:** flash writes (settings saves, OTA)
  disable the cache. Since v2.4.1 the display's scan-out interrupts run from
  internal RAM (`lib/sonos_scanout`) so the panel keeps refreshing through them,
  and `tools/check_isr_placement.py` guards that in CI. Anything added to that
  interrupt path must stay out of flash and PSRAM.
- **Greyscale JPEG:** the ESP32-P4 hardware decoder cannot output RGB565 for
  greyscale images; they are converted via the GRAY8 format.
- **JPEG COM markers:** the ESP32-P4 decoder chokes on comment markers, so they
  are stripped before decoding.

Each of these is documented where it matters, in a comment above the code that
works around it. [docs/TROUBLESHOOTING.md](../docs/TROUBLESHOOTING.md) covers the
user-facing side.

## Project structure

```
SonosESP/
├── src/
│   ├── main.cpp                 # Entry point
│   ├── sonos_controller.cpp     # Sonos SOAP API
│   ├── ui_album_art.cpp         # Album art download & decode
│   ├── lyrics.cpp               # Synced lyrics from lrclib.net
│   ├── aura/                    # Aura UI: player, drawers, Library, lyrics,
│   │                            #   clock faces and the six Settings sections
│   ├── screens/                 # Immersive and Amber players, boot screen,
│   │                            #   panel wizard, clock host, update popup
│   ├── dev/                     # Bench tools (serial screenshot, navigation,
│   │                            #   memory traces). Dev builds only, never in
│   │                            #   released firmware: see src/dev/README.md
│   └── ...
├── include/
│   ├── config.h                 # Build configuration
│   └── ui_common.h              # Shared UI declarations, firmware version
├── lib/                         # Panel drivers (st7701_lcd, jd9165_lcd) and
│                                #   the cache-safe scan-out (sonos_scanout)
├── test/                        # Host unit tests (pio test -e native)
├── tools/                       # ui_lint.py, check_isr_placement.py, screenshot tools
├── scripts/                     # PlatformIO build hooks and release scripts
├── docs/                        # VitePress site + guides
├── web-installer/               # ESP Web Tools manifests
├── platformio.ini               # Build environments
└── README.md
```

## Translations

To add a language or correct one, follow the
[translation guide](https://opensurface.github.io/SonosESP/guide/translate). Each
language is one file in [translations/](../translations/), and no code changes.

For code that puts text on a screen:

- Wrap it in `tr("...")` and add it to [en.json](../translations/en.json), with
  the same English on both sides. Other languages show the English until someone
  translates it.
- When you change an English text, change its left side in every language file too.
- Use `trc("weather", "Clear")` when one English word needs two translations. Its
  entry is `"weather|Clear"`.
- `scripts/i18n_gen.py` turns the files into `src/i18n_table.inc` before each
  build. That file is not in Git; do not edit it.
- `python tools/i18n_check.py` finds missing texts, broken placeholders, letters
  the panel cannot show and text that does not fit. `ui_lint.py` runs it too.

## Commit messages

- Use the imperative mood ("Fix crash", not "Fixed crash" or "Fixes crash").
- Keep the first line under 72 characters.
- Explain the why in the body, and reference issues after the first line.

**Examples:**
```
Fix SDIO crash during OTA downloads

Raise the TLS settle delay from 100ms to 500ms and the per-chunk
delay from 10ms to 25ms. Without the extra time, the SDIO RX
buffers ran out during 2MB firmware downloads.

Addresses #123
```

```
Add HTTP downgrade for Spotify album art

Use HTTP instead of HTTPS for public CDNs (Spotify, Deezer, TuneIn).
That skips the TLS handshake and takes load off the SDIO link.

Related to #45
```

## Code of conduct

Be kind. The short version is in [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## License

By contributing, you agree that your contributions will be licensed under the
project's license: GPL-3.0-or-later with the additional terms in
[NOTICE](../NOTICE) (see [LICENSE](../LICENSE)). Contributions made before 2.5.0
were under the MIT license, kept in [LICENSES/MIT.txt](../LICENSES/MIT.txt).

Thanks for helping.
