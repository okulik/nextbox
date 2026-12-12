#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Rasterise the Nextbox logo (docs/logo/nextbox.svg) into the pixel file gen_logo.py reads.

    raster_logo.py SVG OUT

OUT is docs/logo/nextbox-96x48.txt: the icon drawn at 96 x 48 pixels (12 x 6 tiles; a pixel of the tilemap is twice
as tall as wide, so the square icon shows square), each pixel sampled 4 x 4 times at the centres of its sub-pixels,
each sample the colour of the last shape that covers it (black where nothing does, as outside the rounded corners),
and the pixel the colour most of its samples have (on a tie the first in the legend). The fills are snapped to the
five colours of the legend. This is the method of the O2 ABOUT mockup (docs/mockups/m5b-about-o2.html, its
rasterLogo), which samples a browser canvas the same way.

Only what nextbox.svg uses: rect and path elements (M, L, H, V, Q and Z, absolute; Q flattened into 8 segments),
filled, inside groups clipped by clipPath elements of such shapes. Python stdlib only.
"""
import re
import sys
import xml.etree.ElementTree as ET

NS = "{http://www.w3.org/2000/svg}"
W, H, SS = 96, 48, 4
Q_STEPS = 8
# The legend of the file: a character and its colour as R G B, 0..7 each (RGB333); the first is the background
LEGEND = [(".", (0, 0, 0)), ("B", (1, 3, 7)), ("G", (1, 6, 3)), ("Y", (7, 5, 1)), ("O", (7, 3, 1))]
TOKEN = re.compile(r"[A-Za-z]|-?(?:\d+\.?\d*|\.\d+)(?:[eE]-?\d+)?")

HEADER = """# SPDX-License-Identifier: GPL-3.0-only
# The Nextbox logo (nextbox.svg, option D of firmware/sloop/docs/mockups/m5b-logo.html) as the Next shows it on
# ABOUT: 96 x 48 pixels, 12 x 6 tiles of 8 x 8, one character a pixel. A pixel is twice as tall as wide on the
# tilemap, so the 64 x 64 icon shows square.
# Made by firmware/sloop/tools/raster_logo.py from nextbox.svg (do not edit: run it again): the icon drawn at
# 96 x 48, each pixel sampled 4 x 4 times at the centres of its sub-pixels, each sample the colour of the shape on
# top there (black outside the rounded corners), and the pixel the colour of most of its samples (on a tie the first
# in the legend), the fills snapped to the legend. The method of the O2 ABOUT mockup (m5b-about-o2.html, design B).
# The legend, at most 8 colours: a character, then its colour as R G B, 0..7 each (RGB333, the 9-bit palette of the
# Next). The first is the background. tools/gen_logo.py makes the tiles of the app from this file: each different
# tile once, and the 12 x 6 map of them.
"""


def path_polys(d):
    """The subpaths of an SVG path (absolute M, L, H, V, Q, Z) as polygons: lists of (x, y), Q flattened."""
    toks = TOKEN.findall(d)
    polys, cur, i, cmd = [], [], 0, None
    x = y = 0.0

    def num():
        nonlocal i
        v = float(toks[i])
        i += 1
        return int(v) if v == int(v) else v

    while i < len(toks):
        if toks[i].isalpha():
            cmd = toks[i]
            i += 1
        if cmd == "M":
            if cur:
                polys.append(cur)
            x, y = num(), num()
            cur = [(x, y)]
            cmd = "L"                                     # more pairs after M are lines
        elif cmd == "L":
            x, y = num(), num()
            cur.append((x, y))
        elif cmd == "H":
            x = num()
            cur.append((x, y))
        elif cmd == "V":
            y = num()
            cur.append((x, y))
        elif cmd == "Q":
            cx, cy, ex, ey = num(), num(), num(), num()
            for k in range(1, Q_STEPS + 1):
                t = k / Q_STEPS
                u = 1 - t
                p = (u * u * x + 2 * u * t * cx + t * t * ex, u * u * y + 2 * u * t * cy + t * t * ey)
                cur.append((ex, ey) if k == Q_STEPS else p)
            x, y = ex, ey
        elif cmd == "Z":
            if cur:
                polys.append(cur)
            cur, cmd = [], None
        else:
            raise ValueError(f"path command {cmd} not supported")
    if cur:
        polys.append(cur)
    return polys


def inside(poly, x, y):
    """1 when (x, y) is inside the polygon (even-odd rule)."""
    hit = False
    j = len(poly) - 1
    for i in range(len(poly)):
        (xi, yi), (xj, yj) = poly[i], poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            hit = not hit
        j = i
    return hit


def shape_polys(el):
    """The polygons of a rect or path element."""
    if el.tag == NS + "path":
        return path_polys(el.get("d"))
    if el.tag == NS + "rect":
        x, y = float(el.get("x", 0)), float(el.get("y", 0))
        w, h = float(el.get("width")), float(el.get("height"))
        return [[(x, y), (x + w, y), (x + w, y + h), (x, y + h)]]
    return []


def snap(fill):
    """The legend index nearest to a #rrggbb fill."""
    v = [int(fill[k:k + 2], 16) for k in (1, 3, 5)]
    return min(range(len(LEGEND)), key=lambda n: sum((v[c] - LEGEND[n][1][c] * 255 / 7) ** 2 for c in range(3)))


