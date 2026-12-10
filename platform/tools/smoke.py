#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make smoke: an end-to-end check of the Next -> Pi event path, run on the Pi.

Needs: the spike app (or any app with an SLNX mailbox) running on the Next, and nextboxd running in attach mode
(NEXTBOXD_ARGS empty) and attached to it. Then smoke:

  1. reads nextboxd's stats socket and checks attached=1;
  2. finds the mailbox page in NR 0x7F, checks its SLNX magic, and plays a short four-track loop (TUNE: lead,
     bass, chords and drums on tracks 0..3, 4 bars at 140 BPM, about 7 s) by writing its note-on/off events
     straight into the event ring on time, as the Z80 does: the 4-byte entry at [head] first, then head + 1
     (proto/slnx.h, next/common/evring.c). Each write runs with the CPU paused, so the app never runs between
     the entry and the head store;
  3. waits 3 s;
  4. checks that `events` rose by the loop's event count (EXPECTED) and that xruns=0 and ev_dropped=0;
  5. writes a PING into the command ring (entry first, then CMD_HEAD + 1, CPU paused for each write), waits up
     to 500 ms for REPLY_SEQ = its seq and REPLY_ST = 0 (RS_OK), and checks that `cmds` rose by 1;
  6. if `state_writes` > 0, checks that STATE_SEQ is even and STATE_LEN is 1..2048.
It prints "smoke OK" or the failing counter, and exits non-zero on failure.

--d2 N gives every event (note on and note off) the data2 byte N, for an engine that reads data2 as something
other than a velocity; without it a note on carries its velocity and a note off 0.

SAFETY: only the Z80 writes head in normal use. Run smoke only while nobody plays keys on the Next: a key event
that the app's keyboard interrupt is half-way through when the CPU pauses can overwrite one of smoke's events
(smoke then fails; the Next is not harmed). Smoke is a second producer on the command ring too (step 5), so
the same goes for the app's commands: nobody touches the app while smoke runs (no keys, no mouse).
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
OFF_TICK = 0x0E      # u16 LE, the Z80 1 ms tick (proto/slnx.h); an event carries its low byte
OFF_HEAD, OFF_TAIL, OFF_RING = 0x10, 0x11, 0x100
OFF_CMD_HEAD, OFF_CMD_TAIL, OFF_REPLY_ST, OFF_REPLY_SEQ = 0x13, 0x14, 0x15, 0x16
OFF_CMDRING, CMD_N, CMD_LEN, CMD_SUM_SEED = 0x500, 64, 8, 0x5A
OP_PING, RS_OK = 0x00, 0
OFF_STATE_SEQ, OFF_STATE_LEN, STATE_MAX = 0x700, 0x701, 2048
PING_POLLS = 50      # 10 ms apart: the 500 ms reply wait
STATE_POLLS = 100    # 10 ms apart: the 1 s the state seq may stay odd
EV_ON, EV_OFF = 0x90, 0x80
STEP_S = 60 / 140 / 4    # a 16th note at 140 BPM
OFF_EARLY_S = 0.02       # a note-off this much before its step ends, so the next note on the track starts clean
# TUNE: an original four-bar trance loop in A minor, Am F C G. One row per track, each note
# (start step, note, length in steps, velocity), 16 steps a bar. Track 3 is a drum track: GM notes (36 kick,
# 39 clap, 46 open hat). It has 108 notes, so 216 events, less than the 256-entry ring holds.
_BARS = (  # per bar: bass root, chord, lead notes on _LEAD_STEPS
    (45, (57, 60, 64), (69, 72, 76, 81, 76, 72, 74, 76, 72, 69)),     # Am
    (41, (53, 57, 60), (65, 69, 72, 77, 72, 69, 72, 74, 72, 69)),     # F
    (48, (55, 60, 64), (67, 72, 76, 79, 76, 72, 74, 76, 79, 76)),     # C
    (43, (55, 59, 62), (67, 71, 74, 79, 74, 71, 74, 79, 83, 81)))     # G
_LEAD_STEPS = (0, 2, 3, 5, 6, 8, 10, 11, 13, 14)


def _tune():
    lead, bass, pad, drums = [], [], [], []
    for bar, (root, chord, riff) in enumerate(_BARS):
        b = 16 * bar
        lead += [(b + st, n, 1, 100) for st, n in zip(_LEAD_STEPS, riff, strict=True)]
        bass += [(b + st, root, 2, 110) for st in (2, 6, 10, 14)]
        pad += [(b, n, 16, 70) for n in chord]
        drums += [(b + st, 36, 1, 120) for st in (0, 4, 8, 12)]
        drums += [(b + st, 39, 1, 100) for st in (4, 12)]
        drums += [(b + st, 46, 1, 80) for st in (2, 6, 10, 14)]
    return (lead, bass, pad, drums)


def _events(tune):
    """The loop as (time in s, status, note, velocity), in time order; at the same time the note-offs first."""
    ev = []
    for track, notes in enumerate(tune):
        for start, note, length, vel in notes:
            ev.append((start * STEP_S, 1, EV_ON | track, note, vel))
            ev.append(((start + length) * STEP_S - OFF_EARLY_S, 0, EV_OFF | track, note, 0))
    return [(t, st, n, v) for t, _, st, n, v in sorted(ev)]


