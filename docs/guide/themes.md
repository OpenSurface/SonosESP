---
title: Player themes and clock faces
description: SonosESP has three now-playing themes, led by Aura, which takes its colours from the album cover, and six clock faces, each with its own switches for the track, the weather, a photo and night. See what each looks like and how to switch.
---

# Themes and clock faces

SonosESP gives you two things to choose: the **player theme**, which is how
the now-playing screen looks, and the **clock face**, which is what you see
when the panel is resting. You can change either at any time and it applies
straight away.

## Player themes

To switch, tap the **gear** on the player. Settings opens on **Appearance**;
tap one of the three theme tiles at the top. There are three:

| Theme | What it looks like |
|---|---|
| **Aura** *(default)* | Colour from the cover. One colour from the album art repaints the whole screen, with the cover on the left and the controls on the right |
| **Immersive** | The cover fills the room: full-bleed colour, an oversized title and large lyrics |
| **Amber** | Warm and flat. The artwork runs down the left with a shelf beneath it, and every control stays visible on the right |

![Settings, Appearance: the Aura, Immersive and Amber theme tiles, with the Colour choice under them](/aura/settings-appearance.webp)

All three have play and pause, skip, volume, the sleep timer, and a battery
level when the selected speaker is a portable one. Aura and Amber also have
shuffle and repeat buttons on the player. Immersive keeps its controls to a
minimum: shuffle is in the **Queue** drawer, and there's no repeat button.

::: tip Where did the SonosESP theme go?
Aura replaced it in 2.5.0. A panel that was set to the SonosESP (Classic)
theme opens on Aura after the update, so there is nothing to do. The blurred
album-art background went with it. Ambient was removed earlier, in v2.0.0; a
panel that was set to Ambient switched to Amber.
:::

### Aura

![The Aura player: the album cover on the left with the time and weather under it, and the title, progress, playback controls and volume on the right](/aura/player.webp)

Aura is the default from 2.5.0. Across the top on the right are the
**room name**, which opens Rooms, the **Library** and the **gear**. Under
them are the title, artist and album, the progress bar, previous, play and
next, and the volume with mute. The bottom row has four buttons:
**shuffle**, **repeat**, **lyrics** and the **sleep timer**.

The line under the cover shows the time, the date and the weather, or the
next track if you turn **Clock on the player** off in
**Settings → Appearance**. The queue icon at its end opens the queue, and a
portable speaker's battery shows there too.

In **Settings → Appearance** you can also set:

- **Colour**: **From the cover** (the default) or **One fixed colour**, if
  you would rather the screen kept one look whatever is playing.
- **Synced lyrics**: on Aura the lyrics run as a reel over the cover. The
  current line is bright, the next ones are dimmed, and the reel slides up as
  the song moves on. In a long break three dots fill in until the next line.
  The lyrics button on the player switches the same setting.

![Synced lyrics as a reel over the album cover](/aura/lyrics.webp)

### Immersive

Built around a big lyric stage. A row of small round buttons along the top
holds settings, the queue, an **LRC** marker that lights up when synced lyrics
were found for the song, and the battery level.

### Amber

The shelf under the artwork shows one of three things: what's **next up**,
the current line of **synced lyrics**, or a small **clock**. Lyrics are on by
default. For the clock, turn on **Clock on the player** in
**Settings → Appearance**. On Amber the two switches take turns: turning one
on turns the other off. With both off, the shelf shows Next up.

## Rooms, Queue and Sleep

These open **over** the player instead of replacing it, so the controls stay
in reach. Tap outside one, or its **×**, to close it.

- **Rooms**: tap the room name at the top of the player. The group this panel
  controls is at the top with its volume. Every other group is listed under
  **Group with…**, with its rooms on a line beneath it. Tap a room to control
  it, **+** to add it to your group, **−** to take a room out, or **Ungroup**
  to split your group. **Find my other speakers** (or **Search again**, once
  several rooms are known) looks for speakers the panel hasn't seen yet.
  **Settings → Speakers** shows the same list.
- **Queue**: tap the queue icon under the cover. Tap a track to play it. The
  footer has **Shuffle** and **Clear**. Clear turns into **Sure?** and needs a
  second tap, because it empties the queue for everyone using that speaker.
- **Sleep timer**: tap the timer button, the last in the bottom row. Pick 15,
  30, 45, 60 or 90 minutes. While a timer runs, it shows the minutes left and
  when the music stops, with presets under **CHANGE TO** and **Turn off** to
  cancel. It uses the speaker's own sleep timer, so a timer set from the Sonos
  app or by voice shows up here too.

<DrawerShots />

![Settings, Speakers: the same rooms list as the Rooms drawer, with Find my other speakers](/aura/settings-speakers.webp)

On Amber, Rooms, the queue and the sleep timer are Amber's own versions. Its
sleep timer also has **+15** to add time. Immersive has no Rooms button, so
switch speakers in **Settings → Speakers** there.

## The clock screensaver

When the panel is resting it can show a large clock, with the weather and
an optional photo behind it, instead of the player.

::: warning The clock is off until you turn it on
Out of the box the panel stays on the player. To use the clock, set
**Settings → Clock → Show the clock**.
:::

**Show the clock** decides when the clock appears. Each option waits for the
time set by **After** (1 to 60 minutes, 5 by default) since you last touched
the screen:

| Setting | When the clock appears |
|---|---|
| **Never** *(default)* | Never |
| **On inactivity** | After the wait, whether or not music is playing (but see **Show the player** below) |
| **When paused** | After the wait, only while no music or radio is playing |
| **When stopped** | After the wait, only when nothing is loaded, or the speaker is on TV audio or line-in |

