# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import re
import tempfile
import unittest

from docmeta import faults, main

# The caller's old names, as a module would pass them with --forbid-re (here the platform's own test id).
FORBID = [r"(?i)\btestfw-(test|next)\b", r"(?i)\btest_testfw_"]
EXTRA = [re.compile(x) for x in FORBID]


class DocmetaTests(unittest.TestCase):
    def test_flagged_lines(self):
        for line in (
            "Plan 6 added the screen",
            "since milestone 5a it works",
            "see spec row 244",
            "the owner checks at O2",
            "done in T8",
            "it no longer reads the folder",
            "the owner chose the colours",
            "the target was renamed",
            "the files were moved",
            "it has been replaced",
            "it used to scroll",
            "previously the app",
            "formerly the app",
            "since plan 4",
            "since v0.5",
            "tasks 3 and 4",
        ):
            with self.subTest(line=line):
                self.assertTrue(faults(line), line)

    def test_forbid_re_flags_the_callers_names(self):
        for line in ("run make testfw-test", "make TESTFW-NEXT", "the host test test_testfw_files"):
            with self.subTest(line=line):
                self.assertEqual(faults(line), [], line)
                self.assertTrue(faults(line, EXTRA), line)
        self.assertEqual(faults("make testfw-bench", EXTRA), [])

    def test_clean_lines(self):
        for line in (
            "PAL_T1 is the first palette entry",
            "built with -O2",
            "the status line is row 30",
            "the file is replaced only by a whole copy",
            "FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX",
            "tested on the KS3",
            "make fm1-test runs test_fm1_files",
            "the NBNX v5 mailbox",
            "TESTFW on the Next",
            "since 2 s with no key",
            "rows 0-31",
            "the planner",
        ):
            with self.subTest(line=line):
                self.assertEqual(faults(line, EXTRA), [], line)

    def test_case_sensitive_checkpoint_names(self):
        self.assertEqual(faults("t8 is lower case"), [])
        self.assertTrue(faults("O3 is a checkpoint"))

    def test_main_reports_path_line_and_pattern(self):
        with tempfile.TemporaryDirectory() as d:
            good = os.path.join(d, "good.md")
            bad = os.path.join(d, "bad.md")
            with open(good, "w") as f:
                f.write("# Good\n\nIt runs.\n")
            with open(bad, "w") as f:
                f.write("# Bad\n\nIt runs.\nIt no longer runs.\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(main([good]), 0)
                self.assertEqual(main([good, bad]), 1)
            text = out.getvalue()
            self.assertIn(bad + ":4: ", text)
            self.assertIn("no longer", text)
            self.assertNotIn(good, text)

    def test_main_forbid_re(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "old.md")
            with open(path, "w") as f:
                f.write("# Old\n\nRun make TestFW-test.\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(main([path]), 0)
                self.assertEqual(main(["--forbid-re", FORBID[0], "--forbid-re", FORBID[1], path]), 1)
                self.assertEqual(main(["--forbid-re", "(", path]), 2)
            self.assertIn(path + ":3: " + FORBID[0], out.getvalue())
            self.assertIn("bad --forbid-re", out.getvalue())

    def test_main_missing_file(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(main(["/nonexistent/x.md"]), 1)
        self.assertIn("/nonexistent/x.md:1:", out.getvalue())


if __name__ == "__main__":
    unittest.main()
