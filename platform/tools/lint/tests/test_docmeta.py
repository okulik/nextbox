# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import tempfile
import unittest

from docmeta import faults, main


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
            "the SLNX v4 mailbox",
            "the slnx.h header",
            "run make sloop-test",
            "make sloop-next-test",
            "make sloop-golden-song",
            "make sloop-bench-cross",
            "make sloop-font-force",
            "the host test test_sloop_files",
        ):
            with self.subTest(line=line):
                self.assertTrue(faults(line), line)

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
            "SLOOP on the Next",
            "rows 0-31",
            "the planner",
        ):
            with self.subTest(line=line):
                self.assertEqual(faults(line), [], line)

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

    def test_main_missing_file(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(main(["/nonexistent/x.md"]), 1)
        self.assertIn("/nonexistent/x.md:1:", out.getvalue())


if __name__ == "__main__":
    unittest.main()
