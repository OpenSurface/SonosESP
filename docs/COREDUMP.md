---
title: "Reading a crash off the device"
description: "How to read a SonosESP crash off the panel: the [COREDUMP] lines to paste into an issue, and how developers decode the full backtrace with esp-coredump."
prev: false
next: false
---

# Reading a crash off the device

If your panel crashed and you want to help get it fixed, the short version is:
connect it to a computer, open a serial monitor at 115200 baud
([how](TROUBLESHOOTING.md#how-to-get-a-serial-log)), restart the panel, and paste
every line starting `[COREDUMP]` into your issue. The rest of this page is for
developers who want the full backtrace.

The firmware writes an ELF core dump to flash on every panic. This has always been
on — `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH=y`, ELF format, CRC32-checked, into a
64 KB `coredump` partition at `0xFF0000` — but nothing read it back until v1.15.3.

Two things changed:

- **The firmware reports a stored dump on every boot**: size, offset, faulting
  task, PC, the RISC-V trap registers, and whether the dump came from the
  firmware now running. That much lands in any serial log a user pastes into an
  issue, with no tooling. Since v2.0.6 the report is printed by the main app
  task about 6 seconds after boot, not from `setup()`, so it does not land in
  the burst of output a console sees while it is still attaching.
- **This page** is how to get the full symbolised backtrace.

The dump is **not** erased after being reported. It survives reboots and is only
overwritten by the next panic, so there is no rush to collect it — but reflashing
a *different build* will make the symbols useless (see the ELF warning below).

## What you get for free

If the device has crashed, its next boot prints something like:

```
[BOOT] Reset reason: PANIC (4) - CRASH: exception or assert
[BOOT] *** PREVIOUS RUN ENDED ABNORMALLY ***
[COREDUMP] *** A CRASH FROM A PREVIOUS RUN IS STORED ON THIS DEVICE ***
[COREDUMP] 12480 bytes at flash offset 0xFF0000
[COREDUMP]   task   : SonosPoll
[COREDUMP]   PC     : 0x400D2A1C
[COREDUMP]   mcause : 0x00000005   mtval : 0x00000000
[COREDUMP]   ra     : 0x400D29F0   sp    : 0x3FCA1B20
[COREDUMP]   build  : 3f9a1c2b7 - this firmware
[COREDUMP] Full backtrace: read the partition and decode it against
[COREDUMP]   .pio/build/<env>/firmware.elf  (see docs/COREDUMP.md)
```

The `build` line compares the dump's ELF hash with the firmware now running. If
it says `a DIFFERENT firmware, not this version`, the crash happened before the
last update or reflash, and may be an old one: the dump stays until the next
panic overwrites it.

You can also see crashes without a computer: **Settings → System →
Recent restarts** lists the last 8 restarts and marks the unexpected ones
(crashes, freezes, power dips and the like) in amber.

`mcause` is the RISC-V trap cause. The ones worth recognising:

| mcause | Meaning |
|---|---|
| `0x2` | Illegal instruction — often a corrupted function pointer |
| `0x5` | Load access fault — read from a bad address (null/freed pointer) |
| `0x7` | Store access fault — write to a bad address |
| `0x1` | Instruction access fault — jumped somewhere invalid |

A load/store fault with `mtval` at or near `0x00000000` is a null dereference.

## Full backtrace

Install the tool once:

```bash
python -m pip install esp-coredump
```

Then read the dump straight off the device, symbolised against the firmware:

```bash
python -m esp_coredump --chip esp32p4 --port COM9 \
    info_corefile .pio/build/esp32_4inch/firmware.elf
```

Use `esp32_7inch` for the 7" build, the `_r3` env (`esp32_4inch_r3` /
`esp32_7inch_r3`) on ESP32-P4 rev 3.x silicon, and your own serial port.

### The ELF has to match the build that crashed

`firmware.elf` is what turns addresses into function names and line numbers. It
must be the **exact build that was running when the crash happened**. If you have
rebuilt or reflashed since, the addresses will resolve to the wrong symbols and
quietly produce a plausible, wrong backtrace.

The dump records the crashing build's `app_elf_sha256`, so `esp_coredump` will
warn on a mismatch — do not ignore that warning.

If the build is gone, the reset reason and the register dump above are still
valid; only the symbol names are lost.

### Saving the raw dump

To archive it before it is overwritten, or to hand it to someone else:

```bash
python -m esp_coredump --chip esp32p4 --port COM9 \
    info_corefile -s crash.elf .pio/build/esp32_4inch/firmware.elf
```

`-s` writes the core file out. Attach that plus the matching `firmware.elf` to an
issue and it can be decoded anywhere.

Releases do not publish `firmware.elf`, so if your panel runs a build you
installed from a release rather than built yourself, you will not have the
matching ELF. In that case the `[COREDUMP]` block from the boot log is the part
to paste into the issue.

## Reading it without the serial console

The console is USB CDC, which means the serial port belongs to the chip. A reset
tears the port down, so anything the panic handler printed on its way out is lost
before it reaches the host — which is exactly why a spontaneous reboot shows a
clean log, a dropped port, and a fresh boot with no explanation.

The core dump is written to flash *before* that happens. It is the only account of
the crash that survives, and it is why the boot-time report exists.

## If there is no dump

`[COREDUMP]` lines absent on boot means no dump is stored. Combined with the
`[BOOT] Reset reason:` line, that narrows things considerably:

| Reset reason | No dump means |
|---|---|
| `POWERON` | Power was applied or the button was pressed. Not a crash. |
| `BROWNOUT` / `PWR_GLITCH` | The supply dipped. Cable, PSU, or USB port — **not firmware**. |
| `USB` | A serial console or flasher attached and reset the chip. Normal, not a crash. |
| `TASK_WDT` / `INT_WDT` | A hang, not an exception. Watchdogs do not write dumps. |
| `PANIC` | A crash that failed to write its dump — flash busy, or the panic hit inside the dump writer. |
| `SW` | A deliberate `esp_restart()` — OTA or a settings change. |
