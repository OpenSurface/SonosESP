---
title: "Screenshots over serial"
description: "Capture real screenshots of the SonosESP panel over USB serial with tools/screenshot.py, and how the frame grab works if you want to change it."
prev: false
next: false
---

# Screenshots over serial

Real screenshots for the README and the docs site, instead of photographing the
panel with a phone.

The screenshot command is in development builds only. The firmware people
install does not read the serial port, so flash a dev build first:

```
pio run -e esp32_4inch_dev -t upload      # or esp32_7inch_dev
```

Then:

```
pip install pyserial pillow
python tools/screenshot.py COM9 docs/public/shots/player.png
```

Put the screen in the state you want first, then run the command. `--scale 2`
upscales with nearest-neighbour for a crisp 2× image. `--baud` only matters if
you are capturing on the UART rather than native USB-CDC, which ignores it.

The UI freezes for a second or two while the frame transfers. That is the dump,
not a crash.

A frame is ~1.1 MB of base64, so at 115200 baud the transfer alone is around 90
seconds. That is the line rate, not overhead. If a capture fails mid-stream it is
almost always another task logging into the same port and corrupting a line —
just run it again.

## A whole tour at once

`tools/capture_tour.py` walks the Aura screens (player, lyrics, queue, rooms,
library, the six Settings sections and the clock), saves a PNG of each, and can
assemble a GIF:

```
python tools/capture_tour.py COM9 --gif tour.gif
```

It prompts before each shot so you can navigate there: Enter to capture, `s` to
skip, `r` to retake the last one. `--only player,queue,rooms` captures a
subset. With `--nav` it drives the panel itself with the `nav` commands
(below), with no prompts.

## Driving the panel from serial

A development build also has a `nav` command, so every Aura screen can be
captured without tapping through the UI. Type a command on the serial port
before `screenshot`:

| Command | Shows |
|---|---|
| `nav player` | The player |
| `nav rooms` · `nav queue` · `nav sleep` | Rooms, the Queue or the Sleep timer drawer |
| `nav library` | The Library |
| `nav update` | Settings → System, as the update popup opens it |
| `nav set 0` … `nav set 5` | Settings: Appearance, Screen, Clock, Speakers, Network, System |
| `nav clock` | The clock, now (when it is already up: re-applies the face at once) |
| `nav boot` | The start-up screen (`nav player` dismisses it) |
| `nav theme N` | Switch to theme N (0 Aura, 1 Immersive, 2 Amber) |
| `nav face ID` · `nav clockopt ID P W PH L` | Clock face by id (`aura`, `sleeve`, `almanac`, `tuner`, `orbit`, `hairline`) or index; its Now playing, Weather, Photo background and Low light at night switches (0/1). Not saved |
| `nav night 0\|1\|auto` · `nav time HH:MM\|off` | Force the clock's night state; a fixed displayed time |
| `nav h12 0\|1` | 24-hour or 12-hour time on the clock. Not saved |
| `nav clockshow 0\|1\|2` | Settings → Clock → Show the clock: Never, When music stops, Always. Not saved |
| `nav demo 0\|1` · `nav pause 0\|1` | Sample track and weather at 10:42 (no city); the sample track paused |
| `nav fakephoto` | A striped test photo behind the clock. For testing only, not for the docs |
| `nav about` | Settings → System → About |
| `nav lyrics` · `nav lyr 0\|1` | Made-up lyrics over the cover, now; lyrics off or on, not saved |
| `nav toast` | The *Version 2.5.0 is ready* popup |
| `nav bar rooms N` · `nav bar check N` | A search or update-check button frozen at N% |
| `nav scan` · `nav do wifiscan` · `nav do check` | Run the real speaker search, Wi-Fi scan or update check |
| `nav tap X Y` | A click on whatever is at that point of the screen, drawers and popups first. For the pages no other command reaches |
| `nav scroll X Y DY` | Scroll the page or list under that point down by DY pixels (negative goes back up) |

Every `nav` setting lives in memory only. Opening the serial port resets the
panel on some boards, and the settings go with it, so send a batch's commands
and screenshots in one serial session. On such a board `capture_tour.py --nav`,
which opens the port for each shot, loses them between shots.

The sample track from `nav demo 1` borrows whatever cover the speaker has
loaded, so its title and cover rarely match. For a clock shot with a real
track and the sample weather, play the track, open the clock and, once it has
fetched the weather, send `nav demo 1`, `nav demo 0` and `nav time 10:42`: the
sample weather stays and the track is the real one. It stays on every screen
until the next weather fetch, up to 15 minutes later, or a reboot, so later
shots in the same session show it too.

Never publish a capture of `nav boot`, Settings → Network, the *No speakers
found* screen or the Wi-Fi join screen: they show your Wi-Fi name, and some
your IP address. The docs also leave out System → About. Keep Settings → Clock
above the Location and Time zone cards, which show where you are, and use the
sample weather rather than your own sunrise and sunset times.

The captures in `docs/public/aura/` were taken this way: most on a 4" panel,
the clock faces and some Settings pages on a 7" panel (see the README in that
folder). The lyrics in them come from `nav lyrics`, so no song's words are
reproduced.

