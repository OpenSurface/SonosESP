---
name: Bug report
about: Something on your panel isn't working the way it should
title: '[BUG] '
labels: bug
assignees: ''

---

<!--
Thanks for taking the time to report this. The questions below are the ones
that actually get a bug fixed, so please fill in what you can. If you don't
know an answer, just say so. Notes like this one won't show up in your issue
once it's posted, so you can leave them in place.
-->

**What happened?**
<!-- A sentence or two is plenty. -->


**What did you expect to happen instead?**


**How can it be made to happen again?**
<!-- If it only happens sometimes, roughly how often? Once a day, once a week? -->
1.
2.
3.

**Your panel**
<!--
Firmware version: shown at the top of Settings → System (for example
SonosESP 2.5.0). About, at the bottom of that page, shows the screen size.

Which build: the choice you made in the web installer.
  4-inch: "Revision v1.x or older" or "Revision v3.x"
  7-inch: "Board V1 or V2" or "Board V3 (P4V3X)"
If you have a serial log, the line starting [CHIP] gives the exact chip revision.
-->
- Firmware version:
- Screen size (4-inch or 7-inch):
- Which build you installed:
- 7-inch only, the version on the board sticker (-V2, -V3, or none):
- How you installed it (web installer, over-the-air update, esptool/PlatformIO):
- Update channel (Stable or Nightly):

**Your Sonos setup**
- Speakers involved (e.g. Era 100, a Beam with a Sub, a Move):
- What was playing (e.g. a Favorite, a Sonos Playlist, radio, line-in, TV):

**Did the panel restart?**
<!--
Settings → System → Recent restarts lists the last 8 restarts,
newest first. The amber ones are worth reporting: please copy what they say.
-->


**Serial log**
<!--
This is the single most useful thing you can attach, and it only takes a few
minutes. How to get one:
https://github.com/OpenSurface/SonosESP/blob/main/docs/TROUBLESHOOTING.md#how-to-get-a-serial-log

If the panel crashed, its next boot prints lines starting [COREDUMP]. Please
include those too. Reading a crash in full:
https://github.com/OpenSurface/SonosESP/blob/main/docs/COREDUMP.md

Before sharing, remove private details such as Wi-Fi names, IP addresses,
room names, RINCON IDs, location coordinates and private URLs.
-->
```
Paste the serial output here
```

**Screenshots or photos**
<!-- A phone photo of the screen is absolutely fine. -->


**Anything else?**


**Checklist**
- [ ] I searched the existing issues and this isn't already reported
- [ ] I'm on the latest version, or I've said above why not
- [ ] I've had a look at the [troubleshooting guide](https://github.com/OpenSurface/SonosESP/blob/main/docs/TROUBLESHOOTING.md)
