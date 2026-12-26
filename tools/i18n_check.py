#!/usr/bin/env python3
"""Checks the panel's translations (translations/*.json). No build needed.

    python tools/i18n_check.py            # exit 1 on a problem
    python tools/i18n_check.py --widths   # also list texts much wider than the English

Fails on: a broken file, a tr("...") that is not in en.json, a text nothing
uses, a translated text put on screen without tr(),
placeholders (%d, %s) or line breaks that differ from the English, a character
the panel's fonts do not have, and a text wider than its place on a settings row.
A text that is not translated yet is fine: it shows in English, and the last
lines count them. Run by ui_lint.py, so CI runs it too.
"""
import glob
import io
import os
import json
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import i18n_gen  # noqa: E402

EN = i18n_gen.FOLDER + '/en.json'
LIT = r'"(?:[^"\\]|\\.)*"'
CHAIN = LIT + r'(?:\s*' + LIT + r')*'


def read(path):
    with io.open(os.path.join(ROOT, path), encoding='utf-8') as f:
        return f.read()


def text(chunk):
    """The string a chunk of adjacent C literals stands for."""
    s = ''.join(x[1:-1] for x in re.findall(LIT, chunk))
    s = re.sub(r'((?:\\x[0-9A-Fa-f]{2})+)',
               lambda m: bytes.fromhex(m.group(1).replace('\\x', '')).decode('utf-8', 'replace'), s)
    return s.replace('\\n', '\n').replace('\\"', '"')


def line_of(path, key):
    """The line of a text in its file, for the message."""
    want = json.dumps(key, ensure_ascii=False) + ':'
    for n, line in enumerate(read(path).splitlines(), 1):
        if line.strip().startswith(want):
            return n
    return 0


def sources():
    files = []
    for pat in ('src/**/*.cpp', 'src/**/*.h', 'include/*.h'):
        files += glob.glob(os.path.join(ROOT, pat), recursive=True)
    return {os.path.relpath(f, ROOT).replace('\\', '/'): io.open(f, encoding='utf-8', errors='replace').read()
            for f in files if 'esp_hosted' not in f and 'fonts' + os.sep not in f}


def strip_comments(s):
    return re.sub(r"('(?:[^'\\\n]|\\.)'|" + LIT + r')|//[^\n]*|/\*.*?\*/',
                  lambda m: m.group(1) or re.sub(r'[^\n]', ' ', m.group(0)), s, flags=re.S)


def used_keys(srcs):
    """{key: 'file:line'} for every literal inside tr(), TR_N() and trc()."""
    keys = {}
    for path, s in srcs.items():
        if path in ('include/i18n.h', 'src/i18n.cpp'):
            continue
        s = strip_comments(s)
        for m in re.finditer(r'\b(tr|TR_N)\(\s*(' + CHAIN + r')\s*\)', s):
            keys.setdefault(text(m.group(2)), '%s:%d' % (path, s.count('\n', 0, m.start()) + 1))
        for m in re.finditer(r'\btrc\(\s*(' + LIT + r')\s*,\s*(' + LIT + r')\s*\)', s):
            keys.setdefault(text(m.group(1)) + '|' + text(m.group(2)),
                            '%s:%d' % (path, s.count('\n', 0, m.start()) + 1))
        if path == 'include/reboot_log.h':      # framework-free: its labels are translated by the caller
            for m in re.finditer(r'return (' + LIT + r');', s[s.index('label('):]):
                keys.setdefault(text(m.group(1)), path)
    return keys


# Lines whose English is on purpose: logs, comparisons, and the update status,
# which the System page reads its state from.
KEEP_ENGLISH = re.compile(r'Serial|strcmp|strstr|lbl_ota_status|error_msg|extractXML')


def bare(srcs, table):
    """[(file:line, key)] for a translated text written to the screen without tr()."""
    out = []
    for path, s in srcs.items():
        if not (path.startswith(('src/aura/', 'src/screens/')) or path == 'src/main.cpp'):
            continue
        s = strip_comments(s)
        for m in re.finditer(r"'(?:[^'\\\\\n]|\\\\.)'|(" + CHAIN + r')', s):
            if not m.group(1) or text(m.group(1)) not in table:
                continue
            line = s[s.rfind('\n', 0, m.start()) + 1:s.find('\n', m.end())]
            if re.search(r'(\btr|TR_N)\(\s*$|trc\([^)]*$', s[max(0, m.start() - 40):m.start()]):
                continue
            if not KEEP_ENGLISH.search(line):
                out.append(('%s:%d' % (path, s.count('\n', 0, m.start()) + 1), text(m.group(1))))
    return out


