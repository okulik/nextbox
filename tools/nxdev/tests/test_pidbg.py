import unittest

import pidbg
from fakenext import FakeNext
from pidbg import PiDbg, PiDbgError, page_phys


class PiDbgTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)

    def test_sram_roundtrip(self):
        data = bytes(i & 0xFF for i in range(300))
        self.dbg.sram_write(page_phys(100), data)
        self.assertEqual(self.dbg.sram_read(page_phys(100), 300), data)
        self.assertEqual(bytes(self.fake.sram[page_phys(100):page_phys(100) + 300]), data)

    def test_sram_large_is_chunked(self):
        data = bytes(i * 7 & 0xFF for i in range(10000))
        self.dbg.sram_write(page_phys(10), data)
        self.assertEqual(self.dbg.sram_read(page_phys(10), 10000), data)
        self.assertTrue(all(len(f) <= 4096 for f in self.fake.frames))

    def test_nr_roundtrip(self):
        self.dbg.nr_write(0x7F, 0x55)
        self.assertEqual(self.dbg.nr_read(0x7F), 0x55)
        self.assertEqual(self.fake.nr[0x7F], 0x55)

    def test_status_decodes_paused(self):
        self.assertEqual(self.dbg.status().busrq, 0)
        self.dbg.cpu_pause()
        self.assertEqual(self.dbg.status().busrq, 2)
        self.dbg.wait_paused()
        self.dbg.cpu_resume()
        self.assertEqual(self.dbg.status().busrq, 0)

    def test_wait_paused_times_out(self):
        self.fake.pause_polls = 10 ** 9  # never reaches paused
        self.dbg.cpu_pause()
        with self.assertRaises(PiDbgError):
            self.dbg.wait_paused(timeout_s=0.05)

    def test_halted_is_active_low(self):
        self.fake.halted = True
        self.assertTrue(self.dbg.status().halted)
        self.fake.halted = False
        self.assertFalse(self.dbg.status().halted)

    def test_dma_active_is_active_low(self):
        self.assertFalse(self.dbg.status().dma_active)
        self.fake.dma_active = True
        self.assertTrue(self.dbg.status().dma_active)

    def test_decodes_real_version(self):
        # Measured on hardware 2026-11-30: A1 00 00 00 -> 00 00 10 FF
        self.assertEqual(self.dbg.version(), (0x10, 0xFF))
        dbg = PiDbg(lambda tx: bytes([0x00, 0x00, 0x10, 0xFF]))
        self.assertEqual(dbg.version(), (0x10, 0xFF))

    def test_decodes_real_status(self):
        # Hardware: STATUS rx[2]=0x10 -> dma_active_n=1, cpu_halted_n=0 -> halted
        st = PiDbg(lambda tx: bytes([0, 0, 0x10, 0])).status()
        self.assertTrue(st.halted)
        self.assertFalse(st.dma_active)
        self.assertEqual(st.busrq, 0)
        self.assertFalse(st.had_reset)
        self.assertFalse(st.error)

    def test_had_reset_and_error_flags(self):
        st = PiDbg(lambda tx: bytes([0, 0, 0x99, 0x05])).status()
        self.assertTrue(st.had_reset)
        self.assertTrue(st.error)
        self.assertEqual(st.hotkeys, 0x05)

    def test_frames_exact(self):
        self.dbg.sram_read(0x123456 & 0x1FFFFF, 2)
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("A7 12 34 56 00 02 00 00 00"))
        self.dbg.sram_write(0x000010, b"\xAA\xBB")
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("A8 00 00 10 00 02 AA BB"))
        self.dbg.nr_read(0xA0)
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("AB A0 00 00"))
        self.dbg.nr_write(0x7F, 0x12)
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("AC 7F 12 00"))
        self.dbg.version()
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("A1 00 00 00"))
        self.dbg.status()
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("A2 00 00 00"))
        self.dbg.system(pidbg.SYS_SOFT_RESET)
        self.assertEqual(self.fake.frames[-1], bytes.fromhex("A3 01"))
        self.dbg.cpu_pause()
        self.assertEqual(self.fake.frames[-1], b"\xA4")
        self.dbg.cpu_step()
        self.assertEqual(self.fake.frames[-1], b"\xA6")
        self.dbg.cpu_resume()
        self.assertEqual(self.fake.frames[-1], b"\xA5")

    def test_page_phys(self):
        self.assertEqual(page_phys(0), 0x040000)
        self.assertEqual(page_phys(100), 0x040000 + 100 * 0x2000)
        self.assertEqual(page_phys(223), 0x040000 + 223 * 0x2000)

    def test_page_phys_rejects_reserved(self):
        for p in (32, 40, 41, 42, 43, 224, -1):
            with self.assertRaises(ValueError):
                page_phys(p)

    def test_sram_bounds(self):
        with self.assertRaises(ValueError):
            self.dbg.sram_read(0x200000, 1)
        with self.assertRaises(ValueError):
            self.dbg.sram_write(0x1FFFFF, b"ab")

    def test_reg_read_requires_pause(self):
        with self.assertRaises(PiDbgError):
            self.dbg.reg_read(0x00)
        with self.assertRaises(PiDbgError):
            self.dbg.reg_write(0x00, 1)
        # the fake itself also rejects a raw frame while running
        with self.assertRaises(PiDbgError):
            self.fake(bytes([0xAD, 0x00, 0, 0]))

    def test_reg_roundtrip_when_paused(self):
        self.fake.pause()
        self.dbg.reg_write(0x16, 0x34)
        self.assertEqual(self.dbg.reg_read(0x16), 0x34)
        self.assertEqual(self.fake.regs[0x16], 0x34)

    def test_set_pc_hook(self):
        self.fake.set_pc(0x8000)
        self.assertEqual(self.fake.pc, 0x8000)
        self.fake.set_pc(0x8123)
        self.assertEqual(self.fake.regs[0x16], 0x81)
        self.assertEqual(self.fake.regs[0x17], 0x23)

    def test_pc_read_write(self):
        self.fake.pause()
        self.dbg.pc_write(0x8123)
        self.assertEqual(self.fake.pc, 0x8123)
        self.assertEqual(self.dbg.pc_read(), 0x8123)
        self.assertEqual((pidbg.REG_PCH, pidbg.REG_PCL, pidbg.REG_SPH, pidbg.REG_SPL), (0x16, 0x17, 0x14, 0x15))

    def test_cs_high_resets_module_state(self):
        # one transfer = one command; a truncated frame must not leak into the next
        self.fake(bytes([0xA7, 0x00]))
        self.assertEqual(self.dbg.version(), (0x10, 0xFF))

    def test_system_hook_records(self):
        self.dbg.system(pidbg.SYS_HARD_RESET)
        self.assertEqual(self.fake.system_cmds, [pidbg.SYS_HARD_RESET])

    def test_step_counts(self):
        self.dbg.cpu_pause()
        self.dbg.wait_paused()
        self.dbg.cpu_step()
        self.assertEqual(self.fake.steps, 1)
        self.assertEqual(self.dbg.status().busrq, 2)


class NxdevCliTest(unittest.TestCase):
    def run_cli(self, argv, xfer):
        import io
        import nxdev
        out = io.StringIO()
        orig = nxdev.sys.stdout
        nxdev.sys.stdout = out
        try:
            rc = nxdev.main(argv, xfer=xfer)
        finally:
            nxdev.sys.stdout = orig
        return rc, out.getvalue()

    def test_status_connected(self):
        rc, out = self.run_cli(["status"], FakeNext())
        self.assertEqual(rc, 0)
        self.assertIn("version=1 caps=0xFF", out)
        self.assertIn("halted=0", out)

    def test_status_not_connected(self):
        for b in (0x00, 0xFF):
            rc, out = self.run_cli(["status"], lambda tx, b=b: bytes([b]) * len(tx))
            self.assertEqual(rc, 1)
            self.assertEqual(out.strip(), "not connected")

    def test_reset_sends_soft_reset(self):
        fake = FakeNext()
        rc, _ = self.run_cli(["reset"], fake)
        self.assertEqual(rc, 0)
        self.assertEqual(fake.system_cmds, [pidbg.SYS_SOFT_RESET])


if __name__ == "__main__":
    unittest.main()
