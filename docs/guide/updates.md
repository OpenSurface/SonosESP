---
title: Updating the firmware over Wi-Fi
description: SonosESP updates itself over Wi-Fi. How to check for updates, Stable vs Nightly, what happens during an install, and the safety net that undoes a bad update.
---

# Updating

The panel updates itself over Wi-Fi, so once it's installed you never need a
computer again. This is often called an OTA (over-the-air) update.

## Check for an update

1. Tap the **gear** on the player, then choose **System**, the last item in
   the left-hand list. The top card shows the version you have.
2. Tap **Check now**. The button fills up while it checks. If you're up to
   date, the card says so, for example **Up to date · checked today at 18:02**.
3. If there's something newer, the card says **Version X is available**, with
   **You have Y · Stable channel** under it. Tap **Install update**, or
   **Later** to leave it for now.

![Settings, System: the installed version with Check now, the Channel, Restart, Recent restarts, Count this panel and About](/aura/settings-system.webp)

You don't have to remember to look. About ten minutes after the panel starts,
and then once a day, it checks by itself. If the panel is offline or too busy
to start a check, it tries again in five minutes.

If there's a new version, a small popup appears at the top of the screen
saying **Version X is ready**, with an **Update** button. Tap it to open
**Settings → System**, where the install starts.

![The update popup at the top of the player: Version 2.5.0 is ready, with an Update button](/aura/update-popup.webp)

The panel knows its own screen size and chip revision, so it always downloads
the build that matches. You never have to pick a file.

## Install updates automatically

If you would rather not do it by hand, **Settings → System** has a switch,
**Install updates automatically**, under **Channel**. It says "Overnight, when
nothing is playing. Stable only." It is **off by default**.

When it is on, the panel installs a new Stable version by itself, using the
same install, trial and rollback as the **Install update** button. It waits
until all of these are true:

- the channel is **Stable** (never on Nightly);
- the daily check has found a newer version, and that check is no more than
  about a day old;
- that release has been out for at least three days, so a release that was
  just published, or that keeps being replaced, is not installed yet;
- the local time is between 03:00 and 05:00, which needs the clock's time zone
  to be known (see below);
- no music is playing on the selected speaker, and nobody has touched the
  panel for 10 minutes. A soundbar on its TV input, or a speaker on line-in,
  does not count as music, so it does not hold the update back;
- Wi-Fi is up, and the panel is not busy with a download, a search or an
  earlier update's trial minute.

Each version is tried **once**. If that install fails, is refused or rolls
back, the panel does not try it again by itself. You still get the usual
**Version X is ready** popup, and you can install it by hand from **Settings →
System**. A newer release gets its own single try. Opening **Settings →
System** clears the result of the last check, so automatic install then waits
for the next daily check or for **Check now**.

A panel that was dimmed, or dark at night, stays at that level through the
restarts of the install instead of lighting the room. The first touch wakes it
as usual.

If the line under the switch reads **Needs a time zone: Settings > Clock >
Time zone**, the panel does not know where it is, so it cannot tell when the
night is and will not install by itself. This happens when the time zone is
**Automatic** and the weather is off or set to a named city. Pick your zone
under **Settings → Clock → Time zone**, or turn the weather on with the
location **Where I am**, and the line goes back to normal.

## Stable and Nightly

**Channel**, in **Settings → System**, has two choices:

- **Stable** is the default and the right choice for nearly everyone. These
  are the tested releases.
- **Nightly** gets test builds of what's coming next, before they're
  released. The panel's hint says "Nightly carries the latest test builds",
  and test builds can break. Choose it if you're happy to try new things
  early and report problems.

A few things are worth knowing if you switch:

- On **Stable**, the panel only offers a version with a **higher number** than
  the one you have. Nightly builds are often numbered the same as, or higher
  than, the latest stable release. So if you go back from Nightly to Stable,
  the panel may stay on the nightly until the next stable release is out. To
  go back straight away, reinstall with the [web installer](#the-web-installer-as-a-fallback).
- On **Nightly**, the panel offers whichever nightly build is newest, even if
  its number is lower than yours. Check the version in **Version X is
  available** before you tap **Install update**.

## What happens during an update

1. You tap **Install update**. The panel says **Restarting to install
   update...** and restarts. It does the download straight after starting
   up, before anything else is running, because the download needs most of
   the panel's memory to itself.
2. An install page comes back, titled **Installing version X**, with a
   progress ring and three steps: **Download**, **Install** and **Restart**.
   It shows connecting, downloading, then **Installing & verifying...**.
   Before anything is installed, the panel checks the download against the
   fingerprint (SHA-256) that GitHub publishes for the file, so a damaged
   download is thrown away rather than installed.
3. It says **Restarting to apply update...** and starts up on the new version.

Your Wi-Fi, speaker choice and every setting are kept. Your speakers carry on
playing throughout, since the panel is only the remote.

::: warning Keep the panel plugged in
The install page reminds you of this: "Keep the panel powered. It restarts
by itself when it is done." If the power does go
mid-download, the panel normally starts up on the version it had, because the
new one isn't switched on until it has been fully downloaded and checked. If
it doesn't start, reinstall with the [web installer](#the-web-installer-as-a-fallback).
:::

## Rollback

A new version starts out **on trial**. If it crashes or freezes within its
first 60 seconds, the panel automatically goes back to the version it had
before. After a healthy minute, the new version is confirmed and stays.

During that minute, **Install update** won't start another install. It shows
**Finishing last update - try in a minute** instead. Wait a moment and tap it
again.

The same safety net covers an update that cannot start the display or the
touch at all. Instead of staying dark until you unplug it, the panel restarts
by itself and returns to the previous version. **Settings → System → Recent
restarts** then lists **Update rolled back**.

If you find yourself back on the old version after an update, that's the
safety net at work. Please
[open an issue](https://github.com/OpenSurface/SonosESP/issues) so we can
find out why.

## If an update stops partway

It picks up where it left off. If the download stalls, the panel reconnects
and continues from the point it reached instead of starting over. It tries up
to six times, within ten minutes in total. Seeing **Download stalled -
resuming...** or **Resuming from 47%...** means the recovery is working, so
let it run.

If it gives up, it shows **Download failed - try again later** for a few
seconds, then restarts on the version you already had. Nothing is lost. Move
the panel closer to the router if you can, and try again.

For every message and what to do about it, see
[Updates fail or stop partway](/TROUBLESHOOTING#updates-fail-or-stop-partway).

## Protection against the wrong file

From version 2.4.1, every firmware image says which ESP32-P4 chip revisions
it can run on. If an image for the other revision ever reached your panel,
the update would stop with **Update failed: Could Not Activate The Firmware**
and nothing would be installed. In normal use you'll never see this, because
the panel picks its file by name in the first place.

## The web installer as a fallback

The [web installer](/guide/install) does the same job over a USB cable from
a desktop browser. Use it when:

- an update over Wi-Fi keeps failing;
- you want to go back from Nightly to Stable straight away;
- you want to start completely fresh.

Pick your panel, then your chip revision (4-inch) or board version (7-inch),
then install. Your settings are kept **unless you choose to erase the device**
when it asks.
