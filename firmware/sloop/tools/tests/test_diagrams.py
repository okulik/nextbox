# SPDX-License-Identifier: GPL-3.0-only
import glob
import os
import re
import sys
import unittest
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import diagrams  # noqa: E402

MANUAL = os.path.join(HERE, "..", "..", "..", "..", "docs", "manual")
IMAGES = os.path.join(MANUAL, "images")


class DiagramsTest(unittest.TestCase):
    def test_committed_files_are_what_it_draws(self):
        """docs/manual/images/syn-*.svg are what diagrams.py draws now, no more and no fewer (make diagrams)"""
        drawn = diagrams.render_all()
        committed = {os.path.basename(p) for p in glob.glob(os.path.join(IMAGES, "syn-*.svg"))}
        self.assertEqual(committed, set(drawn), "run make diagrams and commit the images")
        for name, text in drawn.items():
            with open(os.path.join(IMAGES, name)) as f:
                self.assertEqual(f.read(), text, "%s: run make diagrams and commit the images" % name)

    def test_each_is_svg_640_wide_with_dark_colours(self):
        """Each parses as SVG, 640 wide with its viewBox the same size, and has the dark colours of the site"""
        for name, text in diagrams.render_all().items():
            root = ET.fromstring(text)
            self.assertEqual(root.tag, "{http://www.w3.org/2000/svg}svg", name)
            self.assertEqual(root.get("width"), "640", name)
            self.assertEqual(root.get("viewBox"), "0 0 640 %s" % root.get("height"), name)
            self.assertIn("@media (prefers-color-scheme: dark)", text, name)
            self.assertNotIn("nan", text, name)

    def test_chapter_shows_every_diagram(self):
        """synthesis-basics.md shows each diagram once, as a figure with a caption"""
        with open(os.path.join(MANUAL, "synthesis-basics.md")) as f:
            md = f.read()
        shown = re.findall(r"^!\[([^\]]+)\]\(images/(syn-[a-z-]+\.svg)\)$", md, re.M)
        self.assertEqual(sorted(n for _, n in shown), sorted(diagrams.render_all()))

    def test_num(self):
        self.assertEqual([diagrams.num(v) for v in (1.0, 2.25, -0.04, 3.14159, 640)], ["1", "2.2", "0", "3.1", "640"])


if __name__ == "__main__":
    unittest.main()