TUNE = _tune()
EVENTS = _events(TUNE)
EXPECTED = len(EVENTS)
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
    """Write one event as the Z80 does (entry, then head), with the CPU paused. The entry's tick byte is the header
    tick read just now, so nextboxd sees the event as fresh as a real key (age 0)."""
    for _ in range(FULL_TRIES):
        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            tick = dbg.mem_read(page, OFF_TICK, 1)[0]
            head, tail = dbg.mem_read(page, OFF_HEAD, 2)
            if (head + 1) & 0xFF != tail:
                dbg.mem_write(page, OFF_RING + 4 * head, bytes((status, d1, d2, tick)))
                dbg.mem_write(page, OFF_HEAD, bytes(((head + 1) & 0xFF,)))    # last: publishes the entry
                return
        finally:
            dbg.cpu_resume()
        sleep(0.01)
    raise SmokeError("event ring full (head %d, tail %d): nextboxd is not reading it" % (head, tail))


def send_ping(dbg, page, sleep):
    """Write a PING as the Z80 does (entry, then CMD_HEAD), CPU paused. Returns its seq."""
    for _ in range(FULL_TRIES):
        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            head, tail = dbg.mem_read(page, OFF_CMD_HEAD, 2)
            if (head + 1) & (CMD_N - 1) != tail:
                prev = dbg.mem_read(page, OFF_CMDRING + CMD_LEN * ((head - 1) & (CMD_N - 1)), 1)[0]
                seq = (prev + 1) & 0xFF or 1
                body = bytes((seq, OP_PING, 0, 0, 0, 0, 0))
                entry = body + bytes(((CMD_SUM_SEED + sum(body)) & 0xFF,))
                dbg.mem_write(page, OFF_CMDRING + CMD_LEN * head, entry)
                dbg.mem_write(page, OFF_CMD_HEAD, bytes(((head + 1) & (CMD_N - 1),)))    # last: publishes
                return seq
        finally:
            dbg.cpu_resume()
        sleep(0.01)
    raise SmokeError("command ring full (head %d, tail %d): nextboxd is not reading it" % (head, tail))


def wait_reply(dbg, page, seq, sleep):
    for _ in range(PING_POLLS):
        rseq, rst = dbg.mem_read(page, OFF_REPLY_ST, 2)[::-1]
        if rseq == seq and rst == RS_OK:
            return True
        sleep(0.01)
    return False


def check_state(dbg, page, sleep):
    for _ in range(STATE_POLLS):
        seq = dbg.mem_read(page, OFF_STATE_SEQ, 1)[0]
        if not seq & 1:
            break
        sleep(0.01)
    else:
        raise SmokeError("state block torn (seq odd for 1 s)")
    n = int.from_bytes(dbg.mem_read(page, OFF_STATE_LEN, 2), "little")
    if not 1 <= n <= STATE_MAX:
        raise SmokeError("state block: STATE_LEN=%d, expected 1..%d" % (n, STATE_MAX))
    return n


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


def play(dbg, page, sleep, clock, d2=None):
    """Write EVENTS into the ring, each at its time from now (a late one goes at once); d2: the data2 of every event,
    None for the velocity of a note on and 0 for a note off."""
    t0 = clock()
    for t, status, note, vel in EVENTS:
        wait = t0 + t - clock()
        if wait > 0:
            sleep(wait)
        push_event(dbg, page, status, note, vel if d2 is None else d2, sleep)


def smoke(dbg, sock, out, sleep, clock=time.monotonic, d2=None):
    before = read_stats(sock)
    if "attached" not in before:
        raise SmokeError("nextboxd's stats have no attached= key: deploy the current nextboxd (make run-pi)")
    if before["attached"] != 1:
        raise SmokeError("nextboxd is not attached (attached=0): start the app (make run-next APP=spike) "
                         "and nextboxd in attach mode (NEXTBOXD_ARGS empty)")
    page = find_mailbox(dbg, before)
    print("smoke: nextboxd attached to page %d, events=%d; writing %d events" % (page, before.get("events", 0),
                                                                            EXPECTED), file=out, flush=True)
    play(dbg, page, sleep, clock, d2)
    sleep(WAIT_S)
    after = read_stats(sock)
    bad = check(before, after)
    summary = "events %d -> %d, xruns=%d, ev_dropped=%d, link_errors=%d, key_to_dac_us_max=%d" % (
        before.get("events", 0), after.get("events", 0), after.get("xruns", 0), after.get("ev_dropped", 0),
        after.get("link_errors", 0), after.get("key_to_dac_us_max", 0))
    if bad:
        print("smoke FAILED: %s (%s)" % ("; ".join(bad), summary), file=out)
        return 1
    cmds0 = after.get("cmds", 0)
    seq = send_ping(dbg, page, sleep)
    if not wait_reply(dbg, page, seq, sleep):
        raise SmokeError("no reply to PING (seq %d)" % seq)
    final = read_stats(sock)
    if final.get("cmds", 0) - cmds0 != 1:
        raise SmokeError("cmds %+d after the PING, expected +1" % (final.get("cmds", 0) - cmds0))
    if final.get("state_writes", 0) > 0:
        summary += ", state_len=%d" % check_state(dbg, page, sleep)
    print("smoke OK (%s)" % summary, file=out)
    return 0


def main(argv=None, dbg=None, out=None, sleep=time.sleep, clock=time.monotonic):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="smoke", description=__doc__.split("\n\n")[0])
    ap.add_argument("--sock", default=STATS_SOCK, help="nextboxd's stats socket (default %s)" % STATS_SOCK)
    ap.add_argument("--d2", type=lambda v: int(v, 0), choices=range(256), metavar="N",
                    help="data2 of every event, 0..255 (default: the velocity of a note on, 0 for a note off)")
    args = ap.parse_args(argv)
    try:
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return smoke(dbg, args.sock, out, sleep, clock, args.d2)
    except (SmokeError, pidbg.PiDbgError) as e:
        print("smoke FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
