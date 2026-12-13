# SPDX-License-Identifier: MIT
"""Tests of tools/srcarchive.py: the source archive of a release, the submodules' files included."""
import gzip
import os
import subprocess
import sys
import tarfile
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import srcarchive  # noqa: E402

GIT_ENV = {"GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid", "GIT_COMMITTER_NAME": "t",
           "GIT_COMMITTER_EMAIL": "t@example.invalid", "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}


def git(cwd, *args, date=None):
    env = dict(os.environ, **GIT_ENV)
    if date:
        env["GIT_AUTHOR_DATE"] = env["GIT_COMMITTER_DATE"] = date
    return subprocess.run(["git", "-c", "init.defaultBranch=main", "-c", "protocol.file.allow=always", *args],
                          cwd=cwd, env=env, check=True, capture_output=True, text=True).stdout


def write(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


class TestSrcArchive(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(subprocess.run, ["rm", "-rf", self.dir])
        sub = os.path.join(self.dir, "sub")
        os.mkdir(sub)
        git(sub, "init", "-q")
        write(os.path.join(sub, "lib.c"), "int lib;\n")
        write(os.path.join(sub, "src", "deep.h"), "#define DEEP 1\n")
        git(sub, "add", ".")
        git(sub, "commit", "-q", "-m", "sub", date="2020-01-01T00:00:00Z")
        self.top = os.path.join(self.dir, "top")
        os.mkdir(self.top)
        git(self.top, "init", "-q")
        write(os.path.join(self.top, "README.md"), "top\n")
        write(os.path.join(self.top, "tools", "run.sh"), "#!/bin/sh\necho hi\n", 0o755)
        write(os.path.join(self.top, "untracked.txt"), "not in the archive\n")
        git(self.top, "add", "README.md", "tools/run.sh")
        git(self.top, "submodule", "add", "-q", sub, "third/sub")
        git(self.top, "commit", "-q", "-m", "top", date="2021-06-01T12:00:00Z")
        self.time = int(git(self.top, "log", "-1", "--format=%ct").strip())

    def make(self, name="a.tar.gz"):
        out = os.path.join(self.dir, name)
        srcarchive.make_archive(out, "nextbox-v1.2.3", top=self.top)
        return out

    def test_both_repos_under_the_prefix(self):
        out = self.make()
        with tarfile.open(out, "r:gz") as t:
            members = {m.name: m for m in t.getmembers()}
            names = set(members)
            self.assertEqual(names, {"nextbox-v1.2.3/README.md", "nextbox-v1.2.3/tools/run.sh",
                                     "nextbox-v1.2.3/.gitmodules", "nextbox-v1.2.3/third/sub/lib.c",
                                     "nextbox-v1.2.3/third/sub/src/deep.h"})
            self.assertFalse(any("/.git/" in n or n.endswith("/.git") for n in names))
            self.assertEqual(t.extractfile("nextbox-v1.2.3/third/sub/src/deep.h").read(), b"#define DEEP 1\n")
            for m in members.values():
                self.assertEqual(m.mtime, self.time)
                self.assertEqual((m.uid, m.gid, m.uname, m.gname), (0, 0, "", ""))
            self.assertEqual(members["nextbox-v1.2.3/tools/run.sh"].mode, 0o755)
            self.assertEqual(members["nextbox-v1.2.3/README.md"].mode, 0o644)

    def test_same_bytes_each_time(self):
        a, b = self.make("a.tar.gz"), self.make("b.tar.gz")
        with open(a, "rb") as f1, open(b, "rb") as f2:
            self.assertEqual(f1.read(), f2.read())
        with gzip.open(a) as g:
            g.read()
            self.assertEqual(g.mtime, self.time)

    def test_cli(self):
        out = os.path.join(self.dir, "cli.tar.gz")
        r = subprocess.run([sys.executable, srcarchive.__file__, out, "p"], cwd=os.path.join(self.top, "tools"),
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        with tarfile.open(out, "r:gz") as t:
            self.assertIn("p/third/sub/lib.c", t.getnames())


if __name__ == "__main__":
    unittest.main()
