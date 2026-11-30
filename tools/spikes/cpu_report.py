#!/usr/bin/env python3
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


def gate(rows):
    """Return [(name, passed)] for the three gate scenarios, or raise if one is missing."""
    by = {r[0]: r[2] for r in rows}
    return [(n, by[n] < LIMIT) for n in GATE]


def main(argv):
    rows = parse(open(argv[1]).read())
    if not rows:
        print("no cpuns lines found", file=sys.stderr)
        return 2
    top = int(argv[2]) if len(argv) > 2 else 20
    print("| # | scenario | ns/frame | CPU % |\n|--|--|--|--|")
    for i, (n, ns, pct) in enumerate(ranked(rows)[:top], 1):
        print("| %d | %s | %.1f | %.1f |" % (i, n, ns, pct))
    ok = True
    print()
    by = {r[0]: r[2] for r in rows}
    for n, passed in gate(rows):
        print("GATE %-34s %6.1f %%  %s" % (n, by[n], "pass" if passed else "FAIL"))
        ok = ok and passed
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
