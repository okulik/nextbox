# SPDX-License-Identifier: MIT
"""Check that docs say how things are: no plan, task or checkpoint names, no history, no old names.

Usage: python3 tools/lint/docmeta.py FILE...
Prints path:line: <pattern> for each line that matches one of the patterns and exits 1; else exits 0.
"""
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
        (r"\bsince (plan|task|milestone|v?[0-9])", _I),
        (r"\b(was|were|has been|have been) (renamed|replaced|moved|removed|changed|dropped|added)\b", _I),
        (r"(?<![-\w])[OT][0-9]{1,2}\b", 0),  # checkpoint and task names, not -O2 or PAL_T1
        (r"\bslnx", _I),
        (r"\bsloop-(test|next|next-test|golden-song|bench-cross|font-force)\b", _I),
        (r"\btest_sloop_", _I),
    )
]


def faults(line: str) -> list:
    """The patterns (as strings) that the line matches."""
    return [p.pattern for p in PATTERNS if p.search(line)]


def main(argv) -> int:
    rc = 0
    for path in argv:
        try:
            with open(path, encoding="utf-8") as f:
                lines = f.read().splitlines()
        except OSError as e:
            print("%s:1: %s" % (path, e))
            rc = 1
            continue
        for n, line in enumerate(lines, 1):
            for pattern in faults(line):
                print("%s:%d: %s" % (path, n, pattern))
                rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
