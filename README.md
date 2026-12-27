<div align="center">

# SonosESP

**A touchscreen Sonos controller you build yourself from a ready-made ESP32-P4 panel.**

No soldering and no code. Plug a GUITION 4-inch or 7-inch touchscreen into your computer, install SonosESP from your browser, and it becomes a Sonos remote and now-playing display with album art, synced lyrics, multi-room control and six clock faces.

### [Install in your browser](https://opensurface.github.io/SonosESP/) &nbsp;·&nbsp; [Read the guide](https://opensurface.github.io/SonosESP/guide/features) &nbsp;·&nbsp; [What's new](https://opensurface.github.io/SonosESP/changelog)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![GitHub Downloads (all releases)](https://img.shields.io/github/downloads/OpenSurface/SonosESP/total?style=flat-square&logo=github&label=Downloads)](https://github.com/OpenSurface/SonosESP/releases)
[![GitHub Release](https://img.shields.io/github/v/release/OpenSurface/SonosESP?style=flat-square&logo=github&label=Latest%20Release)](https://github.com/OpenSurface/SonosESP/releases/latest)
[![GitHub Stars](https://img.shields.io/github/stars/OpenSurface/SonosESP?style=flat-square&logo=github&label=Stars)](https://github.com/OpenSurface/SonosESP/stargazers)

[![Panels running SonosESP](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fpizza.goatcounter.com%2Fcounter%2FTOTAL.json&query=%24.count_unique&style=for-the-badge&color=ff8c00&label=Panels%20running%20SonosESP)](https://opensurface.github.io/SonosESP/)

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20the%20project-ff5e5b?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/pizzapasta)

</div>

![SonosESP on a 4-inch ESP32-P4 panel: the Aura player, which takes its colours from the album cover, with the cover on the left and the track, playback controls and volume on the right](docs/public/aura/hero.webp)

<div align="center">

[Features](#features) · [Hardware](#hardware) · [Install](#installation) · [Setup](#first-time-setup) · [Library](#music-sources) · [Themes](#player-themes) · [Clock](#clock-faces) · [Updating](#updating) · [FAQ](#faq) · [Troubleshooting](docs/TROUBLESHOOTING.md) · [Contributing](#contributing)

</div>

## Three steps to music

<table>
  <tr>
    <th width="33%">1. Get a panel</th>
    <th width="33%">2. Install from your browser</th>
    <th width="33%">3. Set it up on the screen</th>
  </tr>
  <tr>
    <td valign="top">A GUITION <b>JC4880P443C</b> (4-inch) or <b>JC1060P470C</b> (7-inch), and a USB-C cable that carries data.</td>
    <td valign="top">Open the <a href="https://opensurface.github.io/SonosESP/">web installer</a> in Chrome, Edge or Opera and click <b>Connect and install</b>. Writing takes about a minute.</td>
    <td valign="top">Join your Wi-Fi, pick a room and press play.</td>
  </tr>
  <tr>
    <td align="center"><a href="#hardware">Which panel?</a></td>
    <td align="center"><a href="#installation">Step by step</a></td>
    <td align="center"><a href="#first-time-setup">First-time setup</a></td>
  </tr>
</table>

Everything after that, including updates, happens on the screen. There is no account, no app and nothing to sign in to.

## A look around

<table>
  <tr>
    <td width="33%"><img src="docs/public/aura/lyrics.webp" alt="Synced lyrics as a reel over the album cover, with the current line bright and the next lines dimmed"/></td>
    <td width="33%"><img src="docs/public/aura/library-pins.webp" alt="The Library with a pinned favourite at the top, above tiles for Favorites, Sonos Playlists and Internet Radio, and the playing track along the bottom"/></td>
    <td width="33%"><img src="docs/public/aura/queue.webp" alt="The queue drawer over the player: the track list with the playing track marked, and Shuffle and Clear buttons under it"/></td>
  </tr>
  <tr>
    <td align="center"><sub>Synced lyrics over the cover</sub></td>
    <td align="center"><sub>The Library, with a pinned favourite</sub></td>
    <td align="center"><sub>The queue</sub></td>
  </tr>
  <tr>
    <td width="33%"><img src="docs/public/aura/rooms.webp" alt="The Rooms drawer: the room this panel controls with its volume, and a button to find the other speakers"/></td>
    <td width="33%"><img src="docs/public/aura/sleep-timer.webp" alt="The sleep timer drawer over the player: presets of 15, 30, 45, 60 and 90 minutes, and a note that a timer set by voice or in the Sonos app shows up here too"/></td>
    <td width="33%"><img src="docs/public/aura/clock-orbit-photo.webp" alt="The Orbit clock face over a photo background: clock hands inside a ring that shows the track's progress"/></td>
  </tr>
  <tr>
    <td align="center"><sub>Rooms</sub></td>
    <td align="center"><sub>The sleep timer</sub></td>
    <td align="center"><sub>One of six clock faces</sub></td>
  </tr>
</table>

These are captures of the real screen, not mock-ups. The colours come from the album cover that is playing.

## Features

SonosESP is a dedicated Sonos remote that sits on a shelf, a desk or a bedside table and shows what is playing. It talks to your speakers directly over your home network, so there is nothing to sign in to.

> **New in 2.7.0:** the panel in Danish, Dutch, French and German, with a simple way to [add your own language](#languages), and covers for Telmore Musik. 2.7.1 brings back covers for Amazon Music. Every release is on the [What's new page](https://opensurface.github.io/SonosESP/changelog).

### Playing music

- **The basics.** Play and pause, skip, go back, shuffle, repeat, volume and mute. Drag the progress bar to jump around in a track, or swipe left or right on the album cover to skip to the next or previous track.
- **A Library that matches your system.** Browse Favorites, Sonos Playlists, internet radio, your music library and shares, and Line-In. See [Music sources](#music-sources).
- **Streaming without a sign-in.** Favorites and playlists from Spotify, Apple Music and other services play straight from the panel, because your speakers already hold the logins.
- **Pinned favourites.** Pin up to six with the star in **Library → Favorites**. They sit at the top of the Library and, on Aura with nothing loaded, on the player itself.
- **A queue you can build.** Tap the queue icon at the end of the line under the cover to open the queue drawer. It has Shuffle and Clear, and Clear asks "Sure?" first. Library rows for playlists, albums and tracks have **Add to queue** and **Play next** buttons. Play next shows only while the queue is playing and shuffle is off.
- **A sleep timer.** The timer button under the volume has 15, 30, 45, 60 and 90 minute presets. While it runs it shows the minutes left and when the music stops, with presets to change it and Turn off. It uses the speaker's own timer, so one you set by voice or in the Sonos app shows up here too.
- **TV and line-in.** TV audio from a soundbar and line-in get their own look, with the input named over the cover.

### Rooms and speakers

- **Rooms.** Tap the room name at the top of the player to open **Rooms**: switch rooms, and set the volume of the group you control. When your room is in a group, the Aura Rooms drawer also has a slider for each room of the group.
- **Grouping.** Group speakers from the same list: **+** adds a room to your group, **−** takes it out, and **Ungroup** splits the group. **Settings → Speakers** has the same list.
- **Battery levels.** Portables such as Move and Roam show their charge: green from 50%, yellow from 20%, red and blinking below that.
- **Rooms, not boxes.** Bonded Subs, surrounds and the hidden half of a stereo pair stay out of the speaker list.

### On the screen

- **Aura.** Album art, and since 2.5.0 the **Aura** look: one colour from the cover repaints the whole screen (the player, the drawers, the clock and Settings) and fades to the next on a track change. Immersive fills the screen with the cover's colour; Amber keeps its own warm palette. See [Player themes](#player-themes).
- **Synced lyrics.** From [LRCLIB](https://lrclib.net/), shown on Aura as a reel over the cover that slides line by line. No API key needed.
- **Six clock faces.** Aura, Sleeve, Almanac, Tuner, Orbit and Hairline, for when the panel is resting. Each face has its own **Now playing**, **Weather**, **Photo background** and **Low light at night** switches, and the clock can stay up when music starts. See [Clock faces](#clock-faces).
- **Dimming and night mode.** Auto-dim after a quiet spell, and a night mode that keeps the screen darker or off between two times.
- **Five languages.** English, Danish, Dutch, French and German, in **Settings → System → Language**. See [Languages](#languages).
- **Accented letters.** Titles and artists display properly, including Polish, Czech, Hungarian, Turkish and Romanian letters (Beyoncé, Björk, Sigur Rós, Łódź).
- **Tidy song titles.** On by default, in **Settings → Appearance**. It hides tags such as "- Remastered 2011" at the end of a title.

### Looking after itself

- **Updates on the panel.** OTA (over-the-air) updates on a Stable or Nightly channel. Interrupted downloads pick up where they stopped, and a bad update rolls itself back. An optional **Install updates automatically** switch (off by default, Stable only) installs overnight. See [Updating](#updating).
- **A restart history.** **Settings → System → Recent restarts** lists the last eight restarts and why each happened. See [Troubleshooting](docs/TROUBLESHOOTING.md#the-panel-restarted-on-its-own).

The [full feature list](https://opensurface.github.io/SonosESP/guide/features) on the docs site goes into more detail.

## Community builds

Real SonosESP installs, sent in by people who built one.

<!-- showcase-start -->

<table>
  <tr>
    <td align="center" width="50%">
      <a href="https://github.com/OpenSurface/SonosESP/issues/97"><img src="docs/public/community/brennan-b3.jpg" width="380" alt="4-inch SonosESP Sonos display next to a Brennan B3 jukebox"/></a><br>
      <sub><b>Living room · Brennan B3 Jukebox</b><br>Sonos Beam 2 + 2 Symfonisk frames · <a href="https://github.com/johnhenrick3-cpu">@johnhenrick3-cpu</a></sub>
    </td>
    <td align="center" width="50%">
      <a href="https://github.com/OpenSurface/SonosESP/issues/96"><img src="docs/public/community/brennan-b2.jpg" width="380" alt="4-inch SonosESP now-playing screen next to a Brennan B2 jukebox"/></a><br>
      <sub><b>Living room · Brennan B2 Jukebox</b><br>Sonos Era 300 · <a href="https://github.com/johnhenrick3-cpu">@johnhenrick3-cpu</a></sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <a href="https://github.com/OpenSurface/SonosESP/issues/95"><img src="docs/public/community/kitchen-7in.jpg" width="380" alt="7-inch SonosESP Sonos controller on a kitchen table"/></a><br>
      <sub><b>Kitchen table · 7&quot; variant</b><br>Sonos Move 2 · <a href="https://github.com/johnhenrick3-cpu">@johnhenrick3-cpu</a></sub>
    </td>
    <td align="center" width="50%">
      <a href="https://github.com/OpenSurface/SonosESP/issues/94"><img src="docs/public/community/bedside.jpg" width="380" alt="4-inch SonosESP on a bedside table"/></a><br>
      <sub><b>Bedside table</b><br>Sonos Ray + 2 Symfonisk lamps · <a href="https://github.com/johnhenrick3-cpu">@johnhenrick3-cpu</a></sub>
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2"><em>Want yours featured?</em> <a href="https://github.com/OpenSurface/SonosESP/issues/new?template=showcase.yml">Share a photo</a></td>
  </tr>
</table>

<!-- showcase-end -->

More builds and casual sharing in [Show and tell](https://github.com/OpenSurface/SonosESP/discussions/categories/show-and-tell).

## Hardware

SonosESP runs on two GUITION touchscreen boards. Both run it from the same code, with the same features; each gets its own build. Other ESP32 boards are not supported.

| | **4-inch** | **7-inch** |
|---|---|---|
| **Part number to search for** | **JC4880P443C** (sold as 4.3"; you may also see JC4880P443C_I_W) | **JC1060P470C** (also listed as JC1060P470C_I_W_Y) |
| **Screen** | 800×480 | 1024×600 |
| **Size** | The compact one | A bigger screen |
| **Choices in the installer** | Revision v1.x or older, or Revision v3.x | Board V1 or V2, or Board V3 (P4V3X) |
| **Desk stand to print** | In [`3D_Files/`](3D_Files/) (STL and 3MF) | None in this repository |

You also need:

- **A USB-C cable that carries data.** Charge-only cables will not work.
- **Chrome, Edge or Opera on a desktop or laptop.** Firefox, Safari and phone browsers cannot flash the board.
- **A 2.4 GHz Wi-Fi network**, with at least one Sonos speaker on the same network.

![GUITION JC4880P443C, the 4-inch ESP32-P4 touchscreen board SonosESP runs on](docs/public/panel.webp)

<details>
<summary><b>Full specs</b></summary>

| | **4-inch** | **7-inch** |
|---|---|---|
| **Board** | GUITION JC4880P443C | GUITION JC1060P470C |
| **Display** | ST7701, MIPI DSI (a fast serial display link). A 480×800 portrait panel, rotated in software to an 800×480 landscape UI | JD9165, MIPI DSI. 1024×600 landscape |
| **Touch** | GT911 capacitive | GT911 capacitive |
| **Processor** | ESP32-P4, dual-core RISC-V | ESP32-P4, dual-core RISC-V |
| **Wi-Fi** | A separate ESP32-C6 chip (2.4 GHz), driven through Espressif's ESP-Hosted | A separate ESP32-C6 chip (2.4 GHz), driven through Espressif's ESP-Hosted |
| **Flash / PSRAM** (storage / extra memory) | 16 MB / 32 MB OPI | 16 MB / 32 MB OPI |
| **Connector** | USB-C | USB-C |

- The 7-inch board has an Ethernet port, but SonosESP does not use it. The panel is Wi-Fi only.
- GUITION have shipped two different LCDs under the 7-inch part number. On first boot the panel shows colour bars and asks "Can you read this?". Tap **Looks good** if it does. If the picture is wrong, just wait: after 20 seconds it restarts and tries the other setting. See [Troubleshooting](docs/TROUBLESHOOTING.md#7-inch-screen-stripes-or-blank-after-flashing).
- Newer boards of both sizes carry ESP32-P4 rev 3.x silicon, which needs its own build. The installer asks which you have (see below), and updates pick the right build automatically after that.
- The 7-inch V3 build has not been tested on a real V3 board yet. If you have one, please [report how it goes](https://github.com/OpenSurface/SonosESP/issues).

</details>

More on choosing a board: [Hardware guide](https://opensurface.github.io/SonosESP/guide/hardware).

## Installation

1. Open the **[web installer](https://opensurface.github.io/SonosESP/)** in Chrome, Edge or Opera.
2. Choose your screen size.
3. Choose your board version:
   - **4-inch:** **Revision v1.x or older** (every panel sold up to late 2026) or **Revision v3.x**.
   - **7-inch:** go by the sticker on the board. **Board V1 or V2** if it shows "-V2" or no V-number; **Board V3 (P4V3X)** if it shows "-V3".
   - Not sure? Pick the first option. If the backlight never comes on afterwards, your board is the newer kind: install the other build over the top. Nothing is damaged.
4. Plug the board in with your USB-C data cable. **If no port shows up, try the board's other USB-C port**: it has two and only one talks to a computer.
5. Click **Connect and install**, pick the port, then choose **Install**. The installer offers to erase the board first. That is fine on a first install; if you are reinstalling and want to keep your settings, leave it unticked.
6. Writing takes about a minute. Then the panel restarts (unplug it and plug it back in if it does not). The first boot can take up to 30 seconds before anything appears.

## First-time setup

On a 7-inch you may see the colour-bar screen first (see [Hardware](#hardware)). After that, a boot screen checks **Display**, **Wi-Fi** and **Speakers**. On a fresh install Wi-Fi says *Not configured*, which is expected, and then the Aura player shows *Wi-Fi is not set up*, with **Set up Wi-Fi** and **Wi-Fi settings** buttons. (If a saved Wi-Fi is down it says *Wi-Fi is not connected* and the button reads **Choose Wi-Fi**.)

1. **Join your Wi-Fi.** Tap **Set up Wi-Fi**. The network list opens already scanning. Pick your network, type the password on the on-screen keyboard and tap **Connect**. On Immersive or Amber, use the **gear**, then **Network**, **Change**, then **Scan**.
2. **Find your speakers.** After a join from **Set up Wi-Fi**, the panel searches by itself for about 20 seconds and opens **Rooms**: tap the room you want to control. If it finds none, tap **Search again**, on the *No speakers found* screen or in **Settings → Network**.
3. **Play something.** Tap **Open library** or **Favorites** on the player (**Favorites** opens your Favorites list), pick something, and you are done.

Two things worth setting while you are in there:

- **Your time zone.** It is set to *Automatic*, which uses the weather lookup (Weather on, Location on *Where I am*) and shows UTC until it has a zone. Otherwise pick yours in **Settings → Clock → Time zone**.
- **The clock.** It is off until you set **Settings → Clock → Show the clock** to *When music stops* or *Always* (the default is *Never*). For a panel that rests on the clock, choose *Always*.

Your Wi-Fi details and settings are saved on the panel and survive restarts and updates. Next time it starts, it reconnects to the speaker you picked by itself.

If Wi-Fi will not connect or no speakers appear, the usual reasons are a 5 GHz-only network, a guest network, or a router setting that keeps devices apart. [Troubleshooting](docs/TROUBLESHOOTING.md) walks through each one.

## Music sources

The **Library** shows what your household actually has. Open it with the Library button beside the room name on the player, or with **Open library** or **Favorites** when nothing is playing. It asks your speaker what it has rather than using a fixed list, so what you see matches your system.

| Source | What is in it |
|---|---|
| **Favorites** | Everything saved in the Sonos app, including streaming-service playlists and mixes |
| **Sonos Playlists** | Your saved queues |
| **Internet Radio** | Radio stations and shows |
| **Music Library** | Artists, albums, genres, composers, tracks and imported playlists from your network share |
| **Music Shares** | The network (SMB/NAS) shares Sonos has indexed |
| **Line-In** | The analogue input, on players that have one |

Folders nest as deep as they go, with a back arrow so you can always step out. Long lists load in pages with **Load more**. The queue is not in the Library: it has its own drawer on the player, though playlist, album and track rows have **Add to queue** and **Play next** buttons. In **Favorites**, the star on a row pins it (up to six).

**Streaming services:** anything you have saved in the Sonos app plays from the panel, with no sign-in on the device. You cannot search a service's whole catalogue from the panel; add what you want in the Sonos app and it shows up here. More in the [music sources guide](https://opensurface.github.io/SonosESP/guide/sources).

## Player themes

Pick one in **Settings → Appearance**: tap one of the three tiles at the top.

| Theme | Look |
|---|---|
| **Aura** *(default)* | Colour from the cover. One colour from the album art repaints the whole screen. The cover sits on the left with the clock or the next track under it; the controls are on the right |
| **Immersive** | The cover fills the room: full-bleed colour, an oversized title and large lyrics |
| **Amber** | Warm and flat. Artwork down the left with a shelf underneath for the next track, the current lyric or an optional clock; every control always visible on the right |

![Settings, Appearance: the three theme tiles, Aura, Immersive and Amber, with the Colour choice under them](docs/public/aura/settings-appearance.webp)

All three have the sleep timer and the battery indicator. Aura replaced the old SonosESP theme in 2.5.0; a panel that used it opens on Aura.

## Clock faces

The clock is off by default. Turn it on in **Settings → Clock → Show the clock**, and choose a look under **Face**, which shows a preview of each. *When music stops* gives you the player, with lyrics, while music plays and the clock once it stops. *Always* brings the clock even with music on, and with the face's **Now playing** switch on it shows what is playing. **After** sets how long the panel waits, from 1 to 60 minutes. It only comes up over the player, never over Settings, the Library or an open drawer.

| Face | Look |
|---|---|
| **Aura** *(default)* | A heavy hour and a light minute, in the cover's colour |
| **Sleeve** | The cover fills half the screen, the time beside it |
| **Almanac** | The day as a sun arc, with the forecast on it |
| **Tuner** | Warm hi-fi bands with a needle. Matches the Amber player |
| **Orbit** | Clock hands inside a ring that is the track |
| **Hairline** | A light time and one thin line |

<table>
  <tr>
    <td width="33%"><img src="docs/public/aura/clock-aura.webp" alt="The Aura clock face: a heavy hour and a light minute, the date and the weather above, the playing track and play controls at the bottom"/></td>
    <td width="33%"><img src="docs/public/aura/clock-sleeve.webp" alt="The Sleeve clock face: the album cover fills the left half, the time, the date, the weather and play controls beside it"/></td>
    <td width="33%"><img src="docs/public/aura/clock-almanac.webp" alt="The Almanac clock face: the time under the day's sun arc, with the coming hours' temperatures marked on the arc and the track at the bottom"/></td>
  </tr>
  <tr>
    <td align="center"><sub>Aura</sub></td>
    <td align="center"><sub>Sleeve</sub></td>
    <td align="center"><sub>Almanac</sub></td>
  </tr>
  <tr>
    <td width="33%"><img src="docs/public/aura/clock-tuner.webp" alt="The Tuner clock face: amber digits over two hi-fi scales, one for the day and one for the track, each with a needle, and the weather underneath"/></td>
    <td width="33%"><img src="docs/public/aura/clock-orbit.webp" alt="The Orbit clock face: clock hands inside a ring that shows the track's progress, with the date, the weather and the track beside it"/></td>
    <td width="33%"><img src="docs/public/aura/clock-hairline.webp" alt="The Hairline clock face: a light time over one thin line, with the date and the weather above and the track below"/></td>
  </tr>
  <tr>
    <td align="center"><sub>Tuner</sub></td>
    <td align="center"><sub>Orbit</sub></td>
    <td align="center"><sub>Hairline</sub></td>
  </tr>
</table>

Each face has four switches of its own, under **Face** in **Settings → Clock**. The face rearranges itself around what is switched off.

- **Now playing**: the cover, the track and play controls.
- **Weather**: the temperature and forecast, from [Open-Meteo](https://open-meteo.com/). It also needs the **Weather** switch further down the Clock page.
- **Photo background**: Bing's daily photo behind the face.
- **Low light at night**: a dim red version during the **Night mode** hours. Night mode has to be on in **Settings → Screen**.

All but Photo background start on. Here is Aura with the switches changed:

<table>
  <tr>
    <td width="33%"><img src="docs/public/aura/clock-aura-minimal.webp" alt="The Aura face with Now playing and Weather off: only the time and the date"/></td>
    <td width="33%"><img src="docs/public/aura/clock-aura-night.webp" alt="The Aura face in low light at night: the time and the date in dim red on black"/></td>
    <td width="33%"><img src="docs/public/aura/clock-aura-photo.webp" alt="The Aura face with Photo background on: the time, the weather and the track over a photo of a river at dusk"/></td>
  </tr>
  <tr>
    <td align="center"><sub>Now playing and Weather off</sub></td>
    <td align="center"><sub>Low light at night</sub></td>
    <td align="center"><sub>Photo background on</sub></td>
  </tr>
</table>

The play controls on the faces work without leaving the clock; tap anywhere else to go back to the player. If music starts while the clock is up, for example from the Sonos app, *When music stops* goes back to the player and *Always* keeps the clock. Only music and radio count: TV audio and line-in count as stopped, so the TV never switches the panel to the player. During the night hours set under **Settings → Screen → Night mode**, music never brings the player back by itself.

More about the clock, including how its settings moved over from older versions, is in the [themes guide](https://opensurface.github.io/SonosESP/guide/themes#the-clock-screensaver).

## Languages

The panel starts in English. Choose another language in **Settings → System → Language**; the panel restarts to change it, and your speakers keep playing.

| Language | File |
|---|---|
| English | [`en.json`](translations/en.json) |
| Dansk (Danish) | [`da.json`](translations/da.json) |
| Deutsch (German) | [`de.json`](translations/de.json) |
| Français (French) | [`fr.json`](translations/fr.json) |
| Nederlands (Dutch) | [`nl.json`](translations/nl.json) |

City names and a few technical lines during an update stay in English.

**Add yours, no programming needed.** Each language is one text file in [`translations/`](translations/):

1. Copy `en.json` to a file named after your language, such as `sv.json` for Swedish.
2. Put the language's own name on the first line, and translate the right side of each line.
3. Open a pull request. A check points out anything too long or broken, and the build adds the language to the menu by itself.

You can send an unfinished file: texts you leave in English show in English. Corrections to the current translations are just as welcome, because not all of them have been checked by a native speaker. The [translation guide](https://opensurface.github.io/SonosESP/guide/translate) has the details, and there is a [form](https://github.com/OpenSurface/SonosESP/issues/new?template=translation.yml) if you would rather not edit files.

## Updating

Once SonosESP is installed you never need to plug the panel into a computer again. Open **Settings → System** and tap **Check now**, then **Install update**. When a new version is out, the panel also shows a small popup, *Version X is ready*; tap **Update** on it to go straight to Settings → System.

- **Channels:** choose **Stable** or **Nightly** in **Settings → System → Channel**. Nightly gets changes first and can break.
- **The right build, automatically:** the panel downloads the build for its own screen size and chip revision. A build for the wrong chip revision is refused at the end of the download and never activated, so your panel keeps running its current version.
- **Interrupted downloads resume** from where they stopped, so `Resuming from 47%…` means it is working. The finished download is checked against the SHA-256 checksum GitHub publishes for it.
- **Automatic installs:** **Install updates automatically** in **Settings → System** is off by default. When on, it installs a Stable version between 03:00 and 05:00, once the release is at least three days old and nothing is playing. Each version is tried once.
- **A safety net:** after an update the new version runs on trial for its first minute. If it crashes or hangs in that time, the panel goes back to the version it had.

If an update fails, see [Troubleshooting](docs/TROUBLESHOOTING.md#updates-fail-or-stop-partway). More in the [updating guide](https://opensurface.github.io/SonosESP/guide/updates).

## Privacy

SonosESP has no account and no cloud of its own. What it does send is small:

- **A start-up count.** About 90 seconds after it starts, the panel sends one anonymous "panel started" count carrying only the firmware version and screen size.
- **A rollback report.** If an update ever fails and rolls back, it sends one more count saying which version failed.

No device ID, Wi-Fi name or music information is sent. You can switch both counts off in **Settings → System → Count this panel**.

Everything else the panel fetches (lyrics, weather, clock photos, album art and updates) it asks for directly from those services. If the weather location is left on **Where I am** (the default), it looks that up from your IP address. [PRIVACY.md](PRIVACY.md) lists every request in plain English.

## FAQ

<details>
<summary><b>Do I need to solder or write code?</b></summary>

No. The GUITION boards are complete touchscreens with a USB-C port. You install SonosESP from your browser and set it up on the screen.

</details>

<details>
<summary><b>Does it need my Sonos or Spotify login?</b></summary>

No. It controls your speakers over your home network, and your Sonos Favorites and playlists play because the speakers already hold the logins. There is no catalogue search on the panel.

</details>

<details>
<summary><b>Which build do I pick?</b></summary>

On the 4-inch, *Revision v1.x or older* unless you know you have a v3.x chip. On the 7-inch, go by the board sticker: *Board V1 or V2*, or *Board V3 (P4V3X)* if it says "-V3". If the backlight never comes on, install the other build; nothing is harmed. After that, updates choose correctly by themselves.

</details>

<details>
<summary><b>Why can't it see my Wi-Fi or my speakers?</b></summary>

The panel only does 2.4 GHz, it cannot join hidden networks or ones with a sign-in page (captive portals), and it has to be on the same network as your Sonos. Guest networks and "client isolation" router settings block it from finding speakers.

</details>

<details>
<summary><b>Will updating wipe my settings?</b></summary>

No. Wi-Fi, speakers and every setting survive updates and restarts. They are only cleared if you erase the board, for example by ticking the erase option when reinstalling from the browser.

</details>

<details>
<summary><b>What can't it do yet?</b></summary>

There are no alarms, no EQ (bass, treble, loudness), no soundbar Night Sound or speech enhancement, no crossfade and no catalogue search. The Ethernet port on the 7-inch board is not used, and the panel cannot yet show its own battery level.

</details>

<details>
<summary><b>Can the clock stay up while music plays?</b></summary>

Yes. Every face can show the track and play controls. Set **Settings → Clock → Show the clock** to *Always*, and **After** to 1 minute for a panel that rests on the clock.

</details>

<details>
<summary><b>Is the screen in other languages?</b></summary>

Yes: English, Danish, Dutch, French and German, in **Settings → System → Language**. You can [add another](#languages) without programming. Song titles and artists with accented Western and Central European letters display correctly; Vietnamese, Cyrillic, Greek, Chinese, Japanese, Korean and right-to-left scripts are not covered yet.

</details>

<details>
<summary><b>Can I put it on a shelf or a wall?</b></summary>

Anywhere a USB-C cable can reach: the panel is powered over USB-C. For the 4-inch there is a 3D-printable desk stand in [`3D_Files/`](3D_Files/) (STL and 3MF).

</details>

## Troubleshooting

Board not showing up on your computer? Update stopping partway? Blank screen? **[docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)** covers the common problems and how to get a serial log.

The ones that catch people out most often:

- **The board has two USB-C ports** and only one talks to a computer. If nothing appears, try the other port first.
- **Wi-Fi is 2.4 GHz only.** If your router uses one name for both 2.4 and 5 GHz, that is a common reason setup fails.
- **Mesh routers** (Orbi, Deco, Eero and others) can take a while to let a new device in. The panel retries after 15 seconds and waits up to 45. If it says *Still trying in the background*, give it a minute before you check the password.

Still stuck? [Open an issue](https://github.com/OpenSurface/SonosESP/issues) and say which panel you have and which version it runs (it is shown at the top of **Settings → System**, and **About** there shows the screen size).

## Under the hood

SonosESP is open-source firmware that runs entirely on the panel. It finds and controls your speakers on your own network, and nothing sits between the two.

<details>
<summary><b>How it works</b></summary>

- **UI:** LVGL 9.6, with resolution-relative scaling (`ui_scale.h`) so one layout serves both panel sizes.
- **Tasks:** separate FreeRTOS tasks (independent jobs the chip runs side by side) for the UI, album art, lyrics, Sonos polling and touch sampling. All LVGL work happens on the UI thread, and shared state is mutex-protected.
- **Sonos:** speakers are found with SSDP (a "who is out there?" search on your network) and controlled with UPnP/SOAP, Sonos's local control interface, over HTTP on port 1400, all on your local network.
- **Images:** the ESP32-P4's hardware JPEG decoder, with software PNG and progressive-JPEG fallback and fixed-point bilinear scaling.
- **Memory:** PSRAM holds artwork, lyrics and photo buffers; internal RAM is kept for Wi-Fi and TLS.
- **Reliability:** network access is serialised behind layered defences for SDIO, the link between the main chip and the Wi-Fi chip, and updates run a trial boot with automatic rollback.

</details>

## Contributing

Contributions are welcome. Please read [CONTRIBUTING.md](.github/CONTRIBUTING.md) first. To help with a language, see [Languages](#languages); you do not need to write code.

Found a bug or have an idea? [Open an issue](https://github.com/OpenSurface/SonosESP/issues).

## Contributors

<a href="https://github.com/OpenSurface/SonosESP/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=OpenSurface/SonosESP" alt="SonosESP contributors" />
</a>

- [@BaileyLawson](https://github.com/BaileyLawson)
- [@johnhenrick3-cpu](https://github.com/johnhenrick3-cpu)
- [@freeformz](https://github.com/freeformz)

## Support

If SonosESP is useful to you, you can support its development on Ko-fi.

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support-ff5e5b?style=for-the-badge&logo=ko-fi)](https://ko-fi.com/pizzapasta)

## License

GPL-3.0-or-later, see [LICENSE](LICENSE), with two additional terms in [NOTICE](NOTICE):

- **Keep the credit.** Any copy or fork you share, modified or not, must keep "Based on SonosESP by OpenSurface" with a link to this repository, on its About screen and in its README. That holds however the copy was made, AI tools included.
- **Say it is modified.** A modified version must not be presented as the original SonosESP.

Releases up to 2.4.1 were MIT licensed and stay that way; the old text is in [LICENSES/MIT.txt](LICENSES/MIT.txt). Album covers and photos in the docs and screenshots are not covered by the license; see [docs/public/aura/README.md](docs/public/aura/README.md).

SonosESP is an independent project. It is not affiliated with or endorsed by Sonos, Inc., and "Sonos" is a trademark of Sonos, Inc., used here only to say which speakers it works with.

## Acknowledgments

- [LVGL](https://lvgl.io/), the embedded graphics library behind the UI
- [PlatformIO](https://platformio.org/), the build system and toolchain
- [LRCLIB](https://lrclib.net/), the free synced-lyrics API
- [Open-Meteo](https://open-meteo.com/), the free weather API, no key required
- [Bing](https://www.bing.com/), whose daily photos appear behind the clock
- [ESP Web Tools](https://esphome.github.io/esp-web-tools/), the browser-based installer
- The Sonos UPnP/SOAP community, for documenting the control interface

---

<div align="center">

[Install](https://opensurface.github.io/SonosESP/) · [Docs](https://opensurface.github.io/SonosESP/guide/features) · [Troubleshooting](docs/TROUBLESHOOTING.md) · [Report a bug](https://github.com/OpenSurface/SonosESP/issues) · [Request a feature](https://github.com/OpenSurface/SonosESP/issues)

</div>
