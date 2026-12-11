---
title: Player themes and clock faces
description: SonosESP has three now-playing themes and five clock faces. See what each looks like, how to switch, and how to turn on the clock screensaver, which starts off.
---

# Themes and clock faces

SonosESP gives you two things to choose: the **player theme**, which is how
the now-playing screen looks, and the **clock face**, which is what you see
when the panel is resting. You can change either at any time and it applies
straight away.

## Player themes

To switch, tap the **gear** on the player, stay on **General**, and use
**Player appearance** in the **Theme** card. There are three:

| Theme | What it looks like |
|---|---|
| **Amber** *(default)* | A flat, warm panel. The artwork runs down the left with a shelf beneath it, and every control stays visible on the right |
| **SonosESP** | The original. Blurred album art fills the whole screen behind the player |
| **Immersive** | Full-bleed colour, an oversized title and large lyrics |

All three have play and pause, skip, volume, the **Sleep** button, and a
battery level when the selected speaker is a portable one. Amber and SonosESP
also have shuffle and repeat buttons on the player. Immersive keeps its
controls to a minimum: shuffle is in the **Queue** drawer, and there's no
repeat button.

### Amber

The shelf under the artwork shows one of three things: what's **next up**,
the current line of **synced lyrics**, or a small **clock**. Lyrics are on by
default. For the clock, turn on **Show a clock on the player** in
**Settings → General → Lyrics & clock**. The two switches take turns:
turning one on turns the other off. With both off, the shelf shows Next up.

### SonosESP

The blurred backdrop is made from the current album art. If you'd rather
have a plain background, turn off **Blurred album art** in
**Settings → Display → Player background**. The hint on that switch says
"Classic theme only", which is the old name for this theme. Amber and
Immersive paint their own backgrounds, so the switch does nothing there.

This theme also has a sources button on the player, a shortcut to
[Music sources](/guide/sources).

### Immersive

Built around a big lyric stage. A row of small round buttons along the top
holds settings, the queue, an **LRC** marker that lights up when synced lyrics
were found for the song, and the battery level.

::: tip Looking for Ambient?
Ambient was removed in v2.0.0. Amber covers what it was for: a flat panel
with the lyrics kept off the artwork. A panel that was set to Ambient
switches to Amber when it updates. Every other theme keeps its setting.
:::

## Queue, Rooms and Sleep

These open **over** the player instead of replacing it, so the controls stay
in reach. Tap outside one to close it.

- **Queue** slides in from the right. Tap a track to play it. The footer has
  **Shuffle** and **Clear**. Clear asks you to tap again before it does
  anything, because it empties the queue for everyone using that speaker.
- **Rooms** lists every speaker found, with the selected one's volume right
  there. On Amber, tap the room pill. On SonosESP, tap the back arrow at the
  top left. Immersive has no Rooms button, so switch speakers in
  **Settings → Speakers** there.
- **Sleep** offers 15, 30, 45, 60 or 90 minutes. While a timer runs, it shows
  the minutes left, with **+15** to add time and **Turn off** to cancel. It
  uses the speaker's own sleep timer, so a timer set from the Sonos app or by
  voice shows up here too.

## The clock screensaver

When the panel is resting it can show a large clock, with the weather and
an optional photo behind it, instead of the player. Think of it as a bedside or
kitchen clock that knows what's playing.

::: warning The clock is off until you turn it on
Out of the box the panel stays on the player. To use the clock, go to
**Settings → Clock** and set **Activate clock**.
:::

**Activate clock** decides when the clock appears. Each option waits for the
**Inactivity timeout** (1 to 60 minutes, 5 by default) since you last touched
the screen:

| Setting | When the clock appears |
|---|---|
| **Disabled** *(default)* | Never |
| **On inactivity** | After the timeout, whether or not music is playing |
| **When paused** | After the timeout, only while nothing is playing |
| **When stopped** | After the timeout, only when nothing is loaded at all |

Touch the screen to go back to the player. With **When paused** or **When
stopped**, the clock also closes by itself when music starts.

::: tip Check your time zone
The clock starts on UTC. Pick your zone in
**Settings → Clock → Time Zone**, and turn on **12-hour format** in the same
screen if you prefer it.
:::

### Clock faces

Choose a face with **Face**, in the **Display** card of **Settings → Clock**.
There are five, listed here in the order the menu shows them:

| Face | What it looks like |
|---|---|
| **StandBy** | Oversized overlapping digits, tinted from the album art |
| **Orbit** | A light clock with a live sun-path arc and a temperature curve |
| **Monolith** | Hours stacked over minutes, with a column of details |
| **Horizon** | A centred clock over a soft glow, with a 6-hour forecast |
| **Amber** *(default)* | A warm, flat clock with the weather, the forecast and the paused track |

With a sleep timer running, the Amber face tells you when the music will
stop, for example **UNTIL 22:15**.

### Photo background

Every face can sit on a photo. The photos are Bing's daily photography,
fetched over the internet. In **Settings → Clock → Photo Background** you can:

- turn **Enable photo background** on or off (it starts on);
- pick a **Photo region**: Shuffle all, or one of United States, United
  Kingdom, Canada, Australia, India, Germany, France, Spain, Italy, Brazil,
  Japan or China. Each region has its own set of pictures;
- set how often it changes with **Photo refresh interval** (1 to 60 minutes,
  10 by default).

### Weather

The weather comes from Open-Meteo and needs no account or key. Set it up in
**Settings → Clock → Weather**:

- **Enable widget** turns it on or off (it starts on).
- **Location method** is one of **Auto-detect from IP**, **Predefined city**
  or **Custom coordinates**. Auto-detect looks up a rough location from your
  internet connection. If you'd rather it didn't, pick a city or enter
  coordinates. [PRIVACY.md](https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md)
  explains exactly what is sent.
- **Temperature unit** switches between Celsius and Fahrenheit.

### Dimming at night

The screen's brightness, auto-dim and night hours live in
**Settings → Display**, not here. Night hours there are for the screen only.
They have nothing to do with Sonos's Night Sound. When the clock is up at
night, your first touch just brightens the screen, so you can read it
without leaving the clock.
