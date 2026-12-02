# SPDX-License-Identifier: MIT
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import benchaddr  # noqa: E402

# Lines from build/next/hello.c.lis and hello.map (z88dk), and spike's frames++ (counter at IX-5).
HELLO_LIS = """\
   859                          _main:
   860  0033  dde5              \tpush\tix
   909                          ;hello/hello.c:21: frames++;
   910  008a  dd34fc            \tinc\t(ix-4)
"""
HELLO_MAP = "_main                           = $969F ; addr, public, , hello_c, code_compiler, hello/hello.c:859\n"
SPIKE_LIS = """\
  2563  068b  dde5              \tpush\tix
  2610                          ;spike/spike.c:277: frames++;
  2611  06d8  dd34fb            \tinc\t(ix-5)
"""
SPIKE_LIS = "  2562                          _main:\n" + SPIKE_LIS
SPIKE_MAP = "_main                           = $9D9C ; addr, public, , spike_c, code_compiler, spike/spike.c:2562\n"


class BenchAddrTest(unittest.TestCase):
    def test_hello_matches_the_old_default(self):
        self.assertEqual(benchaddr.find(HELLO_LIS, HELLO_MAP), (0x96F6, -4))

    def test_spike_counter_at_ix_minus_5(self):
        self.assertEqual(benchaddr.find(SPIKE_LIS, SPIKE_MAP), (0x9DE9, -5))

    def test_no_frames_counter(self):
        with self.assertRaises(ValueError):
            benchaddr.find("   859   _main:\n   860  0033  dde5   push ix\n", HELLO_MAP)


if __name__ == "__main__":
    unittest.main()
