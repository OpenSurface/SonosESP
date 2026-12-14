---
title: Updating the firmware over Wi-Fi
description: SonosESP updates itself over Wi-Fi. How to check for updates, Stable vs Nightly, what happens during an install, and the safety net that undoes a bad update.
---

# Updating

The panel updates itself over Wi-Fi, so once it's installed you never need a
computer again. This is often called an OTA (over-the-air) update.

## Check for an update

1. Tap the **gear** on the player, then choose **System**, the last item in
   the left-hand list. The top card shows the version you have, for example
   **SonosESP 2.5.0**.
2. Tap **Check now**. The button fills up while it checks. If you're up to
   date, the card says so, for example **Up to date · checked today at 18:02**.
3. If there's something newer, the card says **Version X is available**, with
   **You have Y · Stable channel** under it. Tap **Install update**, or
   **Later** to leave it for now.

![Settings, System: the installed version with Check now, the Channel, Restart, Recent restarts, Count this panel and About](/aura/settings-system.webp)

You don't have to remember to look. About ten minutes after the panel starts,
and then once a day, it checks by itself. If there's a new version, a small
popup appears at the top of the screen saying **Version X is ready**, with an
**Update** button. Tap it to open **Settings → System**, where the install
starts.

![The update popup at the top of the player: Version 2.5.0 is ready, with an Update button](/aura/update-popup.webp)

The panel knows its own screen size and chip revision, so it always downloads
the build that matches. You never have to pick a file.

## Stable or Nightly?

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

## The first minute: a safety net

A new version starts out **on trial**. If it crashes or freezes within its
first 60 seconds, the panel automatically goes back to the version it had
before. After a healthy minute, the new version is confirmed and stays.

During that minute, **Install update** won't start another install. It shows
**Finishing last update - try in a minute** instead. Wait a moment and tap it
again.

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
