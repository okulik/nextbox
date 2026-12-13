#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The source archive of a release: every file git tracks, the submodules' files included (GitHub's own source
archives leave submodules out).

    srcarchive.py ARCHIVE PREFIX

Run inside the repo: the files are `git ls-files --recurse-submodules` from the top, read from the working tree,
written into a .tar.gz under PREFIX/ in name order. Every mtime (and the gzip header's) is the HEAD commit's time,
the owner and group are 0 and nameless, and the modes are 644 or 755, so the same tree gives the same bytes. A file
git tracks but the tree has lost is left out.
"""
import gzip
import io
import os
import stat
import subprocess
import sys
import tarfile


def git(top, *args):
    return subprocess.run(["git", *args], cwd=top, check=True, capture_output=True).stdout


def make_archive(archive, prefix, top=None):
    """Writes the archive; returns the number of files in it."""
    top = git(top or os.getcwd(), "rev-parse", "--show-toplevel").decode().strip()
    mtime = int(git(top, "log", "-1", "--format=%ct").decode().strip())
    names = sorted(n.decode() for n in git(top, "ls-files", "-z", "--recurse-submodules").split(b"\0") if n)
    count = 0
    with open(archive, "wb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=mtime) as gz, \
            tarfile.open(fileobj=gz, mode="w", format=tarfile.PAX_FORMAT) as tar:
        for name in names:
            path = os.path.join(top, name)
            if not os.path.lexists(path):
                continue
            st = os.lstat(path)
            info = tarfile.TarInfo(prefix.rstrip("/") + "/" + name)
            info.mtime, info.uid, info.gid, info.uname, info.gname = mtime, 0, 0, "", ""
            if stat.S_ISLNK(st.st_mode):
                info.type, info.linkname, info.mode = tarfile.SYMTYPE, os.readlink(path), 0o777
                tar.addfile(info)
            elif stat.S_ISREG(st.st_mode):
                with open(path, "rb") as f:
                    data = f.read()
                info.size, info.mode = len(data), 0o755 if st.st_mode & 0o100 else 0o644
                tar.addfile(info, io.BytesIO(data))
            else:
                continue
            count += 1
    return count


def main(argv=None):
    args = sys.argv[1:] if argv is None else argv
    if len(args) != 2:
        print("usage: srcarchive.py ARCHIVE PREFIX", file=sys.stderr)
        return 2
    try:
        n = make_archive(os.path.abspath(args[0]), args[1])
    except (OSError, subprocess.CalledProcessError) as e:
        print("srcarchive: %s" % e, file=sys.stderr)
        return 1
    print("%s: %d files under %s/" % (args[0], n, args[1].rstrip("/")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
