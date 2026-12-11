# SPDX-License-Identifier: GPL-3.0-only
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gen_logo  # noqa: E402

TOOL = os.path.join(HERE, "..", "gen_logo.py")
LOGO = os.path.join(HERE, "..", "..", "..", "..", "docs", "logo", "nextbox-64x32.txt")


def source(legend, rows):
    """A logo file: a comment, the legend lines, the pixel rows."""
    return "# SPDX-License-Identifier: GPL-3.0-only\n# a test\n" + "".join(
        f"{ch} {r} {g} {b}\n" for ch, (r, g, b) in legend) + "".join(row + "\n" for row in rows)


class GenLogoTest(unittest.TestCase):
    def test_64x32_to_32_tiles(self):
        """8 x 4 tiles of 8 x 8, row by row; each tile 8 rows of 4 bytes, the left pixel in the high nibble, the
        legend index as the colour."""
        rows = ["." * 64 for _ in range(32)]
        rows[0] = "AB" + "." * 62                         # tile 0, row 0: pixels 0 and 1
        rows[1] = "." * 15 + "B" + "." * 48               # tile 1 (x 8..15), its row 1: pixel 7
        rows[31] = "." * 63 + "A"                         # tile 31, its row 7: pixel 7
        legend, img = gen_logo.parse(source([(".", (0, 0, 0)), ("A", (7, 0, 0)), ("B", (0, 0, 7))], rows))
        tiles = gen_logo.tiles(img)
        self.assertEqual(len(tiles), 32)
        self.assertTrue(all(len(t) == 32 for t in tiles))
        self.assertEqual(tiles[0][0], 0x12)
        self.assertEqual(sum(tiles[0]), 0x12)
        self.assertEqual(tiles[1][4 + 3], 0x02)
        self.assertEqual(sum(tiles[1]), 0x02)
        self.assertEqual(tiles[31][28 + 3], 0x01)
        self.assertTrue(all(sum(t) == 0 for t in tiles[2:31]))
        # the logo of the repo: 64 x 32, its tiles, black first, the rows above the bands empty
        with open(LOGO) as f:
            legend, img = gen_logo.parse(f.read())
        self.assertEqual((len(img), len(img[0])), (32, 64))
        self.assertEqual(legend[0], gen_logo.rgb333(0, 0, 0))
        tiles = gen_logo.tiles(img)
        self.assertEqual(len(tiles), 32)
        self.assertEqual(sum(tiles[0][:16]), 0)
        self.assertGreater(sum(1 for t in tiles if any(t)), 8)

    def test_colours_rgb333(self):
        """The legend as RGB333 (RRRGGGBBB): the four track colours of the app (scr.h C_T1..C_T4) and black."""
        with open(LOGO) as f:
            legend, _ = gen_logo.parse(f.read())
        rgb = gen_logo.rgb333
        self.assertEqual(legend, [0, 1 << 6 | 3 << 3 | 7, 1 << 6 | 6 << 3 | 3, 7 << 6 | 5 << 3 | 1, rgb(7, 3, 1)])
        self.assertEqual(gen_logo.rgb333(7, 7, 7), 0x1FF)
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "nextbox_logo.h")
            r = subprocess.run([sys.executable, TOOL, LOGO, out], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            with open(out) as f:
                h = f.read()
        self.assertIn("#define NB_LOGO_NCOL 5", h)
        self.assertIn("0x000, 0x05F, 0x073, 0x1E9, 0x1D9", h)
        self.assertIn("NB_LOGO_TILES[32 * 32]", h)
        self.assertNotIn("'", h)                          # z88dk: no apostrophes
        with self.assertRaises(ValueError):
            gen_logo.parse(source([(".", (0, 0, 0)), ("A", (8, 0, 0))], ["." * 64] * 32))   # 0..7 only

    def test_rejects_more_than_8_colours(self):
        """At most 8 colours (the legend), every pixel one of them, 64 x 32."""
        legend = [(ch, (i % 8, 0, 0)) for i, ch in enumerate(".ABCDEFGH")]
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend, ["." * 64] * 32))
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend[:8], ["." * 63 + "Z"] + ["." * 64] * 31))   # not in the legend
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend[:8], ["." * 64] * 31))                       # 31 rows
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend[:8], ["." * 65] + ["." * 64] * 31))          # 65 wide
        with tempfile.TemporaryDirectory() as d:
            src = os.path.join(d, "bad.txt")
            with open(src, "w") as f:
                f.write(source(legend, ["." * 64] * 32))
            r = subprocess.run([sys.executable, TOOL, src, os.path.join(d, "x.h")], capture_output=True, text=True)
            self.assertEqual(r.returncode, 1)
            self.assertIn("8 colours", r.stderr)
            self.assertFalse(os.path.exists(os.path.join(d, "x.h")))


if __name__ == "__main__":
    unittest.main()
