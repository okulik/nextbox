# SPDX-License-Identifier: MIT
import os
import subprocess
import sys
import tempfile
import unittest

import changelog

TOOL = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "changelog.py")

TEXT = """# What's new

Newest first.

## Unreleased

- A thing not out yet.

## v0.6.6 (2026-12-20)

- Six.
- More six.

## v0.6.5 (2026-12-18)

- Five.
"""


class ChangelogTest(unittest.TestCase):
    def test_sections(self):
        s = changelog.sections(TEXT)
        self.assertEqual([h for h, _ in s], ["Unreleased", "v0.6.6 (2026-12-20)", "v0.6.5 (2026-12-18)"])

    def test_notes_of_a_version(self):
        self.assertEqual(changelog.notes(TEXT, "v0.6.6"), "- Six.\n- More six.\n")
        self.assertEqual(changelog.notes(TEXT, "v0.6.5"), "- Five.\n")
        self.assertIsNone(changelog.notes(TEXT, "v0.6.4"))
        self.assertIsNone(changelog.notes(TEXT, "v0.6"))   # a whole version, not a prefix

    def test_check_wants_the_version_first(self):
        self.assertIn("Unreleased", changelog.check(TEXT, "v0.6.7"))   # Unreleased still on top
        released = TEXT.replace("## Unreleased\n\n- A thing not out yet.\n\n", "")
        self.assertIsNone(changelog.check(released, "v0.6.6"))
        self.assertIn("v0.6.6", changelog.check(released, "v0.6.7"))
        self.assertIn("date", changelog.check("# X\n\n## v1.0.0\n\n- a\n", "v1.0.0"))
        self.assertIn("empty", changelog.check("# X\n\n## v1.0.0 (2026-01-02)\n\n", "v1.0.0"))
        self.assertIn("no section", changelog.check("# X\n", "v1.0.0"))
        # an empty Unreleased above the version is allowed: nothing waits in it
        self.assertIsNone(changelog.check("# X\n\n## Unreleased\n\n## v1.0.0 (2026-01-02)\n\n- a\n", "v1.0.0"))

    def test_released_drops_unreleased(self):
        out = changelog.released(TEXT)
        self.assertNotIn("Unreleased", out)
        self.assertNotIn("not out yet", out)
        self.assertTrue(out.startswith("# What's new\n\nNewest first.\n\n## v0.6.6 (2026-12-20)\n"))
        self.assertTrue(out.endswith("- Five.\n"))
        self.assertEqual(changelog.released("# X\n\n## v1.0.0 (2026-01-02)\n\n- a\n"),
                         "# X\n\n## v1.0.0 (2026-01-02)\n\n- a\n")

    def test_cli(self):
        with tempfile.TemporaryDirectory() as t:
            path = os.path.join(t, "CHANGELOG.md")
            with open(path, "w", encoding="utf-8") as f:
                f.write(TEXT)

            def run(*a):
                return subprocess.run([sys.executable, TOOL, *a], capture_output=True, text=True)

            r = run("notes", path, "v0.6.5")
            self.assertEqual((r.returncode, r.stdout), (0, "- Five.\n"))
            r = run("notes", path, "v9.9.9")
            self.assertEqual(r.returncode, 1)
            self.assertIn("v9.9.9", r.stderr)
            r = run("check", path, "v0.6.7")
            self.assertEqual(r.returncode, 1)
            self.assertIn("Unreleased", r.stderr)
            r = run("released", path)
            self.assertEqual(r.returncode, 0)
            self.assertNotIn("Unreleased", r.stdout)


if __name__ == "__main__":
    unittest.main()
