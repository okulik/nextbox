# SPDX-License-Identifier: GPL-3.0-only
import io
import os
import re
import sys
import tempfile
import unittest
from contextlib import redirect_stderr

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gen_bank  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
REAL_UI = os.path.join(HERE, "..", "..", "third_party", "sloop-fm1", "firmware", "src", "ui.c")

CORE_H = "#define ENGI_FM6 9u\n#define ENGI_PHYS 10u\n"
UI_C = """\
enum { BK_BASS, BK_KEYS, BK_FX };
static const char *const BANK_KIND[] = {"BASS", "KEYS", "FX"};
static const struct { uint8_t kind, e; const char *name; } BANK[] = {
    {BK_BASS, 0, "808 BOOM"}, {BK_KEYS, ENGI_FM6, "RHODES"},
    {BK_FX,
     3, "CHIP NOISE"},
};
"""


class GenBankTest(unittest.TestCase):
    def test_fixture(self):
        kinds, rows = gen_bank.parse(UI_C, CORE_H)
        self.assertEqual(kinds, ["BASS", "KEYS", "FX"])
        self.assertEqual(rows, [(0, 0, "808 BOOM"), (1, 9, "RHODES"), (2, 3, "CHIP NOISE")])

    def test_bad_row_fails(self):
        bad = UI_C.replace("ENGI_FM6", "ENGI_NOPE")
        with tempfile.TemporaryDirectory() as d:
            ui, core, out = (os.path.join(d, n) for n in ("ui.c", "core.h", "out.h"))
            for path, text in ((ui, bad), (core, CORE_H)):
                with open(path, "w") as f:
                    f.write(text)
            err = io.StringIO()
            with redirect_stderr(err):
                self.assertEqual(gen_bank.main([ui, core, out]), 1)
            self.assertIn("ENGI_NOPE", err.getvalue())
            self.assertFalse(os.path.exists(out))

    def test_apostrophe_fails(self):
        with self.assertRaises(gen_bank.BankError):
            gen_bank.parse(UI_C.replace("RHODES", "RHODES'"), CORE_H)

    def test_real_ui_c(self):
        core_h = os.path.join(os.path.dirname(REAL_UI), "core.h")
        with open(REAL_UI) as f, open(core_h) as g:
            core_text = g.read()
            kinds, rows = gen_bank.parse(f.read(), core_text)
        # NENGINES is (12 + FELUCCA_SLICE) in core.h; the SLICE rows are off in our build
        nengines = int(re.search(r"#define NENGINES \((\d+) \+ FELUCCA_SLICE\)", core_text).group(1))
        self.assertEqual(len(kinds), 8)
        self.assertEqual(len(rows), 153)
        self.assertEqual((kinds[rows[0][0]], rows[0][1], rows[0][2]), ("BASS", 0, "808 BOOM"))
        self.assertTrue(all(r[1] < nengines for r in rows))


if __name__ == "__main__":
    unittest.main()
