#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make latency: key-to-sound latency as nextboxd measures it, read over ssh.

Polls nextboxd's stats socket on the Pi once a second for --seconds (default 120) and collects k2s_us_max and
k2s_us_avg from each stats line (from the key's own Z80 tick to the DAC, as nextboxd counts it). Play
notes on the Next meanwhile. Prints:

  k2s max=..ms avg=..ms samples=n
  budget avg: scan 1 + debounce 2 + avg = ..ms
  budget worst: scan 1 + debounce 2 + max = ..ms (against 15 ms)

A line counts as a sample once the average is non-zero (a key has been seen). The tool reports; it does not gate:
the exit status is 0 also when there are no samples.
"""
import argparse
import subprocess
import sys

SCAN_MS = 1          # the Next's keyboard scan
DEBOUNCE_MS = 2      # the key must read the same this long
LIMIT_MS = 15
# The poll script goes to the Pi's python3 on stdin (`ssh nextpi python3 -`): no shell quoting touches it.
REMOTE_CMD = ["ssh", "nextpi", "python3", "-"]
REMOTE = (
    "import socket,time\n"
    "end=time.time()+%d\n"
    "while time.time()<end:\n"
    " s=socket.socket(socket.AF_UNIX);s.settimeout(3)\n"
    " try:\n"
    "  s.connect('/run/nextboxd.sock');d=b''\n"
    "  while True:\n"
    "   c=s.recv(4096)\n"
    "   if not c:break\n"
    "   d+=c\n"
    "  print(d.decode('ascii','replace').strip(),flush=True)\n"
    " except OSError:pass\n"
    " s.close();time.sleep(1)\n"
)


def parse_stats(text):
    """Stats lines (key=int pairs) in text -> dict(max_us, avg_us, samples); avg_us: the mean of the lines' averages."""
    mx, avgs = 0, []
    for line in text.splitlines():
        kv = {}
        for item in line.split():
            k, sep, v = item.partition("=")
            if sep:
                try:
                    kv[k] = int(v)
                except ValueError:
                    pass
        if "k2s_us_max" in kv and kv.get("k2s_us_avg", 0) > 0:
            mx = max(mx, kv["k2s_us_max"])
            avgs.append(kv["k2s_us_avg"])
    return dict(max_us=mx, avg_us=round(sum(avgs) / len(avgs)) if avgs else 0, samples=len(avgs))


def report(r):
    mx, avg = r["max_us"] / 1000.0, r["avg_us"] / 1000.0
    fixed = SCAN_MS + DEBOUNCE_MS
    return ("k2s max=%.1fms avg=%.1fms samples=%d\n"
            "budget avg: scan %d + debounce %d + %.1f = %.1fms\n"
            "budget worst: scan %d + debounce %d + %.1f = %.1fms (against %d ms)"
            % (mx, avg, r["samples"], SCAN_MS, DEBOUNCE_MS, avg, fixed + avg,
               SCAN_MS, DEBOUNCE_MS, mx, fixed + mx, LIMIT_MS))


def collect_ssh(seconds):
    """The stats lines of `seconds` seconds, read on the Pi (ssh nextpi)."""
    try:
        p = subprocess.run(REMOTE_CMD, input=REMOTE % seconds, capture_output=True, text=True,
                           timeout=seconds + 30)
    except (OSError, subprocess.TimeoutExpired) as e:
        print("latency: ssh nextpi failed: %s" % e, file=sys.stderr)
        return ""
    if p.returncode:
        print("latency: ssh nextpi: %s" % p.stderr.strip(), file=sys.stderr)
    return p.stdout


def main(argv=None, collect=collect_ssh):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--seconds", type=int, default=120)
    a = ap.parse_args(argv)
    print(report(parse_stats(collect(a.seconds))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
