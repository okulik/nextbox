# SPDX-License-Identifier: GPL-3.0-only
import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import anchors

HERE = os.path.dirname(os.path.abspath(__file__))


def slug(text):
    return anchors.gh_slug(text, {})


class SlugTest(unittest.TestCase):
    def test_slug_examples(self):
        self.assertEqual(slug("`S+O`: the SAVE layer"), "so-the-save-layer")
        self.assertEqual(slug("Nextbox's licences"), "nextboxs-licences")
        self.assertEqual(slug("NO PI: NEXTBOXD NOT RUNNING"), "no-pi-nextboxd-not-running")
        self.assertEqual(slug("Notes, octaves and velocity"), "notes-octaves-and-velocity")
        self.assertEqual(slug("The layers: S+ and a letter"), "the-layers-s-and-a-letter")

    def test_duplicate_counts_h1(self):
        md = "# Recording\n\n## Recording\n\n## Steps, notes and drums\n\n## Steps, notes and drums\n"
        seen = {}
        got = [anchors.gh_slug(t, seen) for _, t in anchors.headings(md)]
        self.assertEqual(got, ["recording", "recording-1", "steps-notes-and-drums",
                               "steps-notes-and-drums-1"])

    def test_collision_loop(self):
        seen = {}
        self.assertEqual([anchors.gh_slug(t, seen) for t in ["a", "a", "a-1", "a"]],
                         ["a", "a-1", "a-1-1", "a-2"])
        seen = {}
        self.assertEqual([anchors.gh_slug(t, seen) for t in ["a-1", "a", "a"]],
                         ["a-1", "a", "a-2"])

    def test_fences_and_front_matter_skipped(self):
        md = ('---\ntitle: "x"\n# not a heading\n---\n# Real\n\n```\n# in fence\n```\n'
              '~~~\n## tilde\n~~~\n## **Bold** [link](http://a/b) `code`\n')
        self.assertEqual(anchors.headings(md), [(1, "Real"), (2, "Bold link code")])


class MainTest(unittest.TestCase):
    def run_main(self, h2id):
        d = tempfile.mkdtemp()
        man = os.path.join(d, "manual")
        site = os.path.join(d, "site")
        os.makedirs(man)
        os.makedirs(os.path.join(site, "manual", "intro"))
        with open(os.path.join(man, "intro.md"), "w") as f:
            f.write("# Intro\n\n## Hello, World\n")
        with open(os.path.join(site, "manual", "intro", "index.html"), "w") as f:
            f.write('<h1 id=intro>Intro</h1><h2 id=%s>Hello, World</h2>' % h2id)
        return subprocess.run([sys.executable, os.path.join(HERE, "anchors.py"), man, site],
                              capture_output=True, text=True)

    def test_main_index_maps_to_manual_index(self):
        d = tempfile.mkdtemp()
        man = os.path.join(d, "manual")
        os.makedirs(man)
        os.makedirs(os.path.join(d, "site", "manual"))
        with open(os.path.join(man, "_index.md"), "w") as f:
            f.write("# Top\n\n## Part\n")
        with open(os.path.join(d, "site", "manual", "index.html"), "w") as f:
            f.write("<h2 id=part>Part</h2>")
        r = subprocess.run([sys.executable, os.path.join(HERE, "anchors.py"), man,
                            os.path.join(d, "site")], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout)

    def test_main_ok(self):
        r = self.run_main("hello-world")
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertIn("anchors: 1 headings, OK", r.stdout)

    def test_main_reports_mismatch(self):
        r = self.run_main("hello-world-x")
        self.assertEqual(r.returncode, 1)
        self.assertIn("intro: GitHub hello-world, site hello-world-x", r.stdout)


if __name__ == "__main__":
    unittest.main()
