#!/usr/bin/env python3
"""Generates the clock-face numeral fonts (src/fonts/lv_font_num_<weight>_<px>.c).

Digits and ':' only, Montserrat (OFL) at the weight each face was designed in,
RLE-compressed (LV_USE_FONT_COMPRESSED in lv_conf.h): the big flat glyphs
shrink by about half and only redraw on the minute.
Each face names the DESIGN size (src/aura/clock_fonts.h, CK_N<weight>_<size>);
the 7" panel links the 1.25x file (SMIN/SY factor), the 4" the design size.
Every generated file is gated on SCREEN_SIZE, so a build only compiles its
panel's set.

Usage:
    python tools/gen_clock_fonts.py <dir holding montserrat-latin-<w>-normal.woff>

The woff files come from the @fontsource/montserrat npm package
(package/files/). lv_font_conv must resolve through `npx --no-install`.
The build never runs this script: the generated .c files are committed.
"""
import os
import re
import subprocess
import sys

# (weight, design px) -> one 4" file at px and one 7" file at round(px * 1.25)
FACES = [
    (800, 200),   # Aura hours
    (300, 200),   # Aura colon + minutes
    (700, 152),   # Sleeve
    (700, 280),   # Sleeve solo
    (500, 128),   # Almanac
    (500, 152),   # Almanac solo
    (600, 160),   # Tuner
    (600, 256),   # Tuner solo
    (300, 220),   # Hairline
]
SEVEN_SCALE = 1.25

HEAD = '''/* Probe for a flat "lvgl.h" first - this project builds LVGL that way. Newer
 * lv_font_conv drops this block, which makes the file fall through to the
 * "lvgl/lvgl.h" path and fail to compile. */
#ifdef __has_include
    #if __has_include("lvgl.h")
        #ifndef LV_LVGL_H_INCLUDE_SIMPLE
            #define LV_LVGL_H_INCLUDE_SIMPLE
        #endif
    #endif
#endif

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
#include "lvgl.h"
#else
#include "lvgl/lvgl.h"
#endif

/* Gated per panel: clock-face numerals, {panel_note}
 * (tools/gen_clock_fonts.py; bitmap fonts do not scale with SX()/SY()). */
#ifndef {macro}
    #if defined(SCREEN_SIZE) && SCREEN_SIZE == 7
        #define {macro} {on7}
    #else
        #define {macro} {on4}
    #endif
#endif
'''


def gen(woff_dir: str, weight: int, px: int, seven: bool, out_dir: str) -> str:
    name = f"lv_font_num_{weight}_{px}"
    woff_name = f"montserrat-latin-{weight}-normal.woff"
    woff = os.path.join(woff_dir, woff_name)
    out = os.path.join(out_dir, name + ".c")
    cmd = ["npx", "--no-install", "lv_font_conv", "--bpp", "4", "--size", str(px),
           "--font", woff, "--symbols", "0123456789:", "--format", "lvgl", "-o", out]
    subprocess.run(cmd, check=True, shell=(os.name == "nt"))
    with open(out, "r", encoding="utf-8") as f:
        src = f.read()
    macro = name.upper()
    # The Opts line records the package-relative woff path, not a temp dir.
    src = re.sub(r"--font \S+", f"--font node_modules/@fontsource/montserrat/files/{woff_name}", src, count=1)
    src = re.sub(r"-o \S+\.c", f"-o src/fonts/{name}.c", src, count=1)
    # Replace lv_font_conv's include block and its own `#ifndef X / #define X 1 / #endif`
    # with the probe + the per-panel gate.
    m_inc = re.search(r"#ifdef LV_LVGL_H_INCLUDE_SIMPLE.*?#endif\s*", src, re.S)
    m_gate = re.search(r"#ifndef %s\s*\n\s*#define %s 1\s*\n#endif\s*\n" % (macro, macro), src)
    if not m_inc or not m_gate:
        raise SystemExit(f"{out}: unexpected lv_font_conv output (include or gate block not found)")
    note = "7\" file (the 4\" uses the design size)" if seven else "4\" file (the 7\" uses the 1.25x size)"
    head = HEAD.format(macro=macro, on7=1 if seven else 0, on4=0 if seven else 1, panel_note=note)
    src = src[:m_inc.start()] + head + "\n" + src[m_gate.end():]
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(src)
    return out


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    woff_dir = sys.argv[1]
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = os.path.join(root, "src", "fonts")
    for weight, px in FACES:
        print(gen(woff_dir, weight, px, False, out_dir))
        print(gen(woff_dir, weight, round(px * SEVEN_SCALE), True, out_dir))


if __name__ == "__main__":
    main()
