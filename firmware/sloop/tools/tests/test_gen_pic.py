# SPDX-License-Identifier: GPL-3.0-only
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..")
TOOL = os.path.join(TOOLS, "gen_pic.py")
HERO = os.path.join(TOOLS, "hero_next.py")
PICTURE = os.path.join(HERE, "..", "..", "..", "..", "docs", "images", "nextbox-hero-256x192.png")
LOGO = os.path.join(HERE, "..", "..", "..", "..", "docs", "logo", "nextbox-96x48.txt")
FONT = os.path.join(HERE, "..", "..", "..", "..", "site", "static", "fonts", "InterVariable.woff2")
W, H = 256, 192


def expand(v):
    return v << 5 | v << 2 | v >> 1


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def rows_of():
    """A known picture: the index of pixel (x, y)."""
    return [bytes((x * 7 + y * 3) & 0xFF for x in range(W)) for y in range(H)]


def png(rows, palette, w=W, h=H, depth=8, ctype=3, ftype=0):
    """An indexed PNG: palette a list of (r, g, b) 8-bit triples; every row filtered with ftype."""
    raw = bytearray()
    prev = bytes(w)
    for row in rows:
        raw.append(ftype)
        for x, v in enumerate(row):
            a = row[x - 1] if x else 0
            b = prev[x]
            c = prev[x - 1] if x else 0
            if ftype == 0:
                p = 0
            elif ftype == 1:
                p = a
            elif ftype == 2:
                p = b
            elif ftype == 3:
                p = (a + b) >> 1
            else:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                p = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            raw.append((v - p) & 0xFF)
        prev = row
    plte = b"".join(bytes(c) for c in palette)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, 0))
            + chunk(b"PLTE", plte) + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b""))


def good_palette():
    """256 entries, RGB333 expansions, none with RRRGGGBB 0xE3."""
    out = []
    for i in range(256):
        r, g, b = i >> 5, i >> 2 & 7, (i & 3) << 1
        if i == 0xE3:
            b = 0
        out.append((expand(r), expand(g), expand(b)))
    return out


def run(data):
    """gen_pic.py on a PNG made of data: (exit status, the files it wrote, the directory)."""
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "in.png")
        out = os.path.join(d, "out")
        os.mkdir(out)
        with open(src, "wb") as f:
            f.write(data)
        r = subprocess.run([sys.executable, TOOL, src, out], capture_output=True, text=True)
        files = {n: open(os.path.join(out, n), "rb").read() for n in sorted(os.listdir(out))}
        return r.returncode, files


class GenPicTest(unittest.TestCase):
    def test_round_trip(self):
        rows = rows_of()
        pal = good_palette()
        rc, files = run(png(rows, pal))
        self.assertEqual(rc, 0)
        self.assertEqual(sorted(files), ["nextbox_pic.h", "nextbox_pic0.bin", "nextbox_pic1.bin", "nextbox_pic2.bin"])
        for k in range(3):
            self.assertEqual(files[f"nextbox_pic{k}.bin"], b"".join(rows[k * 64:(k + 1) * 64]))
            self.assertEqual(len(files[f"nextbox_pic{k}.bin"]), 16384)
        text = files["nextbox_pic.h"].decode()
        self.assertIn("#define NB_PIC_NCOL 256", text)
        body = text.split("NB_PIC_RGB[NB_PIC_NCOL] = {")[1].split("}")[0]
        vals = [int(v, 16) for v in body.replace("\n", " ").split(",") if v.strip()]
        self.assertEqual(len(vals), 256)
        for i, (r, g, b) in enumerate(pal):
            self.assertEqual(vals[i], (r >> 5) << 6 | (g >> 5) << 3 | (b >> 5))

    def test_filters(self):
        rows = rows_of()
        pal = good_palette()
        rc, plain = run(png(rows, pal))
        self.assertEqual(rc, 0)
        for ft in (1, 2, 3, 4):
            rc, files = run(png(rows, pal, ftype=ft))
            self.assertEqual(rc, 0, ft)
            for n in ("nextbox_pic0.bin", "nextbox_pic1.bin", "nextbox_pic2.bin"):
                self.assertEqual(files[n], plain[n], (ft, n))

    def test_refuses(self):
        rows = rows_of()
        pal = good_palette()
        bad_e3 = list(pal)
        bad_e3[5] = (expand(7), expand(0), expand(6))     # 7 << 5 | 0 << 2 | 6 >> 1 = 0xE3
        odd = list(pal)
        odd[9] = (10, 20, 30)
        cases = {
            "size": png([r[:100] for r in rows[:50]], pal, w=100, h=50),
            "colour type": png(rows, pal, ctype=0),
            "bit depth": png(rows, pal, depth=4),
            "not RGB333": png(rows, odd),
            "0xE3": png(rows, bad_e3),
            "257 entries": png(rows, pal + [pal[0]]),
        }
        for name, data in cases.items():
            rc, files = run(data)
            self.assertNotEqual(rc, 0, name)
            self.assertEqual(files, {}, name)

    def test_committed_picture(self):
        with open(PICTURE, "rb") as f:
            rc, files = run(f.read())
        self.assertEqual(rc, 0)
        self.assertEqual(len(files["nextbox_pic0.bin"]), 16384)

    def test_hero_next(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow is not installed")
        with tempfile.TemporaryDirectory() as d:
            jpg, shot, out = os.path.join(d, "h.jpg"), os.path.join(d, "s.png"), os.path.join(d, "o.png")
            img = Image.new("RGB", (160, 104))
            img.putdata([(x * 255 // 159, y * 255 // 103, (x + y) & 255) for y in range(104) for x in range(160)])
            img.save(jpg, quality=90)
            Image.new("RGB", (640, 256), (40, 200, 90)).save(shot)
            r = subprocess.run([sys.executable, HERO, jpg, LOGO, shot, FONT, out], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            with open(out, "rb") as f:
                rc, files = run(f.read())
            self.assertEqual(rc, 0)
            self.assertEqual(len(files["nextbox_pic2.bin"]), 16384)
            # the text in its own three colours, the last entries of the palette: white, grey, orange
            top = files["nextbox_pic0.bin"]
            for k in (253, 254, 255):
                self.assertIn(k, top)
            self.assertIn(b"0x1FF, 0x1B6, 0x1E2", files["nextbox_pic.h"])


if __name__ == "__main__":
    unittest.main()
