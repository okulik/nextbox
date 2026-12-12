# SPDX-License-Identifier: GPL-3.0-only
import contextlib
import io
import math
import os
import sys
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import perfcheck  # noqa: E402  (tools/perfcheck.py, which puts platform/tools and nxdev on the path)

PERIOD = perfcheck.PERIOD_NS


class Rig:
    """The Pi stood in for: every event and command written is recorded in order; the stats socket answers with the
    render CPU (percent of a period) the test gives for the phase being sampled, and the counters it gives."""

    def __init__(self, cpu=None, xruns=0):
        self.log = []                   # ("ev", status, d1, d2) and ("view", n) in the order written
        self.cpu = cpu or {}            # phase name -> percent
        self.xruns = xruns
        self.slept = 0.0

    def phase(self):
        name = "demo"
        for entry in self.log:
            if entry[0] == "phase":
                name = entry[1]
        return name

    def stats(self, _sock):
        return {"attached": 1, "page": 7, "xruns": self.xruns, "key_to_dac_us_max": 6500,
                "period_ns_avg": math.ceil(PERIOD * self.cpu.get(self.phase(), 20) / 100)}

    def run(self, *argv):
        out = io.StringIO()

        def mark(name):
            self.log.append(("phase", name))

        def event(_dbg, _page, st, d1, d2, _sleep):
            self.log.append(("ev", st, d1, d2))

        def view(_dbg, _page, v, _sleep, button=0):
            self.log.append(("view", v, button) if button else ("view", v))

        def page(_dbg, _page, button, value, steps, _sleep):
            self.log.append(("page", button, value, steps))

        def select(_dbg, _page, t, _sleep):
            self.log.append(("select", t))

        with mock.patch.object(perfcheck.smoke, "read_stats", self.stats), \
                mock.patch.object(perfcheck.smoke, "find_mailbox", lambda *_: 7), \
                mock.patch.object(perfcheck, "send_event", event), \
                mock.patch.object(perfcheck, "send_view", view), \
                mock.patch.object(perfcheck, "send_select", select), \
                mock.patch.object(perfcheck, "send_page", page), \
                mock.patch.object(perfcheck, "read_state", lambda *_: (1, 5)), \
                mock.patch.object(perfcheck, "PHASE_HOOK", mark):
            rc = perfcheck.main(list(argv), dbg=object(), out=out, sleep=lambda s: None)
        return rc, out.getvalue()


