#!/usr/bin/env python3
"""Aura icon font generator.

    python tools/gen_aura_icons.py            # writes src/fonts/lv_font_aura_*.c + include/aura_icons.h

Rasterises the 74 stroke icons in tools/aura_icons.json (the Aura design's own
icon set, Lucide family, 1.7 stroke on a 24 viewBox) into LVGL 8bpp fonts at
16/24/32/40 px - the same sizes and the same format scripts/gen_amber_icons.js
emits for the Amber set.

Why a second generator: gen_amber_icons.js needs @resvg/resvg-js from npm. This
one renders with the Edge (or Chrome) that is already on the machine, headless,
so it needs nothing installed beyond Pillow. Each icon is drawn white on black at
4x the target size and box-filtered down, which is the same supersampling the
Amber generator does; white on black means the grey value IS the coverage.

Codepoints start at U+E200: clear of the Amber set (U+E000) and the battery
set (U+E100). Append new icons at the END of the JSON so no codepoint moves.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "tools", "aura_icons.json")
OUT_FONTS = os.path.join(ROOT, "src", "fonts")
OUT_HEADER = os.path.join(ROOT, "include", "aura_icons.h")

SIZES = [16, 24, 32, 40]
SS = 4                      # supersample factor
COLS = 10
CP_BASE = 0xE200
# Same as gen_amber_icons.js: line_height = px + base_line keeps the icon where a
# base_line-0 face would put it while text in the fallback chain sits right.
BASE_LINE = {16: 3, 24: 5, 32: 2, 40: 2}
STROKE = "1.7"

BROWSERS = [
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
]


def browser():
    for p in BROWSERS:
        if os.path.exists(p):
            return p
    sys.exit("no Edge/Chrome found")


def render_sheet(icons, px):
    """One headless screenshot holding every icon at px*SS, white on black."""
    cell = px * SS
    rows = (len(icons) + COLS - 1) // COLS
    w, h = COLS * cell, rows * cell
    cells = []
    for i, (_, body) in enumerate(icons):
        x, y = (i % COLS) * cell, (i // COLS) * cell
        cells.append(
            '<svg style="position:absolute;left:%dpx;top:%dpx" width="%d" height="%d" viewBox="0 0 24 24" '
            'fill="none" stroke="#fff" stroke-width="%s" stroke-linecap="round" stroke-linejoin="round" '
            'color="#fff">%s</svg>' % (x, y, cell, cell, STROKE, body.replace("currentColor", "#fff")))
    html = ("<!doctype html><html><head><style>html,body{margin:0;background:#000}</style></head>"
            "<body>%s</body></html>" % "".join(cells))
    tmp = tempfile.mkdtemp(prefix="auraicons_")
    try:
        page = os.path.join(tmp, "s.html")
        png = os.path.join(tmp, "s.png")
        with open(page, "w", encoding="utf-8") as f:
            f.write(html)
        subprocess.run([browser(), "--headless=new", "--disable-gpu", "--hide-scrollbars",
                        "--force-device-scale-factor=1", "--window-size=%d,%d" % (w, h),
                        "--user-data-dir=" + os.path.join(tmp, "prof"), "--no-first-run",
                        "--virtual-time-budget=1500", "--screenshot=" + png,
                        "file:///" + page.replace("\\", "/")],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        if not os.path.exists(png):
            sys.exit("screenshot failed at %d px" % px)
        im = Image.open(png).convert("L")
        im.load()
        return im, cell
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def glyph(sheet, cell, i, px):
    x, y = (i % COLS) * cell, (i // COLS) * cell
    big = sheet.crop((x, y, x + cell, y + cell))
    small = big.resize((px, px), Image.BOX)        # box filter = average of SSxSS samples
    data = list(small.getdata())
    xs = [n % px for n, v in enumerate(data) if v]
    ys = [n // px for n, v in enumerate(data) if v]
    if not xs:
        return [], 0, 0, 0, 0
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    bw, bh = x1 - x0 + 1, y1 - y0 + 1
    out = [data[(yy + y0) * px + (xx + x0)] for yy in range(bh) for xx in range(bw)]
    return out, bw, bh, x0, y0


def emit_font(name, px, icons, sheet, cell):
    bitmap, dsc, lines = [], [], []
    # The label box is px + base_line tall and LVGL draws the px cell at its top,
    # so a centred label left every icon base_line/2 HIGH in its disc (measured on
    # the panel: 2.5 px at 24). Drop each glyph by half the base line so the icon
    # sits on the centre of the box it is aligned by.
    drop = (BASE_LINE[px] + 1) // 2
    for i, (iid, _) in enumerate(icons):
        data, bw, bh, ox, oy = glyph(sheet, cell, i, px)
        dsc.append((len(bitmap), px * 16, bw, bh, ox, px - oy - bh - drop if bh else 0))
        lines.append('    /* U+%04X "%s" */' % (CP_BASE + i, iid))
        for k in range(0, len(data), 16):
            lines.append("    " + ", ".join("0x%02x" % b for b in data[k:k + 16]) + ",")
        lines.append("")
        bitmap.extend(data)
    up = name.upper()
    bl = BASE_LINE[px]
    s = []
    s.append("/*******************************************************************************\n"
             " * Size: %d px\n * Bpp: 8\n"
             " * GENERATED by tools/gen_aura_icons.py from tools/aura_icons.json.\n"
             " * Do not edit by hand - rerun the generator instead.\n"
             " ******************************************************************************/\n\n" % px)
    s.append('#ifdef __has_include\n    #if __has_include("lvgl.h")\n        #ifndef LV_LVGL_H_INCLUDE_SIMPLE\n'
             '            #define LV_LVGL_H_INCLUDE_SIMPLE\n        #endif\n    #endif\n#endif\n'
             '#ifdef LV_LVGL_H_INCLUDE_SIMPLE\n#include "lvgl.h"\n#else\n#include "lvgl/lvgl.h"\n#endif\n\n')
    s.append("#ifndef %s\n#define %s 1\n#endif\n\n#if %s\n\n" % (up, up, up))
    s.append("static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {\n")
    s.append("\n".join(lines))
    s.append("};\n\nstatic const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n")
    s.append("    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */")
    for (bi, adv, bw, bh, ox, oy) in dsc:
        s.append(",\n    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d}"
                 % (bi, adv, bw, bh, ox, oy))
    s.append("\n};\n\nstatic const lv_font_fmt_txt_cmap_t cmaps[] =\n{\n    {\n")
    s.append("        .range_start = %d, .range_length = %d, .glyph_id_start = 1,\n" % (CP_BASE, len(icons)))
    s.append("        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, "
             ".type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY\n    }\n};\n\n")
    s.append("static const lv_font_fmt_txt_dsc_t font_dsc = {\n"
             "    .glyph_bitmap = glyph_bitmap,\n    .glyph_dsc = glyph_dsc,\n    .cmaps = cmaps,\n"
             "    .kern_dsc = NULL,\n    .kern_scale = 0,\n    .cmap_num = 1,\n    .bpp = 8,\n"
             "    .kern_classes = 0,\n    .bitmap_format = 0,\n};\n\n")
    s.append("const lv_font_t %s = {\n"
             "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n"
             "    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n"
             "    .line_height = %d,\n    .base_line = %d,\n"
             "    .subpx = LV_FONT_SUBPX_NONE,\n"
             "    .underline_position = 0,\n    .underline_thickness = 0,\n"
             "    .dsc = &font_dsc,\n    .fallback = NULL,\n    .user_data = NULL,\n};\n\n"
             "#endif /*#if %s*/\n" % (name, px + bl, bl, up))
    return "".join(s), len(bitmap)


def utf8_escape(cp):
    return "".join("\\x%02X" % b for b in chr(cp).encode("utf-8"))


def emit_header(icons):
    h = ["/**",
         " * Aura icon glyphs - GENERATED by tools/gen_aura_icons.py. Do not edit by hand.",
         " *",
         " * Use with the font_aura_* faces (ui_fonts.h). Each face falls back to the text",
         " * font of the same design size, so a glyph and a word can share one label:",
         " *     AU_IC_REFRESH \" Scan\"",
         " */",
         "#ifndef AURA_ICONS_H",
         "#define AURA_ICONS_H",
         ""]
    for i, (iid, _) in enumerate(icons):
        macro = "AU_IC_" + iid.upper().replace("-", "_")
        h.append('#define %-20s "%s"   // U+%04X  %s' % (macro, utf8_escape(CP_BASE + i), CP_BASE + i, iid))
    h.append("")
    h.append("#define AU_IC_COUNT %d" % len(icons))
    h.append("")
    h.append("#endif // AURA_ICONS_H")
    return "\n".join(h) + "\n"


def main():
    with open(SRC, encoding="utf-8") as f:
        icons = list(json.load(f).items())
    total = 0
    for px in SIZES:
        sheet, cell = render_sheet(icons, px)
        name = "lv_font_aura_%d" % px
        src, n = emit_font(name, px, icons, sheet, cell)
        with open(os.path.join(OUT_FONTS, name + ".c"), "w", encoding="utf-8", newline="\n") as f:
            f.write(src)
        total += n
        print("%s: %d glyphs, %d bytes" % (name, len(icons), n))
    with open(OUT_HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write(emit_header(icons))
    print("total bitmap %d bytes; header %s" % (total, OUT_HEADER))


if __name__ == "__main__":
    main()
