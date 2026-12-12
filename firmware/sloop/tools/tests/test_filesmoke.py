# SPDX-License-Identifier: GPL-3.0-only
import contextlib
import io
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import filesmoke  # noqa: E402  (tools/filesmoke.py, which puts platform/tools/nxdev on the path)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402

RING = 0xBDDA                 # kbd_ui_head in page 5 (resident 0xA000-0xBFFF); tail +1, drop +2, the ring from +3
SIZE = 32

# Lines as z88dk writes them in nextbox-sloop.map
MAP = """\
UI_N                            = $0020 ; const, local, , kbd_asm, code_user, kbd.asm:42
_app_list_page                  = $B7DA ; addr, public, , main_c, bss_compiler, main.c:1002
_app_screen                     = $BBC7 ; addr, public, , cards_c, bss_compiler, cards.c:469
_files_cnr                      = $BCDA ; addr, public, , files_c, bss_compiler, files.c:816
_files_ram                      = $3EDB55 ; addr, public, , files_ram_asm, BANK_31, files_ram.asm:12
_files_title                    = $BCB1 ; addr, public, , files_c, bss_compiler, files.c:814
_files_tm                       = $3EDDD5 ; addr, public, , files_ram_asm, BANK_31, files_ram.asm:18
_open_ram                       = $40D647 ; addr, public, , open_ram_asm, BANK_32, open_ram.asm:15
kbd_ui_buf                      = $BDDD ; addr, public, , kbd_asm, bss_user, kbd.asm:485
kbd_ui_head                     = $BDDA ; addr, public, , kbd_asm, bss_user, kbd.asm:479
kbd_ui_tail                     = $BDDB ; addr, public, , kbd_asm, bss_user, kbd.asm:481
"""


class RingTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)
        self.base = page_phys(5) + (RING & 0x1FFF)

    def head_tail(self):
        return self.fake.sram[self.base], self.fake.sram[self.base + 1]

    def buf(self, i):
        return self.fake.sram[self.base + 3 + (i & (SIZE - 1))]

    def test_types_keys_in_ring(self):
        """The codes land at head, in order, wrapping in the 32 entries; head moves past them, written last; tail and
        the drop count stay; every write with the CPU paused, and the CPU running again at the end."""
        self.fake.sram[self.base] = 30
        self.fake.sram[self.base + 1] = 28
        self.fake.sram[self.base + 2] = 7
        writes = []

        def hook(addr, data):
            self.assertTrue(self.fake.paused, "ring written while the CPU runs")
            writes.append(addr)
        self.fake.on_sram_write = hook
        codes = [0x39, 0x29, 0xA9, 0xB9]          # S+O: SYMBOL SHIFT down, O down, O up, SYMBOL SHIFT up
        filesmoke.type_keys(self.dbg, RING, SIZE, codes, sleep=lambda s: None, buf=RING + 3)
        self.assertEqual([self.buf(30), self.buf(31), self.buf(32), self.buf(33)], codes)
        self.assertEqual(self.head_tail(), (34, 28))
        self.assertEqual(self.fake.sram[self.base + 2], 7)
        self.assertEqual(writes[-1], self.base, "head is not the last write")
        self.assertFalse(self.fake.paused)

    def test_types_keys_at_the_ring_buffer(self):
        """The entries at --ui-buf (kbd_ui_buf), not at head + 3: since plan 5a the hold keys and kbd_ticks sit between
        the drop count and the ring (kbd.asm), and they stay."""
        self.fake.sram[self.base] = 5
        self.fake.sram[self.base + 1] = 5
        before = bytes(self.fake.sram[self.base + 2:self.base + 6])
        filesmoke.type_keys(self.dbg, RING, SIZE, [0x39, 0xB9], sleep=lambda s: None, buf=RING + 6)
        self.assertEqual([self.fake.sram[self.base + 6 + 5], self.fake.sram[self.base + 6 + 6]], [0x39, 0xB9])
        self.assertEqual(bytes(self.fake.sram[self.base + 2:self.base + 6]), before)
        self.assertEqual(self.head_tail(), (7, 5))

    def test_ring_full_waits_then_fails(self):
        """No room for the whole chord: it never writes part of one, retries, then fails."""
        self.fake.sram[self.base] = 40
        self.fake.sram[self.base + 1] = 10        # 30 of 32 used
        with self.assertRaises(filesmoke.FileSmokeError):
            filesmoke.type_keys(self.dbg, RING, SIZE, [1, 0x81, 2], sleep=lambda s: None, buf=RING + 3)
        self.assertEqual(self.head_tail(), (40, 10))
        self.assertFalse(self.fake.paused)


class CompareTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def tearDown(self):
        for n in os.listdir(self.dir):
            os.unlink(os.path.join(self.dir, n))
        os.rmdir(self.dir)

    def put(self, name, data):
        p = os.path.join(self.dir, name)
        with open(p, "wb") as f:
            f.write(data)
        return p

    def test_compare_ok(self):
        img = bytes(range(256)) * 75
        self.assertIsNone(filesmoke.compare(self.put("made-1.nxb", img), self.put("took-2.nxb", img)))

    def test_compare_mismatch_fails(self):
        img = bytearray(range(256)) * 75
        a = self.put("made-1.nxb", bytes(img))
        img[1000] ^= 0x40
        why = filesmoke.compare(a, self.put("took-2.nxb", bytes(img)))
        self.assertIn("byte 1000", why)
        why = filesmoke.compare(a, self.put("made-2.nxb", bytes(img[:-4])))
        self.assertIn("19200", why)
        self.assertIn("19196", why)

    def test_new_dumps(self):
        """The images nextboxd dumped since a snapshot, made or taken, in the order of N (10 after 9)."""
        self.put("took-1.nxb", b"x")
        before = filesmoke.snapshot(self.dir)
        for n in ("made-9.nxb", "made-10.nxb", "took-2.nxb", "made-3.cfg", "made-9.nxb.tmp"):
            self.put(n, b"x")
        self.assertEqual(filesmoke.new_dumps(self.dir, before, "made"), ["made-9.nxb", "made-10.nxb"])
        self.assertEqual(filesmoke.new_dumps(self.dir, before, "took"), ["took-2.nxb"])

    def test_new_dumps_rewritten(self):
        """nextboxd counts N from 1 again when it starts: a dump written again under an old name is new too."""
        p = self.put("made-1.nxb", b"old")
        os.utime(p, ns=(10**18, 10**18))
        before = filesmoke.snapshot(self.dir)
        self.put("made-1.nxb", b"new")
        self.assertEqual(filesmoke.new_dumps(self.dir, before, "made"), ["made-1.nxb"])


class TimingTest(unittest.TestCase):
    """files_tm (files.h files_tm_t): call_max u16, call_fn, call_st, then job[15] u16, in CTC ticks (1,003.4 Hz)."""
    @staticmethod
    def tm(call_max, fn, st, jobs):
        b = bytearray(34)
        b[0:2] = call_max.to_bytes(2, "little")
        b[2], b[3] = fn, st
        for j, t in jobs.items():
            b[4 + 2 * j:6 + 2 * j] = t.to_bytes(2, "little")
        return bytes(b)

    def test_job_ticks(self):
        b = self.tm(77, 0xAA, 3, {1: 1505, 14: 0x1234})
        self.assertEqual(filesmoke.tm_job(b, 1), 1505)
        self.assertEqual(filesmoke.tm_job(b, 14), 0x1234)
        self.assertEqual(filesmoke.tm_job(b, 3), 0)

    def test_call_text(self):
        self.assertEqual(filesmoke.tm_call_text(self.tm(77, 0xAA, 3, {})),
                         "the longest esxDOS call 77 ticks (76.7 ms), F_MKDIR in step MKDIR 1")
        self.assertEqual(filesmoke.tm_call_text(self.tm(12, 0x9A, 0, {})),
                         "the longest esxDOS call 12 ticks (12.0 ms), F_OPEN outside a job")

    def test_jobs_text(self):
        self.assertEqual(filesmoke.tm_jobs_text(self.tm(0, 0, 0, {1: 1505, 3: 2759, 13: 90})),
                         "SAVE 1505 ticks (1.50 s), OPEN 2759 ticks (2.75 s), START 90 ticks (0.09 s)")


class MapTest(unittest.TestCase):
    def test_args_from_map(self):
        args = filesmoke.args_from_map(MAP.splitlines())
        self.assertEqual(args[:6], ["--ui-ring", "0xBDDA", "--ui-size", "32", "--ui-buf", "0xBDDD"])
        self.assertIn("app_screen=0xBBC7", args)
        self.assertIn("files_ram=0x3EDB55", args)
        self.assertIn("open_ram=0x40D647", args)
        self.assertIn("files_tm=0x3EDDD5", args)

    def test_args_from_map_refuses_another_ring_layout(self):
        args = filesmoke.args_from_map(MAP.replace("$BDDD", "$BDE0").splitlines())   # the ring after kbd_ticks (5a)
        self.assertEqual(args[4:6], ["--ui-buf", "0xBDE0"])
        with self.assertRaises(filesmoke.FileSmokeError):
            filesmoke.args_from_map(MAP.replace("$BDDD", "$BDDC").splitlines())
        with self.assertRaises(filesmoke.FileSmokeError):
            filesmoke.args_from_map(MAP.replace("$BDDB", "$BDDC").splitlines())
        with self.assertRaises(filesmoke.FileSmokeError):
            filesmoke.args_from_map([ln for ln in MAP.splitlines() if "_open_ram" not in ln])

    def test_refuses_to_run_without_the_ring_buffer(self):
        """No --ui-buf: it does not guess where the entries are (head + 3 is wrong since plan 5a) nor touch the Next."""
        err = io.StringIO()
        with self.assertRaises(SystemExit) as e, contextlib.redirect_stderr(err):
            filesmoke.main(["--ui-ring", "0xBDDA"], dbg=object())
        self.assertEqual(e.exception.code, 2)
        self.assertIn("--ui-buf", err.getvalue())

    def test_where(self):
        """A resident address: page 4 or 5 (bank 2 at 0x8000-0xBFFF); a bank symbol: its page in the upper bits,
        seen at 0xC000 (slot 6) and 0xE000 (slot 7, the next page)."""
        self.assertEqual(filesmoke.where(0xBDDA), (5, 0x1DDA))
        self.assertEqual(filesmoke.where(0x8010), (4, 0x0010))
        self.assertEqual(filesmoke.where(0x3EDB55), (62, 0x1B55))
        self.assertEqual(filesmoke.where(0x40E001), (65, 0x0001))
        with self.assertRaises(filesmoke.FileSmokeError):
            filesmoke.where(0x6000)


if __name__ == "__main__":
    unittest.main()
