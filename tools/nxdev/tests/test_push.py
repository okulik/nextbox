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
                  OFF_PALETTE, ST_READY, ST_LOAD, ST_JUMPED, ST_PARKED)
from tests.test_nexfile import make_nex

DEV = 120
DEV_PHYS = page_phys(DEV)


def is_sram_w(f):
    return f[0] == pidbg.CMD_SRAM_W


def sram_w_addr(f):
    return (f[1] & 0x1F) << 16 | f[2] << 8 | f[3]


def in_dev_page(f):
    return DEV_PHYS <= sram_w_addr(f) < DEV_PHYS + pidbg.PAGE_SIZE


class PushTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)
        self.seen_states = []
        self.seed()

    def seed(self, state=ST_READY, reserved=(DEV,), magic=DEV_MAGIC, park=True):
        s = self.fake.sram
        s[DEV_PHYS:DEV_PHYS + 4] = magic
        s[DEV_PHYS + OFF_STATE] = state
        s[DEV_PHYS + 5] = len(reserved)
        s[DEV_PHYS + 6:DEV_PHYS + 6 + len(reserved)] = bytes(reserved)
        self.fake.nr[0x7F] = DEV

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
        self.assertEqual(bytes(s[page_phys(10):page_phys(10) + 16384]), bytes([5]) * 16384)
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

    def test_entry_bank_maps_slots_6_7(self):
        push(self.dbg, self.nex([5, 2, 0, 7], entry=7))
        self.assertEqual(bytes(self.fake.nr[0x56:0x58]), bytes([14, 15]))
        self.assertEqual(bytes(self.fake.sram[page_phys(14):page_phys(14) + 16384]), bytes([7]) * 16384)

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
            if is_sram_w(f) and not in_dev_page(f):
                self.assertTrue(inside, "bank SRAM write outside pause at frame %d" % i)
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
        self.assertFalse([f for f in self.fake.frames if is_sram_w(f)], "SRAM written")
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
        self.assertFalse([f for f in self.fake.frames if is_sram_w(f)])

    def test_no_launcher_bad_page_number(self):
        for page in (0xFF, 32, 41):
            with self.subTest(page=page):
                self.fake.nr[0x7F] = page
                with self.assertRaises(PushError) as cm:
                    push(self.dbg, self.nex([5, 2, 0]))
                self.assertEqual(str(cm.exception), "launcher not running")

    def test_launcher_busy(self):
        self.seed(state=ST_JUMPED)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]), timeout_s=0.05)
        self.assertIn("state 2", str(cm.exception))
        self.assertFalse([f for f in self.fake.frames if is_sram_w(f)])

    def test_launcher_does_not_park(self):
        self.seed(park=False)
        with self.assertRaises(PushError) as cm:
            push(self.dbg, self.nex([5, 2, 0]), timeout_s=0.05)
        self.assertIn("park", str(cm.exception))
        self.assertNotIn(pidbg.CMD_CPU_PAUSE, [f[0] for f in self.fake.frames])
        self.assertFalse([f for f in self.fake.frames if is_sram_w(f) and not in_dev_page(f)])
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
