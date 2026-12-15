# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import tempfile
import unittest

from linkcheck import links, main


def run(files):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = main(files)
    return rc, out.getvalue()


class LinkcheckTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        os.makedirs(os.path.join(self.root, "sub", "images"))
        for p in ("a.md", "sub/b.md", "sub/images/x.png", "sp ace.md"):
            with open(os.path.join(self.root, p), "w") as f:
                f.write("x\n")

    def doc(self, name, text):
        path = os.path.join(self.root, name)
        with open(path, "w") as f:
            f.write(text)
        return path

    def test_links_resolve(self):
        good = self.doc(
            "sub/c.md",
            "[a](../a.md) [b](b.md#sec) ![x](images/x.png \"title\") [s](<../sp ace.md>) [e](../sp%20ace.md)\n",
        )
        self.assertEqual(run([good]), (0, ""))

    def test_missing_file_names_file_and_line(self):
        bad = self.doc("sub/d.md", "ok [a](../a.md)\n\nsee [gone](nope.md) and [also](../zzz.md#x)\n")
        rc, out = run([bad])
        self.assertEqual(rc, 1)
        self.assertIn("%s:3: nope.md" % bad, out)
        self.assertIn("%s:3: ../zzz.md" % bad, out)
        self.assertNotIn(":1:", out)

    def test_image_path_fails_the_same_way(self):
        bad = self.doc("sub/e.md", "![shot](images/missing.png)\n")
        rc, out = run([bad])
        self.assertEqual(rc, 1)
        self.assertIn("%s:1: images/missing.png" % bad, out)

    def test_skipped(self):
        doc = self.doc(
            "f.md",
            "[x](#x) [w](https://example.com/nope) [m](mailto:a@b.c) [h](http://x/y)\n"
            "```\n[in a fence](nope.md)\n```\n`[in code](nope.md)`\n",
        )
        self.assertEqual(run([doc]), (0, ""))

    def test_directory_target_and_unreadable_file(self):
        doc = self.doc("g.md", "[d](sub/)\n")
        self.assertEqual(run([doc]), (0, ""))
        rc, out = run([os.path.join(self.root, "none.md")])
        self.assertEqual(rc, 1)
        self.assertIn("none.md:1:", out)

    def test_links_lines(self):
        self.assertEqual(links("a [b](c.md) ![d](e.png)\n[f](g.md#h)"), [(1, "c.md"), (1, "e.png"), (2, "g.md")])


if __name__ == "__main__":
    unittest.main()
