#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the picture of the Next: the install screen and the splash show it (Layer 2, 256 x 192, 256 colours).

    hero_next.py PHOTO LOGO SHOT FONT OUT

Run by hand when a part changes; make never runs it (it needs Pillow). OUT is docs/images/nextbox-hero-256x192.png,
which tools/gen_pic.py turns into the Layer 2 banks of the app. The picture is laid out for the Next's own pixels, its
text drawn at them, not scaled down from the header image:
  - the vertical gradient of the header image (rgb(12,13,15) at the top to rgb(29,30,32) at the bottom);
  - PHOTO (docs/images/nextbox-hero-photo.jpg: the header image without its text and screen) from 300/1040 of its
    height down, scaled to 256 x 118 (LANCZOS) at y 49, so it ends at line 166 and the install messages (lines 168
    to 191) cover only the gradient;
  - SHOT (docs/manual/images/tracks.png, TRACKS as the app draws it) scaled to 80 x 64 at (168, 6), in a bezel;
  - LOGO (docs/logo/nextbox-96x48.txt, the logo of ABOUT: its pixels are half as wide as tall, so two columns make
    one square pixel) at 26 x 26 at (6, 6);
  - in FONT (site/static/fonts/InterVariable.woff2, the site's font): NEXTBOX in white from x 38, its baseline at
    y 26; under the logo, from its left edge (x 6), "a groovebox for the" in grey and "ZX Spectrum Next" in orange,
    smaller and bolder. The text is drawn 4 times larger and scaled down, so its letters keep the font's spacing.
Each channel of the picture is cut to 3 bits (the 9-bit colours of the Next), and it is quantised with Floyd-Steinberg
dithering, each entry snapped to the exact 8-bit expansion of its RGB333 colour (an entry that comes out as 0xE3,
RRRGGGBB, the transparent colour of the Next, moves to the nearest other colour). The text is drawn after the
dithering, pixel for pixel: a pixel its letters cover is its colour blended with the picture under it and snapped to
RGB333, so the letters keep smooth edges without dither. Those colours are the last entries of the palette, the three
text colours last of all. OUT is an 8-bit indexed PNG.
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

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
TEXT = [  # the colour (RGB333), then each line: (x of its first letter's left edge, y of its baseline, size in
    # pixels, weight, text)
    ((7, 7, 7), [(38, 26, 22, 600, "NEXTBOX")]),
    ((6, 6, 6), [(6, 44, 12, 700, "a groovebox for the")]),
    ((7, 4, 2), [(6, 57, 12, 700, "ZX Spectrum Next")]),
]
SS = 4  # the text is drawn this many times larger and scaled down, so its letters are spaced as the font has them
TEXT_MIN = 40  # coverage (of 255) below which a pixel at the edge of a letter keeps the picture under it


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


def text_masks(font_path):
    """Each text colour and the coverage of its letters (an L image of W x H), drawn at the Next's own pixels."""
    masks = []
    for colour, lines in TEXT:
        mask = Image.new("L", (W * SS, H * SS))
        d = ImageDraw.Draw(mask)
        for x, y, size, weight, text in lines:
            font = ImageFont.truetype(font_path, size * SS)
            font.set_variation_by_axes([weight])
            left = font.getbbox(text, anchor="ls")[0]  # the first letter's side bearing: its ink starts at x
            d.text((x * SS - left, y * SS), text, fill=255, font=font, anchor="ls")
        masks.append((colour, mask.resize((W, H), Image.BOX)))
    return masks


def snap(c):
    """An RGB colour (0-255 a channel) as the nearest RGB333 colour, never the transparent one."""
    c3 = tuple(min(7, round(v * 7 / 255)) for v in c)
    return nearest(c3, TRANSPARENT) if rrrgggbb(c3) == TRANSPARENT else c3


def convert(photo, logo, shot, font_path):
    """The 256 x 192 indexed picture."""
    frame = compose(photo, logo, shot)
    bg = frame.load()
    # The text over the picture: each covered pixel blended with the picture under it and snapped to RGB333, without
    # dithering, so the letters keep their edges; those colours are the last entries of the palette, the three text
    # colours last of all
    text = {}
    for colour, mask in text_masks(font_path):
        full = tuple(expand(v) for v in colour)
        m = mask.load()
        for y in range(H):
            for x in range(W):
                a = m[x, y]
                if a >= TEXT_MIN:
                    text[x, y] = snap(tuple((f * a + b * (255 - a)) / 255 for f, b in zip(full, bg[x, y], strict=True)))
    solid = [colour for colour, _ in TEXT]
    edges = sorted(set(text.values()) - set(solid))
    extra = edges + solid
    n = 256 - len(extra)
    cut = frame.point(lambda v: (v >> 5) * 255 // 7)
    q = cut.quantize(n, dither=Image.Dither.FLOYDSTEINBERG)
    flat = (q.getpalette() + [0] * 768)[:3 * n]
    pal = []
    for i in range(n):
        c3 = tuple(v >> 5 for v in flat[i * 3:i * 3 + 3])
        if rrrgggbb(c3) == TRANSPARENT:
            c3 = nearest(c3, TRANSPARENT)
        pal += [expand(v) for v in c3]
    for c3 in extra:
        pal += [expand(v) for v in c3]
    q.putpalette(pal)
    index = {c3: n + i for i, c3 in enumerate(extra)}
    px = q.load()
    for (x, y), c3 in text.items():
        px[x, y] = index[c3]
    return q


def main(argv):
    if len(argv) != 6:
        print("usage: hero_next.py PHOTO LOGO SHOT FONT OUT", file=sys.stderr)
        return 2
    photo, logo, shot, font, out = argv[1:]
    convert(Image.open(photo), read_logo(logo), Image.open(shot), font).save(out, optimize=True)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
