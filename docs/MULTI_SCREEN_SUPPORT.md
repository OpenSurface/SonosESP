---
title: The 7-inch screen (GUITION JC1060P470C)
description: Using SonosESP on the 7-inch GUITION JC1060P470C. Which build your board sticker needs, the first-boot screen check, and how the 7-inch differs from the 4-inch.
---

# 7-inch screens

SonosESP runs on the 7-inch **GUITION JC1060P470C** as well as the 4-inch
panel. You get the same features and the same automatic updates on a bigger
screen. This page covers the few things that are different for 7-inch owners:
which build to install, the screen check on first start, and what changes with
the size.

## At a glance

- **Board:** GUITION JC1060P470C (it has also been sold as JC1060P470C_I_W_Y).
- **Screen:** 1024×600, landscape, with a JD9165 display controller.
- **Touch:** GT911 capacitive, like a phone.
- **Chips:** an ESP32-P4, plus an ESP32-C6 that handles Wi-Fi.
- **Memory:** 16 MB flash, 32 MB PSRAM.
- **Network:** 2.4 GHz Wi-Fi only. The board has an Ethernet port, but
  SonosESP doesn't use it.
- **To install:** a USB-C cable that carries data, not just power.

## Which build to install

GUITION have sold this board with two generations of ESP32-P4 chip, and each
needs its own build. The [web installer](https://opensurface.github.io/SonosESP/guide/install)
asks which you have, using the **sticker on the board**:

| Your sticker | Choose in the installer | Installs |
|---|---|---|
| Ends in **-V2**, or has no V-number | **Board V1 or V2** | `firmware-7inch.bin` |
| Ends in **-V3** (GUITION's P4V3X) | **Board V3 (P4V3X)** | `firmware-7inch-r3.bin` |

- **Not sure?** Choose **Board V1 or V2**. If the backlight never comes on
  afterwards, install **Board V3 (P4V3X)** over the top. Nothing is damaged
  by trying the wrong one.
- The "V2" on the sticker is the board's version, not the chip's. A V2 board
  has a v1.x chip and takes the normal build.
- One board with a v3.2 chip was reported with no label at all, so treat the
  sticker as a strong hint rather than proof. If you can read a
  [serial log](./TROUBLESHOOTING.md#how-to-get-a-serial-log), its
  `[CHIP] ESP32-P4 rev …` line settles it.
- The **V3 build hasn't yet been run on a V3 7-inch board.** If you have
  one, please [report how it goes](https://github.com/OpenSurface/SonosESP/issues).

**Updates choose for you.** Once SonosESP is installed, updates over Wi-Fi
always fetch the build that matches your board. You only make this choice
when installing by cable.

## First start: "Can you read this?"

GUITION also changed the 7-inch's LCD partway through production without
changing the product code. The two screens need different settings, and the
firmware has no way to tell which one is fitted. So on first start, the panel
asks you.

You'll see colour bars, the question **"Can you read this?"**, and a
**Looks good** button, with a countdown along the bottom.

- **It looks clean:** tap **Looks good**. That setting is saved and you won't
  be asked again.
- **It's striped, blank or broken:** do nothing. After 20 seconds the panel
  restarts with the other setting and asks again.

If nobody taps during either attempt, the panel settles on the first setting
and stops asking. If the picture is wrong after that, see
[7-inch stripes or blank picture](./TROUBLESHOOTING.md#_7-inch-screen-stripes-or-blank-after-flashing)
for how to bring the question back.

## How the 7-inch differs from the 4-inch

- **Same layout, bigger.** Every screen is laid out once and scaled to fit,
  so the 7-inch looks like the 4-inch with more room. Text is set a size
  larger to match.
- **The dimmest setting is 5%.** **Dim to** (in **Settings → Screen**) goes
  down to 5% on the 7-inch, against 1% on the 4-inch. The 7-inch display
  driver raises any level above 0 to 5%, so lower numbers would change
  nothing.
- **The screen check above** only happens on the 7-inch. Its restarts show up
  in **Recent restarts** as **Screen setup**.
- **Its own builds.** The 7-inch and 4-inch builds aren't interchangeable.
  **Settings → System → About** shows which you're running: the row reads
  **ESP32-P4 · 7 inch**, and **Panel** says **7 inch · 1024 x 600**.
- **No Ethernet.** The port is there, but the panel connects over Wi-Fi only.

Everything else, from themes and clock faces to the Library, the sleep timer,
battery levels and updates, works the same on both sizes.

## If something's wrong

- **Stripes or a blank picture, backlight on:** that's the screen check.
  Wait. See [7-inch stripes or blank picture](./TROUBLESHOOTING.md#_7-inch-screen-stripes-or-blank-after-flashing).
- **The backlight never comes on after installing:** you probably need the
  other build. See
  [The backlight never comes on](./TROUBLESHOOTING.md#black-screen-from-the-very-first-install-esp32-p4-rev-3-x).
- **Black after updating from a very old version (v1.9.0 or earlier):** older
  updaters could fetch the 4-inch file by mistake. See
  [Blank screen after an update](./TROUBLESHOOTING.md#blank-screen-after-an-update).

Anything else is covered in [Troubleshooting](./TROUBLESHOOTING.md).

---

## For developers

*Everything below is for people building or modifying the firmware. You don't
need any of it to use a 7-inch panel.*

### Build environments

One codebase builds four images. `SCREEN_SIZE` picks the screen, and the
PlatformIO board picks the chip revision:

| Environment | Screen | Chip revision | Release asset |
|---|---|---|---|
| `esp32_4inch` | 4-inch (ST7701) | v0.1 to v1.99 | `firmware-4inch.bin` |
| `esp32_4inch_r3` | 4-inch (ST7701) | v3.x | `firmware-4inch-r3.bin` |
| `esp32_7inch` | 7-inch (JD9165) | v0.1 to v1.99 | `firmware-7inch.bin` |
| `esp32_7inch_r3` | 7-inch (JD9165) | v3.x | `firmware-7inch-r3.bin` |

```bash
pio run -e esp32_7inch
```

The r3 environments use the `esp32-p4_r3` board, which brings different
prebuilt libraries, linker scripts and its own bootloader (`bootloader-r3.bin`).
`partitions.bin` and `boot_app0.bin` are shared. From v2.4.1,
`scripts/stamp_chip_window.py` writes each image's supported chip range into
its header, so the bootloader, esptool and OTA all refuse an image from the
other family. Over the air, `src/ui_handlers.cpp` still chooses the asset by
exact file name for the variant it was compiled as; the header is the
backstop.

### Where the 7-inch-specific code lives

Board knowledge is kept to a few places, and everything else is shared:

- **`platformio.ini`**: `[env:esp32_7inch]` and `[env:esp32_7inch_r3]` set
  `-DSCREEN_SIZE=7` and `lib_ignore = st7701_lcd`.
- **`include/config.h`**: the `SCREEN_SIZE == 7` branch sets the resolution
  (1024×600, native landscape, so `PANEL_*` equals `DISPLAY_*` and nothing is
  rotated), the pins, and `BRIGHTNESS_DIM_MIN 5`. `LCD_RST` and the backlight
  share GPIO 23 on this board.
- **`lib/jd9165_lcd/`**: the JD9165 panel driver (see its README), including
  the rev3 DSI clock fix, which is compiled in only for rev3 builds.
- **`src/display_driver.cpp`** chooses the panel driver by `SCREEN_SIZE`, and
  **`src/touch_driver.cpp`** maps the GT911 without rotation.

### Resolution-relative UI

Screens are written once, in an 800×480 "design space", and scaled to the
panel at build time by the macros in **`include/ui_scale.h`**:

```c
#define SX(v)   ((lv_coord_t)((int32_t)(v) * DISPLAY_WIDTH  / UI_DESIGN_W))
#define SY(v)   ((lv_coord_t)((int32_t)(v) * DISPLAY_HEIGHT / UI_DESIGN_H))
#define SMIN(v) (SX(v) < SY(v) ? SX(v) : SY(v))   // keeps circles circular
```

On the 4-inch the factors are exactly 1, so `SX(v) == v`. Type is scaled in
one place only: `uiFontsInit()` in `src/ui_fonts.cpp` points each design-size
name (`font_text_14` and so on) at a larger face on the 7-inch, for example
14 → 16, 16 → 20 and 24 → 32. Call sites never choose a tier themselves, so
don't add a second scaling layer on top.

### The LCD registry and the screen check

`JD9165_PANELS[]` in `lib/jd9165_lcd/jd9165_panels.cpp` has one row per LCD:
**Newer screen** (tried first, the driver's built-in init table) and **Older
screen** (the earlier batch's init table). Each row carries its own DPI clock
and porch timings. On rev3 builds the Newer screen asks for 48 MHz with a
shorter front porch to stay near 59 Hz, because a v3 chip can't make the
52 MHz the pre-rev3 build uses. Supporting another LCD revision is one more
row.

The wizard is `src/screens/ui_panel_wizard.cpp`, called from `setup()`. It
shows the prompt for `PANEL_WIZARD_TIMEOUT_MS` (20 s, `include/config.h`). On
**Looks good** it saves the index to NVS (`panel_var`) and marks it confirmed
(`panel_ok`). Otherwise it advances the index, notes the reboot cause as
**Screen setup** and restarts. After a full cycle with no answer it settles on
`PANEL_VARIANT_DEFAULT` and marks it confirmed, so it can't boot-loop. Only an
NVS erase (wiping the settings storage, as the installer's "erase device" does)
brings the wizard back. Reading the panel ID over DSI isn't an option
on the ESP32-P4, which is why the user's eyes do the detecting.

### Adding another screen size

Following the note in `include/config.h`:

1. Add a PlatformIO environment with `-DSCREEN_SIZE=N` (and an `_r3`
   twin if it should support rev3 chips).
2. Add a matching `SCREEN_SIZE == N` branch in `include/config.h`.
3. Port the panel driver under `lib/` and select it in
   `src/display_driver.cpp` and `src/touch_driver.cpp`.
4. Keep the UI on `SX()` / `SY()` / `SMIN()` and the `font_text_*` names, so no
   per-size layout is needed.
5. Give it its own release asset name in the OTA code, a manifest in
   `web-installer/`, and a place in the release workflows and the installer.

### History

7-inch support was tracked in issue #89. The first 7-inch bring-up was done
in the [CoopsInChina/SonosESP](https://github.com/CoopsInChina/SonosESP) fork,
but that fork was based on the much older 1.6.3. Its board-specific pieces,
chiefly the JD9165 panel driver, were ported onto current `main`
rather than merging the fork, so the 7-inch never drifts behind the 4-inch.
The planning document that used to live on this page is in the git history.
