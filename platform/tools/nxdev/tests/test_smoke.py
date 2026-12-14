# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import re
import socket
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import filecheck  # noqa: E402  (tools/filecheck.py)
import kbdcheck  # noqa: E402  (tools/kbdcheck.py)
import smoke  # noqa: E402  (tools/smoke.py)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402

PAGE = 221
HEAD = 0x10
TAIL = 0x11
RING = 0x100
CMD_HEAD, CMD_TAIL, REPLY_ST, REPLY_SEQ = 0x13, 0x14, 0x15, 0x16
CMDRING = 0x500
STATE_SEQ, STATE_LEN = 0x700, 0x701


class StatsStub:
    """A Unix socket that answers each connection with one stats line built from `values`, like nextboxd."""

    def __init__(self, **values):
        self.values = dict(blocks=1000, xruns=0, events=0, ev_dropped=0, link_errors=0, attached=1, page=PAGE)
        self.values.update(values)
        self.dir = tempfile.mkdtemp()
        self.path = os.path.join(self.dir, "nextboxd.sock")
        self.srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.srv.bind(self.path)
        self.srv.listen(4)
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        while True:
            try:
                c, _ = self.srv.accept()
            except OSError:
                return
            line = " ".join("%s=%d" % kv for kv in self.values.items()) + "\n"
            c.sendall(line.encode())
            c.close()

    def close(self):
        self.srv.close()
        os.unlink(self.path)
        os.rmdir(self.dir)


