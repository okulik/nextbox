#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make perfcheck: the render CPU with punches and rolls running; run on the Pi (plan 5a task 9).

Needs nextbox-sloop running on the Next and attached, nextboxd attached with the demo playing (the Pi has a song to
render), nobody at the keys and the mouse (as smoke.py: the tool is a second producer on the event ring and the
command ring, each write with the Z80 paused). It samples render CPU (period_ns_avg / one 64-frame period) from
nextboxd's stats socket every 100 ms, as filesmoke.py does, through five phases:

  demo     10 s   nothing written: the demo playing
  punch     5 s   the Pi view set to PUNCH (SLC_VIEW SLV_PUNCH: the throws only follow the hold keys while the view is
                  PUNCH, sloop_keys.c keys_view), then a PUNCH tile down: white key 0 (F3) on track 0
  throws    5 s   both hold keys down, as TRUE VIDEO and INV VIDEO are on the Next (REV THROW, ECHO THROW): a CTL event
  roll     10 s   the holds up, the punch up, the view to TRACKS (SLV_TRACKS), the drum track selected (SLC_SELECT 3:
                  the Pi plays a key on the selected track and ignores the event's track nibble), then two ROLL pads
                  down: the pads of lanes 0 and 2 (drums.c key_of_lane: keys 0 and 4)
  page     10 s   the roll over, synth track 0 selected, the view to PAGES on the FX button (SLC_VIEW SLV_PAGES,
                  SLG_B_FX: the Pi builds the page image of the FX page, bulk slot 4, every period it changes), and
                  every 100 ms SLC_PAGE on its first card, DIST (value 0 = card 0 x 4 + place 0), +1, then -1

The events are the Next key events of proto/sloop_cmd.h: status 0x90 | track down, 0x80 | track up, 0xB0 | track a hold
key changed (d1 0); d1 = SLOOP key number | 0x80; d2 = SLK_LAYER | holds | SLK_OCT, octave 0 being 3 << 5 = 0x60, so
PUNCH is 0x61 (+ SLK_H0 0x08 + SLK_H1 0x10 = 0x79) and ROLL 0x63.

It prints the average and the maximum render CPU per phase, the xruns that happened during the run, and
key_to_dac_us_max (since nextboxd started). It exits 1 if any phase averages 60 % or more, or any xrun happened.
The Pi's view and selected track are read from the state block first, changed behind the app's back as above, and put
back at the end; the keys and holds are let go too, whatever happens. The app must not be on a page screen when it
starts (read_state does not read the page button, SLS_VGROUP, so the view is put back without it), and the run marks
the song changed (SLC_PAGE does), so the app's autosave runs during the page phase (files.c, SLC_FILE MAKE_SONG and
SAVED through the app's own seq): its replies share the one reply slot with this tool's, which can then miss one. The
tool says so with a "perfcheck: warning" line when an entry of the app follows its own in the command ring.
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

SLC_SELECT, SLC_VIEW, SLC_PAGE, SLV_TRACKS, SLV_PUNCH, SLV_PAGES = 0x11, 0x17, 0x25, 0, 11, 15
SLG_B_FX = 2                 # sloop_page.h: the FX button; its card 0 is FX (DIST CHOR DLY REV) on a synth track
PAGE_VALUE = 0               # card 0 x 4 + place 0: DIST
OFF_STATE = 0x710               # SLNX_OFF_STATE (platform/proto/slnx.h): the state block data
SLS_SEL, SLS_VIEW = 1, 123      # the state block (proto/sloop_state.h): the selected track, the screen
EV_ON, EV_OFF, EV_CTL = 0x90, 0x80, 0xB0
SLK_KEY, SLK_H0, SLK_H1 = 0x80, 0x08, 0x10
OCT0 = 3 << 5                # SLK_OCT: the Next octave 0, + 3
D2_PUNCH = 1 | OCT0          # SLK_L_FX
D2_THROWS = D2_PUNCH | SLK_H0 | SLK_H1
D2_ROLL = 3 | OCT0           # SLK_L_ROLL
PUNCH_KEY = 0                # F3, the first white key (a tile of PUNCH)
ROLL_KEYS = (0, 4)           # key_of_lane(0), key_of_lane(2)
DRUM_TRACK = 3
SYNTH_TRACK = 0


class Phase:
    """seconds: the sampling time; view: set (SLC_VIEW) before start, None to leave it; start: the events (status, d1,
    d2) written at the start; end: written after the sampling. track: selected (SLC_SELECT) before start. button: the
    a1 of SLC_VIEW (the page button on SLV_PAGES). steps: the SLC_PAGE steps, one a sample, in turn."""

    def __init__(self, name, seconds, view=None, start=(), end=(), track=None, button=0, steps=()):
        self.name, self.seconds, self.view, self.track = name, seconds, view, track
        self.start, self.end = list(start), list(end)
        self.button, self.steps = button, tuple(steps)


PHASES = (
    Phase("demo", 10),
    Phase("punch", 5, view=SLV_PUNCH, start=[(EV_ON | 0, SLK_KEY | PUNCH_KEY, D2_PUNCH)]),
    Phase("throws", 5, view=SLV_PUNCH, start=[(EV_CTL | 0, 0, D2_THROWS)],
          end=[(EV_CTL | 0, 0, D2_PUNCH), (EV_OFF | 0, SLK_KEY | PUNCH_KEY, D2_PUNCH)]),
    Phase("roll", 10, view=SLV_TRACKS, track=DRUM_TRACK,
          start=[(EV_ON | DRUM_TRACK, SLK_KEY | k, D2_ROLL) for k in ROLL_KEYS],
          end=[(EV_OFF | DRUM_TRACK, SLK_KEY | k, D2_ROLL) for k in ROLL_KEYS]),
    Phase("page", 10, view=SLV_PAGES, track=SYNTH_TRACK, button=SLG_B_FX, steps=(+1, -1)),
)
PHASE_HOOK = None            # tests: called with each phase's name as it starts


def send_event(dbg, page, status, d1, d2, sleep):
    smoke.push_event(dbg, page, status, d1, d2, sleep)


def send_cmd(dbg, page, op, a0, sleep, a1=0, a2=0):
    """Command with up to three arguments (a2 a byte: a step is its int8), as the Z80 writes it (entry, then CMD_HEAD,
    CPU paused), then waits for the reply."""
    for _ in range(smoke.FULL_TRIES):
        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            head, tail = dbg.mem_read(page, smoke.OFF_CMD_HEAD, 2)
            if (head + 1) & (smoke.CMD_N - 1) != tail:
                prev = dbg.mem_read(page, smoke.OFF_CMDRING + smoke.CMD_LEN * ((head - 1) & (smoke.CMD_N - 1)), 1)[0]
                seq = (prev + 1) & 0xFF or 1
                body = bytes((seq, op, a0, a1, a2 & 0xFF, 0, 0))
                entry = body + bytes(((smoke.CMD_SUM_SEED + sum(body)) & 0xFF,))
                slot = head
                dbg.mem_write(page, smoke.OFF_CMDRING + smoke.CMD_LEN * head, entry)
                dbg.mem_write(page, smoke.OFF_CMD_HEAD, bytes(((head + 1) & (smoke.CMD_N - 1),)))
                break
        finally:
            dbg.cpu_resume()
        sleep(0.01)
    else:
        raise smoke.SmokeError("command ring full: nextboxd is not reading it")
    if not smoke.wait_reply(dbg, page, seq, sleep):
        rst, rseq = dbg.mem_read(page, smoke.OFF_REPLY_ST, 2)
        head, tail = dbg.mem_read(page, smoke.OFF_CMD_HEAD, 2)
        to_head, to_tail = (head - slot) & (smoke.CMD_N - 1), (tail - slot) & (smoke.CMD_N - 1)
        # The one reply slot holds the latest answer only, and the Next app writes the same ring: its autosave (files.c,
        # SLC_FILE MAKE_SONG and SAVED, with its own seq) while the song is marked changed, as the page phase does. So
        # a reply that is not ours (another seq) is no error when an entry that is not ours sits after ours and the Pi
        # has taken ours (the tail has passed it): the command went through, its answer was overwritten. Anything else
        # is a command lost or late.
        if rseq != seq and 1 <= to_tail <= to_head and to_head >= 2:
            print("perfcheck: warning: no reply read for command 0x%02X (seq %d): the app's entry follows it;"
                  " the slot holds seq %d status %d" % (op, seq, rseq, rst), flush=True)
            return
        raise smoke.SmokeError("no OK reply to command 0x%02X %d (seq %d; the reply read seq %d status %d)" % (
            op, a0, seq, rseq, rst))


def send_view(dbg, page, view, sleep, button=0):
    send_cmd(dbg, page, SLC_VIEW, view, sleep, button)


def send_page(dbg, page, button, value, steps, sleep):
    send_cmd(dbg, page, SLC_PAGE, button, sleep, value, steps)


def send_select(dbg, page, track, sleep):
    send_cmd(dbg, page, SLC_SELECT, track, sleep)


def read_state(dbg, page, sleep):
    """(the selected track, the view) the Pi applied, from the state block (seq even and unchanged around the reads)."""
    for _ in range(smoke.STATE_POLLS):
        seq = dbg.mem_read(page, smoke.OFF_STATE_SEQ, 1)[0]
        if not seq & 1:
            sel = dbg.mem_read(page, OFF_STATE + SLS_SEL, 1)[0]
            view = dbg.mem_read(page, OFF_STATE + SLS_VIEW, 1)[0]
            if dbg.mem_read(page, smoke.OFF_STATE_SEQ, 1)[0] == seq:
                return sel, view
        sleep(0.01)
    raise smoke.SmokeError("state block torn or not written: cannot read the selected track and the view")


def sample(sock, seconds, sleep, each=None):
    """Render CPU in percent, every STATS_S for `seconds`; each(i), if given, is called before every sample."""
    out = []
    for i in range(round(seconds / STATS_S)):
        if each:
            each(i)
        p = smoke.read_stats(sock).get("period_ns_avg")
        if p:
            out.append(100.0 * p / PERIOD_NS)
        sleep(STATS_S)
    return out


def let_go_by(ev, held):
    """True if the event ev (a key up, or a hold change) lets go of the held event: the same key, or a hold change."""
    if ev[0] & 0xF0 == EV_OFF:
        return held[0] & 0xF0 == EV_ON and (held[0] & 0x0F, held[1]) == (ev[0] & 0x0F, ev[1])
    return ev[0] & 0xF0 == EV_CTL and held[0] & 0xF0 == EV_CTL


def run_phases(dbg, page, sock, out, sleep, only=None):
    """The phases in order; returns {name: [percent]}. Whatever happens, the keys held are let go and the selected
    track and the view the Pi had come back."""
    results, held = {}, []
    sel0, view0 = read_state(dbg, page, sleep)
    sel, view = sel0, view0
    try:
        for ph in PHASES:
            if only and ph.name not in only:
                continue
            if PHASE_HOOK:
                PHASE_HOOK(ph.name)
            if ph.track is not None and ph.track != sel:
                sel = ph.track
                send_select(dbg, page, sel, sleep)
            if ph.view is not None and ph.view != view:
                view = ph.view
                if ph.button:
                    send_view(dbg, page, view, sleep, ph.button)
                else:
                    send_view(dbg, page, view, sleep)
            for ev in ph.start:
                send_event(dbg, page, *ev, sleep)
                held.append(ev)
            each = None
            if ph.steps:
                def each(i, ph=ph):
                    send_page(dbg, page, ph.button, PAGE_VALUE, ph.steps[i % len(ph.steps)], sleep)
            results[ph.name] = sample(sock, ph.seconds, sleep, each)
            for ev in ph.end:
                send_event(dbg, page, *ev, sleep)
                held = [h for h in held if not let_go_by(ev, h)]
            print("perfcheck: %s done" % ph.name, file=out, flush=True)
    finally:
        # Held keys let go in reverse, with the layer bits of their own down; then the track and the view
        for st, d1, d2 in reversed(held):
            if st & 0xF0 in (EV_ON, EV_CTL):
                try:
                    send_event(dbg, page, (EV_OFF if st & 0xF0 == EV_ON else EV_CTL) | (st & 0x0F), d1,
                               D2_PUNCH if d2 & SLK_H0 else d2, sleep)
                except (smoke.SmokeError, pidbg.PiDbgError):
                    pass
        for changed, send, was in ((sel != sel0, send_select, sel0), (view != view0, send_view, view0)):
            if changed:
                try:
                    send(dbg, page, was, sleep)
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


def perfcheck(dbg, sock, out, sleep, only=None):
    before = smoke.read_stats(sock)
    if before.get("attached") != 1:
        raise smoke.SmokeError("nextboxd is not attached (attached=%s): start the app and nextboxd in attach mode"
                               % before.get("attached"))
    page = smoke.find_mailbox(dbg, before)
    print("perfcheck: nextboxd attached to page %d; %d phases, %d s" % (
        page, *(lambda ps: (len(ps), sum(p.seconds for p in ps)))([p for p in PHASES if not only or p.name in only])),
        file=out, flush=True)
    results = run_phases(dbg, page, sock, out, sleep, only)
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
    ap.add_argument("--only", nargs="+", choices=[p.name for p in PHASES], metavar="PHASE",
                    help="run only these phases (a latency run under the page phase alone: --only page)")
    args = ap.parse_args(argv)
    try:
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return perfcheck(dbg, args.sock, out, sleep, args.only)
    except (smoke.SmokeError, pidbg.PiDbgError) as e:
        print("perfcheck FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
