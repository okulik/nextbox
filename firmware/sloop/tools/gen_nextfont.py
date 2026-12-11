#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate sloop_font8.h (the 8 x 8 font of the Next app) from SLOOP's Terminus Bold 8 x 16 BDF.

usage: gen_nextfont.py SRC OUT [--source terminus|unscii|font8x8|4x6] [--method or|even|odd|or-fixed] [--name C_NAME]

Each 8 x 16 glyph becomes 8 rows of 8 pixels (1 bit per pixel, MSB left) by one of three methods:
  or    each output row is the OR of a row pair (0|1, 2|3, ...): keeps every pixel, strokes may merge;
  even  rows 0, 2, 4, ... ;
  odd   rows 1, 3, 5, ... .
The table holds ASCII 32..127 (sl_font8[ch - 32]); a code the BDF lacks is blank, but 127 (DEL, which Terminus
lacks) is U+25A0, the solid square, when the BDF has it: the fill of the DELETE ring (next/hold.h). With the or
method S and B are drawn by hand (OR_HAND: OR read S as 6 and B as 8). --name renames
the table (and its include guard and method macro), so the tilemap spike can include several tables at once.
The output has no apostrophes (z88dk).

The font comparison (plan 3 task 13F) adds three candidates, each written as the same [96][8] table:
  --method or-fixed   the or method with the glyphs that read badly in OR drawn by hand (OR_FIXED);
  --source unscii     unscii-8 by viznut (fonts/unscii-8-ascii.hex, public domain), U+25A0 at 127;
  --source font8x8    font8x8_basic by Daniel Hepper (fonts/font8x8_basic.h.txt, public domain), mirrored to MSB
                      left; it has no square, so 127 is the square of the OR font.
The two native fonts are read as data only (fonts/README.md). The default (Terminus, or) is unchanged.
Since task 13G the app font is unscii-8: module.mk (FONT_METHOD unscii) passes --source unscii for sloop_font8.h.

  --source 4x6        the X11 misc-fixed 4 x 6 font (fonts/4x6.bdf, public domain): sloop_font46.h, the medium text
                      of the card screen of plan 5b (next/pages.c), sl_font46[ch - 32] for ASCII 32..127, 6 rows of
                      4 pixels, MSB left (the low nibble zero); 127 is its U+25A0. Read as data only.
"""
import argparse
import re
import sys

METHODS = ("or", "even", "odd", "or-fixed")
SOURCES = ("terminus", "unscii", "font8x8", "4x6")
FIRST, COUNT = 32, 96
ROWS = 16
SQUARE = 0x25A0       # U+25A0 BLACK SQUARE, shown as code 127
# The or method merged the strokes of S into a 6 and of B into an 8 (the owner, on the KS3): drawn by hand for it,
# rows 1-5 (rows 0, 6 and 7 blank), MSB left
OR_HAND = {
    ord("S"): [0, 0x7E, 0xC0, 0x7C, 0x06, 0xFC, 0, 0],    # .######. ##...... .#####.. .....##. ######..
    ord("B"): [0, 0xFC, 0xC6, 0xFC, 0xC6, 0xFC, 0, 0],    # ######.. ##...##. ######.. ##...##. ######..
}
SQUARE_OR = [0, 0, 0x7C, 0x7C, 0x7C, 0x7C, 0, 0]          # the OR form of U+25A0: 5 x 4 pixels, rows 2..5


def _art(*rows):
    """A glyph from 5 (or 6) rows of 7 pixels, # ink, . paper, put at rows 1..5 (6) of 8, column 7 blank."""
    out = [0] + [int(r.replace("#", "1").replace(".", "0") + "0", 2) for r in rows]
    return out + [0] * (8 - len(out))


