# SPDX-License-Identifier: GPL-3.0-only
import contextlib
import io
import os
import re
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import indexnow  # noqa: E402

BASE = "https://nextbox.nisdom.com/"
SITEMAP = ('<?xml version="1.0" encoding="utf-8" standalone="yes"?><urlset '
           'xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">%s</urlset>')


class IndexNowTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.site = self.tmp.name
        self.files = {"": b"home", "manual/": b"manual", "manual/keys/": b"keys"}
        for rel, data in self.files.items():
            os.makedirs(os.path.join(self.site, rel), exist_ok=True)
            with open(os.path.join(self.site, rel, "index.html"), "wb") as f:
                f.write(data)
        self.sitemap(["manual/keys/", "manual/", ""])

    def tearDown(self):
        self.tmp.cleanup()

    def sitemap(self, rels, base=BASE):
        with open(os.path.join(self.site, "sitemap.xml"), "w") as f:
            f.write(SITEMAP % "".join("<url><loc>%s%s</loc></url>" % (base, r) for r in rels))

    def live(self, served):
        return lambda url: served.get(url)

    def test_unchanged_pages_left_out(self):
        served = {BASE + r: d for r, d in self.files.items()}
        self.assertEqual(indexnow.changed(self.site, BASE, self.live(served)), [])

    def test_changed_and_new_pages_in_sitemap_order(self):
        served = {BASE: b"home", BASE + "manual/keys/": b"old keys"}  # /manual/ is new: the live site has none
        self.assertEqual(indexnow.changed(self.site, BASE, self.live(served)),
                         [BASE + "manual/keys/", BASE + "manual/"])

    def test_live_site_unreadable_means_every_page(self):
        self.assertEqual(len(indexnow.changed(self.site, BASE, lambda url: None)), 3)

    def test_sitemap_off_base_is_an_error(self):
        self.sitemap(["manual/"], base="https://example.com/")
        with self.assertRaises(ValueError):
            indexnow.changed(self.site, BASE, lambda url: None)

    def test_live_sitemap(self):
        sitemap = (SITEMAP % "<url><loc>%smanual/</loc></url><url><loc>%s</loc></url>" % (BASE, BASE)).encode()
        self.assertEqual(indexnow.live(BASE, self.live({BASE + "sitemap.xml": sitemap})), [BASE + "manual/", BASE])
        with self.assertRaises(OSError):
            indexnow.live(BASE, lambda url: None)

    def submit(self, urls, answer):
        sent = []

        def send(body):
            sent.append(body)
            return answer
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = indexnow.submit("k3y", BASE, urls, send)
        return code, sent, out.getvalue() + err.getvalue()

    def test_submit_body(self):
        code, sent, out = self.submit([BASE + "manual/"], (202, "Accepted"))
        self.assertEqual(code, 0)
        self.assertEqual(sent, [{"host": "nextbox.nisdom.com", "key": "k3y",
                                 "keyLocation": BASE + "indexnow.txt", "urlList": [BASE + "manual/"]}])
        self.assertIn("1 page submitted (202 Accepted)", out)

    def test_submit_nothing(self):
        code, sent, out = self.submit([], (200, "OK"))
        self.assertEqual((code, sent), (0, []))
        self.assertIn("nothing to submit", out)

    def test_submit_refused(self):
        code, _, out = self.submit([BASE], (403, "Forbidden"))
        self.assertEqual(code, 1)
        self.assertIn("refused, 403 Forbidden", out)
        code, _, out = self.submit([BASE], (0, "timed out"))
        self.assertEqual(code, 1)
        self.assertIn("refused, no answer timed out", out)

    def test_site_key_file(self):
        """site/static/indexnow.txt holds the key: 32 hex digits (IndexNow takes 8 to 128 of a-z, A-Z, 0-9, -)"""
        with open(os.path.join(HERE, "..", "static", "indexnow.txt")) as f:
            self.assertRegex(f.read(), re.compile(r"^[0-9a-f]{32}\n$"))


if __name__ == "__main__":
    unittest.main()
