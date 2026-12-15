#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The screenshots as PNG files, and the check that the committed ones are current.

  shotpng.py write RAW PNG       RAW: the screen as 640 x 256 x 3 bytes (8-bit RGB, row by row, shot_raster);
                                 PNG: 640 x 512, each pixel row twice (a pixel of the 80-column
                                 tilemap is half as wide as it is tall)
  shotpng.py check RAWDIR PNGDIR every RAWDIR/<name>.rgb has a PNGDIR/<name>.png that decodes to its pixels, and
                                 every PNG has its raw file; exit 1 with the names that differ

The PNG is deterministic: 8-bit RGB, one IDAT of zlib level 9, filter 0 on every row, no ancillary chunks. The check
compares decoded pixels, not file bytes, as zlib may compress the same pixels to other bytes elsewhere."""
import os
import struct
import sys
import zlib

W, H = 640, 256
RAW_SIZE = W * H * 3
SIG = b"\x89PNG\r\n\x1a\n"


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def rows_of(raw):
    """The filtered scanlines of the PNG: filter byte 0, then the row, each raw row twice."""
    out = bytearray()
    for y in range(H):
        row = b"\0" + raw[y * W * 3:(y + 1) * W * 3]
        out += row + row
    return bytes(out)


def encode(raw):
    if len(raw) != RAW_SIZE:
        raise ValueError(f"{len(raw)} bytes, not {RAW_SIZE} (640 x 256 x 3)")
    ihdr = struct.pack(">IIBBBBB", W, 2 * H, 8, 2, 0, 0, 0)
    return SIG + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(rows_of(raw), 9)) + chunk(b"IEND", b"")


def decode(png):
    """The scanlines of an 8-bit RGB PNG of 640 x 512 with filter 0 on every row (what encode writes), or None."""
    if png[:8] != SIG:
        return None
    i, ihdr, idat = 8, None, b""
    while i + 8 <= len(png):
        (n,) = struct.unpack(">I", png[i:i + 4])
        kind, data = png[i + 4:i + 8], png[i + 8:i + 8 + n]
        if len(data) != n or png[i + 8 + n:i + 12 + n] != struct.pack(">I", zlib.crc32(kind + data)):
            return None
        if kind == b"IHDR":
            ihdr = data
        elif kind == b"IDAT":
            idat += data
        elif kind == b"IEND":
            break
        i += 12 + n
    if ihdr != struct.pack(">IIBBBBB", W, 2 * H, 8, 2, 0, 0, 0):
        return None
    try:
        return zlib.decompress(idat)
    except zlib.error:
        return None


def write(raw_path, png_path):
    with open(raw_path, "rb") as f:
        raw = f.read()
    try:
        png = encode(raw)
    except ValueError as e:
        print(f"shotpng: {raw_path}: {e}", file=sys.stderr)
        return 1
    with open(png_path, "wb") as f:
        f.write(png)
    return 0


def names(d, ext):
    return {f[:-len(ext)] for f in os.listdir(d) if f.endswith(ext)}


def check(raw_dir, png_dir):
    raws, pngs = names(raw_dir, ".rgb"), names(png_dir, ".png")
    bad = []
    for name in sorted(raws | pngs):
        if name not in pngs:
            bad.append(f"{name}: no {name}.png")
            continue
        if name not in raws:
            bad.append(f"{name}: no {name}.rgb (no such shot)")
            continue
        with open(os.path.join(raw_dir, name + ".rgb"), "rb") as f:
            raw = f.read()
        with open(os.path.join(png_dir, name + ".png"), "rb") as f:
            got = decode(f.read())
        if len(raw) != RAW_SIZE or got != rows_of(raw):
            bad.append(f"{name}: the pixels differ")
    for line in bad:
        print(f"shotpng: {line}")
    if bad:
        print("shotpng: run make screenshots and commit the images")
    return 1 if bad else 0


def main(argv):
    if len(argv) == 3 and argv[0] == "write":
        return write(argv[1], argv[2])
    if len(argv) == 3 and argv[0] == "check":
        return check(argv[1], argv[2])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