# The or-fixed candidate (task 13F): the glyphs whose OR form loses its identity, drawn by hand in the OR style
# (rows 1-5, rows 0, 6 and 7 blank but the tail of Q and of the semicolon, 7 columns, MSB left). On the 80 x 32
# tilemap a pixel is about twice as tall as wide, so 5 rows read as a tall glyph. OR closed every round glyph into
# a box (0, 8, 9, 6, 2, A, C, G, O, Q, P, R, U), made 3 a B and 5 an S: the round ones get cut corners, 0 a slash,
# 8 a waist, C and G an open side, 3 an open left, 5 a square top corner; the colon dots and the angle brackets
# become symmetric, and the star (a blob in OR) gets its six arms. S and B stay as OR_HAND draws them.
OR_FIXED = {
    ord("0"): _art(".#####.", "##..###", "##.#.##", "###..##", ".#####."),
    ord("2"): _art(".#####.", "##...##", "...###.", ".###...", "#######"),
    ord("3"): _art("######.", ".....##", "..####.", ".....##", "######."),
    ord("5"): _art("#######", "##.....", "######.", ".....##", "######."),
    ord("6"): _art("..####.", ".##....", "######.", "##...##", ".#####."),
    ord("8"): _art(".#####.", "##...##", ".#####.", "##...##", ".#####."),
    ord("9"): _art(".#####.", "##...##", ".######", "....##.", ".####.."),
    ord("A"): _art(".#####.", "##...##", "#######", "##...##", "##...##"),
    ord("C"): _art(".######", "##.....", "##.....", "##.....", ".######"),
    ord("G"): _art(".######", "##.....", "##..###", "##...##", ".#####."),
    ord("O"): _art(".#####.", "##...##", "##...##", "##...##", ".#####."),
    ord("P"): _art("######.", "##...##", "######.", "##.....", "##....."),
    ord("Q"): _art(".#####.", "##...##", "##...##", "##...##", ".#####.", "....##."),
    ord("R"): _art("######.", "##...##", "######.", "##..##.", "##...##"),
    ord("U"): _art("##...##", "##...##", "##...##", "##...##", ".#####."),
    ord(":"): _art(".......", "...##..", ".......", ".......", "...##.."),
    ord(";"): _art(".......", "...##..", ".......", ".......", "...##..", "..##..."),
    ord("<"): _art("....##.", "..##...", "##.....", "..##...", "....##."),
    ord(">"): _art(".##....", "...##..", ".....##", "...##..", ".##...."),
    ord("*"): _art(".......", ".#.#.#.", "..###..", ".#.#.#.", "......."),
}


class FontError(Exception):
    pass


def parse_bdf(text, width=8, height=ROWS):
    """Return {code: [height row bytes]} for every width x height glyph with an ENCODING in 0..255, and U+25A0. A
    glyph of another size is an error. The rows are the BDF bytes, MSB left (a glyph of at most 8 pixels)."""
    glyphs = {}
    code, bitmap = None, None
    for line in text.splitlines():
        word = line.split()
        if not word:
            continue
        if word[0] == "STARTCHAR":
            code, bitmap = None, None
        elif word[0] == "ENCODING":
            code = int(word[1])
        elif word[0] == "BBX":
            if word[1:3] != [str(width), str(height)]:
                raise FontError(f"glyph {code}: BBX {' '.join(word[1:])}, expected {width} {height}")
        elif word[0] == "BITMAP":
            bitmap = []
        elif word[0] == "ENDCHAR":
            if bitmap is None or len(bitmap) != height:
                raise FontError(f"glyph {code}: {0 if bitmap is None else len(bitmap)} rows, expected {height}")
            if code is not None and (0 <= code < 256 or code == SQUARE):
                glyphs[code] = bitmap
            code, bitmap = None, None
        elif bitmap is not None:
            bitmap.append(int(word[0], 16) & 0xFF)
    return glyphs


