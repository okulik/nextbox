# SPDX-License-Identifier: GPL-3.0-only
import io
import os
import re
import sys
import tempfile
import unittest
from contextlib import redirect_stderr

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gen_nextfont  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
REAL_BDF = os.path.join(HERE, "..", "..", "third_party", "sloop-fm1", "assets", "fonts", "ter-u16b.bdf")


def _glyph(name, code, rows):
    bitmap = "\n".join("%02X" % r for r in rows)
    return (f"STARTCHAR {name}\nENCODING {code}\nSWIDTH 500 0\nDWIDTH 8 0\nBBX 8 16 0 -4\nBITMAP\n"
            f"{bitmap}\nENDCHAR\n")


# Row k of the fixture glyph "A" (code 65) is 1 << (k % 8) for k < 8 and a fixed pattern after, so every row pair
# differs; "!" (code 33) is a vertical bar of 2 pixels in rows 2..11 with nothing in the other rows.
ROWS_A = [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x81, 0x18, 0xC0, 0x03, 0xF0, 0x0F, 0xAA, 0x55]
ROWS_EXCL = [0, 0] + [0x18] * 10 + [0, 0, 0, 0]
FIXTURE = ("STARTFONT 2.1\nFONT fixture\nSIZE 16 72 72\nFONTBOUNDINGBOX 8 16 0 -4\nCHARS 2\n"
           + _glyph("exclam", 33, ROWS_EXCL) + _glyph("A", 65, ROWS_A) + "ENDFONT\n")


class GenNextFontTest(unittest.TestCase):
    def test_methods(self):
        glyphs = gen_nextfont.parse_bdf(FIXTURE)
        self.assertEqual(sorted(glyphs), [33, 65])
        a = glyphs[65]
        self.assertEqual(gen_nextfont.reduce(a, "or"), [0x03, 0x0C, 0x30, 0xC0, 0x99, 0xC3, 0xFF, 0xFF])
        self.assertEqual(gen_nextfont.reduce(a, "even"), [0x01, 0x04, 0x10, 0x40, 0x81, 0xC0, 0xF0, 0xAA])
        self.assertEqual(gen_nextfont.reduce(a, "odd"), [0x02, 0x08, 0x20, 0x80, 0x18, 0x03, 0x0F, 0x55])
        excl = glyphs[33]
        self.assertEqual(gen_nextfont.reduce(excl, "or"), [0, 0x18, 0x18, 0x18, 0x18, 0x18, 0, 0])

    def test_table_and_header(self):
        glyphs = gen_nextfont.parse_bdf(FIXTURE)
        table = gen_nextfont.table(glyphs, "even")
        self.assertEqual(len(table), 96)
        self.assertEqual(table[65 - 32], [0x01, 0x04, 0x10, 0x40, 0x81, 0xC0, 0xF0, 0xAA])
        self.assertEqual(table[0], [0] * 8)          # missing glyphs (here the space) are blank
        with tempfile.TemporaryDirectory() as d:
            bdf, out = os.path.join(d, "f.bdf"), os.path.join(d, "sloop_font8.h")
            with open(bdf, "w") as f:
                f.write(FIXTURE)
            self.assertEqual(gen_nextfont.main([bdf, out, "--method", "odd"]), 0)
            with open(out) as f:
                text = f.read()
        self.assertIn("static const uint8_t sl_font8[96][8]", text)
        self.assertNotIn("'", text)                    # z88dk: no apostrophes in what it includes
        self.assertIn("0x02, 0x08, 0x20, 0x80, 0x18, 0x03, 0x0F, 0x55", text)
        self.assertEqual(len(re.findall(r"\{[^{}]*\}", text.split("sl_font8[96][8] =")[1])), 96)

    def test_name_renames_table_and_guard(self):
        text = gen_nextfont.render(gen_nextfont.table({}, "or"), "or", "f.bdf", "sl_font8_or")
        self.assertIn("static const uint8_t sl_font8_or[96][8]", text)
        self.assertIn("#ifndef SL_FONT8_OR_H", text)
        self.assertIn("#define SL_FONT8_OR_METHOD", text)

    def test_bad_method_refused(self):
        err = io.StringIO()
        with self.assertRaises(SystemExit), redirect_stderr(err):
            gen_nextfont.main(["x.bdf", "y.h", "--method", "and"])
        self.assertIn("invalid choice", err.getvalue())

    def test_square_at_127(self):
        """Code 127 (DEL, absent from the BDF) is U+25A0, the fill of the DELETE ring; a 127 in the BDF stays."""
        square = [0] * 5 + [0x7C] * 6 + [0] * 5
        fixture = FIXTURE.replace("ENDFONT", _glyph("uni25A0", 0x25A0, square) + "ENDFONT")
        glyphs = gen_nextfont.parse_bdf(fixture)
        self.assertEqual(gen_nextfont.table(glyphs, "or")[127 - 32], [0, 0, 0x7C, 0x7C, 0x7C, 0x7C, 0, 0])
        self.assertEqual(gen_nextfont.table(gen_nextfont.parse_bdf(FIXTURE), "or")[127 - 32], [0] * 8)
        glyphs[127] = ROWS_A
        self.assertEqual(gen_nextfont.table(glyphs, "even")[127 - 32], gen_nextfont.reduce(ROWS_A, "even"))

    def test_real_font(self):
        with open(REAL_BDF) as f:
            glyphs = gen_nextfont.parse_bdf(f.read())
        for method in gen_nextfont.METHODS:
            table = gen_nextfont.table(glyphs, method)
            self.assertEqual(len(table), 96)
            self.assertTrue(all(len(g) == 8 for g in table))
            self.assertNotEqual(table[ord("A") - 32], [0] * 8, method)
            self.assertEqual(table[0], [0] * 8, method)    # the space is blank
        self.assertEqual(gen_nextfont.table(glyphs, "or")[127 - 32], [0, 0, 0x7C, 0x7C, 0x7C, 0x7C, 0, 0])

    def test_or_s_and_b_hand_drawn(self):
        """OR merged S into a 6 and B into an 8: the or method has S and B drawn by hand (rows 1-5), the other
        methods keep the reduced glyphs."""
        with open(REAL_BDF) as f:
            glyphs = gen_nextfont.parse_bdf(f.read())
        tab = gen_nextfont.table(glyphs, "or")
        s, b = tab[ord("S") - 32], tab[ord("B") - 32]
        self.assertEqual(s, [0, 0x7E, 0xC0, 0x7C, 0x06, 0xFC, 0, 0])
        self.assertEqual(b, [0, 0xFC, 0xC6, 0xFC, 0xC6, 0xFC, 0, 0])
        self.assertNotEqual(s, tab[ord("5") - 32])
        self.assertNotEqual(s, tab[ord("6") - 32])
        self.assertNotEqual(b, tab[ord("8") - 32])
        for method in ("even", "odd"):
            even = gen_nextfont.table(glyphs, method)
            self.assertEqual(even[ord("S") - 32], gen_nextfont.reduce(glyphs[ord("S")], method), method)
            self.assertEqual(even[ord("B") - 32], gen_nextfont.reduce(glyphs[ord("B")], method), method)
        # the fixture font has no S or B: the hand-drawn ones go in all the same
        self.assertEqual(gen_nextfont.table(gen_nextfont.parse_bdf(FIXTURE), "or")[ord("S") - 32], s)


if __name__ == "__main__":
    unittest.main()
