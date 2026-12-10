# SPDX-License-Identifier: MIT
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import kbdcheck  # noqa: E402  (tools/kbdcheck.py)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402

PAGE = 221
RESULT = 0x1F00


class KbdcheckTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.fake.nr[0x7F] = PAGE
        self.phys = page_phys(PAGE)
        self.fake.sram[self.phys:self.phys + 4] = b"SLNX"
        self.out = io.StringIO()
        self.sleeps = []

    def result(self, data):
        self.fake.sram[self.phys + RESULT:self.phys + RESULT + len(data)] = data

    def run_check(self):
        return kbdcheck.main([], dbg=PiDbg(self.fake), out=self.out, sleep=self.sleeps.append)

    def test_all_pass(self):
        self.result(b"KBDT\x13\x00\xff")
        self.assertEqual(self.run_check(), 0, self.out.getvalue())
        self.assertEqual(self.out.getvalue().strip(), "kbdtest OK 19/19")

    def test_one_fail_names_the_case(self):
        self.result(b"KBDT\x12\x01\x04")
        self.assertEqual(self.run_check(), 1)
        self.assertIn("kbdtest FAILED", self.out.getvalue())
        self.assertIn("off_after_map", self.out.getvalue())
        self.assertIn("18/19", self.out.getvalue())

    def test_case_count_mismatch_fails(self):
        self.result(b"KBDT\x0b\x00\xff")
        self.assertEqual(self.run_check(), 1)
        self.assertIn("11 cases", self.out.getvalue())

    def test_no_result_waits_then_fails(self):
        self.assertEqual(self.run_check(), 1)
        self.assertIn("no kbdtest result", self.out.getvalue())
        self.assertEqual(len(self.sleeps), kbdcheck.TRIES - 1)

    def test_result_that_appears_late_is_read(self):
        def late(_s):
            self.sleeps.append(_s)
            if len(self.sleeps) == 3:
                self.result(b"KBDT\x13\x00\xff")
        self.assertEqual(kbdcheck.main([], dbg=PiDbg(self.fake), out=self.out, sleep=late), 0, self.out.getvalue())
        self.assertIn("kbdtest OK 19/19", self.out.getvalue())

    def test_no_mailbox_fails(self):
        self.fake.sram[self.phys:self.phys + 4] = b"\0\0\0\0"
        self.result(b"KBDT\x13\x00\xff")
        self.assertEqual(self.run_check(), 1)
        self.assertIn("no SLNX mailbox", self.out.getvalue())

    def test_bram_page_refused(self):
        self.fake.nr[0x7F] = 10
        self.assertEqual(self.run_check(), 1)
        self.assertIn("page 10", self.out.getvalue())


if __name__ == "__main__":
    unittest.main()
