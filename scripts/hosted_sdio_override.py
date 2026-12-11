"""
Pre-build: pin, compile and link-check the patched esp-hosted SDIO driver.

WHY THIS EXISTS
---------------
The worst recurring crash on this board was

    assert failed: sdio_push_data_to_queue sdio_drv.c:928 (pkt_rxbuff)

It is on the P4 (host) side, in esp-hosted 2.12.3, which ships precompiled in
the pinned Arduino libs (libespressif__esp_hosted.a). The RX path mallocs a
packet buffer from internal DMA RAM and asserts if it cannot. Upstream 2.12.13
skips the packet instead, but no Arduino release we can use carries it (see
the platform pin in platformio.ini).

So src/esp_hosted_sdio/sdio_drv.c is the 2.12.3 source with that one change.
It defines every global symbol the archive's sdio_drv.c.obj defines, so the
linker never pulls the archive member: our object wins without --wrap or
--allow-multiple-definition. This script makes that safe in three ways:

1. PIN. The patch is only valid against the exact 2.12.3 build it was ported
   from. Each chip variant links its own archive (esp32p4_es for v1.x/v2.x
   silicon, esp32p4 for rev3), so each is pinned by SHA-256. A framework bump
   fails the build here instead of linking a stale driver into a new
   component. sdio_drv.c also #errors at esp-hosted >= 2.12.13.

2. COMPILE. sdio_drv.c needs esp-hosted's private headers. Those directories
   go on THIS object's include path only, so headers named "stats.h" or
   "mempool.h" cannot shadow anything in the rest of the firmware.

3. LINK GATE. If the override ever stopped being linked (a build_src_filter
   change, a renamed directory) the archive's driver would fill the gap
   silently and the old assert would ship with a green build. After linking,
   the map must show bus_init_internal coming from our object and no
   sdio_drv.c.obj pulled from the archive, or the build fails.

The original sources (registry archive espressif/esp_hosted 2.12.3,
component_hash e23eb702..., the same hash both variants' dependencies.lock
record):
    host/drivers/transport/sdio/sdio_drv.c
        2d995b6a74652b02b81a5ed612586b2e7cdda180e2afadaef3f969ffade965cb
The object it replaces, per variant (ar p libespressif__esp_hosted.a
sdio_drv.c.obj | sha256sum):
    esp32p4_es  c1ed138cc6cf2259825ec234444dc48e3574adcb8d5a92fd6dbb30a5346d4ce8
    esp32p4     27f977f873bf9a44f948964353de1819553f46447452da8ff24c26744053fc35
"""

import hashlib
import os
import re
from pathlib import Path

Import("env")  # type: ignore  # noqa: F821  PlatformIO SCons global

TAG = "[hosted-sdio]"

# libespressif__esp_hosted.a SHA-256 per SDK variant (pioarduino 55.03.38-1,
# framework-arduinoespressif32-libs 5.5.4+sha.735507283d).
ARCHIVE_SHA256 = {
    "esp32p4_es": "38f5369166cd96129449e0e764e4862adeba51eed7a641b2d4c2e751d7fa3894",
    "esp32p4":    "55d60a24ec5d6557f0328997f8cb1b164bb55f0ad068a525dd87617bfb2ba8b7",
}

# The registry hash of the component source the archive was built from.
COMPONENT_HASH = "e23eb702781c804a62909e5394da0641a2bff9adccec6673a7bff60ce8c8b756"

OVERRIDE_DIR = "esp_hosted_sdio"
ARCHIVE_MEMBER = "libespressif__esp_hosted.a(sdio_drv.c.obj)"

# Private esp-hosted header directories sdio_drv.c includes from, relative to
# include/espressif__esp_hosted/host in the variant's SDK.
PRIVATE_INCLUDES = (
    "drivers/transport/sdio",
    "drivers/transport",
    "drivers/serial",
    "drivers/bt",
    "drivers/power_save",
    "drivers/mempool",
    "port/esp/freertos/include",
    "utils",
)


def fail(msg):
    print("%s ERROR: %s" % (TAG, msg))
    env.Exit(1)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


# --- 1. pin ------------------------------------------------------------------
variant = env.BoardConfig().get("build.chip_variant", "")
if variant not in ARCHIVE_SHA256:
    fail("no pinned esp-hosted archive for chip variant %r. Port and pin "
         "src/esp_hosted_sdio/sdio_drv.c for it first." % variant)

libs_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32-libs")
if not libs_dir:
    fail("framework-arduinoespressif32-libs package not found")
sdk = Path(libs_dir) / variant
archive = sdk / "lib" / "libespressif__esp_hosted.a"
hosted_inc = sdk / "include" / "espressif__esp_hosted" / "host"