class EventBytes(unittest.TestCase):
    def test_event_bytes(self):
        """The events of each phase, byte for byte (Global Constraints, the key event)."""
        ph = {p.name: p for p in perfcheck.PHASES}
        self.assertEqual(list(ph), ["demo", "punch", "throws", "roll", "page"])
        self.assertEqual(ph["demo"].start, [])
        # PUNCH: white key 0 (F3), layer FX 1 | SLK_OCT 3 << 5 = 0x61, on track 0, view PUNCH
        self.assertEqual(ph["punch"].view, 11)
        self.assertEqual(ph["punch"].start, [(0x90, 0x80, 0x61)])
        # both hold keys down: a CTL event, d1 0, d2 = 0x61 | SLK_H0 0x08 | SLK_H1 0x10 = 0x79
        self.assertEqual(ph["throws"].view, 11)
        self.assertEqual(ph["throws"].start, [(0xB0, 0x00, 0x79)])
        # the holds up, then the key up; the view back to TRACKS
        self.assertEqual(ph["throws"].end, [(0xB0, 0x00, 0x61), (0x80, 0x80, 0x61)])
        # ROLL: pads of lanes 0 and 2 = keys 0 and 4, on the drum track 3, layer ROLL 3 | 0x60 = 0x63
        self.assertEqual((ph["roll"].view, ph["roll"].track), (0, 3))
        self.assertEqual(ph["roll"].start, [(0x93, 0x80, 0x63), (0x93, 0x84, 0x63)])
        self.assertEqual(ph["roll"].end, [(0x83, 0x80, 0x63), (0x83, 0x84, 0x63)])
        for p in ph.values():
            self.assertEqual(p.seconds, 5 if p.name in ("punch", "throws") else 10)

    def test_events_reach_the_ring_in_order(self):
        rig = Rig()
        rc, _ = rig.run()
        self.assertEqual(rc, 0)
        evs = [e for e in rig.log if e[0] in ("ev", "view", "select")]
        self.assertEqual(evs, [
            ("view", 11), ("ev", 0x90, 0x80, 0x61), ("ev", 0xB0, 0x00, 0x79),
            ("ev", 0xB0, 0x00, 0x61), ("ev", 0x80, 0x80, 0x61), ("select", 3), ("view", 0),
            ("ev", 0x93, 0x80, 0x63), ("ev", 0x93, 0x84, 0x63), ("ev", 0x83, 0x80, 0x63), ("ev", 0x83, 0x84, 0x63),
            ("select", 0), ("view", 15, 2), ("select", 1), ("view", 5)])

    def test_page_phase_commands(self):
        """The page phase: SLC_VIEW SLV_PAGES FX on the synth track 0, then SLC_PAGE DIST +1, -1 in turn, 100 ms
        apart; and the command bytes as the Z80 writes them."""
        ph = {p.name: p for p in perfcheck.PHASES}["page"]
        self.assertEqual((ph.seconds, ph.view, ph.track, ph.button, ph.steps), (10, 15, 0, 2, (1, -1)))
        rig = Rig()
        rc, _ = rig.run()
        self.assertEqual(rc, 0)
        pages = [e for e in rig.log if e[0] == "page"]
        self.assertEqual(len(pages), 100)
        self.assertEqual(pages[:3], [("page", 2, 0, 1), ("page", 2, 0, -1), ("page", 2, 0, 1)])
        ring = FakeRing()
        perfcheck.send_cmd(ring, 7, 0x25, 2, lambda s: None, 0, -1)
        self.assertEqual(ring.entries[0][1:7], bytes((0x25, 2, 0, 0xFF, 0, 0)))
        perfcheck.send_view(ring, 7, 15, lambda s: None, 2)
        self.assertEqual(ring.entries[1][1:7], bytes((0x17, 15, 2, 0, 0, 0)))

    def test_only_runs_the_phases_named(self):
        rig = Rig()
        rc, out = rig.run("--only", "page")
        self.assertEqual(rc, 0, out)
        self.assertEqual([e for e in rig.log if e[0] == "phase"], [("phase", "page")])
        self.assertNotIn("punch", out)

    def test_reply_missing(self):
        """No reply for our command: decided from the ring. Our entry taken by the Pi and an entry of the app after it
        is a warning (the reply slot was overwritten); with no entry after ours, a BADARG, or our entry not taken, an
        error."""
        def run(status=0, later=True, taken=True):
            ring = FakeRing(answer=False, drain=False)
            ring.head = ring.tail = 5
            ring.reply = (status, 1 if status else 99)     # ours is seq 1 (the slot before it reads 0)
            real = ring.mem_write

            def write(page, off, data):
                real(page, off, data)
                if off == perfcheck.smoke.OFF_CMD_HEAD:    # ours went in at slot 5: the app writes one after it
                    ring.head = 7 if later else 6
                    ring.tail = ring.head if taken else 5
            ring.mem_write = write
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                perfcheck.send_cmd(ring, 7, 0x25, 2, lambda s: None)
            return out.getvalue()
        self.assertIn("perfcheck: warning", run())
        with self.assertRaises(perfcheck.smoke.SmokeError):
            run(later=False)                                # nothing after ours: lost or late
        with self.assertRaises(perfcheck.smoke.SmokeError):
            run(status=2)                                   # BADARG, with our seq
        with self.assertRaises(perfcheck.smoke.SmokeError):
            run(taken=False)                                # not taken by the Pi

    def test_page_phase_restores_view(self):
        """The run breaking in the page phase: the track and the view back as they were, last."""
        rig = Rig()
        stats = rig.stats
        calls = []

        def breaking(sock):
            calls.append(1)
            if len(calls) > 330:        # in the page phase
                raise perfcheck.smoke.SmokeError("socket gone")
            return stats(sock)
        rig.stats = breaking
        rc, _ = rig.run()
        self.assertEqual(rc, 1)
        evs = [e for e in rig.log if e[0] in ("view", "select")]
        self.assertEqual(evs[-2:], [("select", 1), ("view", 5)])
        self.assertIn(("view", 15, 2), evs)


class FakeRing:
    """A command ring behind mem_read and mem_write: the entries written are kept; with answer, the reply slot gets
    the seq of the last one at once; the CPU pause calls do nothing."""

    def __init__(self, answer=True, drain=True):
        self.mem = bytearray(0x1000)
        self.entries, self.answer, self.drain, self.head, self.tail, self.reply = [], answer, drain, 0, 0, (0, 0)

    def cpu_pause(self):
        pass

    cpu_resume = wait_paused = cpu_pause

    def mem_read(self, page, off, n):
        sm = perfcheck.smoke
        if off == sm.OFF_CMD_HEAD:
            return bytes((self.head, self.tail))
        if off == sm.OFF_REPLY_ST:
            return bytes(self.reply)
        return bytes(self.mem[off:off + n])

    def mem_write(self, page, off, data):
        sm = perfcheck.smoke
        if off == sm.OFF_CMD_HEAD:
            self.head = data[0]
            self.tail = self.head if self.drain else self.tail
            if self.answer:
                self.reply = (0, self.entries[-1][0])
        else:
            self.mem[off:off + len(data)] = data
            if off >= sm.OFF_CMDRING and len(data) == sm.CMD_LEN:
                self.entries.append(bytes(data))


