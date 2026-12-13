# SPDX-License-Identifier: MIT
"""Check that docs say how things are: no plan, task or checkpoint names, no history, no old names.

Usage: python3 tools/lint/docmeta.py [--forbid-re PATTERN ...] FILE...
Prints path:line: <pattern> for each line that matches one of the patterns and exits 1; else exits 0. The patterns
here are generic; --forbid-re adds the caller's (old names, say), compiled as given (case-insensitive with (?i)).
This script names no project.
"""
import argparse
import re
import sys

_I = re.IGNORECASE

PATTERNS = [
    re.compile(p, f)
    for p, f in (
        (r"\b(plan|task|milestone)s? ?[0-9]+[a-z]?\b", _I),
        (r"\brows? ([4-9][0-9]|[1-9][0-9]{2})\b", _I),  # spec rows; screen rows are 0-31
        (r"\bno longer\b", _I),
        (r"\bused to\b", _I),
        (r"\bpreviously\b", _I),
        (r"\bformerly\b", _I),
        (r"\bowner\b", _I),
        (r"\bsince (plan|task|milestone|v[0-9])", _I),
        (r"\b(was|were|has been|have been) (renamed|replaced|moved|removed|changed|dropped|added)\b", _I),
        (r"(?<![-\w])[OT][0-9]{1,2}\b", 0),  # checkpoint and task names, not -O2 or PAL_T1
    )
]


def faults(line: str, extra=()) -> list:
    """The patterns (as strings) that the line matches: the built-in ones, then extra (compiled patterns)."""
    return [p.pattern for p in (*PATTERNS, *extra) if p.search(line)]


def main(argv) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--forbid-re", action="append", default=[], metavar="PATTERN")
    ap.add_argument("files", nargs="*", metavar="FILE")
    args = ap.parse_args(argv)
    try:
        extra = [re.compile(x) for x in args.forbid_re]
    except re.error as e:
        print("docmeta: bad --forbid-re: %s" % e)
        return 2
    rc = 0
    for path in args.files:
        try:
            with open(path, encoding="utf-8") as f:
                lines = f.read().splitlines()
        except OSError as e:
            print("%s:1: %s" % (path, e))
            rc = 1
            continue
        for n, line in enumerate(lines, 1):
            for pattern in faults(line, extra):
                print("%s:%d: %s" % (path, n, pattern))
                rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