# ── glyphs and widths ───────────────────────────────────────────────────────
def advances(path):
    """{codepoint: advance in px} of an lv_font_conv / LVGL built-in font file."""
    s = io.open(path, encoding='utf-8').read()
    adv = [int(x) / 16.0 for x in re.findall(r'\.adv_w = (\d+)', s)]
    out = {}
    for start, length, first in re.findall(
            r'\.range_start = (\d+), \.range_length = (\d+), \.glyph_id_start = (\d+),\s*'
            r'\.unicode_list = NULL', s):
        for i in range(int(length)):
            if int(first) + i < len(adv):
                out[int(start) + i] = adv[int(first) + i]
    return out


def width(s, px):
    # Montserrat's advances scale with the size; 48 px is the least rounded.
    return max(sum(ADV.get(ord(c), 26) for c in part) for part in s.split('\n')) * px / 48.0


def load_advances():
    adv = advances(os.path.join(ROOT, 'src/fonts/lv_font_latinext_48.c'))
    # ASCII comes from LVGL's own Montserrat, which is not in the repo. These
    # are its advances at 48 px, from lv_font_montserrat_48.c.
    adv.update(ASCII_ADV)
    return adv


ASCII_ADV = {0x20 + i: w for i, w in enumerate([
    13, 13, 19, 34, 30, 40, 33, 10, 16, 16, 19, 28, 11, 18, 11, 17, 32, 18, 28,
    27, 32, 28, 30, 29, 31, 30, 11, 11, 28, 28, 28, 28, 50, 35, 36, 35, 40, 32,
    30, 37, 39, 15, 25, 34, 28, 46, 39, 40, 35, 40, 35, 30, 28, 38, 34, 54, 32,
    31, 32, 16, 17, 16, 28, 24, 29, 29, 33, 27, 33, 29, 17, 33, 33, 13, 14, 30,
    13, 51, 33, 30, 33, 33, 20, 24, 20, 32, 27, 43, 26, 27, 25, 17, 14, 17, 28,
])}
ADV = {}

# Places outside the settings rows with a fixed width: (English, px, room, what).
FIXED = [(k, 14, 208, 'Library tile') for k in (
    'Saved stations and playlists', 'Playlists saved in Sonos', 'Stations and shows', 'Artists, albums, tracks',
    'Shared network folders', 'Play what is plugged in', 'Browse this source')]
FIXED += [(k, 20, 208, 'Library tile') for k in (
    'Favorites', 'Sonos Playlists', 'Internet Radio', 'Music Library', 'Music Shares', 'Line-In')]
FIXED += [(k, 12, 156, 'theme tile') for k in ('Colour from the cover', 'The cover fills the room', 'Warm and flat')]
FIXED += [('Scan', 16, 76, 'scan button'), ('Scanning', 16, 76, 'scan button'), ('Change', 14, 90, 'button'),
          ('Check now', 14, 108, 'button'), ('Install update', 16, 180, 'button'), ('Later', 16, 84, 'button'),
          ('Ungroup', 14, 84, 'button'), ('Keep it plugged in', 14, 160, 'note'), ('to', 14, 28, 'night hours')]


def limits(srcs):
    """[(key, px, max width, what)] for the settings rows, whose space is fixed."""
    s = '\n'.join(strip_comments(v) for k, v in srcs.items() if k.startswith('src/aura/aura_settings'))
    t = r'tr\(\s*(' + CHAIN + r')\s*\)'
    any_ = r'(?:' + t + r'|[^,]*)'
    out = []

    def add(rx, *specs):
        for m in re.finditer(rx, s):
            for group, px, w, what in specs:
                if m.group(group):
                    out.append((text(m.group(group)), px, w, what))
    add(r'asToggle\(\s*\w+,\s*' + any_ + r',\s*' + any_, (1, 16, 432, 'switch row'), (2, 14, 432, 'switch note'))
    add(r'optToggle\(\s*\w+,\s*' + any_ + r',\s*' + any_, (1, 16, 432, 'switch row'), (2, 14, 432, 'switch note'))
    add(r'asChoice\(\s*\w+,\s*' + any_ + r',\s*' + any_, (1, 16, 272, 'choice row'), (2, 14, 272, 'choice note'))
    add(r's_(?:tz|loc)_desc,\s*' + t, (1, 14, 272, 'choice note'))
    add(r's_opt_\w+_desc,[^;]*?\?\s*' + t + r'\s*:\s*' + t, (1, 14, 432, 'switch note'), (2, 14, 432, 'switch note'))
    add(r'asSlider\(\s*\w+,\s*' + t, (1, 16, 402, 'slider row'))
    add(r'asInfo\(\s*\w+,\s*' + t, (1, 16, 204, 'info row'))
    add(r'asScreen\(\s*\w+,\s*' + t, (1, 24, 340, 'page title'))
    add(r'asConfirmDialog\(\s*' + t, (1, 24, 384, 'dialog title'))
    add(r'asOptionDialog\(\s*' + any_ + r',\s*' + any_, (1, 20, 300, 'list title'), (2, 14, 300, 'list note'))
    add(r'define SYS_AUTO_\w+\s+' + t, (1, 14, 432, 'switch note'))
    nav = re.search(r'NAV_NAME\[[^=]*=\s*\{(.*?)\}', s, re.S)
    for x in re.findall(LIT, nav.group(1)):
        out.append((text(x), 16, 134, 'section list'))
    out.append(('Settings', 20, 130, 'section list title'))
    out += FIXED
    faces = '\n'.join(strip_comments(v) for k, v in srcs.items() if '/clock_face_' in k)
    for m in re.finditer(r'ClockFaceDef.*?TR_N\((' + LIT + r')\)', faces, re.S):
        out.append((text(m.group(1)), 14, 272, 'clock face note'))
    return out


