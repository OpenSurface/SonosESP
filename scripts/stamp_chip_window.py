"""
Post-script: build firmware.bin with the ESP32-P4 chip-revision window of the
SDK it links, so an image for the other P4 family is refused instead of run.

WHY THIS EXISTS
---------------
Every image header carries min_chip_rev_full / max_chip_rev_full (offsets 15
and 17 of esp_image_header_t). ESP-IDF's own build passes them to elf2image
from the SDK config (components/esptool_py/project_include.cmake:97-98). The
pioarduino builder does not: builder/main.py's ElfToBin runs elf2image with no
revision arguments, so every SonosESP image up to v2.4.0 says 0..65535, which
means "no limit" (bootloader_common_loader.c:33, IS_FIELD_SET). Nothing refused
a pre-rev3 image on rev3 silicon (#203); the only guard was the OTA asset name.

With the window in the header, code that is ALREADY on every unit refuses the
other family, with no change needed on the receiving side:
  - OTA: Update.end() -> esp_ota_set_boot_partition() -> esp_image_verify()
    -> bootloader_common_check_chip_validity(ESP_IMAGE_APPLICATION). A refused
    image is never activated; the running firmware keeps running.
  - Boot: the second-stage bootloader runs the same check on the app before
    loading it, and moves on to the next app slot if it fails.
  - esptool write-flash refuses it unless --force (cmds.py, write_flash).
The app check enforces both ends: min always, max unless the
DISABLE_WAFER_VERSION_MAJOR eFuse is burned.

The window is read from the sdkconfig.h the sources were compiled against,
never typed here: board esp32-p4 -> chip_variant esp32p4_es -> 1..199
(v0.1..v1.99); board esp32-p4_r3 -> esp32p4 -> 301..399 (v3.1..v3.99). That is
exactly what an ESP-IDF build of the same config stamps (IDF passes --min-rev
only for ESP32 and ESP32-C3, so the legacy min_rev byte stays 0 here as there).

HOW
---
The two flags are appended to the ElfToBin command itself, so there is still
ONE elf2image pass. A second pass over the ELF would drop the framework's
--elf-sha256-offset 0xb0 (framework-arduinoespressif32/tools/
pioarduino-build.py), which writes the ELF's SHA-256 into
esp_app_desc_t.app_elf_sha256: coredumps and esp_app_get_elf_sha256() would
lose their build ID. Patching the header bytes afterwards would also work, but
then the appended image SHA-256 has to be recomputed by hand and
firmware.factory.bin (merged before any later step) patched as well; letting
esptool write the header does both for free.

This is a post: script because ElfToBin does not exist at pre: time: PlatformIO
runs pre: scripts, then the platform's builder/main.py, then post: scripts. By
now main.py has called env.ElfToBin() for firmware.bin, and that node runs the
builder's action OBJECT (the one pioarduino-build.py deep-copied to add the SHA
offset), so extending cmd_list on that object is what the build executes. SCons
signs the command, so the change itself triggers a rebuild of firmware.bin.

FAIL SAFE
---------
Anything unexpected before the build (no sdkconfig.h, values that do not
describe exactly one P4 family, a builder that no longer looks like ElfToBin)
prints a warning and leaves the command alone: the image is then built exactly
as before, 0..65535, which is the behaviour every release up to v2.4.0 shipped.
If the platform ever passes the flags itself, this is a no-op.

Once the flags ARE added, a post-build check reads firmware.bin back and FAILS
the build if the window is not the one asked for, if the ELF SHA-256 at 0xb0 is
not the ELF's, or if the appended image digest is wrong. An image with an
unexpected window could refuse a correct chip, so that must never ship quietly.

The bootloader is NOT stamped. The framework copies the prebuilt bootloader
with its own env.Command (pioarduino-build.py, generate_bootloader_image), not
ElfToBin; the bootloader only applies the MINIMUM to its own header
(bootloader_common_check_chip_validity, ESP_IMAGE_BOOTLOADER); and stamping it
would put the only copy of the boot path behind a check that a mistake could
fail on a working unit, for no gain: write-flash checks every file before
writing any, so the stamped app already stops a mismatched esptool flash.
"""

import hashlib
import os
import re
import struct

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

TAG = "[chip_window]"
APP_DESC_ELF_SHA_AT = 0xB0   # 24 B image header + 8 B segment header + 0x90


def _skip(reason):
    print("%s WARNING: %s; firmware.bin keeps the stock 0..65535 window" % (TAG, reason))


def _find_sdkconfig():
    # The first sdkconfig.h on the include path is the one the compiler used.
    for entry in env.get("CPPPATH", []):  # noqa: F821
        path = os.path.join(env.subst(str(entry)), "sdkconfig.h")  # noqa: F821
        if os.path.isfile(path):
            return path
    return None


def _read_defines(path):
    defines = {}
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            m = re.match(r"\s*#define\s+(CONFIG_\w+)\s+(\S+)", line)
            if m:
                defines[m.group(1)] = m.group(2)
    return defines