if not archive.is_file():
    fail("missing %s" % archive)
got = sha256_file(archive)
if got != ARCHIVE_SHA256[variant]:
    fail("esp-hosted changed under us (%s: %s, pinned %s). The SDIO RX patch in "
         "src/esp_hosted_sdio/ is a copy of 2.12.3: re-port it onto the new "
         "sdio_drv.c, or delete it if the new version no longer asserts at "
         "sdio_push_data_to_queue." % (archive, got, ARCHIVE_SHA256[variant]))

lock = sdk / "dependencies.lock"
if lock.is_file():
    text = lock.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"espressif/esp_hosted:\s*\n\s*component_hash:\s*([0-9a-f]{64})", text)
    if not m or m.group(1) != COMPONENT_HASH:
        fail("%s no longer records esp_hosted component_hash %s" % (lock, COMPONENT_HASH))

for rel in PRIVATE_INCLUDES:
    if not (hosted_inc / rel).is_dir():
        fail("missing esp-hosted header directory %s" % (hosted_inc / rel))


# --- 2. compile --------------------------------------------------------------
def build_sdio_driver(build_env, node):
    src = Path(node.srcnode().get_abspath())
    if src.parent.name != OVERRIDE_DIR:
        return node
    driver_env = build_env.Clone()
    # Our copies of the common/ headers (not shipped in the SDK) come first.
    driver_env.Prepend(CPPPATH=[str(src.parent)])
    driver_env.Append(CPPPATH=[str(hosted_inc / rel) for rel in PRIVATE_INCLUDES])
    return driver_env.Object(node)[0]


env.AddBuildMiddleware(build_sdio_driver, "*sdio_drv.c")


# --- 3. link gate ------------------------------------------------------------
def map_candidates(target_env):
    name = target_env.subst("${PROGNAME}.map")
    return [Path(target_env.subst("$BUILD_DIR")) / name,
            Path(target_env.subst("$PROJECT_DIR")) / name]


def drop_stale_maps(target, source, env):
    # A map left over from an earlier link must not be able to pass the gate.
    for p in map_candidates(env):
        try:
            p.unlink()
        except FileNotFoundError:
            pass    # no stale map: the state this function exists to reach
        except OSError as e:
            print("%s cannot remove stale %s: %s" % (TAG, p, e))
            return 1
    return 0


def link_gate(target, source, env):
    maps = [p for p in map_candidates(env) if p.is_file()]
    if not maps:
        print("%s ERROR: no linker map after linking, so the SDIO override "
              "cannot be verified. platformio.ini must keep -Wl,-Map,firmware.map."
              % TAG)
        return 1
    text = maps[0].read_text(encoding="utf-8", errors="replace")

    if ARCHIVE_MEMBER in text:
        print("%s ERROR: the linker pulled %s from the prebuilt archive, so the "
              "patched src/%s/sdio_drv.c is NOT what runs." % (TAG, ARCHIVE_MEMBER, OVERRIDE_DIR))
        return 1

    # The map lists --gc-sections victims under "Discarded input sections",
    # with address 0, BEFORE the real layout. A symbol named there was dropped,
    # not linked, so only look at the layout part and only at placed (non-zero)
    # addresses.
    marker = text.find("Linker script and memory map")
    if marker < 0:
        print("%s ERROR: the linker map has no 'Linker script and memory map' "
              "section; cannot verify the SDIO override." % TAG)
        return 1
    layout = text[marker:]

    def placed_owners(section):
        return re.findall(r"\.text\.%s\s+0x0*[1-9a-fA-F][0-9a-fA-F]*\s+0x[0-9a-fA-F]+\s+(\S+)"
                          % re.escape(section), layout)

    def ours(owner):
        return OVERRIDE_DIR in owner.replace("\\", "/") and owner.endswith("sdio_drv.c.o")

    owners = placed_owners("bus_init_internal")
    if not owners or not all(ours(o) for o in owners):
        print("%s ERROR: bus_init_internal must come from src/%s/sdio_drv.c; the "
              "map places it from %r" % (TAG, OVERRIDE_DIR, owners))
        return 1

    owners = placed_owners("hosted_rx_stats_get")
    if not owners or not all(ours(o) for o in owners):
        print("%s ERROR: hosted_rx_stats_get is not linked from src/%s/sdio_drv.c "
              "(map: %r); nothing reads the drop counters." % (TAG, OVERRIDE_DIR, owners))
        return 1

    print("%s OK: sdio_drv.c from src/%s replaces the archive's (%s)"
          % (TAG, OVERRIDE_DIR, variant))
    return 0


elf = os.path.join("$BUILD_DIR", "${PROGNAME}.elf")
env.AddPreAction(elf, drop_stale_maps)
env.AddPostAction(elf, link_gate)
