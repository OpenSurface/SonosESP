---
title: "Features: lyrics, album art, rooms and a clock"
description: "What SonosESP does with your Sonos: playback, rooms and grouping, album art with colours from the cover, synced lyrics, a sleep timer, battery levels, a weather clock and self-updating firmware."
---

# Everything it does

SonosESP turns a small touchscreen into a Sonos controller that lives in one
place: on a shelf, a bedside table or the kitchen counter. It shows what is
playing, lets you control it without reaching for your phone, and can switch
to a clock when you are not using it.

The short version:

- **Control any room or group** from the panel: play, skip, volume, the queue
  and your Sonos Favorites.
- **See what is playing**, with album art and, where a song has them, lyrics
  that follow along in time.
- **An optional clock screensaver** with the weather, for when you are not
  using it.
- **It keeps itself up to date** over Wi-Fi.

You install it from Chrome, Edge or Opera with a USB cable, with nothing to
install on your computer (see [Install](/guide/install)). It is free, GPL-3.0
licensed and [on GitHub](https://github.com/OpenSurface/SonosESP).

Here is the full list, grouped so you can skim. If something you want is not
here, check [what it does not do](#what-it-does-not-do) at the bottom.

![The Aura player on the 4-inch panel: the album cover on the left, the title, artist and album, a progress bar, playback controls and volume on the right, and the time and weather under the cover](/aura/player.webp)

## Playing music

- **All the controls you expect.** Play and pause, next and previous, shuffle,
  repeat, volume and mute. Drag the progress bar to jump to another part of the
  track.
- **A progress bar that moves smoothly.** The speaker only reports its position
  once a second, so the panel fills in the gaps itself and stays in step with
  the speaker.
- **Every room, and groups.** Tap the room name at the top of the player to
  open **Rooms**. It lists every group with its rooms under it, so you can
  switch rooms and see which are playing. **+** adds a room to your group,
  **−** takes one out, and **Ungroup** splits it. Volume changes apply to the
  whole group. **Settings → Speakers** has the same list.
- **Only the speakers you can actually pick.** A Sub, the surround speakers of
  a home-theatre setup and the hidden half of a stereo pair are left out of the
  list, so you only see real rooms.
- **Your whole library.** The panel asks your speaker what it has and shows
  that, rather than a fixed menu: your music library and shared folders on a
  network drive, Sonos Playlists, Favorites and internet radio, all in the
  **Library**. Line-In appears only on speakers that have one. See
  [Music sources](/guide/sources).
- **Any streaming service, through your Favorites.** Anything you have saved in
  the Sonos app plays from the panel, whichever service it came from. You never
  sign in to anything on the device; your speaker already holds the accounts.
- **The queue.** Tap the queue icon under the cover and it slides in over the
  player. Tap a track to play it, or shuffle or clear it. Clear asks
  **Sure?** first, because it empties the queue for everyone using that
  speaker.
- **Radio, TV and line-in.** Radio stations show the station and what is on air,
  and hide the skip buttons that do nothing for a live stream. A soundbar on its
  TV input shows **TV Audio**, with a TV mark where the cover would be and
  "Playing from the TV input". A speaker playing its line-in shows **Line In**
  the same way.
- **Sleep timer.** Tap the timer button, the last of the four buttons under the
  volume, and pick 15, 30, 45, 60 or 90 minutes. While it runs you see the
  minutes left and when the music stops (for example *Music stops at 22:15*),
  with the presets to change it and **Turn off**. It uses the speaker's own
  timer, so a timer you set by voice or in the Sonos app shows up on the panel
  too.
- **Progress you can see.** A speaker search, a Wi-Fi scan, an update check
  and the groups check fill their own button as they go, so you can tell the
  panel is working.

![The sleep timer drawer over the player, with presets from 15 to 90 minutes](/aura/sleep-timer.webp)

## On the screen

- **Album art, done properly.** Covers are decoded by the ESP32-P4's built-in
  hardware JPEG decoder, with PNG and progressive JPEG handled as well. Art is
  cached per album, so a whole album does not reload it on every track.
- **Colour from the cover.** On Aura, the default look since 2.5.0, the
  strongest colour on the cover repaints every screen (the player, the
  drawers, the clock and Settings) and fades to the next one in under half a
  second when the track changes. Grey and black-and-white covers get a neutral
  dark ground with a cream accent. If you would rather keep one look, set
  **Settings → Appearance → Colour** to **One fixed colour**. Immersive fills
  the screen with the cover's colour; Amber keeps its own fixed colours.
- **Synced lyrics.** Words appear line by line in time with the song, using
  [LRCLIB](https://lrclib.net/), a free lyrics database that needs no account.
  On Aura they run as a reel over the cover: the current line is bright, the
  next ones are dimmed, and the reel slides up as the song moves on. In a long
  instrumental break, three dots fill in until the next line. Only time-synced
  lyrics are shown, so songs without them simply show none. Switch them with
  the lyrics button on the player or **Settings → Appearance → Synced lyrics**.
- **Three player looks.** Aura (the default) takes its colours from the cover.
  Immersive goes full-bleed with an oversized title and large lyrics. Amber is
  a warm, flat panel with the artwork in a column and the controls always
  visible. See [Themes](/guide/themes).
- **Battery levels for portable speakers.** Speakers such as the Move and Roam
  show their charge on the player (on Aura, in the line under the cover), in
  Rooms and in **Settings → Speakers**.
  It is green at 50% and above (and while charging), yellow from 20% to 49%,
  and red and blinking below 20%. At 10% or less a warning symbol appears.
- **Accents in titles and names.** Text covers Western and Central European
  accented letters, so Beyoncé and Björk look right. Cyrillic, Greek, Chinese,
  Japanese, Korean and right-to-left scripts are not covered, and the menus
  are in English only.

## When you are not using it

- **A clock screensaver, if you want one.** It is off until you set
  **Settings → Clock → Show the clock**. You can have it appear after a period
  of inactivity (5 minutes by default), whenever the music is paused, or when
  it is stopped. There are five faces: Aura, Duo (the default), Dial, Quiet and
  Amber. Most of them keep play controls on the clock, so you can pause or skip
  without leaving it.
- **Or the clock as home.** Set **Settings → Appearance → Home screen** to
  **Clock with player** and the panel rests on the clock. Tap it for the
  player; it comes back 15 seconds after your last touch.
- **Weather.** Current temperature and conditions and a 6-hour forecast, from
  [Open-Meteo](https://open-meteo.com/). When nothing is playing, the Aura face
  adds sunrise, sunset, humidity and wind; the Amber face also shows how warm
  it feels and the UV index. No API key needed. Pick a city or enter
  coordinates yourself, or let the panel guess your location from your
  internet connection.
- **Photo backgrounds.** The clock can sit on Bing's daily photograph. Choose a
  region, or shuffle all of them, and how often it changes.
- **When the music will stop.** With a sleep timer running, the Aura clock face
  shows **Until** and the time the music stops (the Amber face shows
  **UNTIL**).
- **A clock on the player.** On Aura, the line under the cover shows the time,
  the date and the weather instead of the next track. It is on by default;
  switch it with **Settings → Appearance → Clock on the player**. On Amber the
  same switch puts a clock on the shelf under the artwork, in place of the
  lyrics.

![The Duo clock face over the day's Bing photo, with the album cover, the time, the weather and play controls](/aura/clock-duo-photo.webp)

## Brightness and night time

- **Auto-dim.** After a spell without a touch the screen dims to the **Dim to**
  level. Choose the wait in **Settings → Screen → Auto-dim after**: Off, 15 s,
  30 s (the default), 1 min, 2 min or 5 min. On the 4-inch the dimmed level can be as low as
  1%, on the 7-inch 5%. A new track does not wake the screen while the clock is
  showing.
- **Night mode.** In **Settings → Screen → Night mode**, set the **Hours**,
  such as 21:00 to 07:00, when the screen rests darker or fully off
  (**Night brightness**), with its own level for when you touch it
  (**A touch at night wakes to**). The first
  touch at night just brings the screen up, so checking the time in the dark does
  not throw you back into the player. This is about the screen; it is not
  Sonos's Night Sound setting.

![Settings, Screen: Brightness, Auto-dim after with steps from Off to 5 min, Dim to, and Night mode](/aura/settings-screen.webp)

## Looking after itself

- **OTA (over-the-air) updates.** The panel updates itself over Wi-Fi from
  **Settings → System**, and tells you when a new version is out with a small
  *Version X is ready* popup. If a download
  is interrupted, it carries on from where it stopped. If a new version crashes
  or hangs in its first minute, the panel goes back to the previous one by
  itself. See [Updating](/guide/updates).
- **The right build, automatically.** Each panel downloads the build made for
  its screen size and chip, so you never pick a file by hand after the first
  install.
- **Settings that stick.** Wi-Fi details and every setting survive restarts and
  updates. Only an erase during a fresh install clears them.
- **A record of restarts.** **Settings → System → Recent restarts** lists the
  last eight restarts and why each happened. Unexpected ones are shown in
  amber, which makes them easy to report.

## What it does not do

Better to know now than after you have bought a board:

- **No searching inside a streaming service.** You cannot browse all of Spotify
  from the panel. Save what you want in the Sonos app (as a Favorite or a Sonos
  Playlist) and it appears here.
- **No sound settings.** EQ, bass and treble, loudness, crossfade, alarms, and a
  soundbar's Night Sound or speech enhancement are not on the panel. Use the
  Sonos app for those.
- **No 5 GHz Wi-Fi, hidden networks or sign-in pages.** The panel joins 2.4 GHz
  networks that show up in a scan, with a password. Networks that need you to
  log in on a web page (common for guest Wi-Fi) do not work.
- **No Ethernet.** The 7-inch board has a network socket, but the firmware does
  not use it. The panel is Wi-Fi only.
- **No other boards.** SonosESP runs on two specific GUITION touchscreens. See
  [Hardware](/guide/hardware).