class SmokeTest(unittest.TestCase):
    def test_magic_matches_nbnx_h(self):
        header = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "proto", "nbnx.h")
        with open(header) as f:
            text = f.read()
        magic = bytes(ord(re.search(r"#define NBNX_MAGIC%d\s+'(.)'" % i, text).group(1)) for i in range(4))
        self.assertEqual(magic, b"NBNX")
        self.assertEqual(smoke.MAGIC, magic)
        self.assertEqual(filecheck.MAGIC, magic)
        self.assertEqual(kbdcheck.MAGIC, magic)

    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)
        self.fake.nr[0x7F] = PAGE
        self.phys = page_phys(PAGE)
        self.fake.sram[self.phys:self.phys + 8] = b"NBNX\x01\x01\x00\x00"
        self.stub = None
        self.out = io.StringIO()

    def tearDown(self):
        if self.stub:
            self.stub.close()

    def ring(self, n):
        """The first n event entries of the ring, as 4-byte bytes objects."""
        return [bytes(self.fake.sram[self.phys + RING + 4 * i:self.phys + RING + 4 * i + 4]) for i in range(n)]

    def run_smoke(self, **stats):
        self.stub = StatsStub(**stats)
        return smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)

    def consume(self, reply=True):
        """Model nextboxd's mailbox: each head write is read at once, tail follows and `events` counts.
        A command head write is answered with RS_OK (when `reply`) and counted in `cmds`."""
        def hook(addr, data):
            if addr == self.phys + CMD_HEAD:
                self.assertTrue(self.fake.paused, "cmd head written while the CPU runs")
                head = data[0]
                tail = self.fake.sram[self.phys + CMD_TAIL]
                if reply:
                    entry = self.phys + CMDRING + 8 * ((head - 1) & 63)
                    self.fake.sram[self.phys + REPLY_ST] = 0
                    self.fake.sram[self.phys + REPLY_SEQ] = self.fake.sram[entry]
                    self.stub.values["cmds"] = self.stub.values.get("cmds", 0) + ((head - tail) & 63)
                    self.fake.sram[self.phys + CMD_TAIL] = head
            if addr == self.phys + HEAD:
                self.assertTrue(self.fake.paused, "head written while the CPU runs")
                head = data[0]
                tail = self.fake.sram[self.phys + TAIL]
                self.stub.values["events"] += (head - tail) & 0xFF
                self.fake.sram[self.phys + TAIL] = head
        self.fake.on_sram_write = hook

    def test_events_carry_the_header_tick(self):
        self.fake.sram[self.phys + 0x0E] = 0x34
        self.fake.sram[self.phys + 0x0F] = 0x12
        self.run_smoke()
        ring = self.ring(smoke.EXPECTED)
        self.assertEqual([e[3] for e in ring], [0x34] * smoke.EXPECTED)

    def test_counters_that_do_not_move_fail(self):
        rc = self.run_smoke()
        self.assertEqual(rc, 1)
        self.assertIn("events +0, expected +%d" % smoke.EXPECTED, self.out.getvalue())
        # the events still went into the ring, as the Z80 would write them
        self.assertEqual(self.fake.sram[self.phys + HEAD], smoke.EXPECTED)
        self.assertEqual([e[:3] for e in self.ring(smoke.EXPECTED)], [bytes(ev[1:]) for ev in smoke.EVENTS])

    def test_d2_option_sets_data2_of_every_event(self):
        self.stub = StatsStub(events=0)
        self.consume()
        rc = smoke.main(["--sock", self.stub.path, "--d2", "0x60"], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 0, self.out.getvalue())
        ring = self.ring(smoke.EXPECTED)
        self.assertEqual([e[2] for e in ring], [0x60] * smoke.EXPECTED)
        self.assertEqual([e[:2] for e in ring], [bytes(ev[1:3]) for ev in smoke.EVENTS])   # status, note as without

    def test_d2_option_out_of_range_refused(self):
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            smoke.main(["--d2", "256"], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(self.fake.sram[self.phys + HEAD], 0)

    def test_counters_that_move_pass(self):
        self.stub = StatsStub(events=40)
        self.consume()
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 0, self.out.getvalue())
        self.assertIn("smoke OK", self.out.getvalue())
        self.assertEqual(self.stub.values["events"], 40 + smoke.EXPECTED)
        self.assertFalse(self.fake.paused)

    def ping(self, **stats):
        self.stub = StatsStub(events=0, cmds=3, **stats)
        self.consume()

    def go(self):
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        return rc

    def test_ping_is_answered(self):
        self.ping()
        self.assertEqual(self.go(), 0, self.out.getvalue())
        p = self.phys
        e = self.fake.sram[p + CMDRING:p + CMDRING + 8]
        self.assertEqual(e[1], 0)
        self.assertEqual(e[7], (0x5A + sum(e[:7])) & 0xFF)
        self.assertEqual(self.fake.sram[p + CMD_HEAD], 1)
        self.assertEqual(self.fake.sram[p + REPLY_SEQ], e[0])

    def test_ping_seq_follows_the_previous_entry_and_skips_zero(self):
        p = self.phys
        self.fake.sram[p + CMD_HEAD] = 5
        self.fake.sram[p + CMD_TAIL] = 5
        self.fake.sram[p + CMDRING + 8 * 4] = 255
        self.ping()
        self.assertEqual(self.go(), 0, self.out.getvalue())
        self.assertEqual(self.fake.sram[p + CMDRING + 8 * 5], 1)
        self.assertEqual(self.fake.sram[p + CMD_HEAD], 6)

    def test_ping_entry_is_written_before_head(self):
        self.ping()
        writes = []
        inner = self.fake.on_sram_write

        def log(addr, data):
            writes.append(addr - self.phys)
            inner(addr, data)
        self.fake.on_sram_write = log
        self.go()
        cmd = [w for w in writes if w >= CMDRING or w == CMD_HEAD]
        self.assertEqual(cmd[-1], CMD_HEAD)
        self.assertTrue(all(w >= CMDRING for w in cmd[:-1]) and len(cmd) > 1)

    def test_no_reply_to_ping_fails(self):
        self.stub = StatsStub(events=0, cmds=3)
        self.consume(reply=False)
        self.assertEqual(self.go(), 1)
        self.assertIn("no reply to PING (seq 1)", self.out.getvalue())
        self.assertFalse(self.fake.paused)

    def test_cmds_that_do_not_rise_fail(self):
        self.ping()
        inner = self.fake.on_sram_write

        def hook(addr, data):
            inner(addr, data)
            self.stub.values["cmds"] = 3
        self.fake.on_sram_write = hook
        self.assertEqual(self.go(), 1)
        self.assertIn("cmds", self.out.getvalue())

    def test_odd_state_seq_that_stays_odd_fails(self):
        self.ping(state_writes=5)
        self.fake.sram[self.phys + STATE_SEQ] = 7
        self.fake.sram[self.phys + STATE_LEN:self.phys + STATE_LEN + 2] = (100).to_bytes(2, "little")
        self.assertEqual(self.go(), 1)
        self.assertIn("state block torn (seq odd for 1 s)", self.out.getvalue())

    def test_bad_state_len_fails(self):
        self.ping(state_writes=5)
        self.fake.sram[self.phys + STATE_SEQ] = 8
        self.fake.sram[self.phys + STATE_LEN:self.phys + STATE_LEN + 2] = (4000).to_bytes(2, "little")
        self.assertEqual(self.go(), 1)
        self.assertIn("STATE_LEN", self.out.getvalue())

    def test_good_state_block_passes(self):
        self.ping(state_writes=5)
        self.fake.sram[self.phys + STATE_SEQ] = 8
        self.fake.sram[self.phys + STATE_LEN:self.phys + STATE_LEN + 2] = (100).to_bytes(2, "little")
        self.assertEqual(self.go(), 0, self.out.getvalue())

    def test_engine_without_state_skips_the_state_check(self):
        self.ping(state_writes=0)
        self.fake.sram[self.phys + STATE_SEQ] = 7      # would fail if checked
        self.assertEqual(self.go(), 0, self.out.getvalue())

    def test_entry_is_written_before_head(self):
        writes = []
        self.fake.on_sram_write = lambda addr, data: writes.append(addr - self.phys)
        self.run_smoke()
        self.assertEqual(writes[:4], [RING, HEAD, RING + 4, HEAD])
        self.assertEqual(len(writes), 2 * smoke.EXPECTED)

    def test_tune_is_valid_on_four_tracks(self):
        # every event is one nextboxd takes (ON/OFF, track 0..3, 7-bit data); all four tracks play; each note-on
        # has its note-off later on the same track; the loop fits the ring with no reader
        self.assertLess(smoke.EXPECTED, 256)
        self.assertEqual({st & 0x0F for _, st, _, _ in smoke.EVENTS}, {0, 1, 2, 3})
        held = {}
        for t, st, note, vel in smoke.EVENTS:
            self.assertIn(st & 0xF0, (0x90, 0x80))
            self.assertLess(note, 128)
            self.assertLess(vel, 128)
            key = (st & 0x0F, note)
            if st & 0xF0 == 0x90:
                self.assertGreater(vel, 0)
                self.assertNotIn(key, held, "note-on while the same note is still held")
                held[key] = t
            else:
                self.assertGreater(t, held.pop(key))
        self.assertEqual(held, {})
        self.assertEqual([ev[0] for ev in smoke.EVENTS], sorted(ev[0] for ev in smoke.EVENTS))

    def test_events_go_out_on_time(self):
        now = [0.0]
        times = []

        def sleep(s):
            now[0] += s

        def hook(addr, data):
            if addr == self.phys + HEAD:
                times.append(now[0])
        self.fake.on_sram_write = hook
        self.stub = StatsStub()
        smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=sleep, clock=lambda: now[0])
        self.assertEqual(len(times), smoke.EXPECTED)
        for got, ev in zip(times, smoke.EVENTS, strict=True):
            self.assertAlmostEqual(got, ev[0], places=6)

    def test_ring_wraps_from_a_late_head(self):
        self.fake.sram[self.phys + HEAD] = 250
        self.fake.sram[self.phys + TAIL] = 250
        self.stub = StatsStub()
        self.consume()
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 0, self.out.getvalue())
        self.assertEqual(self.fake.sram[self.phys + HEAD], (250 + smoke.EXPECTED) & 0xFF)

    def test_not_attached_fails_before_writing(self):
        rc = self.run_smoke(attached=0)
        self.assertEqual(rc, 1)
        self.assertIn("not attached", self.out.getvalue())
        self.assertEqual(self.fake.sram[self.phys + HEAD], 0)

    def test_old_nextboxd_without_attached_key_fails(self):
        self.stub = StatsStub()
        del self.stub.values["attached"]
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 1)
        self.assertIn("no attached=", self.out.getvalue())

    def test_no_mailbox_at_nr7f_fails(self):
        self.fake.sram[self.phys:self.phys + 4] = b"NBDV"
        rc = self.run_smoke()
        self.assertEqual(rc, 1)
        self.assertIn("no NBNX mailbox", self.out.getvalue())

    def test_page_mismatch_fails(self):
        rc = self.run_smoke(page=120)
        self.assertEqual(rc, 1)
        self.assertIn("page", self.out.getvalue())

    def test_bram_page_refused(self):
        self.fake.nr[0x7F] = 10
        rc = self.run_smoke(page=10)
        self.assertEqual(rc, 1)
        self.assertIn("page 10", self.out.getvalue())

    def test_xruns_fail(self):
        self.stub = StatsStub(xruns=2)
        self.consume()
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 1)
        self.assertIn("xruns=2, expected 0", self.out.getvalue())
        self.assertIn("restart nextboxd to zero the counters", self.out.getvalue())

    def test_ev_dropped_fail(self):
        self.stub = StatsStub(ev_dropped=1)
        self.consume()
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 1)
        self.assertIn("ev_dropped=1, expected 0", self.out.getvalue())

    def test_full_ring_fails(self):
        self.fake.sram[self.phys + HEAD] = 5
        self.fake.sram[self.phys + TAIL] = 6      # (head + 1) == tail: full, and nobody reads it
        rc = self.run_smoke()
        self.assertEqual(rc, 1)
        self.assertIn("ring full", self.out.getvalue())
        self.assertFalse(self.fake.paused)

    def test_missing_socket_fails(self):
        rc = smoke.main(["--sock", "/nonexistent/x.sock"], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 1)
        self.assertIn("cannot read stats", self.out.getvalue())


if __name__ == "__main__":
    unittest.main()
