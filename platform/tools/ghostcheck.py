#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make ghostcheck: which keys the KS3 keyboard reports ghost, run on the Pi (plan 5a task 1).

Needs an app with the keyboard library running (make run-next APP=...). For each key combination the tool prints the
keys to hold, reads the debounced half-rows of kbd_st (kbd.asm) every 20 ms through the Pi debug link (the CPU is
never paused), waits until those keys are down and steady for 300 ms, records every other key reported down, waits
for all keys up and goes on. It ends with a table: combination, extra keys. A key that appears with no extra means
no ghost for that rectangle.
"""
import argparse
import os
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "nxdev"))
import pidbg  # noqa: E402

ROWS = 10                 # kbd.h KBD_ROWS: 8 half-rows of port 0xFE, then NR 0xB0 and NR 0xB1
POLL_S = 0.02
STEADY_S = 0.3
WAIT_S = 120.0            # one phase (hold, or let go) may take this long

# Spike 1d logical matrix: row n = port 0xFE half-row n, bit 0 first. Rows 8, 9 are the extended keys (named by bit).
MATRIX = (("CS", "Z", "X", "C", "V"), ("A", "S", "D", "F", "G"), ("Q", "W", "E", "R", "T"),
          ("1", "2", "3", "4", "5"), ("0", "9", "8", "7", "6"), ("P", "O", "I", "U", "Y"),
          ("ENT", "L", "K", "J", "H"), ("SPC", "SS", "M", "N", "B"))
KEYS = {name: (r, 1 << b) for r, row in enumerate(MATRIX) for b, name in enumerate(row)}
for _r in (8, 9):
    for _b in range(8):
        KEYS["X%d.%d" % (_r, _b)] = (_r, 1 << _b)
KEYS["TV"] = KEYS["X9.3"]      # TRUE VIDEO and INV VIDEO: keys of NR 0xB1, outside the 8x5 matrix
KEYS["IV"] = KEYS["X9.4"]
NAMES = {v: k for k, v in KEYS.items()}    # the aliases come last, so they win

# The hold keys: TRUE VIDEO and INV VIDEO. 9 and 0 ghost on the KS3 (spike 1d, 2026-12-10), these two do not.
HOLD0 = (9, 0x08)         # TRUE VIDEO (X9.3)
HOLD1 = (9, 0x10)         # INV VIDEO (X9.4)

COMBOS = ("9+1+2", "9+2+3", "0+1+2", "0+1+3", "9+0+1", "9+0+Q", "9+W+Q", "0+A+S", "9+1", "0+Q")


class GhostError(Exception):
    pass


def decode_rows(rows):
    """The set of key names down in rows (ROWS debounced bytes)."""
    return {NAMES[(r, 1 << b)] for r, v in enumerate(rows) for b in range(8) if v >> b & 1 and (r, 1 << b) in NAMES}


def parse_combo(text):
    keys = text.upper().split("+")
    for k in keys:
        if k not in KEYS:
            raise GhostError("unknown key %r in %r" % (k, text))
    return keys


def kbd_st_from_map(lines):
    for ln in lines:
        m = re.match(r"^_kbd_st\s*=\s*\$([0-9A-Fa-f]+)\s*;", ln)
        if m:
            return int(m.group(1), 16)
    raise GhostError("the map has no _kbd_st")


def where(addr):
    """(page, offset) of an address of the map: resident 0x8000-0xBFFF is pages 4.. (slots 4, 5); a bank symbol carries
    its first page above bit 16 and is seen from 0xC000."""
    if addr > 0xFFFF:
        off = (addr & 0xFFFF) - 0xC000
        if off < 0:
            raise GhostError("bank address 0x%X below 0xC000" % addr)
        return (addr >> 16) + (off >> 13), off & 0x1FFF
    if not 0x8000 <= addr <= 0xBFFF:
        raise GhostError("address 0x%04X is not resident (0x8000-0xBFFF)" % addr)
    return addr >> 13, addr & 0x1FFF


def make_reader(dbg, addr):
    """A function that returns the debounced row bytes of kbd_st (the second byte of each pair)."""
    page, off = where(addr)

    def read():
        return bytes(dbg.mem_read(page, off, 2 * ROWS)[1::2])
    return read


def wait_for(read, ok, steady_s, clock, sleep, what, seen=None):
    """Polls until ok(down) has held with no change of the key set for steady_s. seen(down) is called on every poll."""
    t0 = clock()
    last, since = None, clock()
    while True:
        down = decode_rows(read())
        now = clock()
        if seen:
            seen(down)
        if down != last:
            last, since = down, now
        if ok(down) and now - since >= steady_s:
            return down
        if now - t0 > WAIT_S:
            raise GhostError("timed out %s" % what)
        sleep(POLL_S)


def check_combo(read, keys, out, clock, sleep):
    """Returns the sorted extra keys seen down while all of keys were down."""
    want = set(keys)
    extras = set()

    def seen(down):
        if want <= down:
            extras.update(down - want)

    print("Hold: %s" % " ".join(keys), file=out, flush=True)
    wait_for(read, lambda d: want <= d, STEADY_S, clock, sleep, "waiting for " + "+".join(keys), seen)
    print("OK, let go", file=out, flush=True)
    wait_for(read, lambda d: not d, STEADY_S, clock, sleep, "waiting for all keys up")
    return sorted(extras, key=lambda k: KEYS[k])


def ghostcheck(read, combos, out, clock=time.monotonic, sleep=time.sleep):
    print("Let go of all keys first.", file=out, flush=True)
    wait_for(read, lambda d: not d, STEADY_S, clock, sleep, "waiting for all keys up")
    results = []
    for text in combos:
        results.append((text, check_combo(read, parse_combo(text), out, clock, sleep)))
    print("", file=out)
    print("%-10s %s" % ("combo", "extra keys"), file=out)
    for text, extras in results:
        print("%-10s %s" % (text, " ".join(extras) if extras else "-"), file=out)
    bad = [t for t, e in results if e]
    print("ghostcheck: %d of %d combinations show extra keys" % (len(bad), len(results)), file=out, flush=True)
    return 1 if bad else 0


def main(argv=None, dbg=None, out=None, clock=time.monotonic, sleep=time.sleep):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="ghostcheck", description=__doc__.split("\n\n")[0])
    ap.add_argument("--map", required=True, help="the build's .map file (for _kbd_st)")
    ap.add_argument("--combos", help="combinations to check, comma separated (default: %s)" % ",".join(COMBOS))
    ap.add_argument("--dump", action="store_true", help="print the keys down now and exit")
    args = ap.parse_args(argv)
    try:
        with open(args.map) as f:
            addr = kbd_st_from_map(f)
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        read = make_reader(dbg, addr)
        if args.dump:
            print("down: %s" % (" ".join(sorted(decode_rows(read()))) or "-"), file=out)
            return 0
        combos = args.combos.split(",") if args.combos else COMBOS
        return ghostcheck(read, combos, out, clock, sleep)
    except (GhostError, pidbg.PiDbgError, OSError) as e:
        print("ghostcheck FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
