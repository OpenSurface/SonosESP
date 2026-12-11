---
title: "First-time setup: Wi-Fi, speakers, music"
description: "Set up your SonosESP Sonos remote after installing - connect it to Wi-Fi, scan for your Sonos speakers, pick a room, set the time zone and start playing music."
---

# First-time setup

You have [installed SonosESP](/guide/install) and the panel has restarted. This
page takes you from there to music playing, which usually takes a few minutes.
You only do it once: the panel remembers everything through restarts and
updates.

In short: **Wi-Fi first, then your speaker, then play something.** All of it
happens in Settings, on the panel itself.

## 1. First boot

Here is what to expect:

- **7-inch only:** you may first see colour bars and **"Can you read this?"**.
  If the picture looks right, tap **Looks good**. If it is striped or blank, wait.
  After 20 seconds it restarts and tries the other screen setting.
- **The start-up screen** shows a progress bar and three checks: **Display**,
  **Wi-Fi** and **Speakers**. On a fresh install, Wi-Fi says **Not configured**
  and Speakers says **Waiting for network**. That's normal.
- Then the **player** appears, saying **Not Playing**.

No Wi-Fi screen pops up by itself, so the next step is to open Settings.

## 2. Connect to Wi-Fi

1. On the player, tap the **gear** icon (top right on the default Amber look).
   Settings opens, with a menu down the left side.
2. Tap **WiFi** in that menu, then tap **Scan** at the top.
3. Tap your network in the list. A password box and an on-screen keyboard
   appear.
4. Type your password and tap **Connect**.

When it works, the status line turns green and says **Connected to** your
network's name, with the panel's address after it. The Wi-Fi screen also shows
the signal strength, which is handy when you're choosing where to put the panel.

If it doesn't connect, the status line says why:

| Message | What to do |
|---|---|
| Failed: Authentication failed - check password | The password is wrong. It is case-sensitive. |
| Failed: Network not found | The panel can't see that network any more. Move closer and scan again. |
| Failed: Connection timeout - check password and try again | The router didn't finish connecting. Check the password and retry. |
| Failed: Connection lost | The connection dropped. Try again. |

::: tip Wi-Fi is 2.4 GHz only
The panel's Wi-Fi chip doesn't do 5 GHz. Most routers broadcast both, so this is
usually fine. If yours only offers 5 GHz, or the panel won't join a network that
uses one name for both, turning on 2.4 GHz (or giving it its own name) usually
sorts it.

Hidden networks don't appear in the scan, and networks that need you to log in on
a web page (common for guest Wi-Fi) won't work. On a mesh system with several
access points, the panel joins the strongest one.
:::

## 3. Find your Sonos speakers

1. Still in Settings, tap **Speakers** in the left menu.
2. Tap **Scan**, and give it a few seconds. The list fills with your rooms, and
   the status line says how many Sonos devices it found.
3. **Tap the room** you want this panel to control.

The panel goes straight back to the player, now showing whatever that room is
playing. You can switch rooms at any time, here or from the player.

The panel has to be on the same network as your speakers. If the scan finds
nothing, see
[It can't find my speakers](/TROUBLESHOOTING#no-sonos-speakers-found).

## 4. Play something

If the room is already playing, you'll see it straight away: artwork, title, and
lyrics if the song has synced ones.

If it's quiet, open **Settings → Sources** and pick something. **Favorites** is
the quickest start, because it holds everything you have saved in the Sonos app,
from any streaming service. Tap an item and it starts playing, and the panel
returns to the player. More in [Music sources](/guide/sources).

That's it. You have a working Sonos touchscreen.

## 5. Set your time zone

The panel's clock starts on **UTC**, so set your own: **Settings → Clock**, then
the **Time Zone** card, then **Timezone**. While you're there, turn on
**12-hour format** if you prefer it to the 24-hour clock.

## Make it yours (optional)

A few things worth knowing about, all in Settings:

- **Change the look.** **General → Theme → Player appearance** switches between
  Amber, SonosESP and Immersive. See [Themes](/guide/themes).
- **Turn on the clock screensaver.** It is off until you choose when it appears:
  **Clock → Activate clock** offers *On inactivity*, *When paused* and
  *When stopped*. Pick a face from **Face** in the same card.
- **Weather.** The clock shows the weather, with your location guessed from your
  internet connection. To set it yourself, change **Clock → Weather →
  Location method** to *Predefined city* or *Custom coordinates*. Turn on
  **Temperature unit** for Fahrenheit.
- **Brightness and dimming.** **Display** has the screen brightness, how long
  before it dims and how dim it goes, and **Night hours** for a darker screen
  overnight.
- **Lyrics or a clock on the player.** **General → Lyrics & clock** turns synced
  lyrics on or off. On the Amber look you can show a clock there instead; turning
  one on turns the other off.
- **Anonymous count.** By default the panel sends one anonymous "a panel started"
  message per start-up (and one more if an update ever rolls back), so the
  project knows roughly how many panels are in use. It carries only the firmware
  version and screen size. Turn off
  **General → Anonymous stats → Count this panel** to stop it. Full details are
  in the [privacy notes](https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md).

## Getting around

- **The player is home.** Everything starts here.
- **The gear opens Settings.** The **×** at the top of the Settings menu takes you
  back to the player.
- **The queue and room list open over the player**, so the controls stay in
  reach. Tap outside to close them.
- **Leaving the clock:** touch the screen. During night hours the first touch only
  brightens the screen, so you can check the time without leaving the clock.

## Next time it starts

The panel remembers your Wi-Fi and the room you picked, and reconnects to them on
its own. If that speaker isn't reachable when the panel starts (switched off, for
example), the start-up screen says so. Go to
**Settings → Speakers → Scan** and tap the room again.

Your settings survive restarts and [updates](/guide/updates). Only an erase
during a fresh install clears them.

Something not right? [Troubleshooting](/TROUBLESHOOTING) covers the common
problems, including
[Wi-Fi that won't connect](/TROUBLESHOOTING#wi-fi-wont-connect).