TV audio from a soundbar and line-in count as nothing playing: a soundbar
reports "playing" for as long as the TV input is on, so the clock would
otherwise never come up during an evening of TV.

![Settings, Clock: Show the clock, After and When music starts, then the Face](/aura/settings-clock.webp)

The clock only comes up from the player, never over Settings, the Library
or an open drawer such as Rooms, so nothing you were doing there is lost.

Touch the screen to go back to the player. The play controls on the faces
work without leaving the clock, unless **When music starts** is on
**Show the player** (see below).

**When music starts** decides what happens when your speaker starts playing
while the clock is up, for example from the Sonos app:

| Setting | What happens |
|---|---|
| **Keep the clock** *(default)* | The clock stays up, with the track on it if the face's **Now playing** is on |
| **Show the player** | The panel goes back to the full-screen player, with the lyrics, and by day the clock stays away while music plays, in every mode |

**Show the player** only reacts to music and radio. TV audio and line-in keep
the clock up, since there is no track to show. During night hours
(**Night mode** in **Settings → Screen**) it keeps the clock up too, so music started
from your phone or an alarm does not light up a dark bedroom. Music that was
already playing during night hours keeps the clock up after the night ends,
until it stops. Pressing play on a face counts as music starting.

::: tip Check your time zone
The clock starts on UTC. Pick your zone in **Settings → Clock → Time zone**.
For a 12-hour clock, turn off **24-hour time** in the same section.
:::

### Resting on the clock

To have the panel rest on the clock, set **Show the clock** to
**On inactivity**, **After** to 1 minute and **When music starts** to
**Keep the clock**. Leave **Now playing** on for the face. The clock then
comes back a minute after your last touch on the player, playing or not, and
shows what is playing. Tap it for the player.

### Clock faces

Tap **Face** in **Settings → Clock** to see a preview of each. There are
six, listed here in the order the panel shows them:

| Face | What it looks like |
|---|---|
| **Aura** *(default)* | A heavy hour and a light minute, in the cover's colour |
| **Sleeve** | The cover fills half the screen, the time beside it |
| **Almanac** | The day as a sun arc, with the forecast on it |
| **Tuner** | Warm hi-fi bands with a needle. Matches the Amber player |
| **Orbit** | Clock hands inside a ring that is the track |
| **Hairline** | A light time and one thin line |

<ClockShots />

#### Your own mix

Under the face in **Settings → Clock**, each face has four switches of its
own. The face rearranges itself for whatever you switch off:

- **Now playing**: the cover, the track and the play controls.
- **Weather**: the temperature and the forecast. It also needs the
  **Weather** switch further down.
- **Photo background**: Bing's daily photo behind this face.
- **Low light at night**: a dim red version of the face during the
  **Night mode** hours in **Settings → Screen**. Night mode has to be on
  there. Off keeps the day look all night. A tap shows the day look for a
  few seconds.

Now playing, Weather and Low light at night start on; Photo background
starts off.

The weather on each face differs a little. All of them show the temperature
and the conditions, and all but Hairline show today's high and low. Almanac
puts the coming hours on its sun arc, with sunrise and sunset. Tuner shows
the next sunrise or sunset and how warm it feels, and Sleeve also shows how
warm it feels. With **Now playing** off, Orbit adds sunrise and sunset.

At night, with **Low light at night** and **Now playing** on, Hairline's thin
line shows how long the sleep timer has left, and gets shorter as it runs
down.

#### Same face, four ways

What the switches change, on Aura:

<ClockShots set="aura" />

#### Coming from an older version

The clock faces before this version were replaced. After the update your
panel shows the nearest new face, and the **Photo background** setting moves
to that face. A panel that never picked a face starts on Sleeve. A new panel
starts on Aura with the photo off. If you had the clock as your home screen,
the panel now has **Show the clock** on **On inactivity**, **After** on 1
minute and **When music starts** on **Keep the clock**. The clock then comes
back a minute after your last touch. If you go back to 2.5.x, check **Face**
afterwards.

### Photo background

Every face can sit on a photo. The photos are Bing's daily photography,
fetched over the internet. In **Settings → Clock** you can:

- turn **Photo background** on or off for the face you picked (it starts off);
- pick a **Region**: Shuffle all, or one of United States, United Kingdom,
  Canada, Australia, India, Germany, France, Spain, Italy, Brazil, Japan or
  China. Each region has its own set of pictures;
- set **New photo every**: 1, 2, 5, 10, 15, 20, 30, 45 or 60 minutes, 10 by
  default.

![The Orbit clock face over a Bing photo of the northern lights above snowy trees, with the date, the weather and the playing track beside the dial](/aura/clock-orbit-photo.webp)

### Weather

The weather comes from Open-Meteo and needs no account or key. Set it up in
**Settings → Clock**:

- **Weather** turns it on or off (it starts on).
- **Location** opens a page with **Find the weather for**: **Where I am**,
  **A city** or **Coordinates**. Where I am looks up a rough location from
  your internet connection. If you'd rather it didn't, pick a city or enter
  coordinates. [PRIVACY.md](https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md)
  explains exactly what is sent.
- **Temperature** switches between °C and °F.

### Dimming at night

The screen's brightness, auto-dim and night mode live in
**Settings → Screen**, not here. Night mode there is for the screen only.
It has nothing to do with Sonos's Night Sound. When the clock is up at
night, your first touch just brightens the screen, so you can read it
without leaving the clock.
