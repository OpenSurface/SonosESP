---
title: "Install from your browser"
description: "Flash the SonosESP Sonos controller firmware onto a GUITION ESP32-P4 touchscreen over USB from Chrome, Edge or Opera, step by step, or by hand with esptool."
---

# Install

You install SonosESP straight from this page. Plug the screen into your
computer, pick your board, click install, and about a minute later it restarts
running SonosESP. Nothing needs installing on your computer.

**Before you start, you need:**

- One of the [two supported GUITION screens](/guide/hardware).
- A **USB-C cable that carries data**. Charge-only cables look the same and won't
  work.
- **Chrome, Edge or Opera on a desktop or laptop.** These browsers can talk to
  USB devices (a feature called Web Serial). Firefox, Safari and phone browsers
  can't.

<ClientOnly>
  <InstallPanel />
</ClientOnly>

## Step by step

### 1. Pick your panel

Choose **4-inch** (JC4880P443C) or **7-inch** (JC1060P470C).

### 2. Pick your hardware revision

Some boards carry a newer ESP32-P4 chip that needs its own build, so the
installer asks one more question. The install button stays greyed out until you
answer it.

**On the 4-inch**, choose:

- **Revision v1.x or older**: every panel sold up to late 2026. Pick this if
  you're unsure.
- **Revision v3.x**: newer chips. You need this if the screen's backlight never
  comes on with the build above.

**On the 7-inch**, look at the label on the board and choose:

- **Board V1 or V2**: the sticker ends in **-V2**, or has no V-number. Pick this
  if you're unsure.
- **Board V3 (P4V3X)**: the sticker ends in **-V3**.

