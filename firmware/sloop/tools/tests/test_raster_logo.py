# SPDX-License-Identifier: GPL-3.0-only
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import raster_logo  # noqa: E402

DOCS = os.path.join(HERE, "..", "..", "..", "..", "docs", "logo")
SVG = os.path.join(DOCS, "nextbox.svg")
TXT = os.path.join(DOCS, "nextbox-96x48.txt")


class RasterLogoTest(unittest.TestCase):
    def test_path_parse(self):
        """M, L, H, V, Z make a polygon; Q is flattened to its end point and points along the curve"""
        (poly,) = raster_logo.path_polys("M0 7H64V57H0Z")
        self.assertEqual(poly, [(0, 7), (64, 7), (64, 57), (0, 57)])
        (poly,) = raster_logo.path_polys("M7.00 80.00L7.00 -11.14L37.00 18.86Z")
        self.assertEqual(poly, [(7, 80), (7, -11.14), (37, 18.86)])
        (poly,) = raster_logo.path_polys("M8 0H56Q64 0 64 8V56Z")
        self.assertEqual(poly[:2], [(8, 0), (56, 0)])
        self.assertIn((64, 8), poly)
        self.assertEqual(poly[-1], (64, 56))
        self.assertTrue(all(56 <= x <= 64 and 0 <= y <= 8 for x, y in poly[2:-1]))

    def test_inside(self):
        sq = [(0, 0), (10, 0), (10, 10), (0, 10)]
        self.assertTrue(raster_logo.inside(sq, 5, 5))
        self.assertFalse(raster_logo.inside(sq, 11, 5))
        self.assertFalse(raster_logo.inside(sq, 5, -1))

    def test_svg_samples(self):
        """The colour at a point of the icon (64 x 64 units): black outside the rounded corner and above the bands,
        the blue band at its left edge, orange at the bottom of the N"""
        shapes, _ = raster_logo.load(SVG)
        self.assertEqual(raster_logo.sample(shapes, 0.3, 0.3), 0)        # cut by the rounded corner
        self.assertEqual(raster_logo.sample(shapes, 32, 3), 0)           # above the band clip (y 7..57)
        self.assertEqual(raster_logo.sample(shapes, 9, 30), 1)           # blue: x 7..12
        self.assertEqual(raster_logo.sample(shapes, 14, 50), 2)          # green: x 12..17
        self.assertEqual(raster_logo.sample(shapes, 55, 50), 4)          # orange: x 52..57

    def test_committed_txt_is_the_raster(self):
        """docs/logo/nextbox-96x48.txt is what the rasteriser makes of nextbox.svg (so the two cannot drift)"""
        with open(TXT) as f:
            committed = f.read()
        self.assertEqual(raster_logo.render(SVG), committed)
        rows = [ln for ln in committed.splitlines() if ln and not ln.startswith("#")][5:]
        self.assertEqual((len(rows), {len(r) for r in rows}), (48, {96}))
        self.assertNotIn("'", committed)


if __name__ == "__main__":
    unittest.main()
