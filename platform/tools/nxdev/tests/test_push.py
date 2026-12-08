# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import tempfile
import unittest

import nexfile
import nxdev
import pidbg
from fakenext import FakeNext
from pidbg import PiDbg, page_phys
from push import (PushError, push, DEV_MAGIC, OFF_STATE, OFF_PALFLAG, OFF_HEADER,
                  OFF_PALETTE, OFF_SPIN, MAX_STEPS, ENTRY_REGION, ST_READY, ST_LOAD, ST_JUMPED, ST_PARKED)
from tests.test_nexfile import make_nex

DEV = 120
DEV_PHYS = page_phys(DEV)
SPIN = 0x80A0  # where the launcher's jr $ is


def is_sram_w(f):
    return f[0] == pidbg.CMD_SRAM_W


def is_bram_w(f):
    return f[0] == pidbg.CMD_BRAM_W


def is_mem_w(f):
    return is_sram_w(f) or is_bram_w(f)


def sram_w_addr(f):
    return (f[1] & 0x1F) << 16 | f[2] << 8 | f[3]


def in_dev_page(f):
    return is_sram_w(f) and DEV_PHYS <= sram_w_addr(f) < DEV_PHYS + pidbg.PAGE_SIZE


def is_bank_w(f):
    return is_mem_w(f) and not in_dev_page(f)


class DevPageInBramTest(unittest.TestCase):
    def test_launcher_found_on_a_bram_page(self):
        """The dev page is read as the CPU sees it: page 10 lives in BRAM, not SRAM."""
        import push as pushmod
        fake = FakeNext()
        fake.nr[0x7F] = 10
        fake.bram5[0:0x1A] = DEV_MAGIC + bytes([ST_READY, 1, 10]) + bytes(17) + bytes([SPIN & 0xFF, SPIN >> 8])
        page, reserved, spin = pushmod._find_launcher(PiDbg(fake))
        self.assertEqual((page, reserved, spin), (10, [10], SPIN))


class PushTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)
        self.seen_states = []
        self.seed()

    def seed(self, state=ST_READY, reserved=(DEV,), magic=DEV_MAGIC, park=True, spin=SPIN):
        s = self.fake.sram
        s[DEV_PHYS:DEV_PHYS + 4] = magic
        s[DEV_PHYS + OFF_STATE] = state
        s[DEV_PHYS + 5] = len(reserved)
        s[DEV_PHYS + 6:DEV_PHYS + 6 + len(reserved)] = bytes(reserved)
        s[DEV_PHYS + OFF_SPIN:DEV_PHYS + OFF_SPIN + 2] = spin.to_bytes(2, "little")
        self.fake.nr[0x7F] = DEV
        self.fake.set_pc(SPIN)  # parked in jr $

        def launcher(addr, data):
            # Model of the launcher's loop: on state 1 it applies the border and
            # palette, then parks (state 3) in di + jr $.
            if addr == DEV_PHYS + OFF_STATE and len(data) == 1:
                self.seen_states.append(data[0])
                if data[0] == ST_LOAD and park:
                    s[DEV_PHYS + OFF_STATE] = ST_PARKED
        self.fake.on_sram_write = launcher

    def state(self):
        return self.fake.sram[DEV_PHYS + OFF_STATE]

    def nex(self, banks, **kw):
        return nexfile.NexFile.parse(make_nex(banks, **kw))

    def test_push_writes_banks_and_header(self):
        raw = make_nex([5, 2, 0], pc=0x8123, sp=0xFF58)
        n = nexfile.NexFile.parse(raw)
        push(self.dbg, n)
        s = self.fake.sram
        # bank 5 lives in the ULA BRAM (what the CPU sees), not in SRAM pages 10-11
        self.assertEqual(bytes(self.fake.bram5), bytes([5]) * 16384)
        self.assertEqual(bytes(s[page_phys(10):page_phys(10) + 16384]), bytes(16384))
        self.assertEqual(bytes(s[page_phys(4):page_phys(4) + 16384]), bytes([2]) * 16384)
        self.assertEqual(bytes(s[page_phys(0):page_phys(0) + 16384]), bytes([0]) * 16384)
        self.assertEqual(bytes(s[DEV_PHYS + OFF_HEADER:DEV_PHYS + OFF_HEADER + 512]), raw[:512])
        self.assertEqual(bytes(self.fake.nr[0x50:0x58]),
                         bytes([0xFF, 0xFF, 0x0A, 0x0B, 0x04, 0x05, 0x00, 0x01]))
        self.assertEqual(self.fake.regs[pidbg.REG_SPH] << 8 | self.fake.regs[pidbg.REG_SPL], 0xFF58)
        self.assertEqual(self.fake.pc, 0x8123)
        self.assertEqual(self.seen_states, [ST_LOAD, ST_JUMPED])
        self.assertEqual(self.state(), ST_JUMPED)
        self.assertFalse(self.fake.paused)
        # the dev page itself is untouched apart from state/header/palette flag
        self.assertEqual(bytes(s[DEV_PHYS:DEV_PHYS + 4]), DEV_MAGIC)

    def test_push_real_z88dk_nex(self):
        fix = os.path.join(os.path.dirname(__file__), "fixtures", "hello.nex")
        with open(fix, "rb") as f:
            n = nexfile.NexFile.parse(f.read())
        push(self.dbg, n)
        for bank, data in n.banks:
            self.assertEqual(bytes(self.fake.sram[page_phys(2 * bank):page_phys(2 * bank) + 16384]), data)
        self.assertEqual(self.fake.pc, n.pc)
        self.assertEqual(self.state(), ST_JUMPED)

    def test_bank_7_split_bram_and_sram(self):
        push(self.dbg, self.nex([5, 2, 0, 7]))
        self.assertEqual(bytes(self.fake.bram7), bytes([7]) * 0x2000)           # page 14
        self.assertEqual(bytes(self.fake.sram[page_phys(14):page_phys(15)]), bytes(0x2000))
        self.assertEqual(bytes(self.fake.sram[page_phys(15):page_phys(16)]), bytes([7]) * 0x2000)
        self.assertEqual(bytes(self.fake.bram5), bytes([5]) * 0x4000)

    def test_entry_bank_maps_slots_6_7(self):
        push(self.dbg, self.nex([5, 2, 0, 7], entry=7))
        self.assertEqual(bytes(self.fake.nr[0x56:0x58]), bytes([14, 15]))
        self.assertEqual(self.dbg.mem_read(14, 0, 16384), bytes([7]) * 16384)  # as the CPU sees it

    def test_palette_copied_to_dev_page(self):
        pal = bytes(i & 0xFF for i in range(512))
        push(self.dbg, self.nex([5, 2, 0], flags=0x01, palette=pal, screen_len=49152))
        self.assertEqual(self.fake.sram[DEV_PHYS + OFF_PALFLAG], 1)
        self.assertEqual(bytes(self.fake.sram[DEV_PHYS + OFF_PALETTE:DEV_PHYS + OFF_PALETTE + 512]), pal)

    def test_no_palette_clears_flag(self):
        self.fake.sram[DEV_PHYS + OFF_PALFLAG] = 1  # stale from an earlier push
        push(self.dbg, self.nex([5, 2, 0]))
        self.assertEqual(self.fake.sram[DEV_PHYS + OFF_PALFLAG], 0)

    def test_cpu_paused_during_writes(self):
        push(self.dbg, self.nex([5, 2, 0]))
        frames = self.fake.frames
        cmds = [f[0] for f in frames]
        self.assertEqual(cmds.count(pidbg.CMD_CPU_PAUSE), 1)
        self.assertEqual(cmds.count(pidbg.CMD_CPU_RESUME), 1)
        a4, a5 = cmds.index(pidbg.CMD_CPU_PAUSE), cmds.index(pidbg.CMD_CPU_RESUME)
        self.assertLess(a4, a5)
        n_bank = n_nr = n_reg = 0
        for i, f in enumerate(frames):
            inside = a4 < i < a5
            if is_bank_w(f):
                self.assertTrue(inside, "bank memory write outside pause at frame %d" % i)
                n_bank += 1
            elif f[0] == pidbg.CMD_NR_W:
                self.assertTrue(inside, "NR write outside pause at frame %d" % i)
                n_nr += 1
            elif f[0] == pidbg.CMD_REG_W:
                self.assertTrue(inside, "register write outside pause at frame %d" % i)
                n_reg += 1
        self.assertGreater(n_bank, 0)
        self.assertEqual(n_nr, 8)
        self.assertEqual(n_reg, 4)
        # state 1 is requested while the launcher runs; state 2 is set while paused
        st = [(i, f[6]) for i, f in enumerate(frames)
              if is_sram_w(f) and sram_w_addr(f) == DEV_PHYS + OFF_STATE]
        self.assertEqual([v for _, v in st], [ST_LOAD, ST_JUMPED])
        self.assertLess(st[0][0], a4)
        self.assertTrue(a4 < st[1][0] < a5)

    def assert_refused(self, banks, bank):
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex(banks))
        self.assertIn("bank %d" % bank, str(cm.exception))
        self.assertFalse([f for f in self.fake.frames if is_mem_w(f)], "SRAM written")
        self.assertNotIn(pidbg.CMD_CPU_PAUSE, [f[0] for f in self.fake.frames])
        self.assertEqual(self.state(), ST_READY)

    def test_refuses_reserved_bank(self):
        self.assert_refused([5, 2, 0, 60], 60)  # bank 60 = pages 120-121, the dev page

    def test_refuses_other_reserved_page(self):
        self.seed(reserved=(DEV, 77))
        self.assert_refused([5, 2, 0, 38], 38)  # bank 38 = pages 76-77

    def test_refuses_alpinenext_pages(self):
        for bank in (16, 20, 21):  # page 32 (doorbell), pages 40-43 (.xspi staging)
            with self.subTest(bank=bank):
                self.fake.frames.clear()
                self.assert_refused([5, 2, 0, bank], bank)

    def test_no_launcher(self):
        self.seed(magic=b"SLNX")
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]))
        self.assertEqual(str(cm.exception), "launcher not running")
        self.assertFalse([f for f in self.fake.frames if is_mem_w(f)])

    def test_no_launcher_bad_page_number(self):
        for page in (0xFF, 32, 41):
            with self.subTest(page=page):
                self.fake.nr[0x7F] = page
                with self.assertRaises(PushError) as cm:
                    push(self.dbg, self.nex([5, 2, 0]))
                self.assertEqual(str(cm.exception), "launcher not running")

    def test_launcher_busy(self):
        for st in (ST_JUMPED, ST_PARKED):  # never go back to 0 alone: fail at once
            with self.subTest(state=st):
                self.seed(state=st)
                self.fake.frames.clear()
                with self.assertRaises(PushError) as cm:
                    push(self.dbg, self.nex([5, 2, 0]), timeout_s=60)  # no wait
                self.assertIn("state %d" % st, str(cm.exception))
                self.assertIn("restart", str(cm.exception))
                self.assertFalse([f for f in self.fake.frames if is_mem_w(f)])
                self.assertEqual(self.state(), st)

    def test_pending_request_times_out(self):
        self.seed(state=ST_LOAD, park=False)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]), timeout_s=0.05)
        self.assertIn("state 1", str(cm.exception))
        self.assertFalse([f for f in self.fake.frames if is_mem_w(f)])

    def test_entry_bank_out_of_range(self):
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0], entry=128))
        self.assertIn("entry bank 128", str(cm.exception))
        self.assertFalse([f for f in self.fake.frames if is_mem_w(f)])
        self.assertNotIn(pidbg.CMD_CPU_PAUSE, [f[0] for f in self.fake.frames])

    def test_no_spin_address(self):
        self.seed(spin=0)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]))
        self.assertIn("spin", str(cm.exception))
        self.assertFalse([f for f in self.fake.frames if is_mem_w(f)])

    def test_header_written_before_load_request(self):
        pal = bytes(512)
        push(self.dbg, self.nex([5, 2, 0], flags=0x01, palette=pal, screen_len=49152))
        w = [sram_w_addr(f) - DEV_PHYS for f in self.fake.frames if is_sram_w(f) and in_dev_page(f)]
        i_state1 = w.index(OFF_STATE)
        for off in (OFF_HEADER, OFF_PALETTE, OFF_PALFLAG):
            self.assertLess(w.index(off), i_state1, "offset 0x%X written after state 1" % off)

    def test_steps_to_spin_before_writing(self):
        self.fake.set_pc(SPIN - 2)  # paused between the state-3 write and jr $
        log = []

        def step():
            if self.fake.pc == SPIN - 2:  # not yet at the spin: the launcher's next instruction
                log.append(len(self.fake.frames))
                self.fake.set_pc(SPIN)
        self.fake.on_step = step
        res = push(self.dbg, self.nex([5, 2, 0], pc=0x8123))
        self.assertEqual(self.fake.steps, 2)  # one to the spin, one over the stale fetch
        self.assertEqual(res, (DEV, 1))
        first_bank = next(i for i, f in enumerate(self.fake.frames) if is_bank_w(f))
        self.assertLess(log[0], first_bank)
        self.assertEqual(self.fake.pc, 0x8123)
        self.assertEqual(self.state(), ST_JUMPED)

    def model_stale_fetch(self, junk_pc=0x754A):
        """on_step model: a step after PC was replaced executes the byte at the old PC (SPIN), read from the
        current memory under the current MMU. A RET (0xC9) there jumps to junk; a NOP leaves PC alone."""
        seen = []

        def step():
            if self.fake.pc == SPIN:
                return  # the launcher's own jr $
            page = self.fake.nr[0x50 + (SPIN >> 13)]
            b = self.dbg.mem_read(page, SPIN & 0x1FFF, 1)[0]
            seen.append((b, len(self.fake.frames)))
            if b == 0xC9:
                self.fake.set_pc(junk_pc)
        self.fake.on_step = step
        return seen

    def test_stale_fetch_is_a_nop_then_app_byte_restored(self):
        spin_phys = page_phys(4) + (SPIN & 0x1FFF)
        seen = self.model_stale_fetch()
        n = self.nex([5, 2, 0], pc=0x8123)
        n.banks[1] = (2, bytes([0xC9]) * 16384)  # RET at the spin address
        push(self.dbg, n)
        self.assertEqual([b for b, _ in seen], [0x00])         # the stale instruction was a NOP
        self.assertEqual(self.fake.pc, 0x8123)                  # not the RET's junk
        self.assertEqual(self.fake.sram[spin_phys], 0xC9)       # the app's byte is back
        self.assertEqual(self.fake.steps, 1)
        # order: step < app byte restored < state 2 < resume (last)
        frames = self.fake.frames
        cmds = [f[0] for f in frames]
        i_step = cmds.index(pidbg.CMD_CPU_STEP)
        restore = [i for i, f in enumerate(frames) if is_sram_w(f) and sram_w_addr(f) == spin_phys and i > i_step]
        self.assertEqual(len(restore), 1)
        st2 = [i for i, f in enumerate(frames) if is_sram_w(f) and sram_w_addr(f) == DEV_PHYS + OFF_STATE
               and f[6] == ST_JUMPED]
        i_resume = cmds.index(pidbg.CMD_CPU_RESUME)
        self.assertLess(i_step, restore[0])
        self.assertLess(restore[0], st2[0])
        self.assertLess(st2[0], i_resume)
        self.assertEqual(i_resume, len(cmds) - 1)

    def test_stale_fetch_pc_in_entry_region_is_accepted(self):
        self.fake.on_step = lambda: self.fake.set_pc(0x8125) if self.fake.pc == 0x8123 else None
        push(self.dbg, self.nex([5, 2, 0], pc=0x8123))  # KS3: nex.pc + 2
        self.assertEqual(self.state(), ST_JUMPED)

    def assert_step_pc_rejected(self, pc):
        self.fake.on_step = lambda: self.fake.set_pc(pc) if self.fake.pc == 0x8123 else None
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0], pc=0x8123))
        self.assertIn("CPU left paused; run nxdev reset", str(cm.exception))
        self.assertTrue(self.fake.paused)
        self.assertNotEqual(self.state(), ST_JUMPED)
        self.assertNotIn(pidbg.CMD_CPU_RESUME, [f[0] for f in self.fake.frames])

    def test_stale_fetch_pc_at_spin_rejected(self):
        self.assert_step_pc_rejected(SPIN)

    def test_stale_fetch_pc_past_entry_region_rejected(self):
        self.assert_step_pc_rejected(0x8123 + ENTRY_REGION)

    def test_stale_fetch_pc_junk_rejected(self):
        self.assert_step_pc_rejected(0x754A)

    def test_spin_in_rom_is_refused_before_any_write(self):
        self.seed(spin=0x1234)  # slot 0 is ROM (0xFF)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]))
        self.assertIn("ROM", str(cm.exception))
        self.assertFalse([f for f in self.fake.frames if is_mem_w(f)], "SRAM written")
        self.assertNotIn(pidbg.CMD_CPU_PAUSE, [f[0] for f in self.fake.frames])
        self.assertEqual(self.state(), ST_READY)

    def test_spin_never_reached_resumes(self):
        self.fake.set_pc(0x1234)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]))
        self.assertIn("spin", str(cm.exception))
        self.assertEqual(self.fake.steps, MAX_STEPS)
        cmds = [f[0] for f in self.fake.frames]
        self.assertIn(pidbg.CMD_CPU_RESUME, cmds)
        self.assertFalse(self.fake.paused)
        self.assertFalse([f for f in self.fake.frames if is_bank_w(f)])
        self.assertNotIn(pidbg.CMD_NR_W, cmds)
        self.assertNotIn(pidbg.CMD_REG_W, cmds)
        self.assertEqual(self.state(), ST_PARKED)  # next push says restart

    def test_wait_paused_failure_resumes(self):
        self.fake.pause_polls = 10 ** 9  # never reports paused
        with self.assertRaises(PushError):
            push(self.dbg, self.nex([5, 2, 0]))
        cmds = [f[0] for f in self.fake.frames]
        self.assertIn(pidbg.CMD_CPU_RESUME, cmds)
        self.assertFalse([f for f in self.fake.frames if is_bank_w(f)])
        self.assertNotIn(pidbg.CMD_NR_W, cmds)

    def failing_dbg(self, exc, after=1):
        """A PiDbg whose link raises `exc` on the (after+1)-th bank SRAM write."""
        n = [0]

        def xfer(tx):
            if is_bank_w(tx):
                n[0] += 1
                if n[0] > after:
                    raise exc
            return self.fake(tx)
        return PiDbg(xfer)

    def test_failure_mid_bank_leaves_cpu_paused(self):
        with self.assertRaises(PushError) as cm:
            push(self.failing_dbg(OSError(5, "Input/output error")), self.nex([5, 2, 0]))
        self.assertIn("OSError", str(cm.exception))
        self.assertIn("CPU left paused; run nxdev reset", str(cm.exception))
        self.assertNotIn(pidbg.CMD_CPU_RESUME, [f[0] for f in self.fake.frames])
        self.assertTrue(self.fake.paused)

    def test_ctrl_c_mid_bank_reraises(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), self.assertRaises(KeyboardInterrupt):
            push(self.failing_dbg(KeyboardInterrupt()), self.nex([5, 2, 0]))
        self.assertIn("CPU left paused; run nxdev reset", err.getvalue())
        self.assertNotIn(pidbg.CMD_CPU_RESUME, [f[0] for f in self.fake.frames])

    def test_ctrl_c_while_waiting_withdraws_request(self):
        def launcher(addr, data):
            if addr == DEV_PHYS + OFF_STATE and data == bytes([ST_LOAD]):
                self.fake.on_sram_write = None
                raise KeyboardInterrupt  # arrives while push waits for state 3
        self.fake.on_sram_write = launcher
        with self.assertRaises(KeyboardInterrupt):
            push(self.dbg, self.nex([5, 2, 0]))
        self.assertEqual(self.state(), ST_READY)
        self.assertNotIn(pidbg.CMD_CPU_PAUSE, [f[0] for f in self.fake.frames])

    def test_launcher_does_not_park(self):
        self.seed(park=False)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]), timeout_s=0.05)
        self.assertIn("park", str(cm.exception))
        self.assertNotIn(pidbg.CMD_CPU_PAUSE, [f[0] for f in self.fake.frames])
        self.assertFalse([f for f in self.fake.frames if is_bank_w(f)])
        self.assertEqual(self.state(), ST_READY)  # request withdrawn

    def test_nxdev_push_cli(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "app.nex")
            with open(path, "wb") as f:
                f.write(make_nex([5, 2, 0], pc=0x8000))
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                rc = nxdev.main(["push", path], xfer=self.fake)
        self.assertEqual(rc, 0)
        self.assertEqual(self.state(), ST_JUMPED)
        self.assertIn("pushed", out.getvalue())
        self.assertIn("0 steps to spin", out.getvalue())

    def test_nxdev_push_cli_error(self):
        self.seed(magic=b"XXXX")
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "app.nex")
            with open(path, "wb") as f:
                f.write(make_nex([5, 2, 0]))
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc = nxdev.main(["push", path], xfer=self.fake)
        self.assertEqual(rc, 1)
        self.assertIn("launcher not running", err.getvalue())


if __name__ == "__main__":
    unittest.main()