"V2" is the board version, not the chip, so a V2 board takes the first option.
[Hardware](/guide/hardware#the-7-inch-board-versions-and-the-sticker)
explains the versions in more detail.

::: tip Guessing wrong does no harm
If you pick the older build and the backlight never comes on, you have the newer
chip. Run the installer again and pick the other option. Nothing is damaged.
:::

### 3. Plug in and connect

Plug the panel into your computer with the USB-C cable, then click
**Connect and install**.

Your browser opens a small window listing serial ports. Pick the entry that
appeared when you plugged the panel in, and click **Connect**. If the list is
empty, see [If the browser doesn't see the panel](#if-the-browser-doesn-t-see-the-panel)
below.

### 4. Install

The installer's own window takes over:

1. Choose **Install** if it offers it.
2. It asks whether to **erase the device** first. For a brand-new board either
   answer is fine. If you are reinstalling and want to keep your Wi-Fi and
   settings, leave **Erase device** unticked. Tick it for a completely fresh
   start.
3. Confirm with **Install**.
4. Wait while it prepares, erases (if you asked) and writes. It takes a minute
   or two. Keep the page visible and don't unplug the panel.
5. When you see **Installation complete!**, you're done.

The panel restarts by itself. If the screen stays dark, unplug it and plug it
back in.

### 5. What you'll see on the panel

- **7-inch only:** you may first see colour bars and **"Can you read this?"**. If
  the picture looks right, tap **Looks good**. If it is striped or blank, wait:
  after 20 seconds it restarts and tries the other screen setting. This happens
  once.
- **The start-up screen** shows three checks: **Display**, **Wi-Fi** and
  **Speakers**. On a fresh install Wi-Fi says **Not configured**. That's
  expected.
- Then the panel shows **No speakers found**, with **Search again** and
  **Wi-Fi settings** buttons.

There is no Wi-Fi screen that pops up by itself. You connect to Wi-Fi and pick
your speaker from the panel, which takes a couple of minutes:
**[First-time setup](/guide/setup)**.

## If the browser doesn't see the panel

Work down this list. The first two fix most cases.

1. **Try the other USB-C port on the board.** The board has two USB-C ports and
   only one of them talks to a computer. On the wrong one, nothing happens at
   all, which looks exactly like a dead board.
2. **Try a different cable.** A cable that charges your phone may still be
   charge-only. Use one you know carries data.
3. **Check the browser.** It must be Chrome, Edge or Opera on a computer. If the
   installer says this browser can't flash over USB, switch browsers.
4. **Close anything else using the port.** Only one program can use a serial port
   at a time, so quit any serial monitor or other flashing tool.
5. **Force flashing mode.** Hold the **BOOT** button, plug the cable in while
   still holding it, and let go after a couple of seconds. Some boards have the
   buttons unlabelled or not fitted;
   [Troubleshooting](/TROUBLESHOOTING#the-computer-cant-see-the-device) covers
   both.
6. **Drivers.** The board uses the ESP32-P4's built-in USB serial, which normally
   needs no driver on Windows 10 and 11, macOS or Linux. If your computer shows an
   "unknown device", the board is alive and the problem is the driver or the
   cable, not the board.
7. **Linux only:** if you get a permission error, add yourself to the `dialout`
   group with `sudo usermod -a -G dialout $USER`, then log out and back in.

Still stuck? See [Troubleshooting](/TROUBLESHOOTING), which also explains how to
get a log from the panel.

## Updating later

You only need this page once. After that the panel updates itself over Wi-Fi
from **Settings → System**, and picks the right build for its own screen and
chip. See [Updating](/guide/updates).

## Flashing manually (advanced)

The browser installer is the supported route. Use this if you can't use it: no
Chrome, Edge or Opera, a locked-down computer, or a batch of panels to script.

### The files

Download these from the
[latest release](https://github.com/OpenSurface/SonosESP/releases/latest). They
are the same four parts the browser installer writes:

| Board | Bootloader (0x2000) | Partitions (0x8000) | boot_app0 (0xe000) | Firmware (0x10000) |
|---|---|---|---|---|
| 4-inch, Revision v1.x or older | `bootloader.bin` | `partitions.bin` | `boot_app0.bin` | `firmware-4inch.bin` |
| 4-inch, Revision v3.x | `bootloader-r3.bin` | `partitions.bin` | `boot_app0.bin` | `firmware-4inch-r3.bin` |
| 7-inch, Board V1 or V2 | `bootloader.bin` | `partitions.bin` | `boot_app0.bin` | `firmware-7inch.bin` |
| 7-inch, Board V3 (P4V3X) | `bootloader-r3.bin` | `partitions.bin` | `boot_app0.bin` | `firmware-7inch-r3.bin` |

Each release also has a zip per board, for example
`sonos-controller-firmware-7inch-r3-v2.4.1.zip`, holding the four parts. Inside
the zip they are simply named `bootloader.bin`, `partitions.bin`,
`boot_app0.bin` and `firmware.bin`, even in the r3 zips, so don't mix files from
different zips.

Releases up to v2.4.0 did not include `boot_app0.bin`. For those, download it
from the installer site: <https://opensurface.github.io/SonosESP/boot_app0.bin>.

::: warning v3.x boards need both r3 files
A v3.x board (4-inch Revision v3.x, or a 7-inch Board V3) needs the `-r3`
firmware **and** `bootloader-r3.bin`. The two chip revisions lay out their memory
differently, so the files are not interchangeable.

From v2.4.1 each firmware file declares which chip revisions it supports, so a
build meant for the other revision is refused instead of started. Older images
(v2.4.0 and earlier) are not refused and just leave the screen dark. Either way,
the fix is to flash the correct set over the top.
:::

### Flash with esptool

```bash
pip install esptool

# 4-inch, Revision v1.x or older
esptool.py --chip esp32p4 --port COM9 write_flash \
  0x2000  bootloader.bin \
  0x8000  partitions.bin \
  0xe000  boot_app0.bin \
  0x10000 firmware-4inch.bin
```

For other boards, swap in the bootloader and firmware from the table above. For
example, a 7-inch Board V3 uses `bootloader-r3.bin` and `firmware-7inch-r3.bin`.

::: warning Don't skip boot_app0.bin
The part at `0xe000` resets the record of which firmware slot to boot. Without
it, a panel that has already taken an over-the-air update keeps booting its old
slot: the flash looks successful, but the old firmware still runs.
:::

**Your port:** `COM9` is an example for Windows; use whatever port your panel
appears as. On Linux and macOS it is a `/dev/...` path.

**Which chip do I have?** `esptool.py --chip esp32p4 --port COM9 chip_id` prints
it, for example `ESP32-P4 (revision v3.2)`. A v3.x result needs the r3 files.

**If flashing keeps failing**, erase first with
`esptool.py --chip esp32p4 --port COM9 erase_flash`. This also wipes your Wi-Fi
details and settings.

### Build from source with PlatformIO

From a clone of the repository, PlatformIO builds and flashes in one step. Pick
the environment for your board:

```bash
pio run -e esp32_4inch --target upload      # 4-inch, Revision v1.x or older
pio run -e esp32_4inch_r3 --target upload   # 4-inch, Revision v3.x
pio run -e esp32_7inch --target upload      # 7-inch, Board V1 or V2
pio run -e esp32_7inch_r3 --target upload   # 7-inch, Board V3 (P4V3X)
```

The r3 environments select the right chip target, memory layout and bootloader
for you. The serial monitor runs at 115200 baud.
