# SPDX-License-Identifier: MIT
import json
import unittest

import release_publish as rp

SHA = "a" * 40
OTHER = "b" * 40
ASSETS = ["nextbox-installer.nex", "nextbox-installer.nex.sha256", "nextbox-v1.2.3-source.tar.gz", "SUPPORTED.md"]


class Fake:
    """git and gh as a release in good order: the tag pushed on main, the Release run done, a whole draft"""

    def __init__(self):
        self.calls = []
        self.local = SHA
        self.remote = SHA
        self.on_main = True
        self.runs = [{"databaseId": 7, "status": "completed", "conclusion": "success", "headSha": SHA,
                      "url": "https://gh/run/7"}]
        self.release = {"isDraft": True, "url": "https://gh/rel", "assets": [{"name": n} for n in ASSETS]}
        self.edit_ok = True
        self.pages = [{"databaseId": 9, "createdAt": "2999-01-01T00:00:00Z", "url": "https://gh/run/9"}]
        self.watch_ok = True

    def __call__(self, cmd):
        self.calls.append(cmd)
        c = " ".join(cmd)
        if c.startswith("git rev-parse"):
            return (0, self.local + "\n", "") if self.local else (1, "", "")
        if c.startswith("git ls-remote"):
            if not self.remote:
                return (0, "", "")
            return (0, "%s\trefs/tags/v1.2.3\n%s\trefs/tags/v1.2.3^{}\n" % ("c" * 40, self.remote), "")
        if c.startswith("git fetch"):
            return (0, "", "")
        if c.startswith("git merge-base --is-ancestor"):
            return (0 if self.on_main else 1, "", "")
        if c.startswith("gh run list") and "release.yml" in c:
            return (0, json.dumps(self.runs), "")
        if c.startswith("gh run list") and "pages.yml" in c:
            return (0, json.dumps(self.pages), "")
        if c.startswith("gh release view"):
            return (0, json.dumps(self.release), "") if self.release else (1, "", "release not found")
        if c.startswith("gh release edit"):
            return (0, "", "") if self.edit_ok else (1, "", "HTTP 403")
        if c.startswith("gh run watch"):
            return (0 if self.watch_ok else 1, "", "")
        raise AssertionError("unexpected command: " + c)


def publish(fake, tag="v1.2.3", watch="pages.yml"):
    out = []
    code = rp.publish(tag, ASSETS, run=fake, say=out.append, workflow="release.yml", branch="main", watch=watch,
                      wait=0)
    return code, "\n".join(out)


def edited(fake):
    return [c for c in fake.calls if c[:3] == ["gh", "release", "edit"]]


class ReleasePublishTest(unittest.TestCase):
    def test_publishes_when_all_is_ready(self):
        f = Fake()
        code, out = publish(f)
        self.assertEqual(code, 0, out)
        self.assertEqual(edited(f), [["gh", "release", "edit", "v1.2.3", "--draft=false", "--latest"]])
        self.assertIn("published", out)
        self.assertIn(["gh", "run", "watch", "9", "--exit-status"], f.calls)

    def test_bad_tag(self):
        f = Fake()
        code, out = publish(f, tag="1.2.3")
        self.assertEqual(code, 1)
        self.assertIn("vX.Y.Z", out)
        self.assertEqual(f.calls, [])

    def test_no_local_tag(self):
        f = Fake()
        f.local = ""
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("no tag v1.2.3", out)
        self.assertEqual(edited(f), [])

    def test_tag_not_pushed(self):
        f = Fake()
        f.remote = ""
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("git push origin v1.2.3", out)
        self.assertEqual(edited(f), [])

    def test_tag_differs_on_origin(self):
        f = Fake()
        f.remote = OTHER
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("another commit", out)

    def test_tag_not_on_main(self):
        f = Fake()
        f.on_main = False
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("origin/main", out)
        self.assertEqual(edited(f), [])

    def test_no_release_run(self):
        f = Fake()
        f.runs = [{"databaseId": 5, "status": "completed", "conclusion": "success", "headSha": OTHER, "url": "u"}]
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("no Release workflow run", out)

    def test_release_run_still_running(self):
        f = Fake()
        f.runs[0].update(status="in_progress", conclusion="")
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("still running", out)
        self.assertIn("https://gh/run/7", out)
        self.assertEqual(edited(f), [])

    def test_release_run_failed(self):
        f = Fake()
        f.runs[0].update(conclusion="failure")
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("failure", out)
        self.assertEqual(edited(f), [])

    def test_newest_run_counts(self):
        f = Fake()   # a failed run, then a good one after the tag was pushed again: gh lists the newest first
        f.runs = [dict(f.runs[0], databaseId=8, url="https://gh/run/8"),
                  dict(f.runs[0], conclusion="failure")]
        code, out = publish(f)
        self.assertEqual(code, 0, out)

    def test_no_draft(self):
        f = Fake()
        f.release = None
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("no release v1.2.3", out)

    def test_already_published(self):
        f = Fake()
        f.release["isDraft"] = False
        code, out = publish(f)
        self.assertEqual(code, 0)
        self.assertIn("already published", out)
        self.assertEqual(edited(f), [])

    def test_draft_missing_a_file(self):
        f = Fake()
        f.release["assets"] = f.release["assets"][1:]
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("nextbox-installer.nex", out)
        self.assertEqual(edited(f), [])

    def test_publish_refused(self):
        f = Fake()
        f.edit_ok = False
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("HTTP 403", out)

    def test_no_watch(self):
        f = Fake()
        code, out = publish(f, watch="")
        self.assertEqual(code, 0, out)
        self.assertFalse([c for c in f.calls if c[:3] == ["gh", "run", "watch"]])

    def test_pages_run_not_found(self):
        f = Fake()
        f.pages = []
        code, out = publish(f)
        self.assertEqual(code, 0, out)   # the release is out: the deploy is reported, not a failure of the publish
        self.assertIn("gh run list --workflow pages.yml", out)

    def test_pages_run_failed(self):
        f = Fake()
        f.watch_ok = False
        code, out = publish(f)
        self.assertEqual(code, 1)
        self.assertIn("https://gh/run/9", out)


if __name__ == "__main__":
    unittest.main()
