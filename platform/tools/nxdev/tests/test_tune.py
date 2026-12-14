# SPDX-License-Identifier: MIT
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import tune  # noqa: E402  (tools/tune.py)
from fakenext import FakeNext  # noqa: E402
from pidbg import PiDbg, page_phys  # noqa: E402
from tests.test_smoke import PAGE, StatsStub  # noqa: E402

HEAD, TAIL, RING = 0x10, 0x11, 0x100


def vlq(v):
    out = [v & 0x7F]
    v >>= 7
    while v:
        out.append(v & 0x7F | 0x80)
        v >>= 7
    return bytes(reversed(out))


def mtrk(events):
    """events: (delta ticks, raw bytes) -> an MTrk chunk with its end-of-track."""
    body = b"".join(vlq(d) + raw for d, raw in events) + b"\x00\xff\x2f\x00"
    return b"MTrk" + len(body).to_bytes(4, "big") + body


def smf(*tracks, fmt=1, division=96):
    return b"MThd" + (6).to_bytes(4, "big") + bytes((0, fmt, 0, len(tracks), division >> 8, division & 0xFF)) + \
        b"".join(mtrk(t) for t in tracks)


def tempo(us):
    return b"\xff\x51\x03" + us.to_bytes(3, "big")


def on(ch, note, vel=100):
    return bytes((0x90 | ch, note, vel))


def off(ch, note):
    return bytes((0x80 | ch, note, 0))


class ParseTest(unittest.TestCase):
    def test_running_status_and_velocity_zero_off(self):
        data = smf([(0, tempo(600000)), (0, on(0, 60)), (96, bytes((60, 0)))], fmt=0)   # running status, vel 0
        notes = tune.timeline(*tune.parse(data))
        self.assertEqual(notes, [(0.0, 0, 60, 100), (0.6, 0, 60, 0)])

    def test_tempo_change_in_the_first_track_times_the_others(self):
        conductor = [(0, tempo(500000)), (96, tempo(250000))]
        melody = [(0, on(1, 60)), (96, off(1, 60)), (0, on(1, 62)), (96, off(1, 62))]
        notes = tune.timeline(*tune.parse(smf(conductor, melody)))
        self.assertEqual([round(n[0], 6) for n in notes], [0.0, 0.5, 0.5, 0.75])

    def test_meta_and_sysex_are_skipped(self):
        data = smf([(0, b"\xff\x03\x04name"), (0, b"\xf0\x03\x7e\x7f\xf7"), (0, on(2, 64)), (10, off(2, 64))])
        self.assertEqual(len(tune.timeline(*tune.parse(data))), 2)

    def test_refusals(self):
        with self.assertRaises(tune.MidiError):
            tune.parse(b"RIFF....")
        with self.assertRaises(tune.MidiError):
            tune.parse(smf([], division=0xE728))          # SMPTE
        with self.assertRaises(tune.MidiError):
            tune.parse(smf([], fmt=2))
        with self.assertRaises(tune.MidiError):
            tune.parse(smf([(0, b"\x3c\x40")]))          # data byte with no running status


class MapTest(unittest.TestCase):
    def test_auto_map_drums_and_busiest_three(self):
        c = {9: 50, 0: 10, 1: 30, 2: 20, 3: 5}
        self.assertEqual(tune.auto_map(c), {9: 3, 1: 0, 2: 1, 0: 2})

    def test_auto_map_without_drums_keeps_the_drum_track_free(self):
        self.assertEqual(tune.auto_map({0: 1, 1: 2, 2: 3, 3: 4}), {3: 0, 2: 1, 1: 2})

    def test_parse_map(self):
        self.assertEqual(tune.parse_map("1:0,2:1,10:3"), {0: 0, 1: 1, 9: 3})
        for bad in ("0:1", "17:0", "1:4", "x:1", "1"):
            with self.assertRaises(tune.MidiError):
                tune.parse_map(bad)


