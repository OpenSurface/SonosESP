---
title: FAQ
description: Quick answers about SonosESP, the DIY touchscreen Sonos remote for ESP32-P4. Which board to buy, how to install it, Wi-Fi, speakers, lyrics, updates, privacy.
---

# Frequently asked questions

Short answers to the things people ask most about SonosESP, the touchscreen
Sonos controller for GUITION ESP32-P4 panels. Most answers link to the page
with the details. If your question is not here, ask in
[Discussions](https://github.com/OpenSurface/SonosESP/discussions).

## Buying and hardware

### Which boards does it run on?

Two GUITION touchscreens, and only these two:

- the 4-inch **JC4880P443C** (sellers usually list it as 4.3")
- the 7-inch **JC1060P470C**

Search for the part number when you shop. Listings sometimes add a suffix,
such as `_I_W`. Both boards pair an ESP32-P4 with an ESP32-C6 that handles
Wi-Fi. Other ESP32 boards are not supported. More on the
[Hardware](/guide/hardware) page.

### Should I get the 4-inch or the 7-inch?

Pick the 4-inch for a bedside table, a desk or a shelf, and the 7-inch if you
want to read it from across a kitchen or living room. Both run the same
firmware with the same features, and the layout fits either screen: 800x480
on the 4-inch, 1024x600 on the 7-inch, both landscape.

Two things to know about the 7-inch. GUITION have shipped it with two different
LCDs, so the first boot may ask you to confirm the screen looks right. And the
build for the newest 7-inch boards (the V3 sticker) has not yet been run on one
of those boards. See
[Choosing a size](/guide/hardware#choosing-a-size)

### Does the Ethernet port on the 7-inch work?

No. The firmware does not use it, so the panel is Wi-Fi only on both sizes.

### Does it work on 5 GHz Wi-Fi?

No, the Wi-Fi chip is 2.4 GHz only. Hidden networks are not supported, and
neither are networks with a sign-in page (a captive portal), like many hotel
or guest networks.

### Is there a stand or a wall mount?

The repo has a 3D-printable desk stand for the 4-inch, as STL and 3MF files in
the [3D_Files folder](https://github.com/OpenSurface/SonosESP/tree/main/3D_Files).
There is no wall-mount design in the repo yet.

### What does it cost?

The firmware is free and open source under the GPL-3.0 license. You only pay for
the board. If you want to say thanks, there is a
[Ko-fi page](https://ko-fi.com/pizzapasta), but nothing is locked behind it.

## Installing

### What do I need to install it?

- The board.
- A USB-C cable that carries data. Charge-only cables will not work.
- Chrome, Edge or Opera on a desktop or laptop. The installer runs in the
  browser using Web Serial, which Firefox, Safari and phone browsers do not
  support.

Then follow [Install](/guide/install).

### Which build should I pick in the installer?

The installer asks for your screen size first, then one more choice:

- **4-inch:** pick **Revision v1.x or older** unless you know your chip is
  v3.x. In that case, pick **Revision v3.x**.
- **7-inch:** look at the sticker on the board. If it shows "-V2" or no V
  number, pick **Board V1 or V2**. If it shows "-V3", pick
  **Board V3 (P4V3X)**. When in doubt, pick Board V1 or V2.

If you pick the older build and the backlight never comes on, you have the
newer chip. Nothing is damaged: run the installer again and pick the other
option. The details are in
[Troubleshooting](/TROUBLESHOOTING#black-screen-from-the-very-first-install-esp32-p4-rev-3-x).

### My computer does not see the board. What now?

The board has two USB-C ports, and only one of them talks to a computer, so try
the other one first. Then try a different cable, because many cables only
carry power. [Troubleshooting](/TROUBLESHOOTING) has more steps, including how
to force the board into recovery mode.

### Can I flash it without the browser?

Yes, with esptool. The commands and offsets are under "Flashing manually" on
the [Install](/guide/install) page.

### Will installing again wipe my settings?

Only if you ask it to. The installer offers to erase the device; leave that
unticked and your Wi-Fi and settings stay put. OTA (over-the-air) updates,
which the panel downloads over Wi-Fi, never touch your settings.

## Using it

### Nothing asked me for my Wi-Fi. How do I connect?

On a fresh install the boot screen shows Wi-Fi as "Not configured", then the
Aura player shows **Wi-Fi is not set up**.

1. Tap **Set up Wi-Fi**. The network list opens already scanning.
2. Pick your network, type the password and tap **Connect**.
3. The panel says **Wi-Fi connected**, looks for your speakers by itself
   (about 20 seconds) and opens Rooms. Tap your room.

If the panel has a Wi-Fi saved but cannot join it, it says **Wi-Fi is not
connected** and the button reads **Choose Wi-Fi**. On Immersive or Amber, use
the **gear**, then **Network** in the left rail, tap **Change**, then
**Scan**.

The rest is on [First-time setup](/guide/setup).

### How do I find my speakers?

If you joined Wi-Fi from **Set up Wi-Fi**, the panel searches once by itself.
Otherwise tap **Search again**, on the **No speakers found** screen or in
**Settings → Network**. When it finds them, Rooms opens: tap a room. The panel
remembers it and reconnects on its own next time. Later, tap the room name on
the player to open Rooms and switch. Opening Rooms also adds the other rooms
your speakers report, so after a restart you usually don't need to search. Search
if a room is still missing.

The panel has to be on the same network as your speakers. Guest networks,
VLANs and "client isolation" on the router stop it finding them. See
[No Sonos speakers found](/TROUBLESHOOTING#no-sonos-speakers-found).

### Why is the clock showing the wrong time?

The time zone is set to **Automatic**, which uses the zone from the weather
lookup. That only works with **Weather** on and Location on **Where I am**; until
a zone is known the clock shows UTC. Otherwise pick your zone in
**Settings → Clock → Time zone**. The clock is 24-hour unless you turn off **24-hour time** in the same
section.

### How do I turn on the clock screensaver?

It is off until you turn it on. In **Settings → Clock**, set
**Show the clock** to **When music stops** or **Always**:

- **When music stops**: the player, with lyrics, while music plays, and the
  clock once it stops. Music starting brings the player back (by day; see
  [Night hours](/guide/themes#night-hours)).
- **Always**: the clock even with music on. It stays when music starts and
  shows the track. Tap it for the player.

The **After** slider sets the wait: 5 minutes by default, anything from 1 to
60.

Choose the look under **Face**. There are six faces: Aura (the default),
Sleeve, Almanac, Tuner, Orbit and Hairline. Under the face, four switches
of its own turn **Now playing**, **Weather**, **Photo background** and
**Low light at night** on or off. Low light at night needs **Night mode** on
in **Settings → Screen**.
If you want the clock most of the time, choose **Always** and set **After**
to 1 minute.
See [Themes](/guide/themes).

### Can I change how the player looks?

Yes. There are three player themes: **Aura** (the default), **Immersive** and
**Amber**. Change it in **Settings → Appearance**. See
[Themes](/guide/themes). If your panel was on the old SonosESP theme, it moved
to Aura in 2.5.0.

### Where do the lyrics come from?

From [LRCLIB](https://lrclib.net), a free lyrics database. The panel only shows
lyrics that are time-synced to the song, so some tracks have none. Switch
them on or off with the lyrics button on the player, or with **Synced lyrics**
in **Settings → Appearance**. On Amber they share the shelf with
**Clock on the player**, so only one of the two can be on there.

### Can I use the panel in my language?

The menus come in English, Danish, Dutch, French and German: **Settings → System →
Language**. The panel restarts to change it. If yours is missing, you can
[add it](/guide/translate) without programming.

### Can it show song titles in my language?

Song titles, artists, albums and lyrics with
accented Latin letters display fine, including Polish, Czech, Slovak,
Hungarian, Turkish, Romanian, Croatian, Slovenian, Latvian and Lithuanian
(ł, ř, ő, ş, ș, ž), so Beyoncé, Björk and Łódź look right. Vietnamese, Cyrillic,
Greek, Chinese, Japanese, Korean, and right-to-left scripts such as Arabic and
Hebrew are not covered.

### Why does the title not show "Remastered"?

**Settings → Appearance → Tidy song titles** is on by default and hides tags
such as "- Remastered 2011", "(Mono)" or "[Deluxe Edition]" at the end of a
title. Turn it off to see the full title. See
[Themes](/guide/themes#tidy-song-titles).

### Can I skip tracks by swiping?

Yes. Swipe left on the album cover for the next track and right for the
previous one. See [Themes](/guide/themes#swipe-the-cover-to-skip).

### Is there a sleep timer?

Yes, on every player theme. On Aura it is the timer button, the last one
under the volume. Pick 15, 30, 45, 60 or 90 minutes. While it runs you can
change to another preset or turn it off (Amber also has **+15**). It uses the
speaker's own timer, so a timer you set in the Sonos app shows up on the panel
too.

### Can it show the battery level of my Sonos Move or Roam?

Yes. Portable speakers show their battery level in Rooms, in
**Settings → Speakers** and on the player itself (on Aura, in the line under
the cover). The colour turns yellow below 50% and red
below 20%.

### Is "Night mode" in the Screen settings the same as Sonos Night Sound?

No. **Settings → Screen → Night mode** is for the panel: between the
**Hours** you choose, once **Auto-dim after** has dimmed it, the screen rests
at a lower brightness, or goes dark if you set **Night brightness** to 0. The
same hours are the clock's [night hours](/guide/themes#night-hours). The soundbar's Night Sound and speech
enhancement are not controlled from the panel.

### Does the screen still flash blue when I save a setting?

Not since 2.4.1. That release stopped the blue flashes on settings saves and
restarts, and should stop them while an update installs too. The update that
installs 2.4.1 is written by 2.4.0, so that one may still flash once.

### The panel restarted on its own. Should I worry?

Have a look at **Settings → System → Recent restarts**. It lists the last 8
restarts, newest first. The amber ones are unexpected and worth reporting. See
[The panel restarted on its own](/TROUBLESHOOTING#the-panel-restarted-on-its-own).

## Sonos compatibility

### Do I need a Sonos account, or to log in on the panel?

No. The panel talks straight to your speakers over your home network. There is
no account and no sign-in on the device.

### Can I play my streaming services?

Yes, through what you have saved in the Sonos app. Your Sonos Favorites and
Sonos Playlists play from the panel, along with your music library, internet
radio and line-in, if your speakers have them. You cannot search a service's
catalogue from the panel, so save things in the Sonos app first. You can pin
up to six favourites for one-tap play, and add playlists, albums and tracks to
the queue from the Library. See
[Music sources](/guide/sources).

### Does it work with Sonos S1?

The code is written around S2 behaviour, and S1 has not been confirmed either
way. If you try it on an S1 system, please tell us how it went in
[Discussions](https://github.com/OpenSurface/SonosESP/discussions).

### Does it handle groups, soundbars and line-in?

Yes. You can switch rooms, and group and ungroup them in Rooms (tap the room
name on the player) or **Settings → Speakers**.
When the room you control is in a group, the volume slider moves the whole
group, and the Rooms drawer on Aura also has a small slider for each room of
the group, so you can set one room on its own. When a soundbar plays TV audio or a speaker plays line-in, the player
shows that instead of a track. Bonded Subs, surrounds and the second speaker of
a stereo pair are left out of the speaker list, so you only see rooms you can
actually pick.

### What can it not do?

These are not in the firmware:

- alarms
- EQ (bass, treble, loudness)
- soundbar Night Sound and speech enhancement
- crossfade
- searching a music service
- a physical volume knob
- showing the panel's own battery level

The [Features](/guide/features) page lists everything it does.

## Privacy and updates

### How do updates work?

The panel updates itself over Wi-Fi:

1. Go to **Settings → System**.
2. Tap **Check now**.
3. Tap **Install update**.

It picks the right build for your board by itself, and your settings are kept.
If a new version crashes or freezes in its first minute, the panel goes back to
the previous one on its own. The panel also shows a small *Version X is ready*
popup when a new version is out. If you want it hands-free, **Install updates
automatically** (off by default) installs Stable updates between 03:00 and
05:00, when nothing is playing and the release is at least three days old. See
[Updating](/guide/updates), or
[Updates fail or stop partway](/TROUBLESHOOTING#updates-fail-or-stop-partway)
if one gets stuck.

### What is the difference between Stable and Nightly?

Stable gets the regular releases and is the default. Nightly gets the newest builds
first, and test builds can break. Switch between them with **Channel** in
**Settings → System**. There are only these two channels.

### Does the panel send anything about me?

Very little. Once per startup it sends an anonymous count that carries only the
firmware version and the screen size. If an update ever rolls back, it sends one
extra count saying so. There is no device ID, no MAC address, no network name,
no music data and no cookies. Switch it off with **Count this panel** in
**Settings → System**.

To show lyrics, weather, clock photos and album art, and to check for updates,
the panel also connects to those services directly. Weather location is looked
up from your IP address over plain HTTP, but only if you leave
**Settings → Clock → Location** on **Where I am**. Pick a city or enter
coordinates instead and that lookup never happens. The full list is in
[PRIVACY.md](https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md).

### How do I reset it completely?

There is no factory-reset button on the panel. To start from scratch, run the
installer again and tick the erase option, or erase the flash with esptool. See
[Start completely fresh](/TROUBLESHOOTING#start-completely-fresh).

### How can I help?

Report bugs and ideas on
[GitHub](https://github.com/OpenSurface/SonosESP/issues). Show off your setup
with a [showcase post](https://github.com/OpenSurface/SonosESP/issues/new?template=showcase.yml),
or support the project on [Ko-fi](https://ko-fi.com/pizzapasta).
