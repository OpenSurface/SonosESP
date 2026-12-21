# Security Policy

SonosESP is firmware for a touchscreen that sits on your home network and
controls your Sonos speakers. This page explains how to report a security
problem, and what the panel does and does not protect, so you can decide where
it belongs on your network.

## Supported Versions

Fixes ship in the newest release, and the panel updates itself over the air, so
in practice the supported version is whatever is current on the Stable channel.

| Version | Supported |
| ------- | --------- |
| 2.6.x   | Yes       |
| < 2.6   | No        |

If you are on something older, **Settings → System** will bring you up to date;
there is no back-porting.

## Reporting a Vulnerability

**Please do not report security problems in a public issue.**

Report them privately through GitHub instead:

1. Go to the repository's **Security** tab.
2. Click **Report a vulnerability**.
3. Fill in the details.

Only you and the maintainers can see the report.

### What to include

Whatever you have is useful. The most helpful reports cover:

- **What kind of problem it is**, for example a buffer overflow in a network
  parser or a way to make the panel run unexpected code.
- **Where it is**: the source file(s) and the release, tag or commit.
- **How to reproduce it**, step by step.
- **What an attacker could do with it**, and from where (same Wi-Fi network,
  the internet, physical access).
- **Proof-of-concept code**, if you have it.

### What to expect

- You should receive an acknowledgment within **48 hours**.
- We will send a more detailed response within **7 days** indicating next steps.
- We will keep you informed of progress towards a fix.
- We may ask you for more information.

## What the panel protects, and what it doesn't

SonosESP is a hobby device on a trusted home network. It has no login, and the
Sonos speakers it talks to don't ask for one either. Knowing its limits helps
you decide where to put it.

### Your Wi-Fi password

- Your Wi-Fi name and password are stored in the panel's flash memory (NVS,
  the ESP32's settings storage). They are **not encrypted** there.
- **Don't share a flash dump** of your panel: it contains your Wi-Fi password.
- **Erase the panel before you give it away or sell it.** There is no
  factory-reset option in the panel's settings. Use the web installer and
  choose to erase the device, or run
  `esptool.py --chip esp32p4 --port <PORT> erase_flash`. See
  ["Start completely fresh"](../docs/TROUBLESHOOTING.md#start-completely-fresh)
  in the troubleshooting guide.

### Network traffic

- **Sonos control** uses plain HTTP on your local network. That is how the
  Sonos local API works, and the speakers don't require authentication.
- **Album art** is always fetched over plain HTTP, even when the address Sonos
  gives is HTTPS; a server that only answers HTTPS shows no cover. This keeps
  the panel's Wi-Fi link stable.
- **The weather location lookup** (Location: Where I am, the default) goes to
  ip-api.com over plain HTTP.
- **HTTPS connections skip certificate checks.** That covers lyrics, weather,
  the clock's photo backgrounds, the anonymous panel count and firmware
  updates. The traffic is encrypted, but the panel doesn't verify who it is
  talking to.
- [PRIVACY.md](../PRIVACY.md) lists every outside service the panel contacts
  and when.

**Suggestions:**

- Keep the panel on a private Wi-Fi network you trust.
- If your router supports it, a separate network or VLAN for smart-home devices
  is a good home for it.

### Physical access

Anyone who can plug a USB cable into the panel can read its flash (including
your Wi-Fi password) or install different firmware. The released builds don't
enable secure boot or flash encryption. Treat physical access as full access.

### Firmware updates

- Over-the-air (OTA) updates are downloaded from the project's GitHub releases
  over HTTPS, without certificate checks.
- Since v2.4.1 the panel checks each download's SHA-256 against the digest
  GitHub publishes for that release file, and won't install a mismatch. That
  catches a corrupted or truncated download. It is an integrity check, not a
  signature: the digest arrives over the same connection as the firmware. A
  release file with no published digest is installed without this check.
- Updates are **not cryptographically signed**.

**Suggestions:**

- Only install firmware from the official GitHub releases or the web
  installer.
- Run updates on a network you trust.

## Disclosure Policy

- We will publish security advisories for accepted vulnerabilities.
- Credit will be given to the reporter (unless you ask to stay anonymous).
- We aim to release patches within 30 days of a verified report.
- We follow coordinated disclosure: please allow time for a patch before
  talking about it publicly.

## Comments on This Policy

If you have suggestions on how this process could be improved, please open a
pull request or an issue.

---

Last updated: 2026-12-21
