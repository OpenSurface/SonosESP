#!/usr/bin/env python3
"""
ui_lint.py — static consistency checks for the LVGL UI.

Why this exists
---------------
The UI is dozens of screen/face build functions across two panel sizes. Auditing
it by flashing means dozens of renders before you even get to states (list
empty, slider at minimum, text too long), so defects that are obvious in a
screenshot survive for releases. These checks are the subset that can be decided
from the source alone.

What it CANNOT do: layout. Overflow, misalignment, truncation and overlap need a
renderer. Those stay a simulator job. Everything here is "this widget was built
differently from its neighbours", which is what actually drives the drift.

Usage:
    python tools/ui_lint.py            # report
    python tools/ui_lint.py --strict   # exit 1 if anything is found (CI)
"""

import os
import re
import sys
from collections import defaultdict

import i18n_check

SRC_DIRS = ['src']
PALETTE_FILE = os.path.join('src', 'ui_globals.cpp')

# Files allowed to hold raw colour literals: the palette itself, and the theme
# registries whose whole purpose is to name per-theme colours.
COLOUR_LITERAL_ALLOWED = {
    os.path.normpath('src/ui_globals.cpp'),
    os.path.normpath('src/ui_theme.cpp'),
}

# Geometry setters whose pixel arguments must go through SX()/SY()/SMIN().
GEOMETRY_CALLS = [
    'lv_obj_set_width', 'lv_obj_set_height', 'lv_obj_set_size',
    'lv_obj_set_x', 'lv_obj_set_y', 'lv_obj_set_pos',
    'lv_obj_align', 'lv_obj_align_to',
]

# Numbers that are fine unscaled anywhere: identity/zero, and the 1-2px hairlines
# used for borders and underlines that should NOT scale.
GEOMETRY_EXEMPT = {'0', '1', '2', '-1', '-2'}


def source_files():
    for d in SRC_DIRS:
        for root, _, files in os.walk(d):
            for f in files:
                if f.endswith(('.cpp', '.h')):
                    yield os.path.normpath(os.path.join(root, f))


def palette_values():
    """Hex values that ARE the palette, so uses of them elsewhere are just drift."""
    vals = {}
    if not os.path.exists(PALETTE_FILE):
        return vals
    with open(PALETTE_FILE, encoding='utf-8', errors='replace') as fh:
        for line in fh:
            m = re.search(r'(COL_[A-Z0-9_]+)\s*=\s*lv_color_hex\((0x[0-9A-Fa-f]{6})\)', line)
            if m:
                vals[m.group(2).lower()] = m.group(1)
    return vals


def strip_comment(line):
    i = line.find('//')
    return line[:i] if i >= 0 else line


def check_colours(findings, palette):
    # 0x000000 is a genuine universal here - shadows, scrims and the letterbox
    # behind album art - not palette drift. Flagging 14 of them buries the signal.
    UNIVERSAL = {'0x000000'}

    hits = []
    for path in source_files():
        if path in COLOUR_LITERAL_ALLOWED:
            continue
        with open(path, encoding='utf-8', errors='replace') as fh:
            for n, raw in enumerate(fh, 1):
                line = strip_comment(raw)
                for m in re.finditer(r'lv_color_hex\((0x[0-9A-Fa-f]{6})\)', line):
                    hits.append((path, n, m.group(1).lower()))

    counts = defaultdict(int)
    for _, _, val in hits:
        counts[val] += 1

    for path, n, val in hits:
        named = palette.get(val)
        if named:
            findings['colour-duplicates-palette'].append(
                (path, n, '%s is %s - use the token' % (val, named)))
        elif val in UNIVERSAL:
            continue
        elif counts[val] > 1:
            findings['colour-repeated-unnamed'].append(
                (path, n, '%s used %d times - a de-facto palette member, name it'
                 % (val, counts[val])))
        else:
            findings['colour-one-off'].append(
                (path, n, '%s used once - check it is deliberate' % val))


def check_geometry(findings):
    call_re = re.compile(r'\b(' + '|'.join(GEOMETRY_CALLS) + r')\s*\(')
    for path in source_files():
        with open(path, encoding='utf-8', errors='replace') as fh:
            for n, raw in enumerate(fh, 1):
                line = strip_comment(raw)
                m = call_re.search(line)
                if not m:
                    continue
                args = line[m.end():]
                # Drop anything already wrapped in a scaling macro or a percentage.
                cleaned = re.sub(r'\b(SX|SY|SMIN)\s*\([^)]*\)', '', args)
                cleaned = re.sub(r'lv_pct\s*\([^)]*\)', '', cleaned)
                cleaned = re.sub(r'LV_(SIZE_CONTENT|PCT|ALIGN_[A-Z_]+)', '', cleaned)
                bare = [t for t in re.findall(r'(?<![\w.])(-?\d+)(?![\w.])', cleaned)
                        if t not in GEOMETRY_EXEMPT]
                if bare:
                    findings['geometry-unscaled'].append(
                        (path, n, '%s( ... %s ) - wrap in SX()/SY()/SMIN()'
                         % (m.group(1), ', '.join(bare))))


