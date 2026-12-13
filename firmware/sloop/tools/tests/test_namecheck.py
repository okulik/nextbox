# SPDX-License-Identifier: GPL-3.0-only
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import namecheck  # noqa: E402

HOME_C = os.path.join(HERE, "..", "..", "next", "home.c")


def blob(*texts):
    return b"\0".join(t.encode() for t in texts) + b"\0\x01\x02ab\x03"


class NamecheckTest(unittest.TestCase):
    def test_clean_passes(self):
        blobs = {"app": blob("NEXTBOX", "C:/NEXTBOX/SONGS")}
        self.assertEqual(namecheck.check(["dist/nextbox-installer.nex"], blobs), [])

    def test_string_with_sloop_fails(self):
        for text in ("NEXTBOX SLOOP", "/tmp/nextboxd-sloop.log", "Sloop"):
            faults = namecheck.check([], {"app.nex": blob("fine", text)})
            self.assertEqual(faults, ["STRING: app.nex: " + text])

    def test_about_lines_allowed(self):
        self.assertEqual(namecheck.check([], {"app.nex": blob(*namecheck.ALLOWED)}), [])

    def test_about_line_inside_longer_string_fails(self):
        for text in (namecheck.ALLOWED[0] + " X", "X" + namecheck.ALLOWED[1]):
            self.assertEqual(len(namecheck.check([], {"a": blob(text)})), 1)

    def test_slnx_string_fails(self):
        for text in ("SLNX", "slnx.h"):
            self.assertEqual(namecheck.check([], {"a": blob(text)}), ["STRING: a: " + text])

    def test_name_with_sloop_fails(self):
        self.assertEqual(namecheck.check(["dist/nextbox-sloop.nex"], {}), ["NAME: dist/nextbox-sloop.nex"])

    def test_name_checks_base_name_only(self):
        self.assertEqual(namecheck.check(["/home/sloop/dist/nextbox.nex"], {}), [])

    def test_names_only_not_scanned(self):
        import tempfile

        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "SUPPORTED.md")
            with open(p, "wb") as f:
                f.write(b"based on sloop\n")
            self.assertEqual(namecheck.main(["--names", p]), 0)
            self.assertEqual(namecheck.main(["--strings", p]), 1)

    def test_need_names_fails_when_empty(self):
        import tempfile

        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "a.bin")
            with open(p, "wb") as f:
                f.write(b"abcd")
            self.assertEqual(namecheck.main(["--strings", p]), 0)
            self.assertEqual(namecheck.main(["--need-names", "--strings", p]), 1)
            self.assertEqual(namecheck.main(["--need-names", "--names", "--strings", p]), 1)
            self.assertEqual(namecheck.main(["--need-names", "--names", p, "--strings", p]), 0)

    def test_short_runs_ignored(self):
        self.assertEqual(namecheck.strings(b"ab\0abcd\x01xyz\0hello"), ["abcd", "hello"])

    def test_allowed_matches_home_c(self):
        with open(HOME_C, encoding="utf-8") as f:
            literals = set(re.findall(r'"([^"\n]*)"', f.read()))
        for line in namecheck.ALLOWED:
            self.assertIn(line, literals)


if __name__ == "__main__":
    unittest.main()
