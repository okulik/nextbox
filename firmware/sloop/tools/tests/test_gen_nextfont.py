# SPDX-License-Identifier: GPL-3.0-only
import hashlib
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
FONTS = os.path.join(HERE, "..", "fonts")
UNSCII = os.path.join(FONTS, "unscii-8-ascii.hex")
FONT8X8 = os.path.join(FONTS, "font8x8_basic.h.txt")
FONT46 = os.path.join(FONTS, "4x6.bdf")
MODULE_MK = os.path.join(HERE, "..", "..", "module.mk")
# sha256 of the app font (sloop_font8.h): unscii-8, the owner choice at the font comparison (plan 3 task 13G)
SHA_APP = "47f0ee53278a5c2e43e9772e51afec6afc5f80d427353f183559ba6cbe4dca1d"
# sha256 of the Terminus OR table, the default of the terminus source (the app font until task 13G), and of the
# spike OR table (sloop_font8_or.h), as gen_nextfont.py wrote them before task 13F (commit 8b51fd9)
SHA_TERMINUS_OR = "3fc7516eae01297cc9f4aeae460486ff0b923c3c2ae850f6d1ef0a046717a2bf"
SHA_OR_NAMED = "6df90d8f980107de9dc92d9c3e63bfa06cab4aea2e5de842349b8d419e928390"
# the characters the app shows, which the hand-fixed OR set must keep apart
APP_CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-.,:;/#'\"=<>()[]_*"
SQUARE_OR = [0, 0, 0x7C, 0x7C, 0x7C, 0x7C, 0, 0]


