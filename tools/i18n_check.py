#!/usr/bin/env python3
"""Checks the panel's translations (src/i18n_strings.inc). No build needed.

    python tools/i18n_check.py            # exit 1 on a problem
    python tools/i18n_check.py --widths   # also list texts much wider than the English

Fails on: a tr("...") with no row, a row nothing uses, a duplicate row, a
translated text put on screen without tr(),
placeholders (%d, %s) or line breaks that differ from the English, a character
the panel's fonts do not have, and a text wider than its place on a settings row.
Run by ui_lint.py, so CI runs it too.
"""
import glob
import io
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
TABLE = 'src/i18n_strings.inc'
LANGS = ['en', 'nl', 'fr', 'de', 'da']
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


def rows():
    out = []
    for n, line in enumerate(read(TABLE).splitlines(), 1):
        if line.startswith('S('):
            out.append((n, [text(x) for x in re.findall(LIT, line)]))
    return out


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
    """[(line in the table, message)]"""
    ADV.update(load_advances())
    bad = []
    table = {}
    srcs = sources()
    used = used_keys(srcs)
    # Texts kept in English and translated where they are shown (tr(variable)).
    dynamic = ''.join(srcs[f] for f in ('src/ui_handlers.cpp', 'src/lyrics.cpp',
                                        'src/aura/aura_settings_system.cpp'))
    for n, cols in rows():
        en = cols[0]
        if len(cols) != len(LANGS):
            bad.append((n, '%d columns, expected %d' % (len(cols), len(LANGS))))
            continue
        if en in table:
            bad.append((n, 'duplicate row "%s"' % en))
        table[en] = (n, cols)
        if en not in used and en not in dynamic:
            bad.append((n, 'nothing uses "%s"' % en))
        for lang, t in zip(LANGS[1:], cols[1:]):
            if not t:
                continue
            fmt = lambda x: re.findall(r'%[-0-9.]*l*[a-z%]', x)
            if fmt(t) != fmt(en):
                bad.append((n, '%s: placeholders differ from "%s"' % (lang, en)))
            if t.count('\n') != en.count('\n'):
                bad.append((n, '%s: line breaks differ from "%s"' % (lang, en.replace('\n', '|'))))
            miss = sorted({c for c in t if c != '\n' and ord(c) not in ADV})
            if miss:
                bad.append((n, '%s: no glyph for %s' % (lang, ' '.join('U+%04X' % ord(c) for c in miss))))
    for key, where in sorted(used.items()):
        if key not in table:
            bad.append((0, '%s: no row for "%s"' % (where, key.replace('\n', '|'))))
    for where, key in bare(srcs, table):
        bad.append((table[key][0], '%s: "%s" is not inside tr()' % (where, key.replace('\n', '|'))))
    for key, px, room, what in limits(srcs):
        if key not in table:
            continue
        n, cols = table[key]
        room = max(room, width(cols[0], px))    # a line the English already cuts
        for lang, t in zip(LANGS[1:], cols[1:]):
            if t and width(t, px) > room:
                bad.append((n, '%s: "%s" is %d px, the %s has %d' % (lang, t, width(t, px), what, room)))
    return sorted(set(bad))


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    bad = check()
    for n, msg in bad:
        print('%s:%d %s' % (TABLE, n, msg))
    if '--widths' in sys.argv:
        for n, cols in rows():
            en = width(cols[0], 14)
            for lang, t in zip(LANGS[1:], cols[1:]):
                if t and width(t, 14) > en * 1.3 + 12:
                    print('%4d %s %3d%%  %s  ->  %s' % (n, lang, 100 * width(t, 14) / en, cols[0], t))
    print('i18n: %d rows, %d problem(s)' % (len(rows()), len(bad)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
