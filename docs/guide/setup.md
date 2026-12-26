---
title: "First-time setup: Wi-Fi, speakers, music"
description: "Set up your SonosESP Sonos remote after installing - connect it to Wi-Fi, search for your Sonos speakers, pick a room, set the time zone and start playing music."
---

# First-time setup

You have [installed SonosESP](/guide/install) and the panel has restarted. This
page takes you from there to music playing, which usually takes a few minutes.
You only do it once: the panel remembers everything through restarts and
updates.

In short: **Wi-Fi first, then your speaker, then play something.** All of it
happens on the panel itself.

## 1. First boot

Here is what to expect:

- **7-inch only:** you may first see colour bars and **"Can you read this?"**.
  If the picture looks right, tap **Looks good**. If it is striped or blank, wait.
  After 20 seconds it restarts and tries the other screen setting.
- **The start-up screen** shows a progress bar and three checks: **Display**,
  **Wi-Fi** and **Speakers**. On a fresh install, Wi-Fi says **Not configured**
  and Speakers says **Waiting for network**. That's normal.
- Then, on the Aura player, the panel shows **Wi-Fi is not set up** and
  **Connect the panel to the same Wi-Fi as your Sonos speakers.** The panel
  does not wait for a network that cannot be there, so this comes up within a
  few seconds. Under it are **Set up Wi-Fi** and **Wi-Fi settings**.

The next step is **Set up Wi-Fi**. If the panel has a Wi-Fi saved but cannot
join it, the screen says **Wi-Fi is not connected** instead, and the main
button reads **Choose Wi-Fi**. The panel keeps trying to reconnect by itself.
If your network changed, choose it again. Immersive and Amber do not have this
screen. Use **Settings → Network** there (see below).

## 2. Connect to Wi-Fi

1. Tap **Set up Wi-Fi** (or **Choose Wi-Fi**). The **Wi-Fi networks** page
   opens and starts scanning by itself. The button fills up as the scan runs.
2. Tap your network in the list. A password box and an on-screen keyboard
   appear.
3. Type your password and tap **Connect**.

If you are on another player theme, or already past that screen, open the same
page by hand: tap the **gear** at the top right of the player, then
**Network** in the menu down the left. Next to the Wi-Fi card, tap **Change**,
then tap **Scan** at the top. **Wi-Fi settings** on the first screen takes you
to the same **Network** page.

When it works on the first screen, the panel shows **Wi-Fi connected** and
**Looking for Sonos speakers. This takes about 20 seconds.**, then finds your
speakers and opens Rooms by itself. Carry on at step 3 below. If you joined
from **Settings → Network**, you are back on **Network** instead. The Wi-Fi card shows your
network's name and **Connected · good signal** (or fair, or weak), with the
panel's **IP address** and its **Signal** in dBm underneath. That is handy when
you're choosing where to put the panel.

If it doesn't connect, a line under the password box says why:

| Message | What to do |
|---|---|
| Authentication failed. Check the password and try again. | The password is wrong. It is case-sensitive. |
| Network not found. Move closer or scan again. | The panel can't see that network any more. Move closer and scan again. |
| Still trying in the background. If it does not join in a minute, check the password. | The router has not let the panel in yet. Mesh routers can take up to a minute. Wait; it keeps trying and saves the password when it gets in. If it never joins, type the password again. |
| Connection lost. Try again. | The connection dropped. Try again. |
| Could not connect. Try again. | Something else went wrong. Try again, and check the router if it keeps happening. |

::: tip Wi-Fi is 2.4 GHz only
The panel's Wi-Fi chip doesn't do 5 GHz. Most routers broadcast both, so this is
usually fine. If yours only offers 5 GHz, or the panel won't join a network that
uses one name for both, turning on 2.4 GHz (or giving it its own name) usually
sorts it.

Hidden networks don't appear in the scan, and networks that need you to log in on
a web page (common for guest Wi-Fi) won't work. On a mesh system with several
access points, the panel joins the strongest one. Some mesh routers ignore a
new device's first try; the panel tries again after 15 seconds and waits up
to 45.
:::

## 3. Find your Sonos speakers

After **Set up Wi-Fi** the panel does this for you, so if Rooms has already
opened, tap the room you want and skip to step 4. It does not do it when a
speaker was already remembered from before, or when the join took longer than
the 45 seconds the dialog waits (it carries on in the background). In those
cases, or if nothing was found, search by hand:

1. Tap **Search again**: on the **No speakers found** screen, or under
   **Speakers** on the same **Network** page.
2. Give it about 20 seconds. The button fills up while it searches, and the
   line under it says how many speakers it found.
3. **Rooms** opens with every room it found. **Tap the room** you want this
   panel to control.

