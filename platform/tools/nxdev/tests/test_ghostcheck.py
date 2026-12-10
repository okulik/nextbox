# SPDX-License-Identifier: MIT
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import ghostcheck  # noqa: E402  (tools/ghostcheck.py)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402


def rows(*keys):
    """The ten debounced row bytes with the named keys down."""
    r = [0] * ghostcheck.ROWS
    for k in keys:
        row, mask = ghostcheck.KEYS[k]
        r[row] |= mask
    return bytes(r)


class Clock:
    def __init__(self):
        self.t = 0.0

    def now(self):
        return self.t

    def sleep(self, s):
        self.t += s


class Scripted:
    """A reader: states[i] (keys down) for the i-th read, the last one for ever. Time moves 20 ms per read."""
    def __init__(self, clock, states):
        self.clock, self.states, self.n = clock, states, 0

    def __call__(self):
        s = self.states[min(self.n, len(self.states) - 1)]
        self.n += 1
        return rows(*s)


class GhostcheckTest(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        self.out = io.StringIO()

    def run_combos(self, combos, states):
        read = Scripted(self.clock, states)
        rc = ghostcheck.ghostcheck(read, combos, self.out, self.clock.now, self.clock.sleep)
        return rc, read

    def test_decode_rows(self):
        self.assertEqual(ghostcheck.decode_rows(bytes(10)), set())
        self.assertEqual(ghostcheck.decode_rows(rows("CS", "V", "A", "G", "T", "1", "0", "6", "P", "Y")),
                         {"CS", "V", "A", "G", "T", "1", "0", "6", "P", "Y"})
        self.assertEqual(ghostcheck.decode_rows(rows("ENT", "H", "SPC", "SS", "B", "9")),
                         {"ENT", "H", "SPC", "SS", "B", "9"})
        raw = bytearray(10)
        raw[4] = 0x02                     # row 4 (0x EF) bit 1 = 9
        raw[8] = 0x01                     # an extended key
        self.assertEqual(ghostcheck.decode_rows(bytes(raw)), {"9", "X8.0"})

    def test_hold_keys_are_true_video_and_inv_video(self):
        self.assertEqual(ghostcheck.HOLD0, (9, 0x08))
        self.assertEqual(ghostcheck.HOLD1, (9, 0x10))
        self.assertEqual(ghostcheck.KEYS["TV"], ghostcheck.HOLD0)
        self.assertEqual(ghostcheck.KEYS["IV"], ghostcheck.HOLD1)
        self.assertEqual(ghostcheck.KEYS["X9.3"], ghostcheck.HOLD0)

    def test_aliases_name_the_keys(self):
        raw = bytearray(10)
        raw[9] = 0x18
        self.assertEqual(ghostcheck.decode_rows(bytes(raw)), {"TV", "IV"})
        self.assertEqual(ghostcheck.parse_combo("tv+iv+1"), ["TV", "IV", "1"])

    def test_combo_clean(self):
        rc, _ = self.run_combos(["9+1+2"], [[]] * 20 + [["9"], ["9", "1", "2"]] + [["9", "1", "2"]] * 30 + [[]])
        self.assertEqual(rc, 0, self.out.getvalue())
        text = self.out.getvalue()
        self.assertIn("Hold: 9 1 2", text)
        self.assertIn("OK, let go", text)
        self.assertRegex(text, r"9\+1\+2\s+-")

    def test_combo_extra_reported(self):
        states = [[]] * 20 + [["9", "1", "2", "0"]] * 30 + [[]]
        rc, _ = self.run_combos(["9+1+2"], states)
        self.assertEqual(rc, 1)
        self.assertRegex(self.out.getvalue(), r"9\+1\+2\s+0\n")

    def test_waits_for_steady(self):
        # the keys flicker for a while: the combination is accepted only after 300 ms of the same set
        states = ([[]] * 20 + [["9", "1"], ["9", "1", "2"]] * 3 + [["9", "1", "2"]] * 5
                  + [["9", "1", "2", "0"]] * 40 + [[]])
        read = Scripted(self.clock, states)
        down = ghostcheck.wait_for(read, lambda d: {"9", "1", "2"} <= d, 0.3, self.clock.now, self.clock.sleep, "x")
        self.assertEqual(down, {"9", "1", "2", "0"})   # the short run of 5 reads (100 ms) did not count
        self.assertGreaterEqual(read.n, 20 + 6 + 5 + 15)

    def test_waits_for_release(self):
        states = [[]] * 20 + [["9", "1"]] * 30 + [["9"]] * 40 + [[]]
        read = Scripted(self.clock, states)
        rc = ghostcheck.ghostcheck(read, ["9+1"], self.out, self.clock.now, self.clock.sleep)
        self.assertEqual(rc, 0)
        self.assertGreater(read.n, 20 + 30 + 40 + 15)   # not done while 9 is still down; then 300 ms of nothing

    def test_times_out(self):
        read = Scripted(self.clock, [[]])
        with self.assertRaises(ghostcheck.GhostError):
            ghostcheck.wait_for(read, lambda d: "9" in d, 0.3, self.clock.now, self.clock.sleep, "waiting")

    def test_unknown_key(self):
        with self.assertRaises(ghostcheck.GhostError):
            ghostcheck.parse_combo("9+Q+!")

    def test_default_combos_parse(self):
        for c in ghostcheck.COMBOS:
            ghostcheck.parse_combo(c)

    def test_main_dump_reads_kbd_st(self):
        fake = FakeNext()
        phys = page_phys(4)
        pairs = bytearray(20)
        pairs[2 * 4 + 1] = 0x02               # row 4 debounced: 9
        pairs[2 * 4] = 0x01                   # row 4 raw: not used
        fake.sram[phys + 0x100:phys + 0x114] = pairs
        with tempfile.NamedTemporaryFile("w", suffix=".map") as f:
            f.write("_foo                 = $8000 ; const, public\n_kbd_st              = $8100 ; code_user\n")
            f.flush()
            rc = ghostcheck.main(["--map", f.name, "--dump"], dbg=PiDbg(fake), out=self.out)
        self.assertEqual(rc, 0, self.out.getvalue())
        self.assertEqual(self.out.getvalue().strip(), "down: 9")

    def test_map_without_kbd_st(self):
        with self.assertRaises(ghostcheck.GhostError):
            ghostcheck.kbd_st_from_map(["_x = $8000 ; a"])


if __name__ == "__main__":
    unittest.main()
