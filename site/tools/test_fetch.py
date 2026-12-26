# SPDX-License-Identifier: GPL-3.0-only
import filecmp
import hashlib
import os
import subprocess
import sys
import tempfile
import unittest

FETCH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fetch.py")
NEX = b"\x00nex bytes\xff"
SUPPORTED = b"# Supported\n\nText.\n"


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


class FetchTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        t = self.tmp.name
        self.src = os.path.join(t, "src")
        self.assets = os.path.join(t, "assets")
        self.out = os.path.join(t, "out")
        os.makedirs(self.src)
        os.makedirs(self.assets)
        write(os.path.join(self.src, "docs/manual/images/a.png"), b"\x89PNG a")
        write(os.path.join(self.src, "docs/manual/images/b.svg"), b"<svg/>")
        write(os.path.join(self.src, "docs/logo/nextbox.svg"), b"<svg/>")
        self.chapter("00-index.md", b"# Index\n")
        self.chapter("03-first-steps.md", b"# First\r\nsteps \xc3\xa9\n")
        self.chapter("synthesis-basics.md", b"# Synth\n")
        self.add_assets()

    def chapter(self, name, data):
        write(os.path.join(self.src, "docs/manual", name), data)

    def add_assets(self, skip=(), archive="nextbox-v9.9.9-source.tar.gz", sha=None):
        files = {
            "nextbox-installer.nex": NEX,
            "nextbox-installer.nex.sha256": (sha or hashlib.sha256(NEX).hexdigest()).encode()
            + b"  nextbox-installer.nex\n",
            "nextbox-manual.pdf": b"%PDF",
            "SUPPORTED.md": SUPPORTED,
            archive: b"tar",
        }
        for n, d in files.items():
            if n not in skip:
                write(os.path.join(self.assets, n), d)

    def run_fetch(self, *extra, version="v9.9.9"):
        return subprocess.run(
            [sys.executable, "-I", FETCH, "--src", self.src, "--assets", self.assets,
             "--version", version, "--out", self.out, *extra],
            capture_output=True, text=True)

    def test_chapters_renamed_byte_identical(self):
        r = self.run_fetch()
        self.assertEqual(r.returncode, 0, r.stderr)
        m = os.path.join(self.src, "docs/manual")
        for src, dst in [("00-index.md", "_index.md"), ("03-first-steps.md", "first-steps.md"),
                         ("synthesis-basics.md", "synthesis-basics.md")]:
            self.assertTrue(filecmp.cmp(os.path.join(m, src),
                            os.path.join(self.out, "content/manual", dst), shallow=False), dst)
        for image in ("a.png", "b.svg"):
            self.assertTrue(filecmp.cmp(os.path.join(m, "images", image),
                            os.path.join(self.out, "static/manual/images", image), shallow=False), image)
        self.assertTrue(filecmp.cmp(os.path.join(self.src, "docs/logo/nextbox.svg"),
                        os.path.join(self.out, "static/logo/nextbox.svg"), shallow=False))

    def test_header_image_copied_when_present(self):
        write(os.path.join(self.src, "docs/images/nextbox-hero.jpg"), b"\xff\xd8jpeg")
        r = self.run_fetch()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertTrue(filecmp.cmp(os.path.join(self.src, "docs/images/nextbox-hero.jpg"),
                        os.path.join(self.out, "static/images/nextbox-hero.jpg"), shallow=False))

    def test_header_image_optional(self):
        r = self.run_fetch()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.out, "static/images/nextbox-hero.jpg")))

    def test_name_collision_fails(self):
        self.chapter("04-keys.md", b"a")
        self.chapter("keys.md", b"b")
        r = self.run_fetch()
        self.assertEqual(r.returncode, 1)
        self.assertIn("manual: keys.md twice", r.stderr)

    def test_assets_copied_and_supported_page(self):
        r = self.run_fetch()
        self.assertEqual(r.returncode, 0, r.stderr)
        for n in ["nextbox-installer.nex", "nextbox-installer.nex.sha256", "nextbox-manual.pdf",
                  "SUPPORTED.md", "nextbox-v9.9.9-source.tar.gz"]:
            self.assertTrue(filecmp.cmp(os.path.join(self.assets, n),
                            os.path.join(self.out, "release", n), shallow=False), n)
        self.assertFalse(os.path.exists(os.path.join(self.out, "static/download")))
        with open(os.path.join(self.out, "content/supported.md"), "rb") as f:
            page = f.read()
        head = b'---\ntitle: "What is supported"\nurl: /supported/\n---\n'
        self.assertTrue(page.startswith(head))
        self.assertTrue(page.endswith(SUPPORTED))
        self.assertEqual(page, head + SUPPORTED)

    def test_bad_sha_fails(self):
        self.add_assets(sha=hashlib.sha256(b"other").hexdigest())
        r = self.run_fetch()
        self.assertEqual(r.returncode, 1)
        self.assertIn("SHA-256 does not match", r.stderr)

    def test_missing_asset_fails_unless_preview(self):
        os.remove(os.path.join(self.assets, "nextbox-manual.pdf"))
        r = self.run_fetch()
        self.assertEqual(r.returncode, 1)
        self.assertIn("assets: nextbox-manual.pdf missing", r.stderr)
        r = self.run_fetch("--preview")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertTrue(os.path.isfile(os.path.join(self.out, "release/nextbox-installer.nex")))
        self.assertFalse(os.path.exists(os.path.join(self.out, "release/nextbox-manual.pdf")))

    def test_source_archive_names_the_version(self):
        for f in os.listdir(self.assets):
            os.remove(os.path.join(self.assets, f))
        self.add_assets(archive="nextbox-v9.9.8-source.tar.gz")
        r = self.run_fetch()
        self.assertEqual(r.returncode, 1)
        self.assertIn("nextbox-v9.9.9-source.tar.gz", r.stderr)
        self.assertEqual(self.run_fetch("--preview").returncode, 0)
        write(os.path.join(self.assets, "nextbox-v9.9.9-source.tar.gz"), b"tar")
        r = self.run_fetch()
        self.assertEqual(r.returncode, 1)
        self.assertIn("assets: 2 source archives", r.stderr)

    CHANGELOG = (b"# What's new\n\nIntro.\n\n## Unreleased\n\n- Soon.\n\n## v9.9.10 (2026-02-02)\n\n- Ten.\n\n"
                 b"## v9.9.9 (2026-01-02)\n\n- Nine, \xc3\xa9.\n\n## v9.9.8 (2026-01-01)\n\n- Eight.\n")
    HEAD = b'---\ntitle: "What\'s new"\nurl: /whats-new/\n---\n'

    def test_whats_new_from_the_version_down(self):
        write(os.path.join(self.src, "CHANGELOG.md"), self.CHANGELOG)
        r = self.run_fetch()
        self.assertEqual(r.returncode, 0, r.stderr)
        with open(os.path.join(self.out, "content/whats-new.md"), "rb") as f:
            page = f.read()
        self.assertEqual(page, self.HEAD + b"# What's new\n\nIntro.\n\n## v9.9.9 (2026-01-02)\n\n- Nine, \xc3\xa9.\n\n"
                         b"## v9.9.8 (2026-01-01)\n\n- Eight.\n")

    def test_whats_new_whole_in_a_preview(self):
        write(os.path.join(self.src, "CHANGELOG.md"), self.CHANGELOG)
        r = self.run_fetch("--preview", version="v9.9.9-3-gabcdef0")
        self.assertEqual(r.returncode, 0, r.stderr)
        with open(os.path.join(self.out, "content/whats-new.md"), "rb") as f:
            self.assertEqual(f.read(), self.HEAD + self.CHANGELOG)

    def test_whats_new_optional(self):
        r = self.run_fetch()                                # no CHANGELOG.md (a release from before it)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.out, "content/whats-new.md")))
        write(os.path.join(self.src, "CHANGELOG.md"), self.CHANGELOG.replace(b"v9.9.9 ", b"v9.9.7 "))
        r = self.run_fetch()                                # no section for the version
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.out, "content/whats-new.md")))

    def test_out_emptied_first(self):
        write(os.path.join(self.out, "stale/old.txt"), b"x")
        r = self.run_fetch()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.out, "stale")))


if __name__ == "__main__":
    unittest.main()
