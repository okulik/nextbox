#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Turn the `cpuns` lines of the bench build of regress into CPU % of one core.

regress's "ns per sample" is wall time of cpu_counted() divided by (nb * CTL) = 44100 stereo
output frames, so it is ns per FRAME (both channels). pct = ns * 44100 / 1e9 * 100.
"""
import re
import sys

FS = 44100
GATE = ("cpu/mix/3parts_full_drums", "cpu/mix/3parts_heavy_now_drums", "cpu/mix/3parts_phys_noise_drums")
LIMIT = 60.0
LINE = re.compile(r"^regress: cpuns (cpu/\S+) ([0-9.]+)\s*$")


def parse(text):
    """Return [(name, ns, pct)] in file order."""
    rows = []
    for line in text.splitlines():
        m = LINE.match(line)
        if m:
            ns = float(m.group(2))
            rows.append((m.group(1), ns, ns * FS / 1e7))
    return rows


def ranked(rows):
    return sorted(rows, key=lambda r: -r[2])


EXIT = re.compile(r"^EXIT=(\d+)\s*$", re.M)


def gate(rows):
    """Return [(name, passed)] for the three gate scenarios; ValueError names any that are missing."""
    by = {r[0]: r[2] for r in rows}
    missing = [n for n in GATE if n not in by]
    if missing:
        raise ValueError("gate scenario(s) missing from the output: %s" % ", ".join(missing))
    return [(n, by[n] < LIMIT) for n in GATE]


def main(argv):
    text = open(argv[1]).read()
    rows = parse(text)
    if not rows:
        print("no cpuns lines found", file=sys.stderr)
        return 2
    try:
        results = gate(rows)
    except ValueError as e:
        print(e, file=sys.stderr)
        return 2
    top = int(argv[2]) if len(argv) > 2 else 20
    print("| # | scenario | ns/frame | CPU % |\n|--|--|--|--|")
    for i, (n, ns, pct) in enumerate(ranked(rows)[:top], 1):
        print("| %d | %s | %.1f | %.1f |" % (i, n, ns, pct))
    ok = True
    print()
    by = {r[0]: r[2] for r in rows}
    for n, passed in results:
        print("GATE %-34s %6.1f %%  %s" % (n, by[n], "pass" if passed else "FAIL"))
        ok = ok and passed
    # regress's own verdict (golden renders, health checks): bench-pi appends EXIT=<status>
    m = EXIT.findall(text)
    if not m:
        print("no EXIT= line: regress has not finished (or bench-pi did not run it)", file=sys.stderr)
        ok = False
    elif m[-1] != "0":
        print("regress failed: EXIT=%s (see the golden/health lines above it)" % m[-1], file=sys.stderr)
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