def check_parts(findings):
    """Theme-sensitive widget parts that are never styled inherit LVGL's defaults."""
    for path in source_files():
        with open(path, encoding='utf-8', errors='replace') as fh:
            text = fh.read()
        lines = text.split('\n')

        # A visible scrollbar with no LV_PART_SCROLLBAR styling anywhere in the file.
        if 'LV_PART_SCROLLBAR' not in text:
            for n, raw in enumerate(lines, 1):
                line = strip_comment(raw)
                if re.search(r'LV_SCROLLBAR_MODE_(AUTO|ON)', line):
                    findings['unstyled-scrollbar'].append(
                        (path, n, 'scrollbar can show but LV_PART_SCROLLBAR is never styled'))

        # A dropdown list with no LV_PART_SELECTED styling: the open list's
        # highlighted row falls back to the light default.
        if 'lv_dropdown_create' in text and 'LV_PART_SELECTED' not in text:
            for n, raw in enumerate(lines, 1):
                if 'lv_dropdown_create' in strip_comment(raw):
                    findings['unstyled-dropdown-selection'].append(
                        (path, n, 'dropdown built but LV_PART_SELECTED is never styled'))


# Sites that already carried the unbounded-DOT defect when the rule was written.
# They are NOT waived: they are held back from failing CI so the rule can start
# guarding new code immediately instead of waiting for a 25-file sweep.
#
# Clearing them needs a decision per site rather than a blanket edit, which is
# why they are not simply fixed here. Some labels are meant to wrap, and forcing
# those to one line would trade an overlap for a truncation. Each needs someone
# to say "this is a row" or "this is a paragraph", then either ambOneLine() or
# an explicit LV_LABEL_LONG_WRAP that records the intent.
#
# Matched on (file, variable) rather than line number so ordinary edits above
# them do not silently re-arm the rule. Remove an entry once its site is gone or
# fixed: a stale entry would silently waive a new file that reuses the name.
UNBOUNDED_DOT_BASELINE = {
    ('ui_theme_immersive.cpp', 'lbl_next_artist'),
    ('ui_theme_immersive.cpp', 'lbl_next_title'),
}


def check_unbounded_dot(findings):
    """LV_LABEL_LONG_DOT on a label that was given a width but never a height.

    This is issue #151. DOT truncates against the object's box, so it needs a
    bounded HEIGHT as well as a width - a width alone leaves the height at
    content size, and LVGL has nothing to clip to. The string then wraps to two
    or three lines and the label grows downward instead of ellipsising. Every
    list row in this project stacks a title and a subtitle aligned about their
    middle, so growing one made them climb over each other: the Rooms overlap
    John photographed, and the same latent defect in the queue drawer.

    The fix is ambOneLine(), which sets width, height and long mode together so
    they cannot drift apart again. This rule catches anyone re-introducing the
    split pair - including the author of that helper, next time.

    Deliberately narrow: it only fires when a set_width and a LONG_DOT name the
    same variable and no set_size/set_height ever does. A label sized with
    set_size is fine, and so is one left to wrap on purpose.
    """
    width_re = re.compile(r'lv_obj_set_width\s*\(\s*(\w+)')
    sized_re = re.compile(r'lv_obj_set_(?:size|height)\s*\(\s*(\w+)')
    dot_re = re.compile(r'lv_label_set_long_mode\s*\(\s*(\w+)\s*,\s*LV_LABEL_LONG_DOT')
    for path in source_files():
        with open(path, encoding='utf-8', errors='replace') as fh:
            lines = [strip_comment(l) for l in fh]

        widthed, sized, dotted = {}, set(), {}
        for n, line in enumerate(lines, 1):
            m = width_re.search(line)
            if m:
                widthed.setdefault(m.group(1), n)
            m = sized_re.search(line)
            if m:
                sized.add(m.group(1))
            m = dot_re.search(line)
            if m:
                dotted.setdefault(m.group(1), n)

        base = os.path.basename(path)
        for var, n in sorted(dotted.items(), key=lambda kv: kv[1]):
            if var not in widthed or var in sized:
                continue
            key = ('unbounded-dot-known' if (base, var) in UNBOUNDED_DOT_BASELINE
                   else 'unbounded-dot')
            findings[key].append(
                (path, n, '%s: LONG_DOT with a width (line %d) but no height '
                          '- it will wrap and overlap, not ellipsise. '
                          'Use ambOneLine().' % (var, widthed[var])))