def check():
    """[(file, line, message)]"""
    ADV.update(load_advances())
    try:
        langs = i18n_gen.load(ROOT)
    except i18n_gen.TranslationError as e:
        path, _, msg = str(e).partition(': ')
        return [(path, 0, msg)]
    bad = []

    def add(path, key, msg):
        bad.append((path, line_of(path, key), msg))

    def label(key):
        return key.replace('\n', '|')

    srcs = sources()
    used = used_keys(srcs)
    # Texts kept in English and translated where they are shown (tr(variable)).
    dynamic = ''.join(srcs[f] for f in ('src/ui_handlers.cpp', 'src/lyrics.cpp',
                                        'src/aura/aura_settings_system.cpp'))
    english = langs[0][2]
    for key, t in english.items():
        if t != i18n_gen.shown(key):
            add(EN, key, 'both sides must be the same English: "%s"' % label(key))
        if key not in used and key not in dynamic:
            add(EN, key, 'nothing uses "%s"' % label(key))
    for key, where in sorted(used.items()):
        if key not in english:
            bad.append((EN, 0, '%s: "%s" is missing here' % (where, label(key))))
    for where, key in bare(srcs, english):
        add(EN, key, '%s: "%s" is not inside tr()' % (where, label(key)))

    room_for = limits(srcs)
    for code, name, texts, path in langs:
        miss = sorted({c for c in name if ord(c) not in ADV})
        if miss:
            add(path, 'language', 'the panel cannot show %s' % ' '.join(miss))
        if code == 'en':
            continue
        for key, t in texts.items():
            if key not in english:
                add(path, key, '"%s" is not a text of the panel; keep the left side as in en.json' % label(key))
                continue
            if not t:
                continue
            if t.count('\n') != key.count('\n'):
                add(path, key, '"%s" must keep its %d line break(s), written \\n' % (label(key), key.count('\n')))
            miss = sorted({c for c in t if c != '\n' and ord(c) not in ADV})
            if miss:
                add(path, key, 'the panel cannot show %s in "%s"' % (
                    ' '.join('%s (U+%04X)' % (c, ord(c)) for c in miss), label(t)))
        for key, px, room, what in room_for:
            t = texts.get(key)
            if not t or key not in english:
                continue
            room = max(room, width(i18n_gen.shown(key), px))    # a line the English already cuts
            if width(t, px) > room:
                add(path, key, 'too long: "%s" is %d px, the %s has %d' % (label(t), width(t, px), what, room))
    return sorted(set(bad))


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    bad = check()
    for path, n, msg in bad:
        print('%s:%d %s' % (path, n, msg))
    try:
        langs = i18n_gen.load(ROOT)
    except i18n_gen.TranslationError:
        langs = []
    for code, name, texts, path in langs[1:]:
        english = langs[0][2]
        # Some words are the same in both languages, so this is not a to-do list.
        same = sum(1 for k in english if texts.get(k, '') in ('', i18n_gen.shown(k)))
        print('%s (%s): %d texts, %d the same as the English' % (name, code, len(english), same))
        if '--widths' in sys.argv:
            for k, t in texts.items():
                en = width(i18n_gen.shown(k), 14)
                if t and width(t, 14) > en * 1.3 + 12:
                    print('  %3d%%  %s  ->  %s' % (100 * width(t, 14) / en, i18n_gen.shown(k), t))
    print('i18n: %d problem(s)' % len(bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
