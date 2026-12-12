# SPDX-License-Identifier: GPL-3.0-only
import os
import re
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gen_canned  # noqa: E402

# The cards of each screen, as the Pi makes them (task 1: params.c PAGES; O2: ENV + LFO and SEL + ARP one screen each)
NCARDS = {"ENVLFO": 5, "SELARP": 4, "FX": 7, "EDIT": 5, "EDIT4": 4, "GLO": 5, "FX6": 6}
# The pages that continue the one before them (SLG_CF_JOIN), by screen, and the family of each card (SLG_C_FAM)
JOINS = {"ENVLFO": {1, 3}, "SELARP": {1, 3}, "FX": {4}, "EDIT": {4}, "EDIT4": {3}, "GLO": {4}, "FX6": {3}}
FAMS = {"ENVLFO": [0, 0, 1, 1, 1], "SELARP": [3, 3, 5, 5]}


class GenCannedTest(unittest.TestCase):
    def test_images_follow_the_format(self):
        """proto/sloop_page.h: the header, 8 + 144 bytes a card, NUL padded texts, empty places flagged."""
        self.assertEqual(sorted(NCARDS), sorted(gen_canned.SCREENS))
        for name, n in NCARDS.items():
            img = gen_canned.image(name)
            self.assertEqual(len(img), 8 + 144 * n, name)
            self.assertEqual(img[0], 1)
            self.assertEqual(img[1], gen_canned.BTN[gen_canned.SCREENS[name][0]])
            self.assertEqual(img[4], n)
            self.assertEqual(img[6:8], b"\0\0")
            for c in range(n):
                card = img[8 + 144 * c:8 + 144 * (c + 1)]
                self.assertTrue(card[0], f"{name} card {c}: a title")
                self.assertIn(card[10], (1, 3, 4), name)
                self.assertEqual(card[11] & 2, 2 if c in JOINS[name] else 0, f"{name} card {c}: JOIN")
                self.assertEqual(card[13], FAMS.get(name, [img[1]] * n)[c], f"{name} card {c}: its family")
                self.assertEqual(card[14:16], b"\0\0")
                for i in range(4):
                    v = card[16 + 24 * i:40 + 24 * i]
                    if v[23] & 1:
                        self.assertEqual(v[:23], bytes(23), f"{name} card {c} place {i}: empty, no texts")
                    else:
                        self.assertTrue(re.fullmatch(rb"[A-Z0-9 ./%+-]+\0*", v[12:19]), f"{name} {c} {i}")
                        tm, um = v[23] >> 2 & 7, v[23] >> 5      # the widths: the text and unit fit them
                        self.assertGreaterEqual(tm, len(v[12:19].rstrip(b"\0")), f"{name} {c} {i}")
                        self.assertGreaterEqual(um, len(v[19:23].rstrip(b"\0")), f"{name} {c} {i}")
                        self.assertGreater(tm, 0)
        glo = gen_canned.image("GLO")
        self.assertEqual(glo[8 + 144 * 2 + 16 + 23], 1)                 # DRUMS CH4: an empty place
        self.assertEqual(gen_canned.image("FX6")[5], 1)                 # the drum track
        self.assertEqual(gen_canned.image("FX")[8 + 144 * 5 + 11], 1)   # DLY: of the song
        self.assertEqual(gen_canned.image("ENVLFO")[1], 0)              # ENV + LFO: the button of ENV
        self.assertEqual(gen_canned.image("SELARP")[1], 3)              # SEL + ARP: of SEL

    def test_adsr_curve(self):
        """The ENV curve of the mockup (ATK 0, DEC 60, SUS 70, REL 20): up at once, down to SUS, down to about 0."""
        g = gen_canned.adsr(0, 60, 70, 20)
        self.assertEqual(len(g), 32)
        self.assertTrue(all(0 <= h <= 63 for h in g))
        self.assertEqual(max(g[:3]), 63)
        self.assertEqual(g[15], 70 * 1000 // 127 * 63 // 1000)              # the sustain level
        self.assertLessEqual(g[-1], 1)                                       # the release, near 0

    def test_rle_round_trip(self):
        names = list(gen_canned.SCREENS)
        stream = b"".join(gen_canned.rle(gen_canned.image(n)) for n in names)
        self.assertEqual(gen_canned.unrle(stream), [gen_canned.image(n) for n in names])
        self.assertLess(len(stream), sum(len(gen_canned.image(n)) for n in names) // 2)
        self.assertEqual(gen_canned.rle(bytes(300) + b"\x05"), b"\0\xff\0\x2d\x05")

    def test_header(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "sloop_canned.h")
            self.assertEqual(gen_canned.main([out]), 0)
            with open(out) as f:
                text = f.read()
        self.assertIn("#define PG_CANNED_N 4", text)
        self.assertIn("static const uint8_t PG_CANNED[] = {", text)
        self.assertNotIn("'", text)
        data = bytes(int(b, 16) for b in re.findall(r"0x([0-9A-F]{2})", text.split("PG_CANNED[] =")[1]))
        self.assertEqual(gen_canned.unrle(data), [gen_canned.image(n) for n in ("ENVLFO", "FX", "EDIT", "GLO")])
        with self.assertRaises(SystemExit):
            gen_canned.main([out, "--screens", "ENVLFO,NOPE"])


if __name__ == "__main__":
    unittest.main()