The player now shows whatever that room is playing. You can switch rooms at
any time: tap the room name at the top of the player.

The panel has to be on the same network as your speakers. If the search finds
nothing, see
[It can't find my speakers](/TROUBLESHOOTING#no-sonos-speakers-found).

## 4. Play something

If the room is already playing, you'll see it straight away: artwork, title, and
lyrics if the song has synced ones.

If it's quiet, the player offers **Open library** and **Favorites**. (The
Library button next to the room name at the top opens the Library.)
**Favorites** opens your Favorites list straight away. It is the quickest
start, because it holds everything you have saved in the Sonos app, from any
streaming service. Tap an item and it starts playing.

Once you have favourites you play a lot, you can pin up to six of them. On
Aura, pinned favourites then show on this quiet player as buttons, so one tap
starts them. See [Pinned favourites](/guide/sources#pinned-favourites). More in
[Music sources](/guide/sources).

That's it. You have a working Sonos touchscreen.

## 5. Set your time zone

The clock's time zone is set to **Automatic**. It shows **UTC** until the
weather lookup tells it where you are, and then it follows your location. This
needs **Weather** on and Location on **Where I am**. If you use a preset city or
typed coordinates, or have turned Weather off, pick your zone yourself: **Settings → Clock →
Time zone**. Any named zone you pick stays, and Automatic only applies when you
choose it again. While you're there, turn off **24-hour time** if you prefer a
12-hour clock.

## Optional settings

A few things worth knowing about, all in Settings:

- **Change the look.** **Appearance** switches between Aura, Immersive and
  Amber and, on Aura, sets the **Colour** (from the cover, or one fixed
  colour). See
  [Themes](/guide/themes).
- **Turn on the clock screensaver.** It is off until you choose when it appears:
  **Clock → Show the clock** offers *When music stops* (the player while music
  plays, the clock once it stops) and *Always* (the clock even with music on).
  Pick a face under **Face**.
- **Weather.** The clock shows the weather, with your location guessed from your
  internet connection. To set it yourself, set **Clock → Location** to
  *A city* or *Coordinates*. Pick **°F** under **Temperature** for Fahrenheit.
- **Brightness and dimming.** **Screen** has the **Brightness**, how long
  before it dims (**Auto-dim after**), how dim it goes (**Dim to**), and
  **Night mode** for a darker screen overnight.
- **Lyrics and a clock on the player.** **Appearance** has **Synced lyrics**
  and **Clock on the player**. On Aura both can be on: the lyrics run over the
  cover and the clock sits in the line under it. On Amber they share one shelf,
  so turning one on turns the other off.
- **Language.** The panel starts in English. **System → Language** offers Danish,
  Dutch, French and German; the panel restarts to change it. You can also
  [add your own language](/guide/translate).
- **Updates.** By default you install updates yourself. **System → Install
  updates automatically** can do it overnight instead. See
  [Updating](/guide/updates#install-updates-automatically).
- **Anonymous count.** By default the panel sends one anonymous "a panel started"
  message per start-up (and one more if an update ever rolls back), so the
  project knows roughly how many panels are in use. It carries only the firmware
  version and screen size. Turn off **System → Count this panel** to stop
  it. Full details are
  in the [privacy notes](https://github.com/OpenSurface/SonosESP/blob/main/PRIVACY.md).

## Getting around

- **The player is home.** Everything starts here.
- **The gear opens Settings**, on **Appearance**. Settings has six sections
  down the left: Appearance, Screen, Clock, Speakers, Network and System. The
  **back arrow** at the top left takes you back to the player, and the small
  player at the bottom of the menu plays, pauses and skips without leaving
  Settings.
- **The Library button**, between the room name and the gear, opens your
  music. See [Music sources](/guide/sources).
- **Rooms, the queue and the sleep timer open over the player**, so the
  controls stay in reach. Tap outside to close them.
- **Leaving the clock:** touch the screen. During night mode, once the screen has
  dimmed, the first touch only brightens it, so you can check the time without
  leaving the clock.

## Next time it starts

The panel remembers your Wi-Fi and the room you picked, and reconnects to them on
its own. If that speaker isn't reachable when the panel starts (switched off, for
example), the start-up screen says so. Tap the room name on the player to open
Rooms (or go to **Settings → Speakers**). The other rooms usually appear by
themselves. If one is missing, tap **Find my other speakers** (it says
**Search again** once several rooms are known), then tap the room.

Your settings survive restarts and [updates](/guide/updates). Only an erase
during a fresh install clears them.

Something not right? [Troubleshooting](/TROUBLESHOOTING) covers the common
problems, including
[Wi-Fi that won't connect](/TROUBLESHOOTING#wi-fi-wont-connect).
