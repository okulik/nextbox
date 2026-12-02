#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Boundary check: no file under DIR may contain a forbidden string.

usage: boundary.py --forbid STR [--forbid STR ...] DIR

Prints "path:line: reaches STR" for each offending line and exits 1. Markdown files and binaries (a NUL in the
first 8 KB) are skipped. The caller supplies the strings; this script names no project paths.
"""

import argparse
import os
import sys


def scan(path, forbid):
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError:
        return
    if b"\0" in data[:8192]:
        return
    for n, line in enumerate(data.decode("utf-8", "replace").split("\n"), 1):
        for s in forbid:
            if s in line:
                yield n, s


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--forbid", action="append", required=True, metavar="STR")
    ap.add_argument("dir")
    args = ap.parse_args(argv)
    if not os.path.isdir(args.dir):
        print("boundary: %s is not a directory" % args.dir)
        return 2
    bad = 0
    for top, dirs, files in os.walk(args.dir):
        dirs[:] = sorted(d for d in dirs if d not in (".git", "build", "__pycache__"))
        for name in sorted(files):
            if name.endswith(".md"):
                continue
            path = os.path.join(top, name)
            for n, s in scan(path, args.forbid):
                print("%s:%d: reaches %s" % (path, n, s))
                bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
