#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Fail when an artefact names the module: release-check runs this (no "sloop" in an artefact).

    namecheck.py [--names FILE...] [--strings FILE...]
--names: a base name holding "sloop" (any case) is a fault (NAME: <file>).
--strings: a printable string (a run of at least 4 bytes in 0x20-0x7E) holding "slnx", or "sloop" unless it
is one of ALLOWED (ABOUT's credit lines), is a fault (STRING: <file>: <text>).
Exit 0, or 1 with one line a fault."""
import argparse
import os
import re
import sys

ALLOWED = (
    "BASED ON SLOOP FOR THE M-VAVE FM-1 BY ISOD89",
    "GITHUB.COM/ISOD89/SLOOP-FM1",
    "SLOOP IS BASED ON FELUCCA BY LEO KUROSHITA, HUGELTON INSTRUMENTS",
)


def strings(data: bytes) -> list[str]:
    return [m.decode("ascii") for m in re.findall(rb"[\x20-\x7e]{4,}", data)]


def check(names, blobs) -> list[str]:
    faults = []
    for n in names:
        if "sloop" in os.path.basename(n).lower():
            faults.append("NAME: " + n)
    for f, data in blobs.items():
        for s in strings(data):
            low = s.lower()
            if "slnx" in low or ("sloop" in low and s not in ALLOWED):
                faults.append(f"STRING: {f}: {s}")
    return faults


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--names", nargs="*", default=[])
    ap.add_argument("--strings", nargs="*", default=[])
    a = ap.parse_args(argv)
    blobs = {}
    for p in a.strings:
        with open(p, "rb") as f:
            blobs[p] = f.read()
    faults = check(a.names, blobs)
    for line in faults:
        print(line)
    if not faults:
        print(f"namecheck: {len(a.names)} names and {len(a.strings)} files, no sloop or slnx")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
