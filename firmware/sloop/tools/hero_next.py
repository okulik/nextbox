#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the header picture of the Next from the hero image (docs/images/nextbox-hero.jpg).

    hero_next.py IN OUT

Run by hand when the hero image changes; make never runs it (it needs Pillow). OUT is docs/images/
nextbox-hero-256x192.png, which tools/gen_pic.py turns into the Layer 2 banks of the app. IN is scaled to 256 pixels
wide (LANCZOS) and pasted, centred, on a 256 x 192 frame filled with the vertical gradient of the image itself (from
rgb(12,13,15) at the top to rgb(29,30,32) at the bottom). Each channel is cut to 3 bits (the 9-bit colours of the
Next), the picture is quantised to 256 colours with Floyd-Steinberg dithering, and each palette entry is snapped to
the exact 8-bit expansion of its RGB333 colour; an entry that comes out as 0xE3 (RRRGGGBB, the transparent colour of
the Next) moves to the nearest other RGB333 colour. OUT is an 8-bit indexed PNG.
"""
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


def convert(src):
    """The 256 x 192 indexed picture of the image src."""
    hero = src.convert("RGB")
    pic = hero.resize((W, round(hero.height * W / hero.width)), Image.LANCZOS)
    frame = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(frame)
    for y in range(H):
        c = 12 + round(17 * y / (H - 1))
        d.line([(0, y), (W - 1, y)], fill=(c, c + 1, c + 3))
    frame.paste(pic, (0, (H - pic.height) // 2))
    cut = frame.point(lambda v: (v >> 5) * 255 // 7)
    q = cut.quantize(256, dither=Image.Dither.FLOYDSTEINBERG)
    flat = (q.getpalette() + [0] * 768)[:768]
    pal = []
    for i in range(256):
        c3 = tuple(v >> 5 for v in flat[i * 3:i * 3 + 3])
        if rrrgggbb(c3) == TRANSPARENT:
            c3 = nearest(c3, TRANSPARENT)
        pal += [expand(v) for v in c3]
    q.putpalette(pal)
    return q


def main(argv):
    if len(argv) != 3:
        print("usage: hero_next.py IN OUT", file=sys.stderr)
        return 2
    convert(Image.open(argv[1])).save(argv[2], optimize=True)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
