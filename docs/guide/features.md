---
title: "Features: lyrics, album art, rooms and a clock"
description: "What SonosESP does with your Sonos: playback and rooms, album art, synced lyrics, a sleep timer, battery levels, a weather clock and self-updating firmware."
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
install on your computer (see [Install](/guide/install)). It is free, MIT
licensed and [on GitHub](https://github.com/OpenSurface/SonosESP).

Here is the full list, grouped so you can skim. If something you want is not
here, check [what it does not do](#what-it-does-not-do) at the bottom.

![The SonosESP player on the 4-inch panel, showing album art, the track title and playback controls](/sonosESP.webp)

## Playing music

- **All the controls you expect.** Play and pause, next and previous, shuffle,
  repeat, volume and mute. Drag the progress bar to jump to another part of the
  track.
- **A progress bar that moves smoothly.** The speaker only reports its position
  once a second, so the panel fills in the gaps itself and stays in step with
  the speaker.
- **Every room, and groups.** Switch between your Sonos rooms, see which are
  playing, and group or ungroup speakers from the panel. Volume changes apply
  to the whole group.
- **Only the speakers you can actually pick.** A Sub, the surround speakers of
  a home-theatre setup and the hidden half of a stereo pair are left out of the
  list, so you only see real rooms.
- **Your whole library.** The panel asks your speaker what it has and shows
  that, rather than a fixed menu: your music library and shared folders on a
  network drive, Sonos Playlists, Favorites, internet radio and the queue.
  Line-In appears only on
  speakers that have one. See [Music sources](/guide/sources).
- **Any streaming service, through your Favorites.** Anything you have saved in
  the Sonos app plays from the panel, whichever service it came from. You never
  sign in to anything on the device; your speaker already holds the accounts.
- **The queue.** Open it over the player, tap a track to play it, or shuffle or
  clear it. Clear asks you to confirm first, because it empties the queue for
  everyone using that speaker.
- **Radio, TV and line-in.** Radio stations show the station and what is on air,
  and hide the skip buttons that do nothing for a live stream. A soundbar on its
  TV input shows a **TV Audio** screen, and a speaker playing its line-in shows
  **Line In**.
- **Sleep timer.** Tap **Sleep** on the player and pick 15, 30, 45, 60 or 90
  minutes. While it runs you see the minutes left, with **+15** and
  **Turn off**. It uses the speaker's own timer, so a timer you set by voice or
  in the Sonos app shows up on the panel too.

## On the screen

- **Album art, done properly.** Covers are decoded by the ESP32-P4's built-in
  hardware JPEG decoder, with PNG and progressive JPEG handled as well. Art is
  cached per album, so a whole album does not reload it on every track. On the
  SonosESP and Immersive looks, the main colour of the artwork tints the rest
  of the screen; Amber keeps its own fixed colours.
- **Synced lyrics.** Words appear line by line in time with the song, using
  [LRCLIB](https://lrclib.net/), a free lyrics database that needs no account.
  Only time-synced lyrics are shown, so songs without them simply show none.
- **Three player looks.** Amber (the default) is a flat panel with the artwork
  in a column and the controls always visible. SonosESP fills the screen with
  blurred album art. Immersive goes full-bleed with an oversized title and large
  lyrics. See [Themes](/guide/themes).
- **Battery levels for portable speakers.** Speakers such as the Move and Roam
  show their charge on the player and in the Speakers, Groups and Rooms lists.
  It is green at 50% and above (and while charging), yellow from 20% to 49%,
  and red and blinking below 20%. At 10% or less a warning symbol appears.
- **Accents in titles and names.** Text covers Western and Central European
  accented letters, so Beyoncé and Björk look right. Cyrillic, Greek, Chinese,
  Japanese, Korean and right-to-left scripts are not covered, and the menus
  are in English only.

## When you are not using it

- **A clock screensaver, if you want one.** It is off until you turn it on in
  **Settings → Clock → Activate clock**. You can have it appear after a period of
  inactivity (5 minutes by default), whenever the music is paused, or when it is
  stopped. There are five faces: StandBy, Orbit, Monolith, Horizon and Amber.
- **Weather.** Current temperature, how warm it feels, humidity, wind and UV,
  plus an hourly forecast and sunrise and sunset, from
  [Open-Meteo](https://open-meteo.com/). No API key needed. Pick a city or enter
  coordinates yourself, or let the panel guess your location from your internet
  connection.
- **Photo backgrounds.** The clock can sit on Bing's daily photograph. Choose a
  region, or shuffle all of them, and how often it changes.
- **When the music will stop.** With a sleep timer running, the Amber clock face
  shows **UNTIL** and the time the music stops.
- **A clock on the player.** If you would rather have the time without the
  screensaver, the Amber player can show a clock under the artwork instead of
  lyrics (**Show a clock on the player**, in
  **Settings → General → Lyrics & clock**).

## Brightness and night time

- **Auto-dim.** After 30 seconds without a touch (you can change this, or turn
  it off) the screen dims to a level you choose. On the 4-inch that can be as low
  as 1%, on the 7-inch 5%. A new track does not wake the screen while the clock
  is showing.
- **Night hours.** Set a window, such as 21:00 to 07:00, when the screen rests
  darker or fully off, with its own brightness for when you touch it. The first
  touch at night just brings the screen up, so checking the time in the dark does
  not throw you back into the player. This is about the screen; it is not
  Sonos's Night Sound setting.

## Looking after itself

- **OTA (over-the-air) updates.** The panel updates itself over Wi-Fi from
  **Settings → Update**, and tells you when a new version is out. If a download
  is interrupted, it carries on from where it stopped. If a new version crashes
  or hangs in its first minute, the panel goes back to the previous one by
  itself. See [Updating](/guide/updates).
- **The right build, automatically.** Each panel downloads the build made for
  its screen size and chip, so you never pick a file by hand after the first
  install.
- **Settings that stick.** Wi-Fi details and every setting survive restarts and
  updates. Only an erase during a fresh install clears them.
- **A record of restarts.** **Settings → General → Device → Recent restarts**
  lists the last eight restarts and why each happened. Unexpected ones are shown in gold,
  which makes them easy to report.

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
