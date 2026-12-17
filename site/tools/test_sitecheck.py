# SPDX-License-Identifier: GPL-3.0-only
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
RELEASES = "https://github.com/okulik/nextbox/releases/download/"


def check(files, *extra):
    d = tempfile.mkdtemp()
    for rel, text in files.items():
        p = os.path.join(d, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as f:
            f.write(text)
    r = subprocess.run([sys.executable, os.path.join(HERE, "sitecheck.py"), d, *extra],
                       capture_output=True, text=True)
    return r.returncode, r.stdout


class SitecheckTest(unittest.TestCase):
    def test_good_site_passes(self):
        code, out = check({
            "index.html": '<a href="/two/#a">x</a><a href="#">t</a><link href="/s.css">',
            "two/index.html": '<h2 id="a">A</h2>', "s.css": ""})
        self.assertEqual(code, 0, out)
        self.assertIn("sitecheck: 2 pages, 3 links, OK", out)

    def test_missing_page(self):
        code, out = check({"index.html": '<a href="/two/">x</a>'})
        self.assertEqual(code, 1)
        self.assertIn("index.html: /two/: no file", out)

    def test_missing_anchor(self):
        code, out = check({"index.html": '<a href="/two/#nope">x</a>',
                           "two/index.html": '<h2 id=a>A</h2>'})
        self.assertEqual(code, 1)
        self.assertIn("no anchor", out)

    def test_unquoted_relative(self):
        code, out = check({"one/index.html": '<a href=../two/#a>x</a>',
                           "two/index.html": '<h2 id=a>A</h2>'})
        self.assertEqual(code, 0, out)

    def test_own_base_is_internal(self):
        code, out = check({"index.html": '<a href="https://nextbox.nisdom.com/three/">x</a>'})
        self.assertEqual(code, 1)
        self.assertIn("no file", out)

    def test_external_skipped(self):
        code, out = check({"index.html": '<a href="https://example.com/x">x</a>'})
        self.assertEqual(code, 0, out)

    def test_forbidden(self):
        code, out = check({"index.html": '<a href="https://nisdom.com/x">x</a>'}, "--forbid", "//nisdom.com")
        self.assertEqual(code, 1)
        self.assertIn("index.html: https://nisdom.com/x: forbidden", out)
        for ref in ["https://nextbox.nisdom.com/", "https://github.com/okulik/nextbox/releases"]:
            code, out = check({"index.html": '<a href="%s">x</a>' % ref}, "--forbid", "//nisdom.com")
            self.assertEqual(code, 0, ref + ": " + out)

    def test_release_links(self):
        d = tempfile.mkdtemp()
        with open(os.path.join(d, "a.nex"), "w") as f:
            f.write("nex")
        flags = ("--release-url", RELEASES + "v9.9.9/", "--release-files", d)
        code, out = check({"index.html": '<a href="%sv9.9.9/a.nex">x</a>' % RELEASES}, *flags)
        self.assertEqual(code, 0, out)
        for ref in [RELEASES + "v9.9.9/b.nex", RELEASES + "v9.9.8/a.nex"]:
            code, out = check({"index.html": '<a href="%s">x</a>' % ref}, *flags)
            self.assertEqual(code, 1, ref)
            self.assertIn("index.html: %s: not a release file" % ref, out)

    def test_release_links_in_other_forms(self):
        # Any spelling that reaches the repo's release files must be the tag's own URL for one of its files
        d = tempfile.mkdtemp()
        with open(os.path.join(d, "a.nex"), "w") as f:
            f.write("nex")
        flags = ("--release-url", RELEASES + "v9.9.9/", "--release-files", d)
        for ref in ["http://github.com/okulik/nextbox/releases/download/v9.9.9/a.nex",
                    "//github.com/okulik/nextbox/releases/download/v9.9.9/a.nex",
                    "https://github.com/okulik/nextbox/releases/latest/download/a.nex",
                    "http://github.com/okulik/nextbox/releases/latest/download/a.nex",
                    "//github.com/okulik/nextbox/releases/latest/download/a.nex",
                    "https://GitHub.com/okulik/nextbox/releases/download/v9.9.9/a.nex",
                    "https://www.github.com/okulik/nextbox/releases/download/v9.9.9/a.nex",
                    "https://github.com:443/okulik/nextbox/releases/download/v9.9.9/a.nex",
                    "https://github.com/OKULIK/NEXTBOX/releases/download/v9.9.9/a.nex",
                    " https://github.com/okulik/nextbox/releases/latest/download/a.nex",
                    RELEASES + "v9.9.9/a.nex?x=1", RELEASES + "v9.9.9/a.nex#x"]:
            code, out = check({"index.html": '<a href="%s">x</a>' % ref}, *flags)
            self.assertEqual(code, 1, ref)
            self.assertIn("index.html: %s: not a release file" % ref, out)

    def test_release_pages_are_not_files(self):
        # The release's page and the list of releases are links like any other
        d = tempfile.mkdtemp()
        flags = ("--release-url", RELEASES + "v9.9.9/", "--release-files", d)
        for ref in ["https://github.com/okulik/nextbox/releases/tag/v9.9.9",
                    "https://github.com/okulik/nextbox/releases/latest", "https://github.com/okulik/nextbox"]:
            code, out = check({"index.html": '<a href="%s">x</a>' % ref}, *flags)
            self.assertEqual(code, 0, ref + ": " + out)

    def test_release_flags_together(self):
        d = tempfile.mkdtemp()
        for flags in [("--release-url", RELEASES + "v9.9.9/"), ("--release-files", d)]:
            code, _ = check({"index.html": ""}, *flags)
            self.assertEqual(code, 2, flags)

    def test_img_src_missing(self):
        code, out = check({"index.html": '<img src=/i.png>'})
        self.assertEqual(code, 1)
        self.assertIn("index.html: /i.png: no file", out)

    def test_percent_encoded_path_and_fragment(self):
        code, out = check({"index.html": '<a href="/a%20b/#x%20y">x</a>',
                           "a b/index.html": '<h2 id="x y">A</h2>'})
        self.assertEqual(code, 0, out)

    def test_a_name_is_a_target(self):
        code, out = check({"index.html": '<a href="/two/#x">x</a>',
                           "two/index.html": '<a name="x"></a>'})
        self.assertEqual(code, 0, out)

    def test_script_and_source_refs(self):
        code, out = check({"index.html": '<script src=/a.js></script><source src=/b.mp4>'})
        self.assertEqual(code, 1)
        self.assertIn("index.html: /a.js: no file", out)
        self.assertIn("index.html: /b.mp4: no file", out)

    def test_relative_resolves_against_the_page(self):
        files = {"manual/a/index.html": '<a href=../b/>x</a>', "manual/b/index.html": "",
                 "manual/a/c/index.html": '<a href=../b/>x</a>'}
        code, out = check(files)
        self.assertEqual(code, 1)
        self.assertNotIn("manual/a/index.html", out)
        self.assertIn("manual/a/c/index.html: ../b/: no file", out)


if __name__ == "__main__":
    unittest.main()