class FakeMailbox:
    """A mailbox image behind mem_read, as pidbg gives it: the state seq reads odd the first time."""

    def __init__(self, sel, view):
        self.mem = bytearray(0x1000)
        self.mem[perfcheck.OFF_STATE + perfcheck.SLS_SEL] = sel
        self.mem[perfcheck.OFF_STATE + perfcheck.SLS_VIEW] = view
        self.seq_reads = 0

    def mem_read(self, page, off, n):
        assert page == 7
        if off == perfcheck.smoke.OFF_STATE_SEQ:
            self.seq_reads += 1
            self.mem[off] = 3 if self.seq_reads == 1 else 4     # odd: the Pi is writing; then even
        return bytes(self.mem[off:off + n])


class ReadState(unittest.TestCase):
    def test_real_read_state_reads_the_state_block(self):
        """The real read_state, against the layout of platform/proto/slnx.h and proto/sloop_state.h."""
        self.assertEqual((perfcheck.OFF_STATE, perfcheck.SLS_SEL, perfcheck.SLS_VIEW), (0x710, 1, 123))
        mb = FakeMailbox(sel=2, view=5)
        self.assertEqual(perfcheck.read_state(mb, 7, lambda s: None), (2, 5))
        self.assertGreater(mb.seq_reads, 1)             # the odd seq was retried

    def test_torn_state_raises(self):
        mb = FakeMailbox(1, 0)
        mb.mem_read = lambda page, off, n: b"\x01" if off == perfcheck.smoke.OFF_STATE_SEQ else b"\0" * n
        with self.assertRaises(perfcheck.smoke.SmokeError):
            perfcheck.read_state(mb, 7, lambda s: None)


class Verdict(unittest.TestCase):
    def test_passes_under_60(self):
        rc, out = Rig(cpu={"roll": 59}).run()
        self.assertEqual(rc, 0, out)
        self.assertIn("perfcheck OK", out)
        self.assertIn("key_to_dac_us_max=6500", out)

    def test_fails_over_60(self):
        rc, out = Rig(cpu={"throws": 61}).run()
        self.assertEqual(rc, 1)
        self.assertIn("perfcheck FAILED", out)
        self.assertIn("throws", out)

    def test_fails_at_60(self):
        rc, _ = Rig(cpu={"roll": 60}).run()
        self.assertEqual(rc, 1)

    def test_fails_on_xrun(self):
        rig = Rig()
        stats = rig.stats
        calls = []

        def rising(sock):
            s = stats(sock)
            calls.append(1)
            if len(calls) > 20:
                s["xruns"] = 1
            return s
        rig.stats = rising
        rc, out = rig.run()
        self.assertEqual(rc, 1)
        self.assertIn("xruns", out)

    def test_keys_let_go_when_the_run_breaks(self):
        rig = Rig()
        stats = rig.stats
        calls = []

        def breaking(sock):
            calls.append(1)
            if len(calls) > 160:        # in the throws phase: the punch down, both holds down
                raise perfcheck.smoke.SmokeError("socket gone")
            return stats(sock)
        rig.stats = breaking
        rc, out = rig.run()
        self.assertEqual(rc, 1)
        evs = [e for e in rig.log if e[0] in ("ev", "view", "select")]
        self.assertEqual(evs[-3:], [("ev", 0xB0, 0x00, 0x61), ("ev", 0x80, 0x80, 0x61), ("view", 5)])

    def test_select_and_view_restored_when_the_run_breaks_in_roll(self):
        rig = Rig()
        stats = rig.stats
        calls = []

        def breaking(sock):
            calls.append(1)
            if len(calls) > 230:        # in the roll phase: the drum track selected, both pads down
                raise perfcheck.smoke.SmokeError("socket gone")
            return stats(sock)
        rig.stats = breaking
        rc, _ = rig.run()
        self.assertEqual(rc, 1)
        evs = [e for e in rig.log if e[0] in ("ev", "view", "select")]
        self.assertEqual(evs[-4:], [("ev", 0x80 | 3, 0x84, 0x63), ("ev", 0x80 | 3, 0x80, 0x63),
                                    ("select", 1), ("view", 5)])

    def test_max_and_average_reported_per_phase(self):
        _, out = Rig(cpu={"punch": 30}).run()
        for name in ("demo", "punch", "throws", "roll", "page"):
            self.assertIn(name, out)
        self.assertIn("avg 30.0 %", out)


if __name__ == "__main__":
    unittest.main()