def parse_unscii(text):
    """unscii .hex: `CODE:HEX` lines, the code in hex. Return {code: [8 row bytes]} for the 8 x 8 glyphs (16 hex
    digits); wider glyphs (32 digits) are skipped. Data only: a line that is not hex is an error."""
    glyphs = {}
    for n, line in enumerate(text.splitlines(), 1):
        if not line.strip():
            continue
        m = re.fullmatch(r"([0-9A-Fa-f]{4,6}):([0-9A-Fa-f]+)", line.strip())
        if not m or len(m.group(2)) not in (16, 32):
            raise FontError(f"unscii line {n}: not CODE:16 or 32 hex digits")
        if len(m.group(2)) == 16:
            glyphs[int(m.group(1), 16)] = list(bytes.fromhex(m.group(2)))
    return glyphs


def _mirror(b):
    return int(f"{b:08b}"[::-1], 2)


def parse_font8x8(text):
    """font8x8_basic.h: the 128 entries of 8 bytes of its C table, LSB the leftmost pixel. Return {code: [8 row
    bytes]} for codes 0..127, mirrored to MSB left. Data only: the text is searched, never compiled."""
    body = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    body = re.sub(r"//[^\n]*", "", body)
    start = body.find("= {")
    if start < 0:
        raise FontError("font8x8: no table")
    entries = re.findall(r"\{([^{}]*)\}", body[start + 3:])
    if len(entries) != 128:
        raise FontError(f"font8x8: {len(entries)} entries, expected 128")
    glyphs = {}
    for code, e in enumerate(entries):
        vals = [v.strip() for v in e.split(",") if v.strip()]
        if len(vals) != 8 or not all(re.fullmatch(r"0[xX][0-9A-Fa-f]{1,2}", v) for v in vals):
            raise FontError(f"font8x8: entry {code} is not 8 hex bytes")
        glyphs[code] = [_mirror(int(v, 16)) for v in vals]
    return glyphs


def reduce(rows, method):
    """8 rows from 16 by `method` (or-fixed reduces as or)."""
    if method in ("or", "or-fixed"):
        return [rows[2 * i] | rows[2 * i + 1] for i in range(8)]
    if method == "even":
        return rows[0::2]
    if method == "odd":
        return rows[1::2]
    raise FontError(f"unknown method {method}")


def table(glyphs, method):
    """The 96 glyphs of ASCII 32..127, each 8 row bytes; 127 is U+25A0 when the font lacks it."""
    glyphs = dict(glyphs)
    if 127 not in glyphs and SQUARE in glyphs:
        glyphs[127] = glyphs[SQUARE]
    tab = [reduce(glyphs[c], method) if c in glyphs else [0] * 8 for c in range(FIRST, FIRST + COUNT)]
    if method in ("or", "or-fixed"):
        for c, rows in OR_HAND.items():
            tab[c - FIRST] = list(rows)
    if method == "or-fixed":
        for c, rows in OR_FIXED.items():
            tab[c - FIRST] = list(rows)
    return tab


def native_table(glyphs):
    """The 96 glyphs of ASCII 32..127 from a native 8 x 8 font; 127 is its U+25A0, else the OR square (a font
    glyph of its own at 0x7F, such as a DEL picture, is not the fill of the DELETE ring)."""
    tab = [list(glyphs.get(c, [0] * 8)) for c in range(FIRST, FIRST + COUNT)]
    tab[127 - FIRST] = list(glyphs.get(SQUARE, SQUARE_OR))
    return tab


def table46(glyphs):
    """The 96 glyphs of ASCII 32..127 from the 4 x 6 font, each 6 row bytes (4 pixels, MSB left); 127 is its
    U+25A0; a code it lacks is blank."""
    glyphs = dict(glyphs)
    if 127 not in glyphs and SQUARE in glyphs:
        glyphs[127] = glyphs[SQUARE]
    return [[b & 0xF0 for b in glyphs.get(c, [0] * 6)] for c in range(FIRST, FIRST + COUNT)]


