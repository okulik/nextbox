#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make perfcheck: the render CPU with punches and rolls running; run on the Pi (plan 5a task 9).

Needs nextbox-sloop running on the Next and attached, nextboxd attached with the demo playing (the Pi has a song to
render), nobody at the keys and the mouse (as smoke.py: the tool is a second producer on the event ring and the
command ring, each write with the Z80 paused). It samples render CPU (period_ns_avg / one 64-frame period) from
nextboxd's stats socket every 100 ms, as filesmoke.py does, through four phases:

  demo     10 s   nothing written: the demo playing
  punch     5 s   the Pi view set to PUNCH (SLC_VIEW SLV_PUNCH: the throws only follow the hold keys while the view is
                  PUNCH, sloop_keys.c keys_view), then a PUNCH tile down: white key 0 (F3) on track 0
  throws    5 s   both hold keys down, as TRUE VIDEO and INV VIDEO are on the Next (REV THROW, ECHO THROW): a CTL event
  roll     10 s   the holds up, the punch up, the view back to TRACKS (SLV_TRACKS), then two ROLL pads down on the
                  drum track: the pads of lanes 0 and 2 (drums.c key_of_lane: keys 0 and 4)

The events are the Next key events of proto/sloop_cmd.h: status 0x90 | track down, 0x80 | track up, 0xB0 | track a hold
key changed (d1 0); d1 = SLOOP key number | 0x80; d2 = SLK_LAYER | holds | SLK_OCT, octave 0 being 3 << 5 = 0x60, so
PUNCH is 0x61 (+ SLK_H0 0x08 + SLK_H1 0x10 = 0x79) and ROLL 0x63.

