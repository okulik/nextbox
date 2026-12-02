# SPDX-License-Identifier: MIT
import io
import unittest

import bpbench
import pidbg
from fakenext import FakeNext
from pidbg import PiDbg, page_phys

ADDR = 0x9729
IX = 0xFF00          # counter at IX-4 = 0xFEFC: slot 7 = page 1


class FakeLoop:
    """hello's loop on FakeNext: every 3rd pause the CPU is at ADDR (frames++); a step from
    there executes inc (ix-4) and moves on."""

    def __init__(self, fake, skip_at=None):
        self.fake = fake
        self.n = 0
        self.steps = 0
        self.skip_at = skip_at
        fake.nr[0x50:0x58] = bytes([0xFF, 0xFF, 0x0A, 0x0B, 0x04, 0x05, 0x00, 0x01])
        fake.regs[pidbg.REG_IXH], fake.regs[pidbg.REG_IXL] = IX >> 8, IX & 0xFF
        fake.set_pc(0x9000)
        fake.on_pause = self.pause
        fake.on_step = self.step

    def counter_addr(self):
        return page_phys(1) + (IX - 4 - 0xE000)

    def pause(self):
        self.n += 1
        if self.n % 3 == 0:
            self.fake.set_pc(ADDR)

    def step(self):
        self.steps += 1
        a = self.counter_addr()
        v = int.from_bytes(self.fake.sram[a:a + 4], "little")
        v += 2 if self.steps == self.skip_at else 1      # 2: the loop went round once unseen
        self.fake.sram[a:a + 4] = v.to_bytes(4, "little")
        self.fake.set_pc(ADDR + 3)


class BpBenchTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.fake.frames = None
        self.dbg = PiDbg(self.fake)

    def test_counts_hits_and_restores(self):
        loop = FakeLoop(self.fake)
        res = bpbench.run(self.dbg, ADDR, hits=20, counter_ix=-4, poll_ms=0, status_reads=10)
        self.assertEqual(res["hits"], 20)
        self.assertEqual(res["wrong_stops"], 0)
        self.assertEqual(res["misses"], 0)
        self.assertEqual(len(res["hit_latency_s"]), 20)
        self.assertGreater(len(res["poll_cost_s"]), 0)
        self.assertGreater(res["status_read_s"], 0)
        self.assertEqual(loop.steps, 19)                  # every continue after the first steps off
        p = page_phys(4) + (ADDR - 0x8000)
        self.assertEqual(bytes(self.fake.sram[p:p + 2]), bytes(2))   # breakpoint patch removed
        self.assertFalse(self.fake.paused)                # app left running

    def test_detects_a_missed_pass(self):
        FakeLoop(self.fake, skip_at=5)
        res = bpbench.run(self.dbg, ADDR, hits=10, counter_ix=-4, poll_ms=0, status_reads=10)
        self.assertEqual(res["misses"], 1)

    def test_report_mentions_b_miss_estimate(self):
        FakeLoop(self.fake)
        res = bpbench.run(self.dbg, ADDR, hits=5, counter_ix=-4, poll_ms=0, status_reads=10)
        out = io.StringIO()
        bpbench.report(res, out)
        text = out.getvalue()
        self.assertIn("hits 5", text)
        self.assertIn("method B", text)
        self.assertIn("1 kHz", text)


if __name__ == "__main__":
    unittest.main()
