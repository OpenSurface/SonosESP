---
title: "Troubleshooting: black screen, Wi-Fi, speakers, updates"
description: Fixes for a black screen, Wi-Fi that won't connect, missing speakers, failed updates and surprise restarts, with quick checks first and deeper steps after.
---

# Troubleshooting

Find the problem that matches yours below. Each section starts with the quick
checks that fix most cases, then goes deeper. If nothing here helps,
[open an issue](https://github.com/OpenSurface/SonosESP/issues) and include a
[serial log](#how-to-get-a-serial-log) if you can. It usually points straight
at the cause.

**Installing:** [The computer can't see it](#the-computer-cant-see-the-device) ·
[Backlight never comes on after a first install](#black-screen-from-the-very-first-install-esp32-p4-rev-3-x) ·
[Start completely fresh](#start-completely-fresh)

**Screen:** [The screen stays black](#the-screen-stays-black) ·
[7-inch stripes or blank picture](#_7-inch-screen-stripes-or-blank-after-flashing) ·
[Blue flashes](#the-screen-flickers-during-an-update) ·
[Dim or dark screen](#the-screen-is-dim-or-goes-dark) ·
[No clock](#the-clock-never-appears) ·
[Wrong time](#the-time-is-wrong)

**Network and music:** [Wi-Fi](#wi-fi-wont-connect) ·
[Speakers](#no-sonos-speakers-found) ·
[Album art](#album-art-doesnt-appear) ·
[Lyrics](#lyrics-dont-appear)

**Updates and stability:** [Updates fail](#updates-fail-or-stop-partway) ·
[Blank after an update](#blank-screen-after-an-update) ·
[Restarted on its own](#the-panel-restarted-on-its-own) ·
[Froze](#it-froze) ·
[Serial log](#how-to-get-a-serial-log)

---

<a id="the-computer-cant-see-the-device"></a>

## The computer can't see the device

You plug the panel in and nothing happens on the computer: no new port, nothing
in Device Manager, and the installer lists nothing to connect to. **This is
almost never a broken board.** Work through these in order.

**Quick checks**

1. **Use the other USB-C port.** This is the most common cause by far. The
   board has two USB-C ports and only one of them talks to a computer:

   | Port | What it's for |
   |---|---|
   | **Full-speed Type-C** | Flashing and serial. **Use this one** |
   | **High-speed Type-C** | USB host/OTG. Looks completely dead to a computer |

   They look identical. On the wrong one there's no sound, no Device Manager
   entry, nothing, exactly like a dead board.
2. **Try a different cable.** Many USB-C cables only carry power. A cable
   that charges your phone proves nothing; use one you know carries data.
3. **Use a desktop Chrome, Edge or Opera.** Firefox, Safari and phone browsers
   can't talk to the board.

**Deeper steps**

- **Force recovery (bootloader) mode.** This works even if the firmware on
  the board crashes at start-up. There are two small buttons next to each other
  on the board, usually marked `BOOT`/`IO0` and `RST`/`EN`:
  1. Hold **one** of them down.
  2. Keep holding it while you plug in the cable.
  3. Hold for about 2 more seconds, then let go.

  If nothing changes, repeat with **the other button**. One of them is BOOT,
  and that's the one that forces recovery mode. On some boards the buttons
  aren't fitted and there are only solder pads. That's normal; rely on the
  quick checks above.
- **Drivers.** The ESP32-P4 uses its own built-in USB serial, so Windows
  10/11, macOS and Linux normally need no driver. If Device Manager shows an
  *unknown device* rather than nothing at all, the board is alive and it's a
  driver or cable issue, not damage.
- **Linux:** if the port appears but can't be opened, add yourself to the
  `dialout` group (`sudo usermod -a -G dialout $USER`), then log out and back
  in.

If the board doesn't appear **in recovery mode, on the right port, with a
known-good data cable, on more than one computer**, it may genuinely be
damaged.

---

## The screen stays black

**Quick checks**

- **Is the backlight on?** Look closely, in a dim room or at an angle. This
  one question splits the problem in two:
  - **Backlight on, but the picture is striped, blank or broken, on a
    7-inch:** that's the first-boot screen check. Wait 20 seconds. See
    [7-inch stripes or blank picture](#_7-inch-screen-stripes-or-blank-after-flashing).
  - **Backlight never comes on at all after a first install:** your board
    probably needs the other build. See
    [The backlight never comes on](#black-screen-from-the-very-first-install-esp32-p4-rev-3-x).
- **Is it night-time?** If **Night mode** is on and **Night brightness** is
  0, the screen switches off at night. Touch it and it wakes.
- **Has it just dimmed?** After a while without a touch the screen dims to
  your **Dim to** level. Touch it to wake. See
  [Dim or dark screen](#the-screen-is-dim-or-goes-dark).
- **Did it go black right after an update?** See
  [Blank screen after an update](#blank-screen-after-an-update).

**Deeper steps**

- Try a different USB power adapter and cable. A weak supply can stop the
  panel starting properly. If it has restarted, **Recent restarts** will show
  **Power dipped** (see [Restarted on its own](#the-panel-restarted-on-its-own)).
- Connect it to a computer and read the [serial log](#how-to-get-a-serial-log).
  If the log shows nothing from SonosESP at all, the firmware isn't starting.
  Reinstall with the [web installer](https://opensurface.github.io/SonosESP/guide/install).

---

<a id="_7-inch-screen-stripes-or-blank-after-flashing"></a><a id="7-inch-screen-stripes-or-blank-after-flashing"></a>

## 7-inch screen: stripes, or blank after flashing

GUITION changed the LCD on the 7-inch partway through production without
changing the product code, so two different screens ship as the same model.
They need different settings, and nothing in the firmware can tell them apart.
So on first boot, the panel lets you tell it.

**You don't need to know which one you have.** After installing, the screen
shows colour bars and asks **"Can you read this?"**, with a countdown at the
bottom (*Display option 1 of 2 - trying the next one in …*).

- **The picture looks clean** (bars run edge to edge, text readable): tap
  **Looks good**. It never asks again.
- **The screen is striped, blank, or the bars are broken:** **do nothing**.
  After 20 seconds it restarts with the other setting and asks again.

That's the whole fix: just wait when it looks wrong. Don't reinstall. The
restarts appear in **Recent restarts** as **Screen setup**, which is expected.

**If nobody tapped in time.** If neither option was confirmed (say the panel
was left alone on first boot), it settles on the first option and stops
asking. There's no setting to bring the question back. If your screen is wrong
after that, reinstall with the
[web installer](https://opensurface.github.io/SonosESP/guide/install) and
choose to **erase the device**. The question then appears again on the next
start. This also clears your Wi-Fi and other settings.

More about 7-inch boards: [7-inch screens](./MULTI_SCREEN_SUPPORT.md).

---

<a id="black-screen-from-the-very-first-install-esp32-p4-rev-3-x"></a>

## Black screen from the very first install (ESP32-P4 rev 3.x)

A brand-new panel installs and verifies without an error, but the screen and
its backlight never come on. The board most likely has the newer **ESP32-P4
revision 3.x** chip and needs the separate rev3 build. GUITION started
shipping these under the same product code, and nothing on the box tells you.

On a **7-inch**, rule out the screen check first: if the backlight is on and
you see colour bars, stripes or a blank picture, that's the
[screen check](#_7-inch-screen-stripes-or-blank-after-flashing). Wait for it.
The rev3 symptom is the backlight never coming on at all.

**Quick fix**

Run the [web installer](https://opensurface.github.io/SonosESP/guide/install)
again and pick the other option in the second step:

| Panel | Choose this for a rev 3.x chip | Instead of |
|---|---|---|
| **4-inch** | **Revision v3.x** | Revision v1.x or older |
| **7-inch** | **Board V3 (P4V3X)** | Board V1 or V2 |

If you guessed wrong, install the other one over the top. Nothing is damaged.

**How to tell which chip you have**

- **7-inch: the sticker on the board.** Ending in `-V3` (GUITION's P4V3X)
  means a v3.x chip. [Hardware](./guide/hardware.md#the-7-inch-board-versions-and-the-sticker)
  explains how to read it.
- **The serial log** (v2.4.0 and later) says it in the first few lines. A
  board reporting `rev v3.x` needs the rev3 build:

  ```
  [CHIP] ESP32-P4 rev v1.0 - image built for v0.1..v1.99 (pre-rev3 build)
  ```

**Good to know**

- The 7-inch rev3 build hasn't yet been run on a rev3 7-inch board. If you
  have one, please report how it goes.
- **Updates over Wi-Fi sort this out by themselves.** Once installed, the
  panel only ever downloads the build for its own chip.
- **Installing by hand?** Use the complete rev3 set, including
  `bootloader-r3.bin`, and don't mix parts. See
  [Flashing manually](./guide/install.md#flashing-manually-advanced).

The two builds exist because the two chip revisions lay out their internal
memory differently, so code built for one doesn't run on the other. The
features are the same.

---

<a id="the-screen-flickers-during-an-update"></a>

## The screen flashes blue

Older versions could flash the screen blue for a moment when you saved a
setting, when the panel restarted, and while an update was being written.
**Version 2.4.1 fixes this.**

**Quick checks**

- Check your version at the top of **Settings → System** (for example
  **SonosESP 2.5.0**). If it's older than 2.4.1, update.
- The update **to** 2.4.1 is installed by 2.4.0, so you may see blue one last
  time during that install. From then on the fix applies.

**If you still see it on 2.4.1 or later**

It's harmless, but please
[open an issue](https://github.com/OpenSurface/SonosESP/issues) saying what
you were doing at the time, with a [serial log](#how-to-get-a-serial-log) if
you can. Two kinds of line are especially useful:

```
[SCANOUT] cache_safe_irqs=1 control_internal=1
[SCANOUT] 2 new underrun(s), 2 since boot - worst frame gap ...
```

The first is printed at start-up. If it says `cache_safe_irqs=0`, the fix
couldn't switch itself on for your board, and the line ends
`(stock fallback: flash writes may still flash blue)`. The second only appears
when a blue frame actually happened.

**Why it happened**

The picture is streamed to the screen continuously from memory. Writing to
the panel's flash memory used to pause the part of the chip that keeps that
stream going. If a pause lasted longer than one frame, the screen showed blue
until the write finished. 2.4.1 keeps the stream running through those writes,
and puts the screen to sleep before every restart so its power-on blue never
shows. Updates should be covered too, though that's the case the fix is least
proven for so far.

---

## The screen is dim or goes dark

**Quick checks**

All of these live in **Settings → Screen**:

- **Auto-dim after**: Off, 15 s, 30 s, 1 min, 2 min or 5 min without a touch
  (30 s by default), then the screen dims. Choose **Off** to turn auto-dim off.
- **Dim to**: how bright it is once dimmed (20% by default). The lowest you
  can set is 1% on the 4-inch and 5% on the 7-inch.
- **Night mode**: if it's on, the screen rests at **Night brightness** between
  the **Hours** you set, once **Auto-dim after** has dimmed it, and 0 means
  fully off. A touch at night brightens it
  to **A touch at night wakes to**.
- **Brightness**: the normal level when you're using it.

Night mode belongs to the panel, not your speakers: it has nothing to do with
the Night Sound setting on a Sonos soundbar. Its hours also count as night for
the clock: **Low light at night** uses them, and during them music never
brings the player back over the clock. See
[Night hours](./guide/themes.md#night-hours).

---

## The clock never appears

The clock screensaver is **off until you turn it on**. Go to
**Settings → Clock** and set **Show the clock** to **When music stops** or
**Always**.

- With **Always** it appears **After** minutes (5 by default) after your last
  touch, whether music is playing or not.
- With **When music stops** it never appears while music or radio plays. It
  appears **After** minutes after the music stops (and after your last touch,
  whichever is later). TV audio and line-in count as stopped. If the panel
  loses the speaker for more than 30 seconds, that counts as stopped too.

The clock only comes up over the player. While Settings, the Library or a
drawer such as the Queue is open, it waits until you are back on the player.
More in [Themes and clock faces](./guide/themes.md).

If the clock goes back to the player whenever a song starts and you'd rather
it stayed, set **Show the clock** to **Always**. With **Now playing** on under
**Face**, the clock shows the track and the play controls itself.

## The time is wrong

The time zone is set to **Automatic**, which takes the zone from the weather
lookup. It needs **Weather** on and Location on **Where I am**, and the clock
shows UTC until a zone is known. With a preset city, typed coordinates or
Weather off, pick your time zone in
**Settings → Clock → Time zone**. Turn off **24-hour time** in the same
section if you prefer a 12-hour clock. The panel sets its clock from the internet, so it
needs to be online first.

---

<a id="wi-fi-wont-connect"></a>

## Wi-Fi won't connect

**First: start from the first screen.** On a fresh install, the start-up screen
shows **Wi-Fi: Not configured**, and then the Aura player shows **Wi-Fi is not
set up**. Tap **Set up Wi-Fi**. The network list opens already scanning. Pick
your network, type the password and tap **Connect**. If the panel has a Wi-Fi
saved but cannot join it, the screen says **Wi-Fi is not connected** and the
button reads **Choose Wi-Fi**. It keeps trying to reconnect by itself, so if
your network changed, choose it again. On Immersive and Amber, or any time
later, use the **gear**, then **Network**, tap **Change**, then **Scan**.
After a successful join from the first screen, the panel looks for your
speakers by itself, which takes about 20 seconds.

**What the messages mean**

| Message | What to do |
|---|---|
| `Authentication failed. Check the password and try again.` | Wrong password. Type it again carefully; it's case-sensitive |
| `Network not found. Move closer or scan again.` | The network wasn't seen. Check it's in range and is a 2.4 GHz network |
| `Still trying in the background. If it does not join in a minute, check the password.` | The router has not let the panel in yet. Mesh systems can take up to a minute. Wait; it keeps trying and saves the password when it joins. If it never does, type the password again |
| `Connection lost. Try again.` | It connected, then dropped. Move closer to the router and try again |
| `Could not connect. Try again.` | Something else went wrong. Try again, and restart the router if it keeps happening |

**Quick checks**

- **2.4 GHz only.** The panel's Wi-Fi can't use 5 GHz. If your router uses
  one name for both bands and the panel won't connect, temporarily splitting
  the bands is the reliable test.
- **Hidden networks** can't be chosen; the list only shows networks that
  broadcast their name.
- **Guest networks with a login page** (captive portals) won't work.
- **Special characters** in the password are fine, but check the on-screen
  keyboard entered exactly what you meant.

Once connected, your Wi-Fi details are saved and survive restarts and updates.
**Settings → Network** shows the live **Signal** in dBm; the closer to zero,
the stronger the signal.

**Mesh networks**

If several access points share one network name, the panel scans every
channel and joins the **strongest** one. This costs about a second when
connecting.

Some mesh routers (Orbi, Deco, Eero) ignore a new device's first attempt. The
panel tries again after 15 seconds and waits up to 45 seconds, then keeps
trying in the background.

**About the separate Wi-Fi chip**

Wi-Fi runs on a second chip on the board, an ESP32-C6, with its own firmware
from the factory. If you ever see a warning that its version (2.3.0 on current
boards) doesn't match the panel's own Wi-Fi driver (2.12.x), that gap is
normal and has been there on every release. There's no supported way to
update the Wi-Fi chip, and doing it wrongly can leave a board with no Wi-Fi at
all. For a real connection problem, a serial log is far more useful.

---

<a id="no-sonos-speakers-found"></a>

## It can't find my speakers

**Quick checks**

1. **Search for them.** After you join Wi-Fi from the **Set up Wi-Fi** screen
   on Aura, the panel searches once by itself. If that found nothing, or you
   joined some other way, tap **Search again**, on the **No speakers found**
   screen or in **Settings → Network**. Wait about 20 seconds while the button
   fills, then **tap a room** in Rooms to choose it.
2. **Check the panel is on Wi-Fi.** The start-up screen's Wi-Fi line, or
   **Settings → Network**, shows it.
3. **Same network.** The panel and your speakers must be on the same network.
   Guest networks, VLANs (a router feature that splits one network into
   separate segments) and some mesh setups block the traffic used to find
   speakers.
4. **Check your phone.** Make sure the Sonos app on a phone on the same Wi-Fi
   can see the speakers.

**If it worked before but now says "None - scan in Settings"**

The panel remembers the speaker you chose, and its address, and reconnects to
it at start-up. If that speaker was off, or your router gave it a new address,
the panel can't reach it. Tap the room name on the player to open Rooms, tap
**Find my other speakers** (or **Search again**), and tap the room. Reserving a fixed
address for the speaker in your router's settings stops this happening.

**A speaker is missing from the list**

Opening Rooms or **Settings → Speakers** adds the rooms your speakers report,
so most of them appear on their own. If one is still missing, tap
**Find my other speakers** (or **Search again**).

From 2.4.1, a **Sub**, **Sub Mini**, **surround speakers** and the second
speaker of a **stereo pair** are hidden on purpose, because none of them can
be controlled on its own. Choose the room they belong to.

**Deeper steps**

- Turn off **AP isolation** or **client isolation** on your router. That's a
  setting that stops devices on the same Wi-Fi from seeing each other, and it
  blocks the panel without any error.
- The panel finds speakers with SSDP, the discovery method Sonos uses: a
  multicast message (one sent to every device at once) on UDP port 1900. It
  then controls them over HTTP on port 1400. A network that blocks
  multicast or broadcast traffic can stop the search finding anything.
- If the search says `No speakers found on this network` (in Settings) or
  `No speakers found` (in Rooms), a
  [serial log](#how-to-get-a-serial-log) taken while searching shows what the
  panel heard. Look for `[SONOS]` lines.

---

<a id="album-art-doesnt-appear"></a>

## Album art doesn't appear

- Some sources simply don't provide artwork; radio stations often have none.
- A placeholder music note means "no artwork available", not a fault.
- **Amazon Music shows no covers at all:** update to 2.7.1 or later. Amazon's
  cover server stopped answering older versions. It is not your network or Pi-hole.
- Covers that carry embedded photo data (EXIF or a colour profile) used to
  fall back to the placeholder. They now display.
- If Wi-Fi dropped just as a track changed, the cover is fetched a few seconds
  after Wi-Fi comes back. It no longer waits for the next track.
- Very large images are skipped on purpose, to protect memory.
- Occasional misses after a long time running are usually memory pressure. A
  restart (**Settings → System → Restart**) brings it back.

---

<a id="lyrics-dont-appear"></a>

## Lyrics don't appear

**Quick checks**

- Make sure **Synced lyrics** is on, in **Settings → Appearance**, or with
  the lyrics button on the player. On the Amber theme it takes turns with
  **Clock on the player**: turning the clock on turns lyrics off.
- Lyrics come from [LRCLIB](https://lrclib.net/) and **only time-synced
  lyrics are shown**. Many songs don't have them, and that's the usual reason.

**Why some songs never get lyrics**

- Matching uses the artist and title that Sonos reports. Live versions,
  remasters and titles with extra text often don't match. With **Tidy song
  titles** on, the panel shows a shorter title but still looks up lyrics with
  the full one from Sonos, so that switch does not change what is found.
- Radio, line-in and TV audio have no lyrics.

---

## Updates fail or stop partway

The progress bar stops, or the update needs several tries.

**Quick checks**

- **Let it run.** Updates resume instead of starting again. If you see
  `Download stalled - resuming...` and then `Resuming from 47%...`, the
  recovery is working. It tries up to 6 times, each picking up where the last
  stopped, within 10 minutes in total.
- **Move the panel closer to the router**, or the router closer to the panel.
  The download is long, and a weak signal is the usual culprit.
- **Try again** from **Settings → System**. If it gave up, the panel restarts
  on the version you already had, so nothing is lost.
- **Automatic updates try each version once.** If you turned on **Install
  updates automatically** and an install failed or rolled back, the panel will
  not try that version again by itself. It shows the usual **Version X is
  ready** popup instead. Install it by hand from **Settings → System**.

**What the messages mean**

| Message | Meaning |
|---|---|
| `Download stalled - resuming...` | No data for 30 seconds. It carries on from where it stopped. Not an error |
| `Download slow - resuming...` | This attempt hit its time limit. The next one carries on from the same point |
| `Resuming from N%...` | Reconnecting and continuing from N%. Normal |
| `Download failed - try again later` | All 6 attempts used, or the 10-minute limit reached. The panel restarts on its current version |
| `Download failed (HTTP …)` | The server refused the request. Check the internet connection |
| `Download corrupted - try again` | The file didn't match the fingerprint GitHub publishes, so it wasn't installed |
| `Update failed: Could Not Activate The Firmware` | The image was refused, usually because it's for the other chip revision. Nothing was installed |
| `Finishing last update - try in a minute` | The last update is still in its first-minute trial. Wait a moment and try again |
| `No firmware URL - check for updates first` | Tap **Check now** before **Install update** |
| `v… available, no build for this screen` | That release has no file for your panel. Wait for the next one |
| `Network busy, try again` | The panel was busy with other network traffic. Try again |
| `Flash write failed: …` | The panel couldn't write to its memory. Use the web installer |
| `Not enough space for OTA` | The update won't fit. Use the web installer |

**Deeper steps**

- If it keeps failing, install the latest version with the
  [web installer](https://opensurface.github.io/SonosESP/guide/install)
  instead. That uses a USB cable, not Wi-Fi. Your settings are kept unless you
  choose to erase the device.
- A [serial log](#how-to-get-a-serial-log) of a failing update (`[OTA]` lines)
  shows exactly where it stopped.

More about how updates work: [Updating](./guide/updates.md).

---

## Blank screen after an update

**Most likely cause: the build for the other screen size was installed.** A
4-inch build on a 7-inch panel, or the reverse, starts the wrong display
driver, so the screen stays dark even though the panel is running.

This affected 7-inch panels updating **from v1.9.0 or earlier**, whose updater
could only find the 4-inch file. It was fixed in v1.10.0, but the fix only
helps once it's on the panel, so those panels need one reinstall by cable.

**Fix:** reinstall with the
[web installer](https://opensurface.github.io/SonosESP/guide/install) and
**pick the right screen size**. From then on, updates choose the right build
by themselves.

---

## The panel restarted on its own

The panel keeps a record of its restarts. **Settings → System →
Recent restarts** lists the last eight, newest first, with when each happened
and how long the panel had been running. **The amber ones are worth
reporting:**

| Shown as | What happened |
|---|---|
| **Crashed** | A firmware fault. The next start prints a crash summary in the [serial log](#how-to-get-a-serial-log); [COREDUMP.md](./COREDUMP.md) explains how to read it |
| **Froze (watchdog)** | Something stopped responding, and the watchdog restarted the panel |
| **Power dipped** | The power supply sagged. Try another USB power adapter or cable |
| **Low memory (self-restart)** · **Low memory after reconnect** | The memory Wi-Fi needs ran low, and the panel restarted to recover |
| **Wi-Fi did not reconnect** | Wi-Fi stayed down, and the panel restarted to try again |
| **Update failed, recovered** | An update didn't complete, and the panel restarted on the version it had |
| **Update rolled back** | A new version could not start its display or touch, so the panel restarted by itself and went back to the previous version. Please [open an issue](https://github.com/OpenSurface/SonosESP/issues) with the version you installed |

Everything else is expected: **You restarted it**, **Firmware update**,
**Screen setup** (the 7-inch screen check), **Powered on**, **Reset button**,
**USB connected** and the like. **USB connected** is what opening a serial
monitor looks like.

**What to do**

- One amber entry now and then is worth noting but not worrying about.
- If they keep appearing, make sure you're on the latest version. 2.4.1, for
  example, stopped one Wi-Fi driver fault from restarting the panel.
- Still happening? [Open an issue](https://github.com/OpenSurface/SonosESP/issues)
  with a photo of the list and, if you can, a serial log from the next start.

---

## It froze

If the screen stops responding to touch, unplug the panel and plug it back
in. Your settings are kept.

An occasional freeze when opening Settings is a known open problem
([#209](https://github.com/OpenSurface/SonosESP/issues/209)). It hasn't been
tracked down yet, so a [serial log](#how-to-get-a-serial-log) captured while
it happens is the most useful thing you could send.

---

## Start completely fresh

To wipe everything (Wi-Fi, speaker choice, theme, clock and display settings):

1. Open the [web installer](https://opensurface.github.io/SonosESP/guide/install).
2. Pick your panel, then your chip revision (4-inch) or board version
   (7-inch).
3. When it asks, choose to **erase the device**.
4. After installing, set up Wi-Fi again (tap **Set up Wi-Fi**; the panel then
   looks for your speakers by itself), and pick your room in Rooms. If it finds
   none, tap **Search again**. On a 7-inch, the
   screen check runs again first.

There's no reset button in the panel's own settings, so this is also the way
to clear a panel before you give it away.

---

## How to get a serial log

The log almost always names the exact failure, and it's the single most useful
thing to attach to an issue.

1. Connect the panel to your computer with a data cable (see
   [the USB section](#the-computer-cant-see-the-device) if it doesn't show up).
2. Open any serial monitor at **115200 baud**: Arduino IDE, PuTTY, `screen`,
   or:
   ```bash
   pio device monitor -b 115200
   ```
   Opening the monitor may restart the panel. That's normal.
3. Make the problem happen.
4. **Before posting**, check the lines around the problem for private details.
   Replace Wi-Fi names, IP addresses, room names, speaker IDs (`RINCON`),
   location coordinates and private URLs with placeholders. Use the same
   placeholder each time a value appears so we can follow what happened.
5. Paste just those lines into your issue, keeping the tags and error codes.

Useful tags to look for: `[OTA]`, `[WIFI]`, `[SONOS]`, `[ART]`, `[CLOCK]`,
`[REBOOT]`, `[BATT]`, `[SLEEP]`, `[CHIP]`, `[COREDUMP]`, `[SCANOUT]`.

---

## Still stuck?

[Open an issue](https://github.com/OpenSurface/SonosESP/issues) with:

- what you were doing and what happened;
- your screen size (4-inch or 7-inch), and on a 7-inch the board sticker
  (V1/V2 or V3) if you know it;
- your firmware version, shown at the top of **Settings → System**;
- a serial log if you can get one;
- if it restarted by itself, a photo of **Settings → System →
  Recent restarts**;
- a photo of the screen, if the problem is visual.
