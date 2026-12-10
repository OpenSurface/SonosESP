#!/usr/bin/env python3
"""
Release gates for .github/workflows/auto-release.yml.

Every check that decides whether a stable release may be published lives
here, so it can be run on a desk against real inputs instead of being
discovered on the next release. Standard library only: the first gates run
before the workflow installs anything.

Usage (each exits 1 with a reason when the gate fails, 0 when it passes):
    python scripts/release_gates.py sources
        version.json, every web-installer/manifest*.json and FIRMWARE_VERSION
        in include/ui_common.h must agree.
    python scripts/release_gates.py actor --allowed pizza-init,OpenSurface \\
                                          --actor A [--triggering-actor B]
        Every named account must be in the allowed list.
    python scripts/release_gates.py version-up --version 2.4.1 --tags-file tags.txt
        The version must be plain X.Y.Z and strictly greater than every
        X.Y.Z tag in the file (one tag per line; nightlies are ignored).
    python scripts/release_gates.py image --version 2.4.1 firmware.bin [...]
        Each app image must report that version (see check_image).
"""

import argparse
import glob
import json
import re
import struct
import sys

STABLE_RE = re.compile(r'^v?(\d+)\.(\d+)\.(\d+)$')


def fail(msg):
    print(f"::error::{msg}")
    return 1


# ---------------------------------------------------------------- sources ---

def cmd_sources(_args):
    # Moved here unchanged from the inline step in auto-release.yml; the
    # reasoning for it is in the comment above that step.
    failed = False
    with open('version.json', encoding='utf-8') as f:
        ver_json = json.load(f)['version']
    with open('include/ui_common.h', encoding='utf-8') as f:
        m = re.search(r'FIRMWARE_VERSION\s+"([^"]+)"', f.read())
    ver_fw = m.group(1) if m else None
    print(f"version.json={ver_json}  FIRMWARE_VERSION={ver_fw}")
    if ver_fw != ver_json:
        print(f"MISMATCH  include/ui_common.h says {ver_fw}, version.json says {ver_json}")
        failed = True
    for mf in sorted(glob.glob('web-installer/manifest*.json')):
        with open(mf, encoding='utf-8') as f:
            mv = json.load(f).get('version')
        if mv != ver_json:
            print(f"MISMATCH  {mf} says {mv}, version.json says {ver_json}")
            failed = True
    if failed:
        return fail("Refusing to publish a release whose firmware reports a different version.")
    print("Versions agree.")
    return 0


# ------------------------------------------------------------------ actor ---

def cmd_actor(args):
    allowed = {a.strip().lower() for a in args.allowed.split(',') if a.strip()}
    if not allowed:
        return fail("No allowed release accounts configured; refusing to publish.")
    # github.actor is whoever pushed (for a merged PR, whoever pressed merge).
    # github.triggering_actor differs from it on a re-run: a re-run by someone
    # else of the owner's run must not publish either.
    who = [('actor', args.actor), ('triggering actor', args.triggering_actor)]
    bad = False
    for role, name in who:
        if name is None:
            continue
        if not name.strip():
            print(f"::error::The {role} is empty; cannot tell who started this release.")
            bad = True
        elif name.strip().lower() not in allowed:
            print(f"::error::The {role} is {name}; only {', '.join(sorted(allowed))} may publish a release.")
            bad = True
    if bad:
        print("Nothing was built or published. Merge the version bump from an allowed account.")
        return 1
    print(f"Release started by an allowed account ({args.actor}"
          + (f", re-run by {args.triggering_actor}" if args.triggering_actor
             and args.triggering_actor != args.actor else "") + ").")
    return 0


# ------------------------------------------------------------- version-up ---

def parse_stable(v):
    m = STABLE_RE.match(v.strip())
    return tuple(int(x) for x in m.groups()) if m else None


def cmd_version_up(args):
    new = parse_stable(args.version)
    if new is None or args.version.startswith('v'):
        return fail(f"version.json says '{args.version}'; a stable release must be plain X.Y.Z.")
    try:
        with open(args.tags_file, encoding='utf-8') as f:
            tags = [t.strip() for t in f if t.strip()]
    except OSError as e:
        return fail(f"cannot read the release list: {e}")
    stable, ignored = [], []
    for t in tags:
        p = parse_stable(t)
        (stable if p else ignored).append((p, t))
    if ignored:
        print(f"Ignored {len(ignored)} non-stable tag(s), e.g. {ignored[0][1]}")
    if not stable:
        # A repo with no stable release yet (a fork, or a wiped history). Not
        # an error: there is nothing the new version could go backwards from.
        print(f"No stable release found among {len(tags)} tag(s); {args.version} is the first.")
        return 0
    latest, latest_tag = max(stable)
    print(f"Latest stable release: {latest_tag}  ->  this release: v{args.version}")
    if new <= latest:
        # /releases/latest, which every panel's update check reads, is the most
        # RECENTLY published stable release, not the highest. Publishing a
        # lower or equal number would make it "latest", and isSemverNewer()
        # in ui_handlers.cpp would then tell every panel there is nothing new,
        # until the next release.
        return fail(f"v{args.version} is not greater than {latest_tag}. "
                    "Bump version.json with scripts/bump_version.py.")
    print("Version goes up.")
    return 0