def _window():
    """(min, max) from the compiled-in SDK config, or None with a warning."""
    sdkconfig = _find_sdkconfig()
    if not sdkconfig:
        _skip("no sdkconfig.h on the include path")
        return None
    cfg = _read_defines(sdkconfig)
    try:
        lo = int(cfg["CONFIG_ESP32P4_REV_MIN_FULL"])
        hi = int(cfg["CONFIG_ESP32P4_REV_MAX_FULL"])
    except (KeyError, ValueError):
        _skip("CONFIG_ESP32P4_REV_MIN_FULL/MAX_FULL missing from %s" % sdkconfig)
        return None
    # IDF stamps CONFIG_ESP_REV_*; on the P4 they default to the ESP32P4_ ones.
    if (cfg.get("CONFIG_ESP_REV_MIN_FULL") not in (None, str(lo))
            or cfg.get("CONFIG_ESP_REV_MAX_FULL") not in (None, str(hi))):
        _skip("CONFIG_ESP_REV_* and CONFIG_ESP32P4_REV_* disagree in %s" % sdkconfig)
        return None
    # A max of 0 or 65535 means "no limit"; anything else outside lo..max is junk.
    if not (0 <= lo <= hi < 65535) or hi == 0:
        _skip("implausible window %d..%d in %s" % (lo, hi, sdkconfig))
        return None
    # The window must describe ONE family, and the family the board links:
    # rev <3.0 and >=3.0 are mutually exclusive in this SDK.
    es_config = "CONFIG_ESP32P4_SELECTS_REV_LESS_V3" in cfg
    es_board = env.BoardConfig().get("build.chip_variant", "") == "esp32p4_es"  # noqa: F821
    if es_config != es_board:
        _skip("sdkconfig %s does not match the board's chip_variant" % sdkconfig)
        return None
    if (es_config and hi >= 300) or (not es_config and lo < 300):
        _skip("window %d..%d spans both P4 families" % (lo, hi))
        return None
    return lo, hi


def _stamp(lo, hi):
    builder = env["BUILDERS"].get("ElfToBin")  # noqa: F821
    action = getattr(builder, "action", None)
    cmd = getattr(action, "cmd_list", None)
    if not isinstance(cmd, str) or "elf2image" not in cmd:
        _skip("ElfToBin is not the elf2image command this script expects")
        return False
    if "--min-rev-full" in cmd or "--max-rev-full" in cmd:
        print("%s the platform already passes a revision window; leaving it" % TAG)
        return False
    if "--elf-sha256-offset" not in cmd:
        # Not ours to fix, but say so: coredumps would carry no build ID.
        print("%s WARNING: ElfToBin has no --elf-sha256-offset" % TAG)
    action.cmd_list = cmd + " --min-rev-full %d --max-rev-full %d" % (lo, hi)
    return True


def _check(lo, hi):
    def check(target, source, env):
        bin_path = target[0].get_abspath()
        name = os.path.basename(bin_path)
        with open(bin_path, "rb") as fh:
            image = fh.read()
        errors = []

        if len(image) < APP_DESC_ELF_SHA_AT + 32 or image[0] != 0xE9:
            errors.append("%s has no image header" % name)
        else:
            _, _, got_lo, got_hi = struct.unpack_from("<HBHH", image, 12)
            if (got_lo, got_hi) != (lo, hi):
                errors.append("%s header says %d..%d, expected %d..%d"
                              % (name, got_lo, got_hi, lo, hi))
            # Byte 23: hash_appended. If set, the last 32 bytes are the SHA-256
            # of everything before them, header included.
            if image[23] == 1 and hashlib.sha256(image[:-32]).digest() != image[-32:]:
                errors.append("%s appended SHA-256 does not match its contents" % name)
            elf_path = os.path.splitext(bin_path)[0] + ".elf"
            if os.path.isfile(elf_path):
                with open(elf_path, "rb") as fh:
                    elf_sha = hashlib.sha256(fh.read()).digest()
                if image[APP_DESC_ELF_SHA_AT:APP_DESC_ELF_SHA_AT + 32] != elf_sha:
                    errors.append("%s does not carry the ELF SHA-256 at 0x%x"
                                  % (name, APP_DESC_ELF_SHA_AT))

        # The factory image is merged by an earlier post-action of this same
        # target; it must hold this exact app, or it is a different image.
        factory = env.subst("$BUILD_DIR/${PROGNAME}.factory.bin")
        if not errors and os.path.isfile(factory):
            at = int(env.subst("$ESP32_APP_OFFSET") or "0x10000", 0)
            with open(factory, "rb") as fh:
                fh.seek(at)
                if fh.read(len(image)) != image:
                    errors.append("%s does not hold %s at 0x%x"
                                  % (os.path.basename(factory), name, at))

        if errors:
            for err in errors:
                print("%s ERROR: %s" % (TAG, err))
            return 1
        print("%s %s: chip revision v%d.%d..v%d.%d, ELF SHA-256 at 0x%x"
              % (TAG, name, lo // 100, lo % 100, hi // 100, hi % 100, APP_DESC_ELF_SHA_AT))
        return 0
    return check


try:
    if env.BoardConfig().get("build.mcu", "").lower() == "esp32p4":  # noqa: F821
        window = _window()
        if window and _stamp(*window):
            env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", _check(*window))  # noqa: F821
except Exception as exc:  # a broken stamp must never break a build
    _skip("unexpected %s: %s" % (type(exc).__name__, exc))
