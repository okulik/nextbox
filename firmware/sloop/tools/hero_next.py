#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the picture of the Next: the install screen and the splash show it (Layer 2, 256 x 192, 256 colours).

    hero_next.py PHOTO LOGO SHOT FONT OUT

Run by hand when a part changes; make never runs it (it needs Pillow). OUT is docs/images/nextbox-hero-256x192.png,
which tools/gen_pic.py turns into the Layer 2 banks of the app. The picture is laid out for the Next's own pixels, so
its text is drawn in the app font, not scaled down from the header image:
  - the vertical gradient of the header image (rgb(12,13,15) at the top to rgb(29,30,32) at the bottom);
  - PHOTO (docs/images/nextbox-hero-photo.jpg: the header image without its text and screen) from 300/1040 of its
    height down, scaled to 256 x 118 (LANCZOS) at y 49, so it ends at line 166 and the install messages (lines 168
    to 191) cover only the gradient;
  - SHOT (docs/manual/images/tracks.png, TRACKS as the app draws it) scaled to 80 x 64 at (168, 6), in a bezel;
  - LOGO (docs/logo/nextbox-96x48.txt, the logo of ABOUT: its pixels are half as wide as tall, so two columns make
    one square pixel) at 26 x 26 at (6, 6);
  - in FONT (the app font, unscii-8 as hex lines): NEXTBOX at 2 x at (38, 9) in white, "a groovebox for the" at
    (6, 38) in grey, "ZX Spectrum Next" at (6, 48) in orange.
Each channel of the picture is cut to 3 bits (the 9-bit colours of the Next), it is quantised to 253 colours with
Floyd-Steinberg dithering, each entry snapped to the exact 8-bit expansion of its RGB333 colour (an entry that comes
out as 0xE3, RRRGGGBB, the transparent colour of the Next, moves to the nearest other colour); the last three entries
are the three text colours, so the text is drawn after the dithering, pixel for pixel. OUT is an 8-bit indexed PNG.
"""
import os
import sys

from PIL import Image, ImageDraw

W, H = 256, 192
TRANSPARENT = 0xE3


def expand(v):
    """A 3-bit channel as 8 bits, the way the Next fills its low bits."""
    return v << 5 | v << 2 | v >> 1


def rrrgggbb(c):
    return c[0] << 5 | c[1] << 2 | c[2] >> 1


def nearest(c, bad):
    """The RGB333 colour closest to c, other than the one whose RRRGGGBB is bad."""
    best = None
    for r in range(8):
        for g in range(8):
            for b in range(8):
                if rrrgggbb((r, g, b)) == bad:
                    continue
                d = (r - c[0]) ** 2 + (g - c[1]) ** 2 + (b - c[2]) ** 2
                if best is None or d < best[0]:
                    best = (d, (r, g, b))
    return best[1]


PHOTO_TOP = 300 / 1040
PHOTO_AT, PHOTO_SIZE = (0, 49), (W, 118)
SHOT_AT, SHOT_SIZE = (168, 6), (80, 64)
LOGO_AT, LOGO_SIZE = (6, 6), 26
TEXT = [  # the colour, then each line: (x, y, scale, text)
    ((7, 7, 7), [(38, 9, 2, "NEXTBOX")]),
    ((6, 6, 6), [(6, 38, 1, "a groovebox for the")]),
    ((7, 4, 2), [(6, 48, 1, "ZX Spectrum Next")]),
]


def read_font(path):
    """The 8 x 8 glyphs of a hex font file: {code: 8 row bytes, the left pixel in bit 7}."""
    font = {}
    with open(path) as f:
        for line in f:
            if ":" in line:
                k, v = line.strip().split(":")
                font[int(k, 16)] = bytes.fromhex(v)
    return font


def read_logo(path):
    """The logo of a gen_logo.py file as a square RGB image (two columns a pixel)."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from gen_logo import parse
    with open(path) as f:
        legend, rows = parse(f.read())
    img = Image.new("RGB", (len(rows[0]) // 2, len(rows)))
    px = img.load()
    for y, row in enumerate(rows):
        for x in range(0, len(row) - 1, 2):
            a, b = legend[row[x]], legend[row[x + 1]]
            px[x // 2, y] = tuple((expand(a >> s & 7) + expand(b >> s & 7)) // 2 for s in (6, 3, 0))
    return img


def gradient():
    frame = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(frame)
    for y in range(H):
        c = 12 + round(17 * y / (H - 1))
        d.line([(0, y), (W - 1, y)], fill=(c, c + 1, c + 3))
    return frame


def compose(photo, logo, shot):
    """The picture before its colours are cut and its text is drawn."""
    frame = gradient()
    photo = photo.convert("RGB")
    top = round(photo.height * PHOTO_TOP)
    frame.paste(photo.crop((0, top, photo.width, photo.height)).resize(PHOTO_SIZE, Image.LANCZOS), PHOTO_AT)
    d = ImageDraw.Draw(frame)
    (sx, sy), (sw, sh) = SHOT_AT, SHOT_SIZE
    d.rounded_rectangle([sx - 3, sy - 3, sx + sw + 2, sy + sh + 2], 3, fill=(32, 34, 32), outline=(70, 74, 70))
    frame.paste(shot.convert("RGB").resize(SHOT_SIZE, Image.LANCZOS), SHOT_AT)
    frame.paste(logo.resize((LOGO_SIZE, LOGO_SIZE), Image.LANCZOS), LOGO_AT)
    return frame


def convert(photo, logo, shot, font):
    """The 256 x 192 indexed picture."""
    n = 256 - len(TEXT)
    cut = compose(photo, logo, shot).point(lambda v: (v >> 5) * 255 // 7)
    q = cut.quantize(n, dither=Image.Dither.FLOYDSTEINBERG)
    flat = (q.getpalette() + [0] * 768)[:3 * n]
    pal = []
    for i in range(n):
        c3 = tuple(v >> 5 for v in flat[i * 3:i * 3 + 3])
        if rrrgggbb(c3) == TRANSPARENT:
            c3 = nearest(c3, TRANSPARENT)
        pal += [expand(v) for v in c3]
    for colour, _ in TEXT:
        pal += [expand(v) for v in colour]
    q.putpalette(pal)
    px = q.load()
    for k, (_, lines) in enumerate(TEXT):
        for x0, y0, scale, text in lines:
            for i, ch in enumerate(text):
                glyph = font.get(ord(ch), font[32])
                for r in range(8):
                    for c in range(8):
                        if glyph[r] >> (7 - c) & 1:
                            for a in range(scale):
                                for b in range(scale):
                                    px[x0 + (i * 8 + c) * scale + b, y0 + r * scale + a] = n + k
    return q


def main(argv):
    if len(argv) != 6:
        print("usage: hero_next.py PHOTO LOGO SHOT FONT OUT", file=sys.stderr)
        return 2
    photo, logo, shot, font, out = argv[1:]
    convert(Image.open(photo), read_logo(logo), Image.open(shot), read_font(font)).save(out, optimize=True)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
