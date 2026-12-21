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

## Swipe the cover to skip

On all three players you can swipe left on the album cover to skip to the next
track, or right to go back. It does the same as the next and previous buttons.
Up and down swipes do nothing, and neither do swipes on the clock faces.

It only works when the skip buttons are usable. It does nothing for radio, TV
or line-in, or when nothing is playing. If the same touch woke a dimmed screen
at night, that swipe only wakes it. The panel takes one swipe skip every 1.5
seconds. Drags that start on a slider, a button or a drawer are not swipes.

## Tidy song titles

**Settings → Appearance → Tidy song titles** is on by default. It hides the
release tags that streaming services add to the end of a title, so
"Here Comes the Sun - Remastered 2019" shows as "Here Comes the Sun", and
"Wish You Were Here (2011 Remaster)" as "Wish You Were Here". Tags such as
" - Single Version", " - Radio Edit", " [Deluxe Edition]" and " (Mono)" go too.
It applies to the title on all three players, the clock faces, the
**Playing** line in Rooms and the radio view.

Anything that names a different recording or performer is always kept:
"Live at ...", "feat. ...", "Acoustic", "Remix", "Demo", "Instrumental". Only
tags at the very end are removed. A title made only of such a tag is left
whole. The **Next up** line and the queue list still show the full title, so a
song can show a tag there and lose it once it plays. The lyrics lookup and the
speaker still use the full original title. Turn the switch off to get the
titles exactly as Sonos sends them.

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

  When the room you control is in a group, a small volume slider for each
  room of the group appears under the group volume, so you can turn one room
  down without moving the others. It is in this Rooms drawer only, not in
  **Settings → Speakers** and not in Amber's own Rooms. The levels are read
  when Rooms opens, when the group changes and after you let go of the group
  slider, so a change made in the Sonos app shows the next time you open Rooms.
  A room that cannot be reached has a greyed-out slider showing **--**. Moving
  a room's slider changes only that room. This has so far been tested with a
  single speaker, so if a group behaves oddly, please
  [tell us](https://github.com/OpenSurface/SonosESP/issues).
- **Queue**: tap the queue icon under the cover. Tap a track to play it. You
  can add to it from the Library with **Add to queue** and **Play next** (see
  [Music sources](/guide/sources#add-to-queue-and-play-next)). The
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

### Which one should I pick?

One setting, **Settings → Clock → Show the clock**, decides it all:

- **You want lyrics and the cover while music plays, and a clock when it's
  quiet?** Pick **When music stops**. The panel follows the music.
- **You want a clock on the wall, with the song on it?** Pick **Always**. The
  panel rests on the clock and the face shows what's playing.
- **You never want the clock?** Leave it on **Never**.

Here is what each option does:

| Show the clock | What you get |
|---|---|
| **Never** *(default)* | The player stays on screen. |
| **When music stops** | The full player, with lyrics, while music or radio plays. The clock comes **After** minutes after the music stops. When music starts again, the player comes back (by day). |
| **Always** | The clock comes **After** minutes after your last touch, even with music on. It stays when music starts and shows the track. Tap it for the player. |

**After** sets the wait, from 1 to 60 minutes (5 by default). A short note
under the card says what the option you picked does, with your **After** time
in it. With **Never** picked, **After** is greyed out.

![Settings, Clock: Show the clock with Never, When music stops and Always, After, and the note under them](/aura/settings-clock.webp)

The clock only comes up over the player, never over Settings, the Library or
an open drawer such as Rooms, so nothing you were doing there is lost. Touch
the clock to go back to the player; the **After** wait then starts again from
that touch. The play controls on a face (play, pause, skip) work without
leaving the clock, except that with **When music stops**, by day, pressing
play brings the player back a few seconds later.

### When music stops

The panel follows the music: the player while it plays, the clock while it's
quiet.

- **While music or radio plays**, the player stays up, with the lyrics. The
  clock doesn't come, by day or at night.
- **When the music stops**, the clock comes **After** minutes later, counted
  from the later of your last touch and the moment the music stopped. A short
  pause doesn't bring it early, and neither does stopping an album you
  listened to without touching the panel.
- **When music starts while the clock is up**, for example from the Sonos
  app, the player comes back about a second later. If the speaker is loading
  a new cover, it can take a few seconds.
- **Pressing play on a face**, by day, brings the player back a few seconds later. If
  the play fails, for example on an empty queue, you stay on the clock.
- **At night** music never brings the player back by itself. See
  [Night hours](#night-hours).

### Always

The panel rests on the clock.

- The clock comes **After** minutes after your last touch, playing or not. A
  new song doesn't restart the wait, so the clock comes in the middle of an
  album too.
- When music starts, the clock stays. With the face's **Now playing** on, it
  shows the track and the play controls.
- It never goes back to the player by itself. Tap it for the player, and the
  clock comes back **After** minutes later.

### What counts as music

The clock only treats **music and radio** as playing.

- **TV audio** from a soundbar and **line-in** count as stopped. A soundbar
  reports "playing" for as long as the TV input is on, even when the TV is
  silent or off. So with **When music stops**, the clock comes during an
  evening of TV, and the TV coming on never switches the panel to an empty
  TV Audio player. Switching the soundbar from TV to music does bring the
  player back.
- **Short gaps** don't count as a stop: the gap between two songs, a radio
  stream rebuffering, or a short pause. With **When music stops**, the clock
  only comes once the music has been off for the whole **After** time.
- A **speaker that drops off** the network for less than 30 seconds changes
  nothing. After 30 seconds it counts as stopped.

### Night hours

Night hours are the **Night mode** hours in **Settings → Screen**, when Night
mode is on. With **When music stops** picked, during those hours:

- Music never brings the player back by itself. Music started from your phone
  or an alarm leaves the clock up, so it doesn't light up a dark bedroom. A
  tap still goes to the player. The note under the card says so with a second
  line, *At night the clock stays when music starts*.
- The clock still doesn't come over music that is playing. For a bedside
  panel that should show the clock while music plays, pick **Always**.
- Music that was already playing during the night doesn't bring the player
  back when the night ends. That lasts until the music stops for a minute,
  you touch a play control on the face, or the clock comes up again by day.

**Always** is the same day and night, so night hours change nothing there.

To have the screen dim at night, turn on **Auto-dim after** in
**Settings → Screen** too: Night mode alone sets the hours and the night
brightness, and Auto-dim is what lowers the screen to it. Once the screen has
dimmed at night, your first touch on the clock only lights it up a little, so
you can read the time. The next touch goes to the player.

::: tip Check your time zone
The time zone is set to **Automatic**, which needs Weather on and Location on
**Where I am**. If the clock is wrong, pick your zone in
**Settings → Clock → Time zone**. For a 12-hour clock, turn off **24-hour time** in the same section.
:::

### Common setups

**A panel that rests on the clock** (living room, desk): **Show the clock**
*Always*, **After** *1 min*, with **Now playing** on for the face. The clock
comes back a minute after your last touch and shows what's playing. Tap it
for the player.

**The player and lyrics while music plays, the clock otherwise**: **Show the
clock** *When music stops*.

**A bedside panel**: **Always**, plus **Night mode** with your sleeping hours
and **Auto-dim after** in **Settings → Screen**. The clock stays up and dims at
night, whatever plays.

**A living room with a soundbar**: either option works with the TV. The TV
never switches the panel to the player. With **When music stops**, the clock
comes during TV as if nothing were playing.

### Coming from v2.6.0

v2.6.0 had two rows, **Show the clock** (*Never*, *On inactivity*, *When
paused*, *When stopped*) and **When music starts** (*Keep the clock*, *Show
the player*). The panel moves your choice over by itself:

| You had | You now have |
|---|---|
| Never | **Never** |
| On inactivity + Keep the clock | **Always** |
| On inactivity + Show the player | **When music stops** |
| When paused, either way | **When music stops** |
| When stopped, either way | **When music stops** |

What changes for you:

- **When paused** or **When stopped** with **Keep the clock**: music starting
  now brings the player back, by day. To keep the clock up while music plays,
  pick **Always**.
- **When stopped**: the clock now also comes when the music is paused, not
  only when nothing is loaded.
- **On inactivity** with **Show the player**: at night the clock no longer
  comes over music that is playing. For a bedside panel, pick **Always**.
- **On inactivity** with **Keep the clock**, now **Always**: a new song no
  longer restarts the wait, so the clock comes in the middle of an album too.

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
  there. Off keeps the day look all night. A tap shows the day look for
  about 10 seconds.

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
the panel now has **Show the clock** on **Always** and **After** on 1 minute.
The clock then comes back a minute after your last touch. If you go back to 2.5.x, check **Face**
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
**Settings → Screen**, not here. Night mode belongs to the panel, not your
speakers: it has nothing to do with Sonos's Night Sound. Its hours are also
the [night hours](#night-hours) the clock follows. Once **Auto-dim after** has
dimmed the screen at night, your first touch on the clock only brightens it a
little, so you can read it without leaving the clock.