def render46(tab, source):
    """The C header of the 4 x 6 table (sl_font46)."""
    out = ["/* SPDX-License-Identifier: GPL-3.0-only */",
           f"/* Generated by gen_nextfont.py from {source} ({FONT_ABOUT['4x6']}).",
           " * Do not edit. sl_font46[ch - 32]: ASCII 32..127, 6 rows of 4 pixels, MSB left. */",
           "#ifndef SL_FONT46_H", "#define SL_FONT46_H", "#include <stdint.h>", "",
           "static const uint8_t sl_font46[96][6] = {"]
    for i, g in enumerate(tab):
        ch = chr(FIRST + i)
        label = ch if ch.isalnum() else "code %d" % (FIRST + i)
        out.append("    {" + ", ".join("0x%02X" % b for b in g) + "},   /* " + label + " */")
    out += ["};", "", "#endif", ""]
    text = "\n".join(out)
    if "'" in text:
        raise FontError("apostrophe in the output (z88dk)")
    return text


FONT_ABOUT = {
    "terminus": "Terminus Bold 8 x 16, SIL OFL 1.1",
    "unscii": "unscii-8 by viznut, public domain",
    "font8x8": "font8x8_basic by Daniel Hepper, public domain",
    "4x6": "X11 misc-fixed 4 x 6, public domain",
}


def render(tab, method, source, name="sl_font8", font="terminus"):
    """The C header. For a native font `method` is the font name (unscii, font8x8), in the method macro too."""
    up = name.upper()
    how = f"method {method}" if font == "terminus" else "8 x 8 as drawn"
    out = ["/* SPDX-License-Identifier: GPL-3.0-only */",
           f"/* Generated by gen_nextfont.py from {source} ({FONT_ABOUT[font]}), {how}.",
           f" * Do not edit. {name}[ch - 32]: ASCII 32..127, 8 rows, 1 bit per pixel, MSB left. */",
           f"#ifndef {up}_H", f"#define {up}_H", "#include <stdint.h>", "",
           f"#define {up}_METHOD \"{method}\"", "",
           f"static const uint8_t {name}[96][8] = {{"]
    for i, g in enumerate(tab):
        ch = chr(FIRST + i)
        label = ch if ch.isalnum() else "code %d" % (FIRST + i)
        out.append("    {" + ", ".join("0x%02X" % b for b in g) + "},   /* " + label + " */")
    out += ["};", "", "#endif", ""]
    text = "\n".join(out)
    if "'" in text:
        raise FontError("apostrophe in the output (z88dk)")
    return text


def main(argv=None):
    ap = argparse.ArgumentParser(description="8 x 8 font for the Next app from an 8 x 16 BDF or an 8 x 8 font, or "
                                 "its 4 x 6 font from a 4 x 6 BDF")
    ap.add_argument("src", help="the BDF (terminus, 4x6), the .hex (unscii) or the C table (font8x8)")
    ap.add_argument("out")
    ap.add_argument("--source", choices=SOURCES, default="terminus")
    ap.add_argument("--method", choices=METHODS, help="terminus only (default or)")
    ap.add_argument("--name", default="sl_font8", help="the C name of the table (default sl_font8)")
    args = ap.parse_args(argv)
    if not re.fullmatch(r"[a-z_][a-z0-9_]*", args.name):
        ap.error(f"--name {args.name}: not a lower-case C identifier")
    if args.source != "terminus" and args.method is not None:
        ap.error(f"--method is for the terminus source, not {args.source}")
    try:
        with open(args.src) as f:
            text = f.read()
        if args.source == "4x6":
            out = render46(table46(parse_bdf(text, width=4, height=6)), args.src.split("/")[-1])
        elif args.source == "terminus":
            method = args.method or "or"
            tab = table(parse_bdf(text), method)
        else:
            method = args.source
            tab = native_table(parse_unscii(text) if args.source == "unscii" else parse_font8x8(text))
        if args.source != "4x6":
            out = render(tab, method, args.src.split("/")[-1], args.name, args.source)
    except (OSError, ValueError, FontError) as e:
        print(f"gen_nextfont: {e}", file=sys.stderr)
        return 1
    with open(args.out, "w") as f:
        f.write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
