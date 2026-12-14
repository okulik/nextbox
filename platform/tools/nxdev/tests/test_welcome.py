# SPDX-License-Identifier: MIT
import io
import unittest
from contextlib import redirect_stdout

import nxdev
from fakenext import FakeNext
from pidbg import PiDbg, page_phys, SYS_SOFT_RESET

DEV = 222
LAST_K, FLAGS = 0x1C08, 0x1C3B       # 0x5C08 and 0x5C3B in page 10 (bank 5, BRAM)


class Clock:
    def __init__(self):
        self.t = 0.0

    def __call__(self):
        return self.t

    def sleep(self, s):
        self.t += s


class WelcomeNext(FakeNext):
    """Models the Welcome screen: a resume with LAST_K = SPACE and FLAGS bit 5 set starts the autoexec, which
    runs the launcher (dev page 222, state 0, NR 0x7F = 222). `boots` = False models a Next that never gets there."""

    def __init__(self):
        super().__init__()
        self.boots = True
        self.paused_at_press = None
        self.launches = 0

    def resume(self):
        if self.paused and self.bram5[LAST_K] == 0x20 and self.bram5[FLAGS] & 0x20:
            self.paused_at_press = True
            if self.boots:
                p = page_phys(DEV)
                self.sram[p:p + 6] = b"NBDV\x00\x01"
                self.nr[0x7F] = DEV
                self.launches += 1
            self.bram5[LAST_K] = 0
            self.bram5[FLAGS] &= ~0x20
        super().resume()


class WelcomeTest(unittest.TestCase):
    def setUp(self):
        self.fake = WelcomeNext()
        self.dbg = PiDbg(self.fake)
        self.clock = Clock()
        self.out = io.StringIO()
        # after a soft reset: NR 0x7F still names the spike app's mailbox page, the old dev page says "jumped"
        self.fake.nr[0x7F] = 221
        self.fake.sram[page_phys(221):page_phys(221) + 4] = b"NBNX"
        self.fake.sram[page_phys(DEV):page_phys(DEV) + 5] = b"NBDV\x02"
        self.fake.bram5[FLAGS] = 0x0C

    def welcome(self, reset=False):
        return nxdev.cmd_welcome(self.dbg, reset=reset, out=self.out, sleep=self.clock.sleep, clock=self.clock)

    def test_presses_space_with_the_cpu_paused_and_waits_for_the_launcher(self):
        self.assertEqual(self.welcome(), 0, self.out.getvalue())
        self.assertTrue(self.fake.paused_at_press)
        self.assertEqual(self.fake.launches, 1)
        self.assertIn("launcher up, dev page 222", self.out.getvalue())
        self.assertFalse(self.fake.paused)

    def test_keeps_the_other_flags_bits(self):
        self.fake.boots = False
        self.welcome()
        # the press set bit 5 on top of 0x0C; the model cleared bit 5 again on resume
        self.assertEqual(self.fake.bram5[FLAGS], 0x0C)

    def test_a_stale_dev_page_is_not_the_launcher(self):
        self.fake.nr[0x7F] = DEV                  # old NBDV page, state 2 (jumped): not up
        self.assertFalse(nxdev.launcher_up(self.dbg))
        self.assertEqual(self.welcome(), 0)
        self.assertEqual(self.fake.launches, 1)

    def test_gives_up_after_three_presses(self):
        self.fake.boots = False
        self.assertEqual(self.welcome(), 1)
        self.assertIn("launcher not up", self.out.getvalue())
        self.assertEqual(self.fake.resumes, 3)

    def test_reset_marks_the_old_dev_page_then_resets(self):
        self.fake.nr[0x7F] = DEV
        self.fake.sram[page_phys(DEV) + 4] = 0      # idle launcher before the reset: state 0 would look "up"
        self.fake.boots = False
        self.assertEqual(self.welcome(reset=True), 1)
        self.assertEqual(self.fake.sram[page_phys(DEV) + 4], 0xFF)
        self.assertIn(SYS_SOFT_RESET, self.fake.system_cmds)

    def test_reset_then_launcher_comes_up(self):
        self.assertEqual(self.welcome(reset=True), 0, self.out.getvalue())
        self.assertIn(SYS_SOFT_RESET, self.fake.system_cmds)
        self.assertEqual(self.fake.launches, 1)

    def test_main_runs_welcome(self):
        with redirect_stdout(self.out):
            rc = nxdev.main(["welcome"], xfer=self.fake)
        self.assertEqual(rc, 0)
        self.assertIn("launcher up", self.out.getvalue())


if __name__ == "__main__":
    unittest.main()