def _font8x8_text(entries):
    """A font8x8_basic.h-like C table of the given 8-byte entries, with the comments the real file has."""
    rows = ["/**", " * 8x8 monochrome bitmap fonts {for rendering}", " **/", "",
            "// Constant: font8x8_basic", "char font8x8_basic[128][8] = {"]
    for i, e in enumerate(entries):
        sep = "," if i < len(entries) - 1 else ""
        rows.append("    { " + ", ".join("0x%02X" % b for b in e) + "}" + sep + "   // U+%04X" % i)
    rows.append("};")
    return "\n".join(rows) + "\n"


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


    def test_app_font_is_unscii(self):
        """module.mk makes the app font (sloop_font8.h) from unscii-8 by default (FONT_METHOD unscii), and that
        table is pinned byte for byte."""
        with open(MODULE_MK) as f:
            mk = f.read()
        self.assertEqual(re.findall(r"^FONT_METHOD \?= *(\S+)", mk, re.M), ["unscii"])
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "sloop_font8.h")
            self.assertEqual(gen_nextfont.main([UNSCII, out, "--source", "unscii"]), 0)
            with open(out, "rb") as f:
                self.assertEqual(hashlib.sha256(f.read()).hexdigest(), SHA_APP)

    def test_terminus_output_unchanged(self):
        """The Terminus OR table (the default of the terminus source) and the spike OR table are byte for byte what
        they were before the comparison spike."""
        with tempfile.TemporaryDirectory() as d:
            out, named = os.path.join(d, "sloop_font8.h"), os.path.join(d, "sloop_font8_or.h")
            self.assertEqual(gen_nextfont.main([REAL_BDF, out]), 0)
            self.assertEqual(gen_nextfont.main([REAL_BDF, named, "--method", "or", "--name", "sl_font8_or"]), 0)
            with open(out, "rb") as f:
                self.assertEqual(hashlib.sha256(f.read()).hexdigest(), SHA_TERMINUS_OR)
            with open(named, "rb") as f:
                self.assertEqual(hashlib.sha256(f.read()).hexdigest(), SHA_OR_NAMED)

    def test_parse_unscii(self):
        """unscii hex: CODE:16 hex digits, the code in hex, 8 rows MSB left; wide glyphs (32 digits) are skipped."""
        text = "00000:" + "0" * 32 + "\n00041:183C66667E666600\n025A0:007E7E7E7E7E7E00\n"
        glyphs = gen_nextfont.parse_unscii(text)
        self.assertEqual(sorted(glyphs), [0x41, 0x25A0])
        self.assertEqual(glyphs[0x41], [0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00])
        self.assertEqual(glyphs[0x25A0], [0, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0])
        for bad in ("00041 183C66667E666600\n", "0004G:183C66667E666600\n", "00041:183C66667E6666\n"):
            with self.assertRaises(gen_nextfont.FontError, msg=bad):
                gen_nextfont.parse_unscii(bad)

    def test_parse_font8x8_mirrors(self):
        """font8x8: 128 entries of 8 bytes with the LSB as the leftmost pixel, mirrored to MSB left."""
        entries = [[0] * 8 for _ in range(128)]
        entries[65] = [0x0C, 0x1E, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x00]    # the A of its README
        entries[1] = [0x01, 0x80, 0x0F, 0xF0, 0x03, 0xC0, 0x55, 0xAA]
        glyphs = gen_nextfont.parse_font8x8(_font8x8_text(entries))
        self.assertEqual(len(glyphs), 128)
        self.assertEqual(glyphs[65], [0x30, 0x78, 0xCC, 0xCC, 0xFC, 0xCC, 0xCC, 0x00])
        self.assertEqual(glyphs[1], [0x80, 0x01, 0xF0, 0x0F, 0xC0, 0x03, 0xAA, 0x55])
        with self.assertRaises(gen_nextfont.FontError):
            gen_nextfont.parse_font8x8(_font8x8_text(entries[:127]))
        with self.assertRaises(gen_nextfont.FontError):
            gen_nextfont.parse_font8x8("char font8x8_basic[128][8] = { { 0x00, 0x01 } };")

    def test_real_native_fonts(self):
        """The vendored files: unscii-8 and font8x8 as 96-glyph tables, the space blank, A as each font draws it."""
        tabs = self._candidates()
        self.assertEqual(tabs["unscii"][ord("A") - 32], [0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00])
        self.assertEqual(tabs["font8x8"][ord("A") - 32], [0x30, 0x78, 0xCC, 0xCC, 0xFC, 0xCC, 0xCC, 0x00])
        for name, tab in tabs.items():
            self.assertEqual(len(tab), 96, name)
            self.assertTrue(all(len(g) == 8 for g in tab), name)
            self.assertEqual(tab[0], [0] * 8, name)
            for c in APP_CHARS:
                self.assertNotEqual(tab[ord(c) - 32], [0] * 8, f"{name} {c}")
        with tempfile.TemporaryDirectory() as d:
            for source, path in (("unscii", UNSCII), ("font8x8", FONT8X8)):
                out = os.path.join(d, source + ".h")
                self.assertEqual(gen_nextfont.main([path, out, "--source", source, "--name", "sl_font8_" + source]),
                                 0)
                with open(out) as f:
                    text = f.read()
                self.assertIn(f"static const uint8_t sl_font8_{source}[96][8]", text)
                self.assertNotIn("'", text)
                self.assertEqual(len(re.findall(r"\{[^{}]*\}", text.split("[96][8] =")[1])), 96)
                self.assertIn("public domain", text)

    def test_square_in_every_candidate(self):
        """Code 127 is a solid square in every candidate: the fill of the DELETE ring (hold.h)."""
        tabs = self._candidates()
        self.assertEqual(tabs["or"][95], SQUARE_OR)
        self.assertEqual(tabs["or-fixed"][95], SQUARE_OR)
        self.assertEqual(tabs["unscii"][95], [0, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0])   # its own U+25A0
        self.assertEqual(tabs["font8x8"][95], SQUARE_OR)                                     # it has none
        # unscii has a glyph of its own at 0x7F (a DEL picture): U+25A0 goes there all the same
        with open(UNSCII) as f:
            self.assertIn(0x7F, gen_nextfont.parse_unscii(f.read()))

    def test_or_fixed(self):
        """or-fixed: the OR table with S and B as today and the hand-fixed glyphs (at least G, 8 and 0), each in the
        OR style (rows 1-5, 7 columns, MSB left; the tail of Q and of the comma-like signs in row 6) and each unlike
        every other glyph of the set; the app characters all distinct."""
        with open(REAL_BDF) as f:
            glyphs = gen_nextfont.parse_bdf(f.read())
        orig, fixed = gen_nextfont.table(glyphs, "or"), gen_nextfont.table(glyphs, "or-fixed")
        hand = gen_nextfont.OR_FIXED
        for c in "G80":
            self.assertIn(ord(c), hand)
        for c in "SB":
            self.assertEqual(fixed[ord(c) - 32], orig[ord(c) - 32])
            self.assertNotIn(ord(c), hand)
        for i in range(96):
            want = hand.get(32 + i, orig[i])
            self.assertEqual(fixed[i], want, chr(32 + i))
        for code, rows in hand.items():
            ch = chr(code)
            self.assertEqual(len(rows), 8, ch)
            self.assertNotEqual(rows, orig[code - 32], f"{ch}: the same as OR")
            self.assertEqual(rows[0] | rows[7], 0, f"{ch}: rows 0 and 7 blank")
            self.assertFalse(any(r & 1 for r in rows), f"{ch}: 7 columns")
            if ch.isalnum() and ch != "Q":
                self.assertEqual(rows[6], 0, f"{ch}: rows 1-5")
            for j, other in enumerate(fixed):
                if j != code - 32:
                    self.assertNotEqual(rows, other, f"{ch} is drawn like {chr(32 + j)}")
        app = [tuple(fixed[ord(c) - 32]) for c in APP_CHARS]
        self.assertEqual(len(set(app)), len(app))
        self.assertEqual(fixed[0], [0] * 8)

    def test_source_options(self):
        """--method belongs to the Terminus source only; an unknown source is refused."""
        for argv in (["x.hex", "y.h", "--source", "unscii", "--method", "even"],
                     ["x.hex", "y.h", "--source", "vga"]):
            err = io.StringIO()
            with self.assertRaises(SystemExit), redirect_stderr(err):
                gen_nextfont.main(argv)
            self.assertTrue(err.getvalue(), argv)

    def test_4x6_glyph_A(self):
        """--source 4x6: the X11 misc-fixed 4 x 6 font (fonts/4x6.bdf) as sl_font46[96][6], 6 rows of 4 pixels, MSB
        left: A as the BDF draws it, the space blank, the header without apostrophes."""
        with open(FONT46) as f:
            glyphs = gen_nextfont.parse_bdf(f.read(), width=4, height=6)
        tab = gen_nextfont.table46(glyphs)
        self.assertEqual(len(tab), 96)
        self.assertTrue(all(len(g) == 6 and all(b & 0x0F == 0 for b in g) for g in tab))
        self.assertEqual(tab[ord("A") - 32], [0x40, 0xA0, 0xE0, 0xA0, 0xA0, 0x00])
        self.assertEqual(tab[0], [0] * 6)
        for c in APP_CHARS:
            self.assertNotEqual(tab[ord(c) - 32], [0] * 6, c)
        with self.assertRaises(gen_nextfont.FontError):             # an 8 x 16 glyph is not a 4 x 6 one
            gen_nextfont.parse_bdf(FIXTURE, width=4, height=6)
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "sloop_font46.h")
            self.assertEqual(gen_nextfont.main([FONT46, out, "--source", "4x6"]), 0)
            with open(out) as f:
                text = f.read()
        self.assertIn("static const uint8_t sl_font46[96][6]", text)
        self.assertIn("#ifndef SL_FONT46_H", text)
        self.assertIn("0x40, 0xA0, 0xE0, 0xA0, 0xA0, 0x00", text)
        self.assertIn("public domain", text)
        self.assertNotIn("'", text)

    def _candidates(self):
        with open(REAL_BDF) as f:
            glyphs = gen_nextfont.parse_bdf(f.read())
        with open(UNSCII) as f:
            unscii = gen_nextfont.native_table(gen_nextfont.parse_unscii(f.read()))
        with open(FONT8X8) as f:
            font8x8 = gen_nextfont.native_table(gen_nextfont.parse_font8x8(f.read()))
        return {"or": gen_nextfont.table(glyphs, "or"), "or-fixed": gen_nextfont.table(glyphs, "or-fixed"),
                "unscii": unscii, "font8x8": font8x8}


if __name__ == "__main__":
    unittest.main()
