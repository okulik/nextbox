# SPDX-License-Identifier: GPL-3.0-only
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "shotpng.py")

W, H = 640, 256


def run(*args):
    return subprocess.run([sys.executable, TOOL, *args], capture_output=True, text=True)


def raw_pixels(seed):
    """A raw screen, 640 x 256 x 3, that differs on every row and column."""
    return bytes((x * 3 + y * 7 + c * 11 + seed) & 255 for y in range(H) for x in range(W) for c in range(3))


def chunks(png):
    """The chunks of a PNG as (type, data)."""
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    out, i = [], 8
    while i < len(png):
        (n,) = struct.unpack(">I", png[i:i + 4])
        kind, data = png[i + 4:i + 8], png[i + 8:i + 8 + n]
        assert struct.unpack(">I", png[i + 8 + n:i + 12 + n])[0] == zlib.crc32(kind + data)
        out.append((kind, data))
        i += 12 + n
    return out


def png_rows(png):
    """The pixel rows of an 8-bit RGB PNG written with filter 0."""
    ck = chunks(png)
    w, h = struct.unpack(">II", ck[0][1][:8])
    data = zlib.decompress(b"".join(d for k, d in ck if k == b"IDAT"))
    stride = 1 + 3 * w
    return w, h, [data[r * stride:(r + 1) * stride] for r in range(h)]


class ShotPngTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.raw = os.path.join(self.tmp.name, "raw")
        self.png = os.path.join(self.tmp.name, "png")
        os.mkdir(self.raw)
        os.mkdir(self.png)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name, pixels):
        with open(os.path.join(self.raw, name + ".rgb"), "wb") as f:
            f.write(pixels)
        r = run("write", os.path.join(self.raw, name + ".rgb"), os.path.join(self.png, name + ".png"))
        self.assertEqual(r.returncode, 0, r.stderr)
        with open(os.path.join(self.png, name + ".png"), "rb") as f:
            return f.read()

    def test_write_then_check(self):
        self.write("tracks", raw_pixels(0))
        self.write("home", raw_pixels(5))
        r = run("check", self.raw, self.png)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_png_shape(self):
        """640 x 512, 8-bit RGB, one IDAT, filter 0 on every row, no ancillary chunks; rows 2k and 2k+1 are row k."""
        pix = raw_pixels(3)
        png = self.write("tracks", pix)
        kinds = [k for k, _ in chunks(png)]
        self.assertEqual(kinds, [b"IHDR", b"IDAT", b"IEND"])
        self.assertEqual(chunks(png)[0][1], struct.pack(">IIBBBBB", 640, 512, 8, 2, 0, 0, 0))
        w, h, rows = png_rows(png)
        self.assertEqual((w, h), (640, 512))
        for k in range(H):
            self.assertEqual(rows[2 * k], rows[2 * k + 1])
            self.assertEqual(rows[2 * k][0], 0)
            self.assertEqual(rows[2 * k][1:], pix[k * W * 3:(k + 1) * W * 3])

    def test_deterministic(self):
        a = self.write("tracks", raw_pixels(1))
        b = self.write("tracks", raw_pixels(1))
        self.assertEqual(a, b)
        self.assertEqual(zlib.compress(zlib.decompress(chunks(a)[1][1]), 9), chunks(a)[1][1])

    def test_changed_pixel_fails(self):
        pix = bytearray(raw_pixels(2))
        self.write("tracks", bytes(pix))
        self.write("home", raw_pixels(4))
        pix[3 * (W * 100 + 17) + 1] ^= 1
        with open(os.path.join(self.raw, "tracks.rgb"), "wb") as f:
            f.write(bytes(pix))
        r = run("check", self.raw, self.png)
        self.assertEqual(r.returncode, 1)
        self.assertIn("tracks", r.stdout + r.stderr)
        self.assertNotIn("home", r.stdout + r.stderr)

    def test_check_compares_pixels(self):
        """A PNG of the same pixels with other zlib bytes (another level) passes: the check decodes."""
        png = self.write("tracks", raw_pixels(6))
        ck = chunks(png)
        idat = zlib.compress(zlib.decompress(ck[1][1]), 1)
        self.assertNotEqual(idat, ck[1][1])
        out = png[:8]
        for kind, data in [ck[0], (b"IDAT", idat), ck[2]]:
            out += struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        with open(os.path.join(self.png, "tracks.png"), "wb") as f:
            f.write(out)
        r = run("check", self.raw, self.png)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_missing_or_extra_fails(self):
        """A raw file with no PNG, or a PNG with no raw file, fails with its name."""
        self.write("tracks", raw_pixels(0))
        with open(os.path.join(self.raw, "home.rgb"), "wb") as f:
            f.write(raw_pixels(1))
        r = run("check", self.raw, self.png)
        self.assertEqual(r.returncode, 1)
        self.assertIn("home", r.stdout + r.stderr)
        os.remove(os.path.join(self.raw, "home.rgb"))
        os.remove(os.path.join(self.raw, "tracks.rgb"))
        r = run("check", self.raw, self.png)
        self.assertEqual(r.returncode, 1)
        self.assertIn("tracks", r.stdout + r.stderr)

    def test_wrong_size_raw_refused(self):
        with open(os.path.join(self.raw, "short.rgb"), "wb") as f:
            f.write(b"\0" * 100)
        r = run("write", os.path.join(self.raw, "short.rgb"), os.path.join(self.png, "short.png"))
        self.assertNotEqual(r.returncode, 0)
        self.assertFalse(os.path.exists(os.path.join(self.png, "short.png")))


if __name__ == "__main__":
    unittest.main()
