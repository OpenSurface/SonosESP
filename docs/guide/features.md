---
title: "Features: lyrics, album art, rooms and a clock"
description: "What SonosESP does with your Sonos: playback, rooms and grouping, album art with colours from the cover, synced lyrics, a sleep timer, battery levels, a weather clock and self-updating firmware."
---

# Features

SonosESP is firmware that turns a GUITION ESP32-P4 touchscreen into a Sonos
controller. It shows what is playing, controls playback, volume and rooms,
and can show a clock when idle.

It installs from Chrome, Edge or Opera over USB (see
[Install](/guide/install)). It is free, GPL-3.0 licensed and
[on GitHub](https://github.com/OpenSurface/SonosESP). What it does not do is
listed under [Limitations](#limitations).

![The Aura player on the 4-inch panel: the album cover on the left, the title, artist and album, a progress bar, playback controls and volume on the right, and the time and weather under the cover](/aura/player.webp)

## Playback

- **Controls.** Play and pause, next and previous, shuffle,
  repeat, volume and mute. Drag the progress bar to jump to another part of the
  track.
- **Progress bar.** The speaker only reports its position
  once a second, so the panel fills in the gaps itself and stays in step with
  the speaker.
- **Rooms and groups.** Tap the room name at the top of the player to
  open **Rooms**. It lists every group with its rooms under it, so you can
  switch rooms and see which are playing. **+** adds a room to your group,
  **−** takes one out, and **Ungroup** splits it. Volume changes apply to the
  whole group. When your room is in a group, Rooms also has a small slider for
  each room under the group volume, so you can turn the Kitchen down without
  moving the Living Room (see [Themes](/guide/themes#rooms-queue-and-sleep)).
  **Settings → Speakers** has the same list, without those sliders. After a restart the
  panel only knows the room you last used; opening Rooms reads the rooms your
  speakers report, and the rest of your rooms appear in the list without a search.
  The room sliders and this room list have so far been tested with a single
  speaker. If a group or a missing room behaves oddly, please
  [tell us](https://github.com/OpenSurface/SonosESP/issues).
- **Speaker list.** A Sub, the surround speakers of
  a home-theatre setup and the hidden half of a stereo pair are left out of the
  list, so you only see real rooms.
- **Library.** The panel asks your speaker what it has and shows
  that, rather than a fixed menu: your music library and shared folders on a
  network drive, Sonos Playlists, Favorites and internet radio, all in the
  **Library**. Line-In appears only on speakers that have one. See
  [Music sources](/guide/sources).
- **Streaming services.** Anything you have saved in
  the Sonos app plays from the panel, whichever service it came from. You never
  sign in to anything on the device; your speaker already holds the accounts.
- **The queue.** Tap the queue icon under the cover and it slides in over the
  player. Tap a track to play it, or shuffle or clear it. Clear asks
  **Sure?** first, because it empties the queue for everyone using that
  speaker. In the Library, playlists, albums and tracks have **Add to queue**
  and **Play next** buttons, so you can build the queue without stopping the
  music. See [Add to queue and Play next](/guide/sources#add-to-queue-and-play-next).
- **Pinned favourites.** Star up to six favourites in **Library → Favorites**.
  They show at the top of the Library and, on Aura when nothing is loaded, on
  the player itself. See [Pinned favourites](/guide/sources#pinned-favourites).
- **Swipe the cover to skip.** On the player, swipe left on the album cover for
  the next track and right for the previous one. It does the same as the
  buttons, and does nothing for radio, TV or line-in. See
  [Themes](/guide/themes#swipe-the-cover-to-skip).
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
- **Progress on buttons.** A speaker search, a Wi-Fi scan, an update check
  and the groups check fill their own button as they go, so you can tell the
  panel is working.

## Display

- **Album art.** Covers are decoded by the ESP32-P4's built-in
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
  lyrics are shown, so songs without them show none. Switch them with
  the lyrics button on the player or **Settings → Appearance → Synced lyrics**.
- **Themes.** Aura (the default) takes its colours from the cover.
  Immersive goes full-bleed with an oversized title and large lyrics. Amber is
  a warm, flat panel with the artwork in a column and the controls always
  visible. See [Themes](/guide/themes).
- **Battery levels for portable speakers.** Speakers such as the Move and Roam
  show their charge on the player (on Aura, in the line under the cover), in
  Rooms and in **Settings → Speakers**.
  It is green at 50% and above (and while charging), yellow from 20% to 49%,
  and red and blinking below 20%. At 10% or less a warning symbol appears.
- **Accented characters.** Titles, artists and albums show Western and Central
  European accented letters, including Polish, Czech, Slovak, Hungarian,
  Turkish, Romanian, Croatian, Slovenian, Latvian and Lithuanian (ł, ř, ő, ş,
  ș, ž and so on), so Beyoncé, Björk and Łódź look right. Vietnamese, Cyrillic,
  Greek, Chinese, Japanese, Korean and right-to-left scripts are not covered,
  and the menus are in English only.
- **Tidy song titles.** **Settings → Appearance → Tidy song titles** is on by
  default. It hides release tags that streaming services add to the end of a
  title, so "Here Comes the Sun - Remastered 2019" shows as "Here Comes the
  Sun". See [Themes](/guide/themes#tidy-song-titles).

## Clock

- **Clock screensaver.** It is off until you set
  **Settings → Clock → Show the clock**. **When music stops** gives you the
  player, with lyrics, while music plays and the clock once it stops;
  **Always** brings the clock even with music on. **After** sets the wait (5
  minutes by default). There are six faces: Aura (the default), Sleeve, Almanac,
  Tuner, Orbit and Hairline. Each has its own switches: **Now playing**,
  **Weather**, **Photo background** and **Low light at night**, and the face
  rearranges itself for what is off. With Now playing on, you can pause or
  skip without leaving the clock. The clock only comes up from the player,
  never over Settings, the Library or an open drawer. Only music and radio
  count as playing: TV audio and line-in count as stopped, so the TV never
  switches the panel to the player. At night, music never brings the player
  back by itself.
- **A panel that rests on the clock.** Set **Show the clock** to **Always**
  and **After** to 1 minute. The clock comes back a minute after your last touch,
  playing or not, and when music starts from the Sonos app the clock stays up
  and, with the face's **Now playing** on (the default), shows the track.
- **Weather.** The temperature and conditions, and on every face but
  Hairline today's high and low, from [Open-Meteo](https://open-meteo.com/),
  with no account or key. Almanac adds the coming hours on its sun arc, with
  sunrise and sunset; Orbit shows sunrise and sunset when Now playing is off;
  Tuner shows the next sunrise or sunset; Sleeve and Tuner add how warm it
  feels. Pick a city or enter coordinates, or let the panel guess your
  location from your internet connection.
- **Photo backgrounds.** The clock can sit on Bing's daily photograph. Choose a
  region, or shuffle all of them, and how often it changes.
- **Sleep timer on the clock.** At night, with **Low light at night** and
  **Now playing** on, Hairline's line shows how long the sleep timer has left.
- **Clock on the player.** On Aura, the line under the cover shows the time,
  the date and the weather instead of the next track. It is on by default;
  switch it with **Settings → Appearance → Clock on the player**. On Amber the
  same switch puts a clock on the shelf under the artwork, in place of the
  lyrics.

![The Aura clock face over the day's Bing photo, with the time, the date, the weather and the playing track](/aura/clock-aura-photo.webp)

## Brightness and night mode

- **Auto-dim.** After a set time without a touch the screen dims to the **Dim to**
  level. Choose the wait in **Settings → Screen → Auto-dim after**: Off, 15 s,
  30 s (the default), 1 min, 2 min or 5 min. On the 4-inch the dimmed level can be as low as
  1%, on the 7-inch 5%. A new track does not wake the screen while the clock is
  showing.
- **Night mode.** In **Settings → Screen → Night mode**, set the **Hours**,
  such as 21:00 to 07:00, when the screen rests darker or fully off
  (**Night brightness**) once **Auto-dim after** has dimmed it, with its own
  level for when you touch it (**A touch at night wakes to**). The first
  touch at night just brings the screen up, so checking the time in the dark does
  not throw you back into the player. This is about the screen; it is not
  Sonos's Night Sound setting.

![Settings, Screen: Brightness, Auto-dim after with steps from Off to 5 min, Dim to, and Night mode](/aura/settings-screen.webp)

## Updates and maintenance

- **OTA (over-the-air) updates.** The panel updates itself over Wi-Fi from
  **Settings → System**, and tells you when a new version is out with a small
  *Version X is ready* popup. You can also let it install Stable updates
  overnight, with **Install updates automatically** (off by default). If a download
  is interrupted, it carries on from where it stopped. If a new version crashes
  or hangs in its first minute, the panel goes back to the previous one by
  itself, and **Settings → System → Recent restarts** says **Update rolled
  back** if that happened because the new version could not start the display
  or touch. See [Updating](/guide/updates).
- **Build selection.** Each panel downloads the build made for
  its screen size and chip, so you never pick a file by hand after the first
  install.
- **Saved settings.** Wi-Fi details and every setting survive restarts and
  updates. Only an erase during a fresh install clears them.
- **Five languages.** English, Danish, Dutch, French and German, in **Settings →
  System → Language**. Anyone can [add another](/guide/translate).
- **Restart log.** **Settings → System → Recent restarts** lists the
  last eight restarts and why each happened. Unexpected ones are shown in
  amber, which makes them easy to report.

## Limitations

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
