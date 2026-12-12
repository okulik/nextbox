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
LOGO = os.path.join(HERE, "..", "..", "..", "..", "docs", "logo", "nextbox-96x48.txt")


def source(legend, rows):
    """A logo file: a comment, the legend lines, the pixel rows."""
    return "# SPDX-License-Identifier: GPL-3.0-only\n# a test\n" + "".join(
        f"{ch} {r} {g} {b}\n" for ch, (r, g, b) in legend) + "".join(row + "\n" for row in rows)


LEGEND3 = [(".", (0, 0, 0)), ("A", (7, 0, 0)), ("B", (0, 0, 7))]


class GenLogoTest(unittest.TestCase):
    def test_tiles_row_by_row(self):
        """The tiles of 8 x 8 row by row; each tile 8 rows of 4 bytes, the left pixel in the high nibble, the legend
        index as the colour."""
        rows = ["." * 96 for _ in range(48)]
        rows[0] = "AB" + "." * 94                         # tile 0, row 0: pixels 0 and 1
        rows[1] = "." * 15 + "B" + "." * 80               # tile 1 (x 8..15), its row 1: pixel 7
        rows[47] = "." * 95 + "A"                         # tile 71, its row 7: pixel 7
        legend, img = gen_logo.parse(source(LEGEND3, rows))
        tiles = gen_logo.tiles(img)
        self.assertEqual(len(tiles), 72)
        self.assertTrue(all(len(t) == 32 for t in tiles))
        self.assertEqual(tiles[0][0], 0x12)
        self.assertEqual(sum(tiles[0]), 0x12)
        self.assertEqual(tiles[1][4 + 3], 0x02)
        self.assertEqual(sum(tiles[1]), 0x02)
        self.assertEqual(tiles[71][28 + 3], 0x01)
        self.assertTrue(all(sum(t) == 0 for t in tiles[2:71]))

    def test_dedupe_and_map(self):
        """A hand-made 16 x 8 input (2 x 1 tiles) and a 24 x 16 one (3 x 2): each tile once, in the order it first
        shows, and the map of every cell to its tile."""
        left = ["A......B"] * 8
        rows = [r + r for r in left]                      # 16 x 8: the same tile twice
        _, img = gen_logo.parse(source(LEGEND3, rows), 16, 8)
        uniq, cells = gen_logo.dedupe(gen_logo.tiles(img))
        self.assertEqual(len(uniq), 1)
        self.assertEqual(cells, [0, 0])
        a, b, c = "A" * 8, "B" * 8, "." * 8
        rows = [a + b + a] * 8 + [c + a + b] * 8          # 24 x 16: A B A / . A B
        _, img = gen_logo.parse(source(LEGEND3, rows), 24, 16)
        tl = gen_logo.tiles(img)
        uniq, cells = gen_logo.dedupe(tl)
        self.assertEqual(cells, [0, 1, 0, 2, 0, 1])
        self.assertEqual(uniq, [tl[0], tl[1], tl[3]])
        self.assertEqual(uniq[0], bytes([0x11] * 32))
        self.assertEqual(uniq[2], bytes(32))

    def test_repo_logo_96x48(self):
        """The logo of the repo: 96 x 48, black first, 12 x 6 cells; with the 24 tiles of NEXTBOX at 2 x it fits in
        the 93 free tiles of a screen"""
        with open(LOGO) as f:
            legend, img = gen_logo.parse(f.read())
        self.assertEqual((len(img), len(img[0])), (48, 96))
        self.assertEqual(legend[0], gen_logo.rgb333(0, 0, 0))
        tl = gen_logo.tiles(img)
        self.assertEqual(len(tl), 72)
        uniq, cells = gen_logo.dedupe(tl)
        self.assertEqual(len(cells), 72)
        self.assertLess(len(uniq), 72)
        self.assertLessEqual(len(uniq) + 24, 93)
        self.assertEqual([uniq[k] for k in cells], tl)
        self.assertEqual(sum(tl[0][:16]), 0)              # the top-left corner is background

    def test_colours_rgb333_and_header(self):
        """The legend as RGB333 (RRRGGGBBB): the four track colours of the app (scr.h C_T1..C_T4) and black; the
        header holds the unique tiles and the map."""
        with open(LOGO) as f:
            legend, img = gen_logo.parse(f.read())
        rgb = gen_logo.rgb333
        self.assertEqual(legend, [0, 1 << 6 | 3 << 3 | 7, 1 << 6 | 6 << 3 | 3, 7 << 6 | 5 << 3 | 1, rgb(7, 3, 1)])
        self.assertEqual(gen_logo.rgb333(7, 7, 7), 0x1FF)
        uniq, cells = gen_logo.dedupe(gen_logo.tiles(img))
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "nextbox_logo.h")
            r = subprocess.run([sys.executable, TOOL, LOGO, out], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            with open(out) as f:
                h = f.read()
        self.assertIn("#define NB_LOGO_W 12", h)
        self.assertIn("#define NB_LOGO_H 6", h)
        self.assertIn(f"#define NB_LOGO_NT {len(uniq)}", h)
        self.assertIn("#define NB_LOGO_NCOL 5", h)
        self.assertIn("0x000, 0x05F, 0x073, 0x1E9, 0x1D9", h)
        self.assertIn("NB_LOGO_TILES[NB_LOGO_NT * 32]", h)
        self.assertIn("NB_LOGO_MAP[NB_LOGO_W * NB_LOGO_H] = {", h)
        body = h[h.index("NB_LOGO_MAP"):]
        body = body[body.index("{") + 1:body.index("}")]
        self.assertEqual([int(v) for v in body.replace(",", " ").split()], cells)
        self.assertNotIn("'", h)                          # z88dk: no apostrophes
        with self.assertRaises(ValueError):
            gen_logo.parse(source([(".", (0, 0, 0)), ("A", (8, 0, 0))], ["." * 96] * 48))   # 0..7 only

    def test_rejects_more_than_8_colours(self):
        """At most 8 colours (the legend), every pixel one of them, 96 x 48."""
        legend = [(ch, (i % 8, 0, 0)) for i, ch in enumerate(".ABCDEFGH")]
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend, ["." * 96] * 48))
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend, ["." * 16] * 8), 16, 8)
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend[:8], ["." * 95 + "Z"] + ["." * 96] * 47))   # not in the legend
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend[:8], ["." * 96] * 47))                       # 47 rows
        with self.assertRaises(ValueError):
            gen_logo.parse(source(legend[:8], ["." * 97] + ["." * 96] * 47))          # 97 wide
        with tempfile.TemporaryDirectory() as d:
            src = os.path.join(d, "bad.txt")
            with open(src, "w") as f:
                f.write(source(legend, ["." * 96] * 48))
            r = subprocess.run([sys.executable, TOOL, src, os.path.join(d, "x.h")], capture_output=True, text=True)
            self.assertEqual(r.returncode, 1)
            self.assertIn("8 colours", r.stderr)
            self.assertFalse(os.path.exists(os.path.join(d, "x.h")))


if __name__ == "__main__":
    unittest.main()
