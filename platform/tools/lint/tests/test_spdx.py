# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import tempfile
import unittest

from spdx import main


class SpdxTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.root = self._tmp.name

    def write(self, rel, text, mode="w"):
        path = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, mode) as f:
            f.write(text)
        return path

    def run_check(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = main(list(args))
        return rc, out.getvalue()

    def areas(self):
        plat, mod = os.path.join(self.root, "plat"), os.path.join(self.root, "mod")
        return ["--area", plat + "=MIT", "--area", mod + "=GPL-3.0-only"]

    def test_mit_in_platform_ok(self):
        p = self.write("plat/a.c", "/* SPDX-License-Identifier: MIT */\nint x;\n")
        rc, out = self.run_check(*self.areas(), "--default", "GPL-3.0-only", p)
        self.assertEqual((rc, out), (0, ""))

    def test_gpl_in_platform_fails(self):
        p = self.write("plat/a.c", "/* SPDX-License-Identifier: GPL-3.0-only */\n")
        rc, out = self.run_check(*self.areas(), "--default", "GPL-3.0-only", p)
        self.assertEqual(rc, 1)
        self.assertIn(p, out)
        self.assertIn("expected MIT", out)
        self.assertIn("found GPL-3.0-only", out)

    def test_mit_in_module_fails(self):
        p = self.write("mod/a.py", "# SPDX-License-Identifier: MIT\n")
        rc, out = self.run_check(*self.areas(), "--default", "GPL-3.0-only", p)
        self.assertEqual(rc, 1)
        self.assertIn("expected GPL-3.0-only, found MIT", out)

    def test_default_area_gpl(self):
        ok = self.write("top.py", "# SPDX-License-Identifier: GPL-3.0-only\n")
        bad = self.write("top2.py", "# SPDX-License-Identifier: MIT\n")
        self.assertEqual(self.run_check(*self.areas(), "--default", "GPL-3.0-only", ok)[0], 0)
        self.assertEqual(self.run_check(*self.areas(), "--default", "GPL-3.0-only", bad)[0], 1)

    def test_shebang_then_spdx_ok(self):
        p = self.write("plat/run", "#!/bin/sh\n# SPDX-License-Identifier: MIT\necho hi\n")
        rc, out = self.run_check("--default", "MIT", p)
        self.assertEqual((rc, out), (0, ""))

    def test_shebang_file_without_extension_checked(self):
        p = self.write("plat/run", "#!/bin/sh\necho hi\n")
        rc, out = self.run_check("--default", "MIT", p)
        self.assertEqual(rc, 1)
        self.assertIn("found none", out)

    def test_spdx_on_line_6_fails(self):
        p = self.write("plat/a.py", "\n\n\n\n\n# SPDX-License-Identifier: MIT\n")
        rc, out = self.run_check("--default", "MIT", p)
        self.assertEqual(rc, 1)
        self.assertIn("found none", out)

    def test_spdx_on_line_5_ok(self):
        p = self.write("plat/a.py", "\n\n\n\n# SPDX-License-Identifier: MIT\n")
        self.assertEqual(self.run_check("--default", "MIT", p)[0], 0)

    def test_missing_fails(self):
        p = self.write("plat/a.h", "int x;\n")
        rc, out = self.run_check("--default", "MIT", p)
        self.assertEqual(rc, 1)
        self.assertEqual(out, "%s: expected MIT, found none\n" % p)

    def test_makefile_hash_style_ok(self):
        a = self.write("plat/Makefile", "# SPDX-License-Identifier: MIT\nall:\n")
        b = self.write("plat/x.mk", "# SPDX-License-Identifier: MIT\n")
        c = self.write("plat/x.Dockerfile", "# SPDX-License-Identifier: MIT\nFROM x\n")
        d = self.write("plat/gdbinit", "# SPDX-License-Identifier: MIT\n")
        self.assertEqual(self.run_check("--default", "MIT", a, b, c, d)[0], 0)

    def test_json_and_md_and_binary_skipped(self):
        a = self.write("plat/a.json", "{}\n")
        b = self.write("plat/a.md", "# hi\n")
        c = self.write("plat/a.nex", b"\x00\x01\x02\xff", mode="wb")
        d = self.write("plat/Z88DK_IMAGE", "image:1\n")
        rc, out = self.run_check("--default", "MIT", a, b, c, d)
        self.assertEqual((rc, out), (0, ""))

    def test_vendored_dir_skipped(self):
        p = self.write("mod/" + "third" + "_party/x/a.c", "int x;\n")
        rc, out = self.run_check(*self.areas(), "--default", "GPL-3.0-only", p)
        self.assertEqual((rc, out), (0, ""))

    def test_longest_prefix_wins(self):
        p = self.write("a/b/x.py", "# SPDX-License-Identifier: GPL-3.0-only\n")
        q = self.write("a/y.py", "# SPDX-License-Identifier: MIT\n")
        a, ab = os.path.join(self.root, "a"), os.path.join(self.root, "a", "b")
        rc, out = self.run_check("--area", a + "=MIT", "--area", ab + "=GPL-3.0-only", "--default", "X", p, q)
        self.assertEqual((rc, out), (0, ""))

    def test_area_prefix_is_a_directory_boundary(self):
        p = self.write("platform2/x.py", "# SPDX-License-Identifier: GPL-3.0-only\n")
        rc, _ = self.run_check("--area", os.path.join(self.root, "platform") + "=MIT", "--default", "GPL-3.0-only", p)
        self.assertEqual(rc, 0)

    def test_files_from(self):
        p = self.write("plat/a.c", "int x;\n")
        lst = self.write("list.txt", p + "\n\n")
        rc, out = self.run_check("--default", "MIT", "--files-from", lst)
        self.assertEqual(rc, 1)
        self.assertIn("found none", out)


if __name__ == "__main__":
    unittest.main()
