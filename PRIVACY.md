# Privacy

SonosESP runs on your own network and talks to your own speakers. This page
covers the one thing it sends to the project, the other services it contacts,
and what it deliberately does not send.

## The panel count

Once per startup, about ninety seconds in, the panel makes a single request.
If the panel is busy at that moment it tries again a few minutes later, for up
to about an hour; after that, the startup goes uncounted.

```
GET https://pizza.goatcounter.com/count?p=/boot/2.6.2/4in&t=SonosESP+boot
User-Agent: SonosESP/2.6.2 (esp32-p4)
```

That is the whole thing. **Two facts: which firmware version it is running, and
whether it is a 4-inch or 7-inch panel.** (`t=` is a fixed label for the stats
dashboard, the same on every panel.) It exists so the project can answer "how
many of these are actually out there". Download counts show how many people
fetched a file, not how many panels are switched on.

### If an update rolls back

There is one exception, and most panels will never send it. If a firmware
update fails on your panel (the new version crashes or hangs in its first
minute, and the panel puts the previous version back by itself), the panel
sends **one** extra request, shortly after that startup's count:

```
GET https://pizza.goatcounter.com/count?p=/rolledback/2.6.3/4in&t=SonosESP+rollback
User-Agent: SonosESP/2.6.2 (esp32-p4)
```

**Two facts again: the version that failed, and the panel size.** (The
User-Agent carries the version it went back to, as the count's always does.)
From the outside, a panel that rolled back looks exactly like one that never
updated, so without this nobody would know a release was failing on real
panels.

A few details, for completeness:

- The firmware file cannot say which version it is, so when an update finishes
  installing, the panel notes the version it just installed. If that note is
  missing, the request says `unknown` instead of a version number.
- It is sent once for each failed update, not on every startup. To manage that,
  the panel keeps a note of which update it has already reported.
- Both notes stay on the panel and are never sent.
- If the request does not get through, the panel tries again at the next
  startup, never more than once per startup.

### What is never sent

- **No MAC address, serial number, or device ID.** Nothing that identifies your
  particular panel, now or across reboots.
- **No location in the panel count.** The request above carries no coordinates,
  no postcode and no Wi-Fi survey. The analytics service records the country it
  arrived from, derived from the IP address at its end and then discarded.
  (The weather widget is separate and does look up an approximate location;
  see [The weather widget and your location](#the-weather-widget-and-your-location)
  below.)
- **No IP address is stored.** GoatCounter uses it to work out the country and
  does not keep it.
- **Nothing about your music.** No room names, no speaker names, no track,
  artist, album, playlist or queue. No Wi-Fi network name. No Sonos account
  information: the firmware never has any.
- **No cookies, no advertising, no third-party trackers.**

### Turning it off

**Settings → System → "Count this panel"**

It is on by default and the switch is remembered across reboots and updates.
When it is off the panel makes no request at all: nothing is queued, retried or
sent later. The same switch covers the rollback report: an update that rolls
back while it is off is never reported, even if you turn it back on afterwards.

If you build the firmware yourself, `-DANALYTICS_ENABLED=0` makes the switch
start off. It only sets the default: the code is still compiled in, and a panel
where the switch was ever turned on keeps that setting until you turn it off.

### Who can see the results

The aggregate numbers are published on the
[project homepage](https://opensurface.github.io/SonosESP/): a total, a country
breakdown and a firmware-version split. The maintainers' GoatCounter dashboard
has the same counts, plus the 4-inch and 7-inch split and any rollback reports.
None of it is shared with anyone else, sold, or used for advertising.

## The weather widget and your location

This is the one other thing worth spelling out, because it is on by default
and it is not part of the panel count.

The weather is on by default. Since 2.5.0 it is not only on the clock
screensaver: the default Aura player shows the time and the weather in the
line under the album cover (**Settings → Appearance → Clock on the player**,
also on by default), so a fresh panel fetches the weather while the player is
up, even if the screensaver is never turned on.

The weather needs coordinates. **Settings → Clock → Location** defaults to
**Where I am**, and in that mode the panel asks a third-party service to guess
where it is from its public IP address:

```
GET http://ip-api.com/json?fields=lat,lon,city
```

Three things to know about it:

- **It is plain HTTP, not HTTPS.** The reply (your approximate latitude,
  longitude and city) comes back unencrypted and is readable by anything on
  the path. The request itself contains nothing but the query above; your IP is
  simply where it came from.
- **It is a city-level guess, not your address.** IP geolocation typically
  resolves to a town or an ISP's regional hub. It is often wrong by miles.
- **It runs at the first weather fetch after the panel starts**, and again
  after each time the clock screensaver closes. The result is cached until
  then. The coordinates, rounded to two decimal places, are then sent to
  Open-Meteo (over HTTPS) to get the forecast, about every 15 minutes, and are
  never sent to us.

**Time zone: Automatic** (**Settings → Clock → Time zone**, the default on a new
panel) makes no request of its own. It reads the time zone from the same
Open-Meteo reply, so it only works with Weather on and the location on Where I
am.

**To avoid it entirely:** go to **Settings → Clock → Location**, and set
**Find the weather for** to **A city** (then pick your city) or
**Coordinates** (then enter your own). Any choice other than Where I am skips
the lookup completely. Turning **Weather** off in **Settings → Clock** also
skips it, along with every other weather request. Either way, pick your zone
under **Settings → Clock → Time zone**, because Automatic follows Where I am
only.

## Everything else the panel talks to

The panel contacts each of these directly, and none of them go through us. The
optional ones only happen while you have that feature switched on:

| Service | Why | When |
|---|---|---|
| Your Sonos speakers | The entire point of the device | Continuously, on your LAN |
| LRCLIB | Synced lyrics. It is sent the artist, title and length of the track | When a track changes, if **Synced lyrics** is on (Settings → Appearance, on by default). Not for radio, line-in or TV |
| Open-Meteo | Weather on the clock screensaver, and on the player's clock (under the cover on Aura, on the shelf on Amber). It is sent the coordinates, rounded to two decimal places | About every 15 minutes while one of them is showing, if Weather is on |
| ip-api.com | Approximate location for that weather lookup, from your IP, over **plain HTTP** | At the first weather fetch after start-up and after each screensaver session, only on Where I am |
| Bing | Daily wallpaper photos for the clock screensaver background. It is sent a region code (the **Region** you picked, or a random one) | When the clock opens, then at the **New photo every** interval, if the clock face has **Photo background** on |
| Album art hosts | Cover images, at whatever URL Sonos supplies, over plain HTTP. For Telmore Musik, whose covers the speaker cannot supply, the panel asks that service's cover server (`artwork.cdn.247e.com`) and sends it the track's number | Per track |
| GitHub | Checking for and downloading firmware updates. The check sends the firmware version in its User-Agent | When you check, 10 minutes after start-up, then once a day in the background. Downloads only when an update installs: when you tap **Install update**, or overnight if **Install updates automatically** is on (Settings → System, off by default) |
| Time servers (pool.ntp.org, time.nist.gov) | Setting the clock. Standard time requests, with nothing about you or the panel | At start-up, then periodically |

Your Wi-Fi credentials are stored on the device and are never transmitted
anywhere. See [SECURITY.md](.github/SECURITY.md) for how they are stored and
what that means if you pass the hardware on. The panel also keeps its
settings, a short restart history (**Settings → System → Recent restarts**)
and, after a crash, a crash report that can only be read over USB. None of
these is sent anywhere.

## Questions

Open an issue. If something here is unclear or looks wrong, that is worth
fixing, so say so.
