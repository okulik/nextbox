# SPDX-License-Identifier: GPL-3.0-only
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "maincopy.py")
MAIN = os.path.join(HERE, "..", "..", "next", "main.c")
COPY = os.path.join(HERE, "..", "shots", "shot_draw.c")


def run(main, copy):
    return subprocess.run([sys.executable, TOOL, main, copy], capture_output=True, text=True)


class MainCopy(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.main = os.path.join(self.dir, "main.c")
        self.copy = os.path.join(self.dir, "shot_draw.c")
        shutil.copy(MAIN, self.main)
        shutil.copy(COPY, self.copy)

    def tearDown(self):
        shutil.rmtree(self.dir)

    def edit(self, path, old, new):
        with open(path) as f:
            text = f.read()
        self.assertEqual(text.count(old), 1, old)
        with open(path, "w") as f:
            f.write(text.replace(old, new))

    def test_the_copy_matches(self):
        r = run(MAIN, COPY)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_a_line_of_main_changed_fails(self):
        self.edit(self.main, "        keys_hold(k, now);\n", "        keys_hold(k, (uint16_t)(now + 1));\n")
        r = run(self.main, self.copy)
        self.assertEqual(r.returncode, 1)
        self.assertIn("keys", r.stdout)

    def test_the_main_loop_is_checked(self):
        self.edit(self.main, "        follow_sel();\n        switched();", "        switched();\n        follow_sel();")
        r = run(self.main, self.copy)
        self.assertEqual(r.returncode, 1)
        self.assertIn("main_frame", r.stdout)

    def test_comments_and_spaces_do_not_count(self):
        self.edit(self.main, "        keys_hold(k, now);\n", "        /* a note */ keys_hold( k,\n  now ) ;\n")
        r = run(self.main, self.copy)
        self.assertEqual(r.returncode, 0, r.stdout)

    def test_a_listed_difference_must_be_in_main(self):
        self.edit(self.main, "    ZXN_WRITE_MMU6(mb_bulk[0]);\n", "")
        r = run(self.main, self.copy)
        self.assertEqual(r.returncode, 1)
        self.assertIn("slots", r.stdout)

    def test_a_function_gone_from_the_copy_fails(self):
        with open(self.copy) as f:
            text = f.read()
        with open(self.copy, "w") as f:
            f.write(re.sub(r"\bdeltap\b", "deltap2", text, count=0))
        r = run(self.main, self.copy)
        self.assertEqual(r.returncode, 1)
        self.assertIn("deltap", r.stdout)

    def test_a_new_function_of_main_must_be_named(self):
        """Every function of main.c is in the list, copied or not: a new one fails until the copy is looked at"""
        mark = "/* ---- the file job ---- */\n"
        self.edit(self.main, mark, "static void spare(void)\n{\n}\n\n" + mark)
        r = run(self.main, self.copy)
        self.assertEqual(r.returncode, 1)
        self.assertIn("spare", r.stdout)


if __name__ == "__main__":
    unittest.main()