class ScheduleTest(unittest.TestCase):
    def test_tracks_and_transpose_spare_the_drums(self):
        notes = [(0.0, 0, 60, 90), (0.0, 9, 36, 120), (1.0, 0, 60, 0), (1.0, 9, 36, 0)]
        ev = tune.schedule(notes, {0: 1, 9: 3}, transpose=12)
        self.assertEqual(ev, [(0.0, 0x91, 72, 90), (0.0, 0x93, 36, 120), (1.0, 0x81, 72, 0), (1.0, 0x83, 36, 0)])

    def test_a_held_note_is_retriggered_not_doubled(self):
        notes = [(0.0, 0, 60, 90), (0.5, 1, 60, 80), (1.0, 0, 60, 0), (1.5, 1, 60, 0)]
        ev = tune.schedule(notes, {0: 0, 1: 0})            # two channels on one track
        self.assertEqual(ev, [(0.0, 0x90, 60, 90), (0.5, 0x80, 60, 0), (0.5, 0x90, 60, 80), (1.0, 0x80, 60, 0)])

    def test_start_length_speed_cut_and_let_go(self):
        notes = [(0.0, 0, 50, 90), (2.0, 0, 60, 90), (3.0, 0, 62, 90), (9.0, 0, 60, 0), (9.0, 0, 62, 0)]
        ev = tune.schedule(notes, {0: 0}, start=2.0, length=2.0, speed=2.0)
        self.assertEqual(ev, [(0.0, 0x90, 60, 90), (0.5, 0x90, 62, 90), (1.0, 0x80, 60, 0), (1.0, 0x80, 62, 0)])

    def test_unmapped_channels_and_out_of_range_notes_are_left_out(self):
        notes = [(0.0, 5, 60, 90), (0.0, 0, 120, 90), (1.0, 0, 120, 0)]
        self.assertEqual(tune.schedule(notes, {0: 0}, transpose=12), [])


class PlayTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.dbg = PiDbg(self.fake)
        self.fake.nr[0x7F] = PAGE
        self.phys = page_phys(PAGE)
        self.fake.sram[self.phys:self.phys + 8] = b"NBNX\x01\x01\x00\x00"
        self.stub = StatsStub()
        self.out = io.StringIO()
        fd, self.path = tempfile.mkstemp(suffix=".mid")
        with os.fdopen(fd, "wb") as f:
            f.write(smf([(0, tempo(500000))],
                        [(0, on(0, 60)), (0, on(9, 36)), (48, off(9, 36)), (48, off(0, 60)), (0, on(0, 64)),
                         (96, off(0, 64))]))
        self.now = [0.0]
        self.times = []

        def hook(addr, data):
            if addr == self.phys + HEAD:
                self.times.append(self.now[0])
                self.fake.sram[self.phys + TAIL] = data[0]
                self.stub.values["events"] += 1
        self.fake.on_sram_write = hook

    def tearDown(self):
        self.stub.close()
        os.unlink(self.path)

    def sleep(self, s):
        self.now[0] += s

    def ring(self, n):
        return [bytes(self.fake.sram[self.phys + RING + 4 * i:self.phys + RING + 4 * i + 3]) for i in range(n)]

    def run_tune(self, *args, sleep=None):
        return tune.main([self.path, "--sock", self.stub.path, *args], dbg=self.dbg, out=self.out,
                         sleep=sleep or self.sleep, clock=lambda: self.now[0])

    def test_plays_on_time_into_the_ring(self):
        self.assertEqual(self.run_tune(), 0, self.out.getvalue())
        self.assertEqual(self.ring(6), [b"\x90\x3c\x64", b"\x93\x24\x64", b"\x83\x24\x00", b"\x80\x3c\x00",
                                        b"\x90\x40\x64", b"\x80\x40\x00"])
        self.assertEqual([round(t, 6) for t in self.times], [0.0, 0.0, 0.25, 0.5, 0.5, 1.0])
        self.assertIn("events 0 -> 6", self.out.getvalue())

    def test_list_plays_nothing(self):
        self.assertEqual(self.run_tune("--list"), 0)
        self.assertEqual(self.times, [])
        self.assertIn("channel 10:     1 notes -> track 3", self.out.getvalue())

    def test_ctrl_c_lets_held_notes_go(self):
        def sleep(s):
            if self.now[0] >= 0.25:
                raise KeyboardInterrupt
            self.sleep(s)
        self.assertEqual(self.run_tune(sleep=sleep), 130)
        # played: C on, kick on, kick off; stopped before C off -> C let go
        self.assertEqual(self.ring(4), [b"\x90\x3c\x64", b"\x93\x24\x64", b"\x83\x24\x00", b"\x80\x3c\x00"])
        self.assertEqual(self.fake.sram[self.phys + HEAD], 4)

    def test_not_attached_plays_nothing(self):
        self.stub.values["attached"] = 0
        self.assertEqual(self.run_tune(), 1)
        self.assertEqual(self.times, [])


if __name__ == "__main__":
    unittest.main()
