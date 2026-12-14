# SPDX-License-Identifier: MIT
import io
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import filecheck  # noqa: E402  (tools/filecheck.py)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402

PAGE = 221
RESULT = 0x1F00
NOW = 1796760000.0      # the Pi clock when the block is read
TICKS_NOW = 9000        # FS_NOW: CTC ticks since the spike started
TICKS_WORK = 1500       # FS_WORK: when the file calls began (so 7,473 ms before NOW)


def block(passed=0x1F, clock=1, state=0x03, longest=(20, 30, 8, 25, 6, 15, 5, 3, 12), twrite=900, tread=850,
          scr_bad=0, scr_n=100, fail_step=0xFF, fail_err=0, clk=(502, 501), mkdir=(18, 18), what=0, first=0,
          sv=(0, 0, 0, 0), stk=(0, 0x5FA0)):
    b = bytearray(80)
    b[0:4] = b"FSPK"
    b[4], b[5], b[6], b[7] = 2, passed, clock, state
    struct.pack_into("<9H", b, 8, *longest)
    struct.pack_into("<HHHH", b, 26, twrite, tread, scr_bad, scr_n)
    b[34], b[35] = fail_step, fail_err
    struct.pack_into("<HH", b, 36, (46 << 9) | (12 << 5) | 9, (11 << 11) | (30 << 5) | 5)   # 2026-12-09 11:30:10
    struct.pack_into("<HH", b, 40, *clk)
    struct.pack_into("<II", b, 44, TICKS_NOW, TICKS_WORK)
    b[52], b[53] = mkdir
    b[54], b[55], b[56], b[57] = 0x7B, 0x82, 0x00, 3
    struct.pack_into("<H", b, 58, 100)
    b[60] = what
    struct.pack_into("<H", b, 62, first)
    struct.pack_into("<4H", b, 64, *sv)
    struct.pack_into("<HH", b, 72, *stk)
    return bytes(b)


class FilecheckTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.fake.nr[0x7F] = PAGE
        self.phys = page_phys(PAGE)
        self.fake.sram[self.phys:self.phys + 4] = b"NBNX"
        self.out = io.StringIO()
        self.sleeps = []
        self.stats = {"attached": 1, "page": PAGE}
        self.log = ["nextboxd: [%.3f] detached (magic)" % (NOW - 20),
                    "nextboxd: [%.3f] attached page=%d" % (NOW - 9, PAGE)]

    def result(self, data):
        self.fake.sram[self.phys + RESULT:self.phys + RESULT + len(data)] = data

    def run_check(self, sleep=None):
        return filecheck.main([], dbg=PiDbg(self.fake), out=self.out, sleep=sleep or self.sleeps.append,
                              clock=lambda: NOW, stats_fn=lambda: self.stats, log_fn=lambda: self.log)

    def test_all_pass(self):
        self.result(block())
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        text = self.out.getvalue()
        for step in filecheck.STEPS:
            self.assertIn("%-32s ok\n" % step, text)
        self.assertIn("clock (M_GETDATE)                yes, 2026-12-09 11:30:10", text)
        self.assertIn("longest call, ms: mkdir 20, create 30, write 8, close 25", text)
        self.assertIn("screen unchanged (100 calls checked)", text)
        self.assertIn("nextboxd attached, page 221", text)
        self.assertIn("no detach since the first file call", text)
        self.assertIn("FILE BUSY timeout it implies: 3.0 s", text)
        self.assertTrue(text.rstrip().endswith("filecheck OK"))

    def test_failed_step_is_named(self):
        self.result(block(passed=0x13, fail_step=2, fail_err=0xFE))
        self.assertEqual(self.run_check(), 1)
        text = self.out.getvalue()
        self.assertIn("(c) read back and compare        FAIL", text)
        self.assertIn("(d) rename, list long names      FAIL", text)
        self.assertIn("first failure: step (c), wrong data, length or name", text)
        self.assertIn("filecheck FAILED", text)

    def test_esx_error_shown(self):
        self.result(block(passed=0x00, fail_step=0, fail_err=8, mkdir=(8, 0)))
        self.assertEqual(self.run_check(), 1)
        self.assertIn("step (a), esxDOS error 8", self.out.getvalue())
        self.assertIn("mkdir results: error 8, made", self.out.getvalue())

    def test_no_clock_is_not_a_failure(self):
        self.result(block(clock=0))
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        self.assertIn("clock (M_GETDATE)                no", self.out.getvalue())

    def test_screen_changed_fails(self):
        self.result(block(scr_bad=4, what=2, first=7))
        self.assertEqual(self.run_check(), 1)
        self.assertIn("screen CHANGED after 4 of 100 calls (first after call 7: a register "
                      "(NR 0x68, 0x6B, 0x50-0x57, 0x8E))",
                      self.out.getvalue())

    def test_bad_timing_clock_fails(self):
        self.result(block(clk=(0, 501)))
        self.assertEqual(self.run_check(), 1)
        self.assertIn("timing clock: CTC 0 ticks, kbd_ticks 501 over the same frames: FAIL", self.out.getvalue())

    def test_not_finished_fails(self):
        self.result(block(state=0x02))
        self.assertEqual(self.run_check(), 1)
        self.assertIn("the spike did not finish", self.out.getvalue())

    def test_not_attached_before_the_calls_fails(self):
        self.result(block(state=0x01))
        self.assertEqual(self.run_check(), 1)
        self.assertIn("nextboxd had not attached", self.out.getvalue())

    def test_detached_now_fails(self):
        self.result(block())
        self.stats = {"attached": 0, "page": -1}
        self.assertEqual(self.run_check(), 1)
        self.assertIn("nextboxd NOT attached to page 221", self.out.getvalue())

    def test_detach_during_the_spike_fails(self):
        self.result(block())
        self.log += ["nextboxd: [%.3f] detached (heartbeat)" % (NOW - 3),
                     "nextboxd: [%.3f] attached page=%d" % (NOW - 2, PAGE)]
        self.assertEqual(self.run_check(), 1)
        self.assertIn("detached (heartbeat); attached page=221", self.out.getvalue())

    def test_detach_before_the_calls_is_ignored(self):
        self.result(block())
        # the work began (9000 - 1500) / 1003.4 = 7.47 s before NOW
        self.log.append("nextboxd: [%.3f] detached (had_reset)" % (NOW - 7.6))
        self.assertEqual(self.run_check(), 0, self.out.getvalue())

    def test_sysvars_build_unchanged(self):
        self.result(block(state=0x07))
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        text = self.out.getvalue()
        self.assertIn("test build filespike-sysvars", text)
        self.assertIn("0x5B00-0x5CFF unchanged after all 100 calls", text)
        self.assertIn("no stack write in the paint 0x5D00-0x5FA0", text)

    def test_sysvars_build_written_is_reported_not_failed(self):
        self.result(block(state=0x07, sv=(96, 1, 0x5C3A, 0x5C78), stk=(0x5F20, 0x5FA0)))
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        text = self.out.getvalue()
        self.assertIn("0x5B00-0x5CFF written by 96 of 100 calls (first: call 1), addresses 0x5C3A-0x5C78", text)
        self.assertIn("lowest stack write 0x5F20 (paint 0x5D00-0x5FA0)", text)

    def test_rom0_build_is_named(self):
        self.result(block(state=0x0B))
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        self.assertIn("test build filespike-rom0", self.out.getvalue())

    def test_long_call_raises_the_timeout(self):
        self.result(block(longest=(20, 1806, 8, 25, 6, 15, 5, 3, 12)))   # 1,800 ms
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        self.assertIn("FILE BUSY timeout it implies: 3.6 s (longest call 1800 ms)", self.out.getvalue())

    def test_fbusy_rule(self):
        self.assertEqual(filecheck.fbusy_timeout_ms(1500), 3000)
        self.assertEqual(filecheck.fbusy_timeout_ms(1600), 3200)

    def test_no_result_waits_then_fails(self):
        self.assertEqual(self.run_check(), 1)
        self.assertIn("no filespike result", self.out.getvalue())
        self.assertEqual(len(self.sleeps), filecheck.TRIES - 1)

    def test_result_that_appears_late_is_read(self):
        def late(s):
            self.sleeps.append(s)
            if len(self.sleeps) == 3:
                self.result(block())
        self.assertEqual(self.run_check(sleep=late), 0, self.out.getvalue())

    def test_version_mismatch_fails(self):
        b = bytearray(block())
        b[4] = 3
        self.result(bytes(b))
        self.assertEqual(self.run_check(), 1)
        self.assertIn("version 3", self.out.getvalue())

    def test_no_mailbox_fails(self):
        self.fake.sram[self.phys:self.phys + 4] = b"\0\0\0\0"
        self.result(block())
        self.assertEqual(self.run_check(), 1)
        self.assertIn("no NBNX mailbox", self.out.getvalue())

    def test_stats_error_fails(self):
        self.result(block())

        def no_stats():
            raise filecheck.FilecheckError("cannot read stats")
        self.assertEqual(filecheck.main([], dbg=PiDbg(self.fake), out=self.out, sleep=self.sleeps.append,
                                        clock=lambda: NOW, stats_fn=no_stats, log_fn=lambda: self.log), 1)
        self.assertIn("filecheck FAILED: cannot read stats", self.out.getvalue())


if __name__ == "__main__":
    unittest.main()