It prints the average and the maximum render CPU per phase, the xruns that happened during the run, and
key_to_dac_us_max (since nextboxd started). It exits 1 if any phase averages 60 % or more, or any xrun happened.
The Pi view is set to PUNCH and back to TRACKS behind the app's back: the app shows what it likes. The keys and the
view are let go whatever happens.
"""
import argparse
import os
import sys
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
for _p in (_HERE, os.path.join(_HERE, "nxdev"),                    # on the Pi: /opt/nextbox
           os.path.join(_HERE, "..", "..", "..", "platform", "tools"),
           os.path.join(_HERE, "..", "..", "..", "platform", "tools", "nxdev")):
    if os.path.isdir(_p) and _p not in sys.path:
        sys.path.insert(0, _p)
import pidbg  # noqa: E402
import smoke  # noqa: E402

PERIOD_NS = 1451247          # 64 frames at 44,100 Hz: render CPU = period_ns_avg / PERIOD_NS
STATS_S = 0.1
LIMIT_PCT = 60.0

SLC_VIEW, SLV_TRACKS, SLV_PUNCH = 0x17, 0, 11
EV_ON, EV_OFF, EV_CTL = 0x90, 0x80, 0xB0
SLK_KEY, SLK_H0, SLK_H1 = 0x80, 0x08, 0x10
OCT0 = 3 << 5                # SLK_OCT: the Next octave 0, + 3
D2_PUNCH = 1 | OCT0          # SLK_L_FX
D2_THROWS = D2_PUNCH | SLK_H0 | SLK_H1
D2_ROLL = 3 | OCT0           # SLK_L_ROLL
PUNCH_KEY = 0                # F3, the first white key (a tile of PUNCH)
ROLL_KEYS = (0, 4)           # key_of_lane(0), key_of_lane(2)
DRUM_TRACK = 3


class Phase:
    """seconds: the sampling time; view: set (SLC_VIEW) before start, None to leave it; start: the events (status, d1,
    d2) written at the start; end: written after the sampling."""

    def __init__(self, name, seconds, view=None, start=(), end=()):
        self.name, self.seconds, self.view = name, seconds, view
        self.start, self.end = list(start), list(end)


PHASES = (
    Phase("demo", 10),
    Phase("punch", 5, view=SLV_PUNCH, start=[(EV_ON | 0, SLK_KEY | PUNCH_KEY, D2_PUNCH)]),
    Phase("throws", 5, view=SLV_PUNCH, start=[(EV_CTL | 0, 0, D2_THROWS)],
          end=[(EV_CTL | 0, 0, D2_PUNCH), (EV_OFF | 0, SLK_KEY | PUNCH_KEY, D2_PUNCH)]),
    Phase("roll", 10, view=SLV_TRACKS,
          start=[(EV_ON | DRUM_TRACK, SLK_KEY | k, D2_ROLL) for k in ROLL_KEYS],
          end=[(EV_OFF | DRUM_TRACK, SLK_KEY | k, D2_ROLL) for k in ROLL_KEYS]),
)
PHASE_HOOK = None            # tests: called with each phase's name as it starts


def send_event(dbg, page, status, d1, d2, sleep):
    smoke.push_event(dbg, page, status, d1, d2, sleep)


def send_view(dbg, page, view, sleep):
    """SLC_VIEW view, as the Z80 writes a command (entry, then CMD_HEAD, CPU paused), then waits for its reply."""
    for _ in range(smoke.FULL_TRIES):
        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            head, tail = dbg.mem_read(page, smoke.OFF_CMD_HEAD, 2)
            if (head + 1) & (smoke.CMD_N - 1) != tail:
                prev = dbg.mem_read(page, smoke.OFF_CMDRING + smoke.CMD_LEN * ((head - 1) & (smoke.CMD_N - 1)), 1)[0]
                seq = (prev + 1) & 0xFF or 1
                body = bytes((seq, SLC_VIEW, view, 0, 0, 0, 0))
                entry = body + bytes(((smoke.CMD_SUM_SEED + sum(body)) & 0xFF,))
                dbg.mem_write(page, smoke.OFF_CMDRING + smoke.CMD_LEN * head, entry)
                dbg.mem_write(page, smoke.OFF_CMD_HEAD, bytes(((head + 1) & (smoke.CMD_N - 1),)))
                break
        finally:
            dbg.cpu_resume()
        sleep(0.01)
    else:
        raise smoke.SmokeError("command ring full: nextboxd is not reading it")
    if not smoke.wait_reply(dbg, page, seq, sleep):
        raise smoke.SmokeError("no reply to SLC_VIEW %d (seq %d)" % (view, seq))


def sample(sock, seconds, sleep):
    """Render CPU in percent, every STATS_S for `seconds`."""
    out = []
    for _ in range(round(seconds / STATS_S)):
        p = smoke.read_stats(sock).get("period_ns_avg")
        if p:
            out.append(100.0 * p / PERIOD_NS)
        sleep(STATS_S)
    return out


def run_phases(dbg, page, sock, out, sleep):
    """The phases in order; returns {name: [percent]}. Whatever happens, the keys held and the view are let go."""
    results, held, view = {}, [], None
    try:
        for ph in PHASES:
            if PHASE_HOOK:
                PHASE_HOOK(ph.name)
            if ph.view is not None and ph.view != view:
                send_view(dbg, page, ph.view, sleep)
                view = ph.view
            for ev in ph.start:
                send_event(dbg, page, *ev, sleep)
                held.append(ev)
            results[ph.name] = sample(sock, ph.seconds, sleep)
            for ev in ph.end:
                send_event(dbg, page, *ev, sleep)
            print("perfcheck: %s done" % ph.name, file=out, flush=True)
        held = []
    finally:
        # Held keys let go in reverse, with the layer bits of their own down; the view back to TRACKS
        for st, d1, d2 in reversed(held):
            if st & 0xF0 in (EV_ON, EV_CTL):
                try:
                    send_event(dbg, page, (EV_OFF if st & 0xF0 == EV_ON else EV_CTL) | (st & 0x0F), d1,
                               D2_PUNCH if d2 & SLK_H0 else d2, sleep)
                except (smoke.SmokeError, pidbg.PiDbgError):
                    pass
        if view not in (None, SLV_TRACKS):
            try:
                send_view(dbg, page, SLV_TRACKS, sleep)
            except (smoke.SmokeError, pidbg.PiDbgError):
                pass
    return results


def verdict(results, xruns):
    """The failures as strings."""
    bad = []
    for name, vals in results.items():
        if not vals:
            bad.append("%s: render CPU not sampled (no period_ns_avg in the stats)" % name)
        elif sum(vals) / len(vals) >= LIMIT_PCT:
            bad.append("%s: average render CPU %.1f %%, the limit is under %d %%" % (
                name, sum(vals) / len(vals), LIMIT_PCT))
    if xruns:
        bad.append("xruns +%d during the run, expected 0" % xruns)
    return bad


def perfcheck(dbg, sock, out, sleep):
    before = smoke.read_stats(sock)
    if before.get("attached") != 1:
        raise smoke.SmokeError("nextboxd is not attached (attached=%s): start the app and nextboxd in attach mode"
                               % before.get("attached"))
    page = smoke.find_mailbox(dbg, before)
    print("perfcheck: nextboxd attached to page %d; %d s in four phases" % (
        page, sum(p.seconds for p in PHASES)), file=out, flush=True)
    results = run_phases(dbg, page, sock, out, sleep)
    after = smoke.read_stats(sock)
    xruns = after.get("xruns", 0) - before.get("xruns", 0)
    for name, vals in results.items():
        if vals:
            print("  %-7s render CPU avg %.1f %%, max %.1f %% (%d samples)" % (
                name, sum(vals) / len(vals), max(vals), len(vals)), file=out)
    summary = "xruns +%d, key_to_dac_us_max=%d" % (xruns, after.get("key_to_dac_us_max", 0))
    bad = verdict(results, xruns)
    if bad:
        print("perfcheck FAILED: %s (%s)" % ("; ".join(bad), summary), file=out)
        return 1
    print("perfcheck OK (%s)" % summary, file=out)
    return 0


def main(argv=None, dbg=None, out=None, sleep=time.sleep):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="perfcheck", description=__doc__.split("\n\n")[0])
    ap.add_argument("--sock", default=smoke.STATS_SOCK, help="nextboxd's stats socket (default %s)" % smoke.STATS_SOCK)
    args = ap.parse_args(argv)
    try:
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return perfcheck(dbg, args.sock, out, sleep)
    except (smoke.SmokeError, pidbg.PiDbgError) as e:
        print("perfcheck FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