# The player's track labels are GLOBALS, and every theme builder puts them
# somewhere different. Geometry written to them from anywhere else applies one
# theme's coordinates to whichever theme happens to be running.
SHARED_PLAYER_LABELS = {'lbl_title', 'lbl_artist', 'lbl_album', 'lbl_device_name'}

# The files that own a layout, and may therefore position these labels.
LABEL_GEOMETRY_OWNERS = {
    'ui_theme_immersive.cpp',   # Immersive
    'ui_theme_amber.cpp',       # Amber
    'aura_player.cpp',          # Aura
}


def check_shared_label_geometry(findings):
    """Geometry written to a shared player label outside its theme builder.

    This is issue #177. setRadioMode(false) put the title back at SY(88) —
    Classic's position, correct when Classic was the only layout — on every
    theme. On Amber the title belongs 26px lower, so after one radio station the
    title sat on top of the artist, and nothing put it back until the panel was
    rebooted or the theme switched. Line-in and TV carried the same defect in a
    milder form: they forced Classic's artist height onto all three layouts.

    The fix is themeRestoreTrackLabels(), which asks the active theme to restore
    position, size and long mode together. This rule stops the next mode handler
    reintroducing the pattern.

    Locals that merely share the name (several screens build their own
    `lbl_title`) are skipped: a declaration in the same file means it is not the
    global.
    """
    call_re = re.compile(
        r'\b(lv_obj_set_(?:pos|x|y|size|width|height)|lv_obj_align(?:_to)?)\s*\(\s*(\w+)')
    decl_re = re.compile(r'lv_obj_t\s*\*\s*(\w+)\s*=')
    for path in source_files():
        if os.path.basename(path) in LABEL_GEOMETRY_OWNERS:
            continue
        with open(path, encoding='utf-8', errors='replace') as fh:
            lines = [strip_comment(l) for l in fh]

        locals_here = {m.group(1) for m in (decl_re.search(l) for l in lines) if m}
        for n, line in enumerate(lines, 1):
            m = call_re.search(line)
            if not m:
                continue
            var = m.group(2)
            if var in SHARED_PLAYER_LABELS and var not in locals_here:
                findings['shared-label-geometry'].append(
                    (path, n, '%s(%s) - the theme builders own this label\'s geometry; '
                              'call themeRestoreTrackLabels()' % (m.group(1), var)))


def main():
    strict = '--strict' in sys.argv
    palette = palette_values()
    findings = defaultdict(list)

    check_colours(findings, palette)
    check_geometry(findings)
    check_parts(findings)
    check_unbounded_dot(findings)
    check_shared_label_geometry(findings)
    for n, msg in i18n_check.check():
        findings['translation'].append((i18n_check.TABLE, n, msg))

    order = [
        ('colour-duplicates-palette', 'Literal repeats a palette colour'),
        ('colour-repeated-unnamed',   'Repeated literal that should be a token'),
        ('unstyled-scrollbar',        'Visible scrollbar, never styled (light-theme leak)'),
        ('unstyled-dropdown-selection', 'Dropdown selection never styled (light-theme leak)'),
        ('unbounded-dot',             'LONG_DOT without a height - wraps instead of truncating'),
        ('unbounded-dot-known',       'Same defect, pre-existing (see UNBOUNDED_DOT_BASELINE)'),
        ('shared-label-geometry',     'Player label positioned outside its theme builder'),
        ('translation',               'Translation missing, malformed or too wide (i18n_check.py)'),
        ('geometry-unscaled',         'Raw pixels, will not scale to the 7in panel'),
        ('colour-one-off',            'One-off literal (informational)'),
    ]

    total = 0
    print('Palette: %d named colours\n' % len(palette))
    for key, title in order:
        rows = findings[key]
        total += len(rows)
        print('%-4d %s' % (len(rows), title))
        by_file = defaultdict(list)
        for path, n, msg in rows:
            by_file[path].append((n, msg))
        for path in sorted(by_file):
            hits = by_file[path]
            shown = hits[:6]
            print('       %s (%d)' % (path.replace('\\', '/'), len(hits)))
            for n, msg in shown:
                print('         :%-5d %s' % (n, msg))
            if len(hits) > len(shown):
                print('         ... %d more' % (len(hits) - len(shown)))
        print()

    # Informational categories never fail the build: a one-off literal may be a
    # deliberate semantic colour (the WHO UV index scale, a per-theme backdrop).
    # Gating CI on those would train people to ignore the linter.
    # unbounded-dot-known is the pre-existing backlog. Held informational so the
    # rule gates new code from today; clearing the baseline promotes it.
    INFORMATIONAL = {'colour-one-off', 'unbounded-dot-known'}
    actionable = sum(len(findings[k]) for k, _ in order if k not in INFORMATIONAL)

    print('TOTAL: %d finding(s) - %d actionable, %d informational'
          % (total, actionable, total - actionable))
    if strict and actionable:
        print('FAIL: %d actionable finding(s)' % actionable)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
