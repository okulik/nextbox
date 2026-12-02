# SPDX-License-Identifier: MIT
import io
import os
import socket
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import smoke  # noqa: E402  (tools/smoke.py)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402

PAGE = 221
HEAD = 0x10
TAIL = 0x11
RING = 0x100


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
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)
        self.fake.nr[0x7F] = PAGE
        self.phys = page_phys(PAGE)
        self.fake.sram[self.phys:self.phys + 8] = b"SLNX\x01\x01\x00\x00"
        self.stub = None
        self.out = io.StringIO()

    def tearDown(self):
        if self.stub:
            self.stub.close()

    def run_smoke(self, **stats):
        self.stub = StatsStub(**stats)
        return smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)

    def consume(self):
        """Model nextboxd's mailbox: each head write is read at once, tail follows and `events` counts."""
        def hook(addr, data):
            if addr == self.phys + HEAD:
                self.assertTrue(self.fake.paused, "head written while the CPU runs")
                head = data[0]
                tail = self.fake.sram[self.phys + TAIL]
                self.stub.values["events"] += (head - tail) & 0xFF
                self.fake.sram[self.phys + TAIL] = head
        self.fake.on_sram_write = hook

    def test_counters_that_do_not_move_fail(self):
        rc = self.run_smoke()
        self.assertEqual(rc, 1)
        self.assertIn("events +0, expected +16", self.out.getvalue())
        # the 16 events still went into the ring, as the Z80 would write them
        self.assertEqual(self.fake.sram[self.phys + HEAD], 16)
        ring = self.fake.sram[self.phys + RING:self.phys + RING + 64]
        self.assertEqual([ring[i] & 0xF0 for i in range(0, 64, 4)], [0x90, 0x80] * 8)

    def test_counters_that_move_pass(self):
        self.stub = StatsStub(events=40)
        self.consume()
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 0, self.out.getvalue())
        self.assertIn("smoke OK", self.out.getvalue())
        self.assertEqual(self.stub.values["events"], 56)
        self.assertFalse(self.fake.paused)

    def test_entry_is_written_before_head(self):
        writes = []
        self.fake.on_sram_write = lambda addr, data: writes.append(addr - self.phys)
        self.run_smoke()
        self.assertEqual(writes[:4], [RING, HEAD, RING + 4, HEAD])
        self.assertEqual(len(writes), 32)

    def test_each_pair_is_note_on_then_off_for_the_same_note(self):
        self.run_smoke()
        ring = self.fake.sram[self.phys + RING:self.phys + RING + 64]
        for i in range(0, 64, 8):
            on, off = ring[i:i + 4], ring[i + 4:i + 8]
            self.assertEqual((on[0], off[0]), (0x90, 0x80))
            self.assertEqual(on[1], off[1])
            self.assertGreater(on[2], 0)

    def test_ring_wraps_from_a_late_head(self):
        self.fake.sram[self.phys + HEAD] = 250
        self.fake.sram[self.phys + TAIL] = 250
        self.stub = StatsStub()
        self.consume()
        rc = smoke.main(["--sock", self.stub.path], dbg=self.dbg, out=self.out, sleep=lambda s: None)
        self.assertEqual(rc, 0, self.out.getvalue())
        self.assertEqual(self.fake.sram[self.phys + HEAD], (250 + 16) & 0xFF)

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
        self.fake.sram[self.phys:self.phys + 4] = b"SLDV"
        rc = self.run_smoke()
        self.assertEqual(rc, 1)
        self.assertIn("no SLNX mailbox", self.out.getvalue())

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
