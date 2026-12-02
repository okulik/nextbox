#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make smoke: an end-to-end check of the Next -> Pi event path, run on the Pi.

Needs: the spike app (or any app with an SLNX mailbox) running on the Next, and nextboxd running in attach mode
(NEXTBOXD_ARGS empty) and attached to it. Then smoke:

  1. reads nextboxd's stats socket and checks attached=1;
  2. finds the mailbox page in NR 0x7F, checks its SLNX magic, and writes 16 note-on/off events (8 pairs on
     track 0) straight into the event ring, as the Z80 does: the 4-byte entry at [head] first, then head + 1
     (proto/slnx.h, next/common/evring.c). Each write runs with the CPU paused, so the app never runs between
     the entry and the head store;
  3. waits 3 s;
  4. checks that `events` rose by 16 and that xruns=0 and ev_dropped=0.
It prints "smoke OK" or the failing counter, and exits non-zero on failure.

SAFETY: only the Z80 writes head in normal use. Run smoke only while nobody plays keys on the Next: a key event
that the app's keyboard interrupt is half-way through when the CPU pauses can overwrite one of smoke's events
(smoke then fails; the Next is not harmed).
"""
import argparse
import os
import socket
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "nxdev"))
import pidbg  # noqa: E402

STATS_SOCK = "/run/nextboxd.sock"
NR_MAILBOX = 0x7F
MAGIC = b"SLNX"
OFF_HEAD, OFF_TAIL, OFF_RING = 0x10, 0x11, 0x100   # proto/slnx.h
EV_ON, EV_OFF = 0x90, 0x80
TRACK = 0
NOTES = (60, 62, 64, 65, 67, 69, 71, 72)          # C major, 8 note-on/off pairs = 16 events
VELOCITY = 100
EXPECTED = 2 * len(NOTES)
NOTE_S = 0.15        # note-on to note-off
GAP_S = 0.05         # note-off to the next note-on
WAIT_S = 3.0         # after the last event, before the counters are read again
FULL_TRIES = 50      # ring full: retries 10 ms apart (nextboxd empties it every 1 ms while attached)


class SmokeError(Exception):
    pass


def read_stats(path):
    """nextboxd's stats line as a dict of ints."""
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
            s.settimeout(3)
            s.connect(path)
            data = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
    except OSError as e:
        raise SmokeError("cannot read stats from %s: %s (is nextboxd running?)" % (path, e)) from e
    stats = {}
    for item in data.decode("ascii", "replace").split():
        k, sep, v = item.partition("=")
        if sep:
            try:
                stats[k] = int(v)
            except ValueError:
                pass
    return stats


def find_mailbox(dbg, stats):
    page = dbg.nr_read(NR_MAILBOX)
    if page in pidbg.BRAM_PAGES:
        raise SmokeError("NR 0x7F = page %d, which is BRAM: never a mailbox page" % page)
    try:
        pidbg.page_phys(page)
    except ValueError as e:
        raise SmokeError("NR 0x7F = %d: %s" % (page, e)) from e
    magic = dbg.mem_read(page, 0, 4)
    if magic != MAGIC:
        raise SmokeError("no SLNX mailbox at NR 0x7F = page %d (found %r): is the app running?" % (page, magic))
    if "page" in stats and stats["page"] != page:
        raise SmokeError("nextboxd is attached to page %d, but NR 0x7F = page %d" % (stats["page"], page))
    return page


def push_event(dbg, page, status, d1, d2, sleep):
    """Write one event as the Z80 does (entry, then head), with the CPU paused."""
    for _ in range(FULL_TRIES):
        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            head, tail = dbg.mem_read(page, OFF_HEAD, 2)
            if (head + 1) & 0xFF != tail:
                dbg.mem_write(page, OFF_RING + 4 * head, bytes((status, d1, d2, 0)))
                dbg.mem_write(page, OFF_HEAD, bytes(((head + 1) & 0xFF,)))    # last: publishes the entry
                return
        finally:
            dbg.cpu_resume()
        sleep(0.01)
    raise SmokeError("event ring full (head %d, tail %d): nextboxd is not reading it" % (head, tail))


def check(before, after):
    """The failures, as 'counter value, expected ...' strings."""
    bad = []
    d = after.get("events", 0) - before.get("events", 0)
    if d != EXPECTED:
        bad.append("events %+d, expected +%d" % (d, EXPECTED))
    for k in ("xruns", "ev_dropped"):
        if after.get(k, 0) != 0:
            bad.append("%s=%d, expected 0 (counted since nextboxd started: restart nextboxd to zero the counters)"
                       % (k, after[k]))
    if after.get("attached") != 1:
        bad.append("attached=%s after the events, expected 1" % after.get("attached"))
    return bad


def smoke(dbg, sock, out, sleep):
    before = read_stats(sock)
    if "attached" not in before:
        raise SmokeError("nextboxd's stats have no attached= key: deploy the current nextboxd (make run-pi)")
    if before["attached"] != 1:
        raise SmokeError("nextboxd is not attached (attached=0): start the app (make run-next APP=spike) "
                         "and nextboxd in attach mode (NEXTBOXD_ARGS empty)")
    page = find_mailbox(dbg, before)
    print("smoke: nextboxd attached to page %d, events=%d; writing %d events" % (page, before.get("events", 0),
                                                                            EXPECTED), file=out, flush=True)
    for note in NOTES:
        push_event(dbg, page, EV_ON | TRACK, note, VELOCITY, sleep)
        sleep(NOTE_S)
        push_event(dbg, page, EV_OFF | TRACK, note, 0, sleep)
        sleep(GAP_S)
    sleep(WAIT_S)
    after = read_stats(sock)
    bad = check(before, after)
    summary = "events %d -> %d, xruns=%d, ev_dropped=%d, link_errors=%d, key_to_dac_us_max=%d" % (
        before.get("events", 0), after.get("events", 0), after.get("xruns", 0), after.get("ev_dropped", 0),
        after.get("link_errors", 0), after.get("key_to_dac_us_max", 0))
    if bad:
        print("smoke FAILED: %s (%s)" % ("; ".join(bad), summary), file=out)
        return 1
    print("smoke OK (%s)" % summary, file=out)
    return 0


def main(argv=None, dbg=None, out=None, sleep=time.sleep):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="smoke", description=__doc__.split("\n\n")[0])
    ap.add_argument("--sock", default=STATS_SOCK, help="nextboxd's stats socket (default %s)" % STATS_SOCK)
    args = ap.parse_args(argv)
    try:
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return smoke(dbg, args.sock, out, sleep)
    except (SmokeError, pidbg.PiDbgError) as e:
        print("smoke FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
