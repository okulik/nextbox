# SPDX-License-Identifier: GPL-3.0-only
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

        def view(_dbg, _page, v, _sleep):
            self.log.append(("view", v))

        def select(_dbg, _page, t, _sleep):
            self.log.append(("select", t))

        with mock.patch.object(perfcheck.smoke, "read_stats", self.stats), \
                mock.patch.object(perfcheck.smoke, "find_mailbox", lambda *_: 7), \
                mock.patch.object(perfcheck, "send_event", event), \
                mock.patch.object(perfcheck, "send_view", view), \
                mock.patch.object(perfcheck, "send_select", select), \
                mock.patch.object(perfcheck, "read_state", lambda *_: (1, 5)), \
                mock.patch.object(perfcheck, "PHASE_HOOK", mark):
            rc = perfcheck.main(list(argv), dbg=object(), out=out, sleep=lambda s: None)
        return rc, out.getvalue()


class EventBytes(unittest.TestCase):
    def test_event_bytes(self):
        """The events of each phase, byte for byte (Global Constraints, the key event)."""
        ph = {p.name: p for p in perfcheck.PHASES}
        self.assertEqual(list(ph), ["demo", "punch", "throws", "roll"])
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
            ("ev", 0xB0, 0x00, 0x61), ("ev", 0x80, 0x80, 0x61), ("view", 0), ("select", 3),
            ("ev", 0x93, 0x80, 0x63), ("ev", 0x93, 0x84, 0x63), ("ev", 0x83, 0x80, 0x63), ("ev", 0x83, 0x84, 0x63),
            ("select", 1), ("view", 5)])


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
        for name in ("demo", "punch", "throws", "roll"):
            self.assertIn(name, out)
        self.assertIn("avg 30.0 %", out)


if __name__ == "__main__":
    unittest.main()
