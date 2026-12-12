# SPDX-License-Identifier: MIT
import fcntl
import os
import tempfile
import threading
import time
import unittest
from unittest import mock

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


class PauseLockTest(unittest.TestCase):
    def test_second_pause_waits_for_the_resume(self):
        """Another process's pause window (a lock on PAUSE_LOCK held through its own file description) keeps cpu_pause
        waiting; the resume of ours lets go."""
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "pidbg.lock")
            other = os.open(path, os.O_CREAT | os.O_RDWR)
            dbg = PiDbg(FakeNext())
            done = threading.Event()
            with mock.patch.object(pidbg, "PAUSE_LOCK", path), mock.patch.object(pidbg, "_lock_fd", None):
                fcntl.flock(other, fcntl.LOCK_EX)
                t = threading.Thread(target=lambda: (dbg.cpu_pause(), done.set()))
                t.start()
                time.sleep(0.1)
                self.assertFalse(done.is_set())             # waiting for the other window
                fcntl.flock(other, fcntl.LOCK_UN)
                t.join(2)
                self.assertTrue(done.is_set())
                probe = os.open(path, os.O_RDWR)
                with self.assertRaises(BlockingIOError):    # ours is held until the resume
                    fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
                dbg.cpu_resume()
                fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
                os.close(probe)
                os.close(pidbg._lock_fd)
            os.close(other)

    def test_busy_lock_says_what_it_waits_for(self):
        """A pause held elsewhere (a DeZog session stopped at a breakpoint) is not a silent hang: cpu_pause says on
        stderr what it waits for, then waits."""
        import io
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "pidbg.lock")
            other = os.open(path, os.O_CREAT | os.O_RDWR)
            dbg = PiDbg(FakeNext())
            done = threading.Event()
            err = io.StringIO()
            with mock.patch.object(pidbg, "PAUSE_LOCK", path), mock.patch.object(pidbg, "_lock_fd", None), \
                    mock.patch.object(pidbg.sys, "stderr", err):
                fcntl.flock(other, fcntl.LOCK_EX)
                t = threading.Thread(target=lambda: (dbg.cpu_pause(), done.set()))
                t.start()
                time.sleep(0.1)
                self.assertFalse(done.is_set())
                self.assertIn("pidbg: waiting for another tool's pause", err.getvalue())
                self.assertIn(path, err.getvalue())
                fcntl.flock(other, fcntl.LOCK_UN)
                t.join(2)
                self.assertTrue(done.is_set())
                dbg.cpu_resume()
                os.close(pidbg._lock_fd)
            os.close(other)

    def test_free_lock_says_nothing(self):
        import io
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "pidbg.lock")
            dbg = PiDbg(FakeNext())
            err = io.StringIO()
            with mock.patch.object(pidbg, "PAUSE_LOCK", path), mock.patch.object(pidbg, "_lock_fd", None), \
                    mock.patch.object(pidbg.sys, "stderr", err):
                dbg.cpu_pause()
                dbg.cpu_resume()
                os.close(pidbg._lock_fd)
            self.assertEqual(err.getvalue(), "")

    def test_lock_file_of_another_user_opens_read_only(self):
        """A lock file first made by another user (mode 0644, not writable for us) still locks: flock needs no
        write access."""
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "pidbg.lock")
            os.close(os.open(path, os.O_CREAT | os.O_RDWR))
            os.chmod(path, 0o444)
            dbg = PiDbg(FakeNext())
            with mock.patch.object(pidbg, "PAUSE_LOCK", path), mock.patch.object(pidbg, "_lock_fd", None):
                dbg.cpu_pause()
                probe = os.open(path, os.O_RDONLY)
                with self.assertRaises(BlockingIOError):
                    fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
                dbg.cpu_resume()
                os.close(probe)
                os.close(pidbg._lock_fd)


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


class BramAndRoutingTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)

    def test_bram_write_frame_exact(self):
        self.dbg.bram_write(0x1234, b"\x11\x22\x33")
        self.assertEqual(self.fake.frames[-1], bytes([0xAA, 0x12, 0x34, 0x00, 0x03, 0x11, 0x22, 0x33]))
        self.assertEqual(bytes(self.fake.bram5[0x1234:0x1237]), b"\x11\x22\x33")

    def test_bram_read_frame_exact(self):
        self.fake.bram7[0x0010:0x0012] = b"\xAB\xCD"
        self.assertEqual(self.dbg.bram_read(0x8010, 2), b"\xAB\xCD")
        self.assertEqual(self.fake.frames[-1], bytes([0xA9, 0x80, 0x10, 0x00, 0x02, 0x00, 0x00, 0x00]))

    def test_bram_chunked(self):
        data = bytes(i * 3 & 0xFF for i in range(0x4000))
        self.dbg.bram_write(0, data)
        self.assertEqual(bytes(self.fake.bram5), data)
        self.assertEqual(self.dbg.bram_read(0, 0x4000), data)
        self.assertTrue(all(len(f) <= pidbg.MAX_XFER for f in self.fake.frames))

    def test_bram_range_checked(self):
        with self.assertRaises(ValueError):
            self.dbg.bram_write(0x3FFF, b"\x00\x00")       # past bank 5
        with self.assertRaises(ValueError):
            self.dbg.bram_read(0x8000 | 0x1FFF, 2)          # past bank 7 (8 KB)

    def test_mem_write_bank5_pages_use_bram(self):
        self.dbg.mem_write(10, 0, b"\x01" * 0x2000)
        self.dbg.mem_write(11, 0x100, b"\x02\x03")
        self.assertEqual(bytes(self.fake.bram5[0:0x2000]), b"\x01" * 0x2000)
        self.assertEqual(bytes(self.fake.bram5[0x2100:0x2102]), b"\x02\x03")
        self.assertEqual(bytes(self.fake.sram[page_phys(10):page_phys(12)]), bytes(0x4000))
        self.assertFalse([f for f in self.fake.frames if f[0] == pidbg.CMD_SRAM_W])

    def test_mem_write_page14_bram7_page15_sram(self):
        self.dbg.mem_write(14, 0, b"\x07" * 0x4000)   # bank 7: page 14 BRAM, page 15 SRAM
        self.assertEqual(bytes(self.fake.bram7), b"\x07" * 0x2000)
        self.assertEqual(bytes(self.fake.sram[page_phys(14):page_phys(15)]), bytes(0x2000))
        self.assertEqual(bytes(self.fake.sram[page_phys(15):page_phys(16)]), b"\x07" * 0x2000)

    def test_mem_write_other_pages_use_sram(self):
        self.dbg.mem_write(4, 0x1FFE, b"\xAA\xBB\xCC\xDD")  # spans pages 4 and 5
        self.assertEqual(bytes(self.fake.sram[page_phys(4) + 0x1FFE:page_phys(4) + 0x2002]), b"\xAA\xBB\xCC\xDD")
        self.assertFalse([f for f in self.fake.frames if f[0] == pidbg.CMD_BRAM_W])

    def test_mem_read_routes(self):
        self.fake.bram5[0x2000] = 0x55
        self.fake.sram[page_phys(12)] = 0x66
        self.assertEqual(self.dbg.mem_read(11, 0, 1), b"\x55")
        self.assertEqual(self.dbg.mem_read(11, 0x2000, 1), b"\x66")   # runs into page 12
        self.assertEqual(self.dbg.mem_read(10, 0x3FFF, 2), b"\x00\x66")

    def test_mem_refuses_reserved_pages(self):
        with self.assertRaises(ValueError):
            self.dbg.mem_write(32, 0, b"\x00")
        with self.assertRaises(ValueError):
            self.dbg.mem_write(39, 0x1FFF, b"\x00\x00")  # runs into page 40

    def test_mem_write_refused_range_writes_nothing(self):
        # The whole route is checked before the first transfer: page 39 is not touched
        # when the range runs on into page 40.
        n = len(self.fake.frames)
        with self.assertRaises(ValueError):
            self.dbg.mem_write(39, 0x1FFF, b"\xAA\xBB")
        self.assertEqual(self.fake.sram[page_phys(39) + 0x1FFF], 0)
        self.assertEqual(len(self.fake.frames), n)

    def test_mem_read_refused_range_sends_nothing(self):
        n = len(self.fake.frames)
        with self.assertRaises(ValueError):
            self.dbg.mem_read(31, 0x1FFF, 2)             # runs into page 32
        self.assertEqual(len(self.fake.frames), n)

    def test_regs_read_checks_pause_once(self):
        with self.assertRaises(PiDbgError):
            self.dbg.regs_read([pidbg.REG_A])
        self.fake.pause()
        self.fake.regs[pidbg.REG_A] = 0x12
        self.fake.regs[pidbg.REG_I] = 0x34
        n = len(self.fake.frames)
        self.assertEqual(self.dbg.regs_read([pidbg.REG_A, pidbg.REG_I]), b"\x12\x34")
        self.assertEqual(len(self.fake.frames) - n, 3)    # one STATUS, two REG_R

    def test_rom_read(self):
        self.fake.sram[3 * 0x4000 + 0x10:3 * 0x4000 + 0x12] = b"\xF3\xAF"
        self.assertEqual(self.dbg.rom_read(3, 0x10, 2), b"\xF3\xAF")
        with self.assertRaises(ValueError):
            self.dbg.rom_read(4, 0, 1)
        with self.assertRaises(ValueError):
            self.dbg.rom_read(0, 0x3FFF, 2)


if __name__ == "__main__":
    unittest.main()
