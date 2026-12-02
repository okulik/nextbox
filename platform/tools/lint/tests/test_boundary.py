# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import tempfile
import unittest

from boundary import main


class BoundaryTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.root = self._tmp.name

    def write(self, rel, data, mode="w"):
        path = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, mode) as f:
            f.write(data)
        return path

    def run_check(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = main(list(args))
        return rc, out.getvalue()

    def test_include_reaching_forbidden_fails(self):
        p = self.write("a.c", '#include <stdio.h>\n#include "../../forbidden/x.h"\n')
        rc, out = self.run_check("--forbid", "forbidden/", self.root)
        self.assertEqual(rc, 1)
        self.assertIn(p + ":2: reaches forbidden/", out)

    def test_makefile_path_fails(self):
        p = self.write("Makefile", "all:\n\tcc forbidden/x.c\n")
        rc, out = self.run_check("--forbid", "forbidden/", self.root)
        self.assertEqual(rc, 1)
        self.assertIn(p + ":2:", out)

    def test_python_path_fails(self):
        p = self.write("t.py", "import sys\nsys.path.append('forbidden/lib')\n")
        rc, out = self.run_check("--forbid", "forbidden/", self.root)
        self.assertEqual(rc, 1)
        self.assertIn(p + ":2:", out)

    def test_markdown_skipped(self):
        self.write("README.md", "see forbidden/ for more\n")
        self.assertEqual(self.run_check("--forbid", "forbidden/", self.root), (0, ""))

    def test_binary_skipped(self):
        self.write("blob.bin", b"\x00forbidden/\n", mode="wb")
        self.assertEqual(self.run_check("--forbid", "forbidden/", self.root), (0, ""))

    def test_clean_tree_ok(self):
        self.write("a.c", "int x;\n")
        self.write("sub/b.py", "x = 1\n")
        self.assertEqual(self.run_check("--forbid", "forbidden/", self.root), (0, ""))

    def test_several_forbid_strings(self):
        a = self.write("a.c", "#include <one/x.h>\n")
        b = self.write("sub/b.c", "#include <two/y.h>\n")
        rc, out = self.run_check("--forbid", "one/", "--forbid", "two/", self.root)
        self.assertEqual(rc, 1)
        self.assertIn(a + ":1: reaches one/", out)
        self.assertIn(b + ":1: reaches two/", out)

    def test_form_feed_keeps_line_numbers(self):
        p = self.write("a.c", "int a;\n\x0c\n#include <forbidden/x.h>\n")
        rc, out = self.run_check("--forbid", "forbidden/", self.root)
        self.assertIn(p + ":3: reaches", out)

    RX = r"\b(from|import)\s+forbidden\.[A-Za-z_]"

    def test_regex_sentence_ending_passes(self):
        self.write("a.c", "/* see the other tree. */\n// ends with forbidden.\n")
        self.assertEqual(self.run_check("--forbid-re", self.RX, self.root), (0, ""))

    def test_regex_from_import_fails(self):
        p = self.write("a.py", "from forbidden.mod import x\n")
        rc, out = self.run_check("--forbid-re", self.RX, self.root)
        self.assertEqual(rc, 1)
        self.assertIn(p + ":1: reaches", out)

    def test_regex_plain_import_fails(self):
        p = self.write("a.py", "import forbidden.mod\n")
        rc, out = self.run_check("--forbid-re", self.RX, self.root)
        self.assertEqual(rc, 1)
        self.assertIn(p + ":1:", out)

    def test_bad_regex_is_error(self):
        rc, out = self.run_check("--forbid-re", "(", self.root)
        self.assertEqual(rc, 2)

    def test_missing_dir_is_error(self):
        rc, out = self.run_check("--forbid", "forbidden/", os.path.join(self.root, "nope"))
        self.assertEqual(rc, 2)
        self.assertIn("not a directory", out)


if __name__ == "__main__":
    unittest.main()