# ------------------------------------------------------------------ image ---

IMAGE_MAGIC = 0xE9            # esp_image_header_t.magic
APP_DESC_MAGIC = 0xABCD5432   # esp_app_desc_t.magic_word
# esp_image_header_t is 24 bytes and the first segment header 8 more, so the
# app description - always the first thing in the first (DROM) segment - starts
# at 0x20. Within it, version[32] is at +16 and project_name[32] at +48
# (esp_app_format.h, IDF 5.5).
APP_DESC_OFF = 0x20
# The string the firmware builds from FIRMWARE_VERSION for the update check's
# User-Agent ("SonosESP/" FIRMWARE_VERSION, ui_handlers.cpp) and analytics
# ("SonosESP/" FIRMWARE_VERSION " (esp32-p4)", analytics.cpp). The compiler
# concatenates the literal, so the built version is in the image verbatim.
EMBEDDED_RE = re.compile(rb'SonosESP/(\d+\.\d+\.\d+[0-9A-Za-z.\-]*)[\0 ]')


def cstr(b):
    return b.split(b'\0', 1)[0].decode('ascii', 'replace')


def check_image(path, version):
    """Return a list of problems (empty = the image reports `version`).

    esp_app_desc_t.version is NOT ours in this build: pioarduino links the
    Arduino core's prebuilt app description, so v2.4.0's image says
    version "14a0af9", project "arduino-lib-builder" (the lib-builder commit).
    It cannot catch anything. What the panel shows, reports to analytics and
    compares in the update check is FIRMWARE_VERSION, so that is checked - in
    the compiled image, not the header file, which is what proves the build
    actually picked it up. If the app description ever does carry a semver
    (PROJECT_VER set by a future build change), it must match too.
    """
    problems = []
    try:
        with open(path, 'rb') as f:
            data = f.read()
    except OSError as e:
        return [f"cannot read: {e}"]
    if len(data) < APP_DESC_OFF + 80 or data[0] != IMAGE_MAGIC:
        return ["not an ESP app image (bad header magic or too short)"]
    (desc_magic,) = struct.unpack_from('<I', data, APP_DESC_OFF)
    if desc_magic != APP_DESC_MAGIC:
        problems.append(f"no esp_app_desc_t at 0x{APP_DESC_OFF:x} (magic 0x{desc_magic:08x})")
    else:
        desc_ver = cstr(data[APP_DESC_OFF + 16:APP_DESC_OFF + 48])
        desc_proj = cstr(data[APP_DESC_OFF + 48:APP_DESC_OFF + 80])
        print(f"  app_desc: version={desc_ver!r} project={desc_proj!r}")
        if re.match(r'^v?\d+\.\d+\.\d+', desc_ver) and desc_ver.lstrip('v') != version:
            problems.append(f"esp_app_desc version is {desc_ver}, expected {version}")
    found = sorted({m.group(1).decode() for m in EMBEDDED_RE.finditer(data)})
    print(f"  embedded FIRMWARE_VERSION: {', '.join(found) or 'none'}")
    if not found:
        problems.append("no 'SonosESP/<version>' string in the image; the check can no "
                        "longer see FIRMWARE_VERSION - update EMBEDDED_RE")
    for v in found:
        if v != version:
            problems.append(f"image carries FIRMWARE_VERSION {v}, expected {version}")
    return problems


def cmd_image(args):
    paths = []
    for p in args.files:
        hits = sorted(glob.glob(p))
        if not hits:
            return fail(f"{p}: no such file - nothing to check is a failure, not a pass")
        paths += hits
    bad = False
    for p in paths:
        print(p)
        for prob in check_image(p, args.version):
            print(f"::error::{p}: {prob}")
            bad = True
    if bad:
        print("Refusing to publish: a built image does not report the version being released.")
        return 1
    print(f"All {len(paths)} image(s) report {args.version}.")
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('sources').set_defaults(fn=cmd_sources)
    a = sub.add_parser('actor')
    a.add_argument('--allowed', required=True, help='comma-separated account logins')
    a.add_argument('--actor', required=True)
    a.add_argument('--triggering-actor')
    a.set_defaults(fn=cmd_actor)
    v = sub.add_parser('version-up')
    v.add_argument('--version', required=True)
    v.add_argument('--tags-file', required=True)
    v.set_defaults(fn=cmd_version_up)
    i = sub.add_parser('image')
    i.add_argument('--version', required=True)
    i.add_argument('files', nargs='+', help='firmware .bin files or globs')
    i.set_defaults(fn=cmd_image)
    args = ap.parse_args(argv)
    return args.fn(args)


if __name__ == '__main__':
    sys.exit(main())
