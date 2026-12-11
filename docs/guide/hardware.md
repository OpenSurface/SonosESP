---
title: "Hardware: the two GUITION ESP32-P4 screens to buy"
description: "The two GUITION ESP32-P4 touchscreens that run SonosESP, how to tell 7-inch board versions apart by the sticker, and the cable and Wi-Fi you need to start."
---

# Hardware: what to buy

SonosESP runs on exactly two touchscreens, both made by GUITION. You buy the
screen, plug it into a computer once to install the firmware, and from then on
it only needs USB-C power wherever you put it. There is no soldering.

If you have never bought a "dev board" before, don't worry: these arrive as a
finished screen with the electronics on the back. Everything below is about
picking the right one and having the right cable.

## The two screens

Search for the part number. It is the most reliable way to find the right board,
because product titles vary between sellers.

| | 4-inch | 7-inch |
|---|---|---|
| **Part number** | GUITION **JC4880P443C** | GUITION **JC1060P470C** |
| **Screen** | 800 × 480, landscape | 1024 × 600, landscape |
| **Touch** | Capacitive (like a phone) | Capacitive (like a phone) |
| **Power and USB** | USB-C | USB-C |
| **Where to look** | [Search AliExpress](https://www.aliexpress.com/w/wholesale-JC4880P443C.html) | [Search AliExpress](https://www.aliexpress.com/w/wholesale-JC1060P470C.html) |

![The GUITION JC4880P443C, the 4-inch ESP32-P4 touchscreen that SonosESP runs on](/panel.png)

A few naming notes:

- Sellers list the 4-inch as a **4.3-inch** screen. The project calls it
  "4-inch", but it is the same board.
- Older posts and listings mention a **JC4880P433C**. The board to look for now
  is the **JC4880P443C**.
- Listings sometimes add letters to the end of the part number. Make sure the
  base number matches one of the two above.

::: warning Only these two boards
SonosESP will not run on other ESP32 boards, or on other touchscreens that look
similar. The screen, touch and Wi-Fi chips on these two boards are what the
firmware is built for.
:::

## Which size should I get?

Either. Both get the same features and the same updates, from the same
firmware.

- **The 4-inch** is the compact one. It suits a bedside table, a desk or a
  shelf, and there is a 3D-printable stand for it (see
  [Stands and mounting](#stands-and-mounting)).
- **The 7-inch** gives the artwork and lyrics more room, and is easier to read
  from across a kitchen or living room.

The interface is landscape on both. (The 4-inch screen is physically a portrait
panel; the firmware turns it on its side.)

## The 7-inch: board versions and the sticker

GUITION have changed the 7-inch twice without changing its part number, so
there are a few versions in circulation. You don't need to know which one you
have before you buy. It only matters when you install, and the
[installer](/guide/install) asks you then.

The easiest way to tell is the **label on the board**, which often ends in a
version number:

| Sticker says | What it is | Pick this in the installer |
|---|---|---|
| **-V2**, or no V-number | Board V1 or V2, with an ESP32-P4 v1.x chip | **Board V1 or V2** |
| **-V3** (also called **P4V3X**) | Board V3, with a newer ESP32-P4 v3.x chip | **Board V3 (P4V3X)** |

Two things that catch people out:

- **"V2" is the board, not the chip.** There is no v2 chip. A V2 board has a v1.x
  chip and takes the normal build.
- **The sticker is a strong hint, not proof.** One v3.x board has been reported
  with no label at all. If you are unsure, pick **Board V1 or V2**. If the screen's
  backlight never comes on, it is a V3: install the other build over the top.
  Nothing is damaged by trying.

The V1 and V2 boards also have different LCDs. You don't need to know which,
because on first boot the 7-inch shows colour bars and asks
**"Can you read this?"**. If the picture looks right, tap **Looks good**. If it
is striped or blank, just wait: after 20 seconds it restarts and tries the other
setting. More in
[Troubleshooting](/TROUBLESHOOTING#_7-inch-screen-stripes-or-blank-after-flashing).

::: info Not yet tested on a V3 7-inch
The build for V3 7-inch boards has not yet been run on one. If you have a V3,
please let us know how it goes in a
[GitHub issue](https://github.com/OpenSurface/SonosESP/issues).
:::

The 7-inch also has an Ethernet socket. SonosESP does not use it: the panel
connects over Wi-Fi only.

## The 4-inch: chip revisions

Newer 4-inch boards can also carry the ESP32-P4 v3.x chip, which needs its own
build. We don't have a sticker guide for the 4-inch, so the installer asks you
to choose
**Revision v1.x or older** (every panel sold up to late 2026, and the right pick
if you are unsure) or **Revision v3.x**. If the backlight never comes on after
installing, it is a v3.x board: install the other one over the top.
[Troubleshooting](/TROUBLESHOOTING#black-screen-from-the-very-first-install-esp32-p4-rev-3-x)
has other ways to tell.

## What else you need

- **A USB-C cable that carries data.** Many USB-C cables only charge, and they
  look identical. If the board never shows up on your computer, the cable is a
  likely culprit. You need this for the first install only.
- **A computer with Chrome, Edge or Opera.** These browsers can talk to a board
  over USB. Firefox, Safari and phone browsers can't. See
  [Install](/guide/install).
- **2.4 GHz Wi-Fi.** The panel's Wi-Fi chip does not do 5 GHz. Most home routers
  offer both, so this is usually fine.
- **At least one Sonos speaker on the same network.** The panel finds your
  speakers on your home network. Guest networks, and routers that keep devices
  apart from each other, get in the way.
- **USB-C power where the panel will live.** After the first install it just
  needs power over USB-C.

You do not need a Sonos account on the device, or any app on your computer.

## Stands and mounting

The repository has a 3D-printable desk stand for the 4-inch (4.3-inch) board in
STL and 3MF format, in the
[3D_Files folder](https://github.com/OpenSurface/SonosESP/tree/main/3D_Files).
There is no official stand or wall mount for the 7-inch yet.

For ideas, here are two community builds, shared by @johnhenrick3-cpu:

![A 4-inch SonosESP Sonos display on a bedside table](/community/bedside.jpg)
*Bedside table, with a Sonos Ray and two Symfonisk lamps
([#94](https://github.com/OpenSurface/SonosESP/issues/94))*

![A 7-inch SonosESP Sonos controller on a kitchen table](/community/kitchen-7in.jpg)
*Kitchen table, 7-inch, with a Sonos Move 2
([#95](https://github.com/OpenSurface/SonosESP/issues/95))*

Built one yourself? [Share a photo](https://github.com/OpenSurface/SonosESP/issues/new?template=showcase.yml).

## The technical details

For the curious, here is what is on each board:

| | 4-inch (JC4880P443C) | 7-inch (JC1060P470C) |
|---|---|---|
| Display | ST7701, MIPI-DSI. Native 480 × 800 portrait, rotated to 800 × 480 | JD9165, MIPI-DSI. Native 1024 × 600 landscape |
| Touch | GT911 capacitive | GT911 capacitive |
| Processor | ESP32-P4, dual-core RISC-V | ESP32-P4, dual-core RISC-V |
| Wi-Fi | ESP32-C6 co-processor over ESP-Hosted (SDIO) | ESP32-C6 co-processor over ESP-Hosted (SDIO) |
| Flash / PSRAM | 16 MB / 32 MB | 16 MB / 32 MB |
| Lowest dimmed brightness | 1% | 5% |

There are four firmware builds in each release: 4-inch, 4-inch for v3.x chips,
7-inch, and 7-inch for V3 boards. The v1.x and v3.x chips lay out their memory
differently, so one file cannot serve both. Once installed, the panel always
updates itself with the build that matches its own screen and chip.
