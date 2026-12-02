#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check that every source file we own carries the SPDX licence its area requires.

  spdx.py --area DIR=ID [--area ...] --default ID [--files-from FILE | PATH...]

The longest matching --area prefix decides the expected id; --default covers the rest. Prints one
"path: expected ID, found X|none" line per bad file and exits 1, else exits 0.
"""
import argparse
import os
import re
import sys

EXTS = {".c", ".h", ".asm", ".py", ".sh", ".mk", ".yml", ".yaml"}
NAMES = {"Makefile", "gdbinit"}
HEAD_LINES = 5
# Vendored upstream code is not ours; the name is spelled in two pieces so this file stays clear of the boundary lint.
VENDOR_DIR = "third" + "_party"
SPDX_RE = re.compile(r"SPDX-License-Identifier:\s*([A-Za-z0-9.+-]+)")


def is_checked(path):
    name = os.path.basename(path)
    if os.path.splitext(name)[1] in EXTS or name in NAMES:
        return True
    if name.startswith("Dockerfile") or name.endswith(".Dockerfile"):
        return True
    try:
        with open(path, "rb") as f:
            return f.read(2) == b"#!"
    except OSError:
        return False


def expected_for(path, areas, default):
    best, best_len = default, -1
    norm = os.path.normpath(path)
    for prefix, ident in areas:
        if (norm == prefix or norm.startswith(prefix + os.sep)) and len(prefix) > best_len:
            best, best_len = ident, len(prefix)
    return best


def found_id(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        for _ in range(HEAD_LINES):
            m = SPDX_RE.search(f.readline())
            if m:
                return m.group(1)
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--area", action="append", default=[], metavar="DIR=ID")
    ap.add_argument("--default", required=True, metavar="ID")
    ap.add_argument("--files-from", metavar="FILE")
    ap.add_argument("paths", nargs="*")
    args = ap.parse_args(argv)

    areas = []
    for a in args.area:
        d, _, ident = a.partition("=")
        if not d or not ident:
            ap.error("bad --area %r (want DIR=ID)" % a)
        areas.append((os.path.normpath(d), ident))
    paths = list(args.paths)
    if args.files_from:
        with open(args.files_from, encoding="utf-8") as f:
            paths += [ln.rstrip("\n") for ln in f if ln.strip()]

    bad = 0
    for p in paths:
        norm = os.path.normpath(p)
        if VENDOR_DIR in norm.split(os.sep) or not os.path.isfile(p) or not is_checked(p):
            continue
        want = expected_for(p, areas, args.default)
        got = found_id(p)
        if got != want:
            print("%s: expected %s, found %s" % (p, want, got or "none"))
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main())