def load(path):
    """The shapes of the SVG in drawing order: (polygons, legend index, clips: a list of polygon lists), and its
    view box (x, y, w, h)."""
    root = ET.parse(path).getroot()
    clips = {c.get("id"): [p for el in c for p in shape_polys(el)] for c in root.iter(NS + "clipPath")}
    shapes = []

    def walk(el, chain):
        ref = el.get("clip-path")
        if ref:
            chain = chain + [clips[re.fullmatch(r"url\(#(.+)\)", ref).group(1)]]
        if el.tag == NS + "clipPath":
            return
        polys = shape_polys(el)
        if polys and el.get("fill", "#000000") != "none":
            shapes.append((polys, snap(el.get("fill", "#000000")), chain))
        for c in el:
            walk(c, chain)

    walk(root, [])
    box = tuple(float(v) for v in root.get("viewBox").split())
    return shapes, box


def sample(shapes, x, y):
    """The legend index at (x, y) of the view box: the last shape that covers it, 0 where none does."""
    col = 0
    for polys, k, chain in shapes:
        if all(any(inside(p, x, y) for p in clip) for clip in chain) and any(inside(p, x, y) for p in polys):
            col = k
    return col


def rasterise(loaded, w=W, h=H, ss=SS):
    """h rows of w legend indexes: each pixel the colour of most of its ss x ss samples, the first on a tie."""
    shapes, (bx, by, bw, bh) = loaded
    sx, sy = bw / (w * ss), bh / (h * ss)
    rows = []
    for r in range(h):
        row = []
        for q in range(w):
            cnt = [0] * len(LEGEND)
            for a in range(ss):
                for b in range(ss):
                    cnt[sample(shapes, bx + (q * ss + b + 0.5) * sx, by + (r * ss + a + 0.5) * sy)] += 1
            row.append(cnt.index(max(cnt)))
        rows.append(row)
    return rows


def render(svg):
    """The text of the pixel file for the SVG."""
    rows = rasterise(load(svg))
    legend = "".join(f"{ch} {r} {g} {b}\n" for ch, (r, g, b) in LEGEND)
    return HEADER + legend + "".join("".join(LEGEND[k][0] for k in row) + "\n" for row in rows)


def main(argv):
    if len(argv) != 3:
        print("usage: raster_logo.py SVG OUT", file=sys.stderr)
        return 2
    try:
        text = render(argv[1])
    except (OSError, ValueError, ET.ParseError) as e:
        print(f"raster_logo: {argv[1]}: {e}", file=sys.stderr)
        return 1
    with open(argv[2], "w") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