## How it works

Either way the panel is driven, there is a moment when one contiguous RGB565
buffer holds the entire screen, and that is what gets copied. Nothing is
re-rendered for a screenshot; the bytes already exist and are base64'd out of
the port.

- **4", default build** (`DISPLAY_PARTIAL_RENDER 1` in `config.h`): LVGL uses
  `LV_DISPLAY_RENDER_MODE_DIRECT` with a single screen-sized buffer. It redraws
  only the invalidated areas, in place, so the buffer always holds the whole
  current frame. The capture is taken on the **last** flush of a refresh, when
  every area has been drawn.
- **7"**, and the 4" with `DISPLAY_PARTIAL_RENDER 0`: LVGL uses
  `LV_DISPLAY_RENDER_MODE_FULL` with two buffers, and every flush carries the
  entire screen.

The capture hook checks the area it is handed and only copies a full-screen
one; anything smaller leaves the request pending for the next flush.

Typing `screenshot` sets a flag **and invalidates the active screen**. That
second part is essential: LVGL only flushes when something has been invalidated,
so on a static screen no flush ever happens and the request would sit pending
forever. The next flush copies the frame into a PSRAM buffer, and the main task
ships it between `[shot]` and `[/shot]` markers.

On the 4" the capture is taken from `px_map`, the landscape 800×480 frame LVGL
drew, and **not** from the rotated portrait copy sent to the panel, which would
come out sideways.

### Wire format

```
[shot] <width> <height> <bytes> <lines>
0000:<76 base64 chars>
0001:<76 base64 chars>
...
[/shot]
```

Status lines are `[shot-busy]` and `[shot-err]`. They deliberately do **not**
start with `[shot]`, because the host locates the header by pattern and an
earlier version parsed a status line as the header.

Commands: `screenshot`, `shotline <hex index>` (resend one line), `shotfree`
(release the capture buffer).

## Why it is built this way

**Nothing is copied until you ask.** The cost on the flush path when idle is one
`bool` test. Copying every frame would be ~768 KB of `memcpy` at frame rate on
the 4" and 1.2 MB on the 7", permanently, for a feature used occasionally.

**No pointer to `px_map` is kept.** The next render overwrites that buffer while
you are still dumping it: in place on the 4" (single buffer, redrawn area by
area), or on the next swap on the 7" (double-buffered). A stored pointer is what
produces torn screenshots, so the frame is copied out instead.

**Every line carries its index.** Other FreeRTOS tasks print to the same port
and nothing stops one landing inside a payload line. Without an index there is
no way to know *which* line was affected, and a damaged line silently shifts
every byte after it — so a frame could decode to the right length and still be
wrong from that point on.

**The byte and line counts are in the header** so the host can prove it received
everything, rather than writing a plausible-looking image with a corrupt tail.

## Traps, if you reimplement this

**A log line stuck on the end is not corruption.** This is the one that caused
the most trouble. Lines routinely arrive as:

```
1B24:wxjDGMMY...wxjD[SOAP/DMA] #3040: pre=136KB post=136KB
```

The base64 in front is complete and correct — another task's output simply
landed between the payload and `println`'s newline. Requiring the whole line to
match base64 throws away good data, and because the interfering log repeats
constantly, re-requesting the line hits exactly the same problem. Match the
*leading* base64 run and ignore what follows. A log spliced into the middle
truncates that run and is genuinely damaged, so it still gets re-requested.

**Do not use `readline()` on the host.** It returns a *partial* line when its
timeout expires mid-transfer. A truncated base64 line silently drops bytes with
no error raised. Read raw chunks and split afterwards.

**Use an idle timeout, not a total one.** A frame is ~1 MB of base64; how long
that takes depends on the link. A fixed overall deadline truncates the transfer
and then reports it as missing bytes, which looks like corruption but is only
impatience.

**Base64 lines must be a multiple of 4 characters.** A group is 4 characters
encoding 3 bytes; splitting one across a newline shifts everything after it.
The firmware uses 76.

**USB-CDC silently discards writes** it cannot fit in the TX buffer — it does
not block and does not retry. The dump raises the TX timeout so `write()` waits
for space, and flushes periodically so the buffer never fills.

**Do not yield inside the dump loop.** An earlier version called `vTaskDelay(1)`
every 32 lines to be polite about CPU. That hands the core to exactly the tasks
that then print into the middle of a line. The watchdog needs its reset, not a
yield.

**Batch the re-requests.** The board's CDC receive buffer is a few hundred
bytes, so 92 `shotline` commands in one burst overflows it and most are never
read.

## Alternative considered

`lv_snapshot_take()` exists in LVGL but allocates a second full framebuffer to
render into. Grabbing the frame already drawn is cheaper and needs no extra
memory in the steady state.

Serial is also not the ideal transport. The board has WiFi and already speaks
HTTP, and an endpoint serving the raw framebuffer over TCP would need none of
the framing, base64 or retransmit machinery above — TCP handles reliability, and
binary is 33% smaller. Everything here exists to work around a shared, unframed
byte stream. Worth doing if screenshots become a regular chore.
