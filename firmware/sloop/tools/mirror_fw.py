#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Mirror SLOOP's firmware/ tree as relative symlinks, except the files given as --skip (made by the caller).

usage: mirror_fw.py SRC_DIR DST_DIR [--skip REL ...]

DST_DIR is made again from nothing. The links are relative, so the mirror also works where the repo is mounted
elsewhere (the Pi's build container).
"""
import argparse
import os
import shutil


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--skip", action="append", default=[])
    a = ap.parse_args()
    if os.path.lexists(a.dst):
        shutil.rmtree(a.dst)
    for root, _, files in os.walk(a.src):
        rel = os.path.relpath(root, a.src)
        out = os.path.normpath(os.path.join(a.dst, rel))
        os.makedirs(out, exist_ok=True)
        for f in files:
            if os.path.normpath(os.path.join(rel, f)) in a.skip:
                continue
            os.symlink(os.path.relpath(os.path.join(root, f), out), os.path.join(out, f))


if __name__ == "__main__":
    main()
