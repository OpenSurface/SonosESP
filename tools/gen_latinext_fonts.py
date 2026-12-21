#!/usr/bin/env python3
"""Generates the accented-Latin supplement fonts (src/fonts/lv_font_latinext_<px>.c).

Montserrat Regular (OFL), 4 bpp, uncompressed, at 12/14/16/20/24/32/48 px.
They are the .fallback of font_text_* (src/ui_fonts.cpp) and hold U+00A0-U+017F
(Latin-1 and Latin Extended-A; Montserrat has no U+00AD soft hyphen) plus
U+0218-U+021B, the Romanian comma-below letters.

Usage:
    python tools/gen_latinext_fonts.py <dir holding montserrat-latin-400-normal.woff
                                        and montserrat-latin-ext-400-normal.woff>

The woff files come from the @fontsource/montserrat npm package
(package/files/). lv_font_conv must resolve through `npx --no-install`.
Needs fontTools (pip install fonttools). The build never runs this script: the
generated .c files are committed.

Two sources, on purpose:
  - Latin-1 (and the four Ext-A letters the latin subset carries) still come
    from montserrat-latin-400-normal.woff with the original command, so every
    glyph that shipped before is byte-for-byte unchanged.
  - The rest of Latin Extended-A, and the four Romanian letters, come from the
    latin + latin-ext subsets MERGED into one face. lv_font_conv forces
    FreeType's auto-hinter, which measures the face's own basic letters
    (o, x, H...) to decide where stems and the x-height snap. The latin-ext
    subset has none of those, so rendered alone every glyph snaps differently
    from its neighbours; from the merged face they snap as the Latin-1 letters
    do (checked: U+0102, which both subsets carry, comes out byte-identical).
"""
import os
import re
import subprocess
import sys
import tempfile

SIZES = [12, 14, 16, 20, 24, 32, 48]
LATIN = "montserrat-latin-400-normal.woff"
LATIN_EXT = "montserrat-latin-ext-400-normal.woff"
MERGED = "montserrat-latin+latin-ext-400-normal.ttf"
# Latin Extended-A minus U+0102, U+0131, U+0152, U+0153: the latin subset already
# has those four, and they keep coming from it. Plus U+0218-U+021B (S/s and T/t
# with comma below, Latin Extended-B): Romanian is written with those, and the
# cedilla forms in Extended-A are only the legacy spelling.
EXT_RANGES = "0x100-0x101,0x103-0x130,0x132-0x151,0x154-0x17F,0x218-0x21B"

PROBE = '''/* Probe for a flat "lvgl.h" first \u2014 this project builds LVGL that way. Newer
 * lv_font_conv drops this block, which makes the file fall through to the
 * "lvgl/lvgl.h" path and fail to compile. */
#ifdef __has_include
    #if __has_include("lvgl.h")
        #ifndef LV_LVGL_H_INCLUDE_SIMPLE
            #define LV_LVGL_H_INCLUDE_SIMPLE
        #endif
    #endif
#endif

'''


def merge(woff_dir: str, out: str) -> None:
    from fontTools.merge import Merger
    font = Merger().merge([os.path.join(woff_dir, LATIN), os.path.join(woff_dir, LATIN_EXT)])
    font.flavor = None
    font.save(out)


def gen(woff_dir: str, merged: str, px: int, out_dir: str) -> str:
    name = f"lv_font_latinext_{px}"
    out = os.path.join(out_dir, name + ".c")
    cmd = ["npx", "--no-install", "lv_font_conv", "--bpp", "4", "--size", str(px), "--no-compress",
           "--font", os.path.join(woff_dir, LATIN), "-r", "0xA0-0x17F",
           "--font", merged, "-r", EXT_RANGES,
           "--format", "lvgl", "-o", out]
    subprocess.run(cmd, check=True, shell=(os.name == "nt"))
    with open(out, "r", encoding="utf-8") as f:
        src = f.read()
    # The Opts line records package-relative paths, not this machine's.
    fonts = re.findall(r"--font (\S+)", src.split("\n", 4)[3])
    if len(fonts) != 2:
        raise SystemExit(f"{out}: unexpected Opts line")
    src = src.replace(fonts[0], f"node_modules/@fontsource/montserrat/files/{LATIN}", 1)
    src = src.replace(fonts[1], MERGED, 1)
    src = re.sub(r"-o \S+\.c", f"-o src/fonts/{name}.c", src, count=1)
    src = src.replace(" ******************************************************************************/",
                      f" * {MERGED} = {LATIN} + {LATIN_EXT},\n"
                      " * merged by tools/gen_latinext_fonts.py (see there for why).\n"
                      " ******************************************************************************/", 1)
    # Same include probe the committed files have always carried.
    if src.count("#ifdef LV_LVGL_H_INCLUDE_SIMPLE") != 1:
        raise SystemExit(f"{out}: unexpected lv_font_conv output (include block not found)")
    src = src.replace("#ifdef LV_LVGL_H_INCLUDE_SIMPLE", PROBE + "#ifdef LV_LVGL_H_INCLUDE_SIMPLE", 1)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(src)
    return out


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    woff_dir = os.path.abspath(sys.argv[1])
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = os.path.join(root, "src", "fonts")
    with tempfile.TemporaryDirectory() as tmp:
        merged = os.path.join(tmp, MERGED)
        merge(woff_dir, merged)
        for px in SIZES:
            print(gen(woff_dir, merged, px, out_dir))


if __name__ == "__main__":
    main()
