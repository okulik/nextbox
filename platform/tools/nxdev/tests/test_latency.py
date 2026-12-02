# SPDX-License-Identifier: MIT
import math
import os
import random
import statistics
import struct
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "spikes"))
import latency  # noqa: E402


def synth(rate, clicks, delay_s, tone_hz=330.0, noise=0.002, seed=1, length_s=None):
    """Mono float samples: a beeper click (a step through an AC-coupled output: a fast exponential, its polarity
    alternating as the toggle makes it) at each time in clicks, a plucked tone (instant attack, exponential decay)
    delay_s later, plus white noise."""
    length_s = length_s or clicks[-1] + 1.0
    n = int(length_s * rate)
    x = [0.0] * n
    for k, t in enumerate(clicks):
        c = int(round(t * rate))
        sgn = 1.0 if k % 2 == 0 else -1.0
        for i in range(c, min(n, c + int(0.05 * rate))):
            x[i] += sgn * 0.3 * math.exp(-(i - c) / (0.005 * rate))
        if delay_s is not None:
            s = int(round((t + delay_s) * rate))
            for i in range(s, min(n, s + int(0.3 * rate))):
                k = i - s
                x[i] += 0.4 * math.exp(-k / (0.15 * rate)) * math.sin(2 * math.pi * tone_hz * k / rate)
    rnd = random.Random(seed)
    return [v + rnd.gauss(0.0, noise) for v in x]


def realistic(rate, n, delays, hold_s=0.35, gap_s=0.7, press_clack=(), release_clack=True, echo=True, seed=3,
              noise=0.0015, room=0.0):
    """Mono float samples shaped like the owner's earcup-on-microphone recordings (Task 13 phase 2):
    LF room rumble and noise; per note a beeper click whose polarity ALTERNATES (the app toggles port 0xFE bit 4)
    with an echo of the click 15.5 ms later; the note (262 Hz, three harmonics, 3 ms attack, random phase) delays[k]
    after the click, held hold_s; a key-release clack while the note sounds; and, for the notes in press_clack, a
    key-press clack 3 ms before the beeper click (louder than the click). Returns (samples, click times)."""
    rnd = random.Random(seed)
    length = 0.3 + n * gap_s + 0.3
    x = [0.0] * int(length * rate)
    def add(t0, fn, dur):
        s0 = int(round(t0 * rate))
        for i in range(max(0, s0), min(len(x), s0 + int(dur * rate))):
            x[i] += fn((i - s0) / rate)
    def burst(amp, dur=0.003):
        b = [rnd.gauss(0.0, amp) for _ in range(int(dur * rate))]
        return lambda t: b[int(t * rate)] * math.exp(-t / 0.001) if int(t * rate) < len(b) else 0.0
    clicks = []
    for k in range(n):
        c = 0.3 + k * gap_s + rnd.uniform(0.0, 0.05)
        clicks.append(c)
        sgn = 1.0 if k % 2 == 0 else -1.0
        add(c, lambda t, s=sgn: s * 0.05 * math.exp(-t / 0.0015), 0.02)
        if echo:
            add(c + 0.0155, lambda t, s=sgn: s * 0.03 * math.exp(-t / 0.0015), 0.02)
        if k in press_clack:
            add(c - 0.003, burst(0.08), 0.003)
        ph = rnd.uniform(0, 2 * math.pi)
        def note(t, ph=ph):
            env = min(1.0, t / 0.003) * (1.0 if t < hold_s else math.exp(-(t - hold_s) / 0.02))
            w = 2 * math.pi * 262.0 * t + ph
            return 0.03 * env * (math.sin(w) + 0.5 * math.sin(2 * w) + 0.3 * math.sin(3 * w))
        add(c + delays[k], note, hold_s + 0.15)
        if release_clack:
            add(c + delays[k] + hold_s - 0.05, burst(0.08), 0.003)
    out, lp, a = [], 0.0, math.exp(-2 * math.pi * 600.0 / rate)
    for i, v in enumerate(x):              # room noise: mostly under 600 Hz, like the owner recordings
        lp = a * lp + (1 - a) * rnd.gauss(0.0, room)
        out.append(v + 0.01 * math.sin(2 * math.pi * 40 * i / rate) + rnd.gauss(0.0, noise) + lp)
    return out, clicks


def write_wav(path, rate, samples, channels=1, width=2):
    full = (1 << (8 * width - 1)) - 1
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(width)
        w.setframerate(rate)
        out = bytearray()
        for v in samples:
            q = max(-full, min(full, int(round(v * full))))
            b = struct.pack("<i", q)[:width]
            out += b * channels
        w.writeframes(bytes(out))


class LatencyTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.dir.cleanup()

    def wav(self, name, *args, **kw):
        path = os.path.join(self.dir.name, name)
        write_wav(path, *args, **kw)
        return path

    def test_five_clicks_9ms(self):
        clicks = [0.5, 1.5, 2.5, 3.5, 4.5]
        path = self.wav("rec.wav", 48000, synth(48000, clicks, 0.009))
        pairs = latency.measure(path)
        self.assertEqual(len(pairs), 5)
        for (c, _), t in zip(pairs, clicks, strict=True):
            self.assertAlmostEqual(c, t, delta=0.0005)
        delays = [1000.0 * (o - c) for c, o in pairs]
        st = latency.stats(delays)
        self.assertAlmostEqual(st["median"], 9.0, delta=0.2)
        self.assertLessEqual(st["p95"], st["max"])

    def test_stereo_24bit(self):
        # varied delays are the realistic tests' job (synth() gives every note the same phase, which a click
        # template cannot tell from the click); here: reading 24-bit stereo
        clicks = [0.4, 1.4, 2.4, 3.4, 4.4]
        path = self.wav("rec24.wav", 48000, synth(48000, clicks, 0.012), channels=2, width=3)
        got = [1000.0 * (o - c) for c, o in latency.measure(path)]
        self.assertEqual(len(got), 5)
        self.assertAlmostEqual(statistics.median(got), 12.0, delta=0.2)

    def test_low_note_is_one_note(self):
        # C3 dips under the threshold at each zero crossing as it decays: still one note per click
        path = self.wav("low.wav", 48000, synth(48000, [0.5, 1.5, 2.5], 0.009, tone_hz=131.0))
        res = latency.analyse(path)
        self.assertEqual((len(res["pairs"]), res["clicks_without_note"], res["notes_without_click"]), (3, 0, 0))
        for c, o in res["pairs"]:
            self.assertAlmostEqual(1000.0 * (o - c), 9.0, delta=0.3)

    def test_float32_wav(self):
        # what a Mac recorder (or afconvert -d LEF32) writes: IEEE float, which the wave module refuses or reads as
        # integers
        x = synth(48000, [0.5, 1.5], 0.009)
        body = struct.pack("<%df" % len(x), *x)
        fmt = struct.pack("<HHIIHH", 3, 1, 48000, 48000 * 4, 4, 32)
        path = os.path.join(self.dir.name, "float.wav")
        with open(path, "wb") as f:
            f.write(b"RIFF" + struct.pack("<I", 4 + 8 + len(fmt) + 8 + len(body)) + b"WAVE")
            f.write(b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(body)) + body)
        got = [1000.0 * (o - c) for c, o in latency.measure(path)]
        self.assertEqual(len(got), 2)
        for g in got:
            self.assertAlmostEqual(g, 9.0, delta=0.2)

    def test_click_without_note_is_not_paired(self):
        path = self.wav("lost.wav", 48000, synth(48000, [0.5, 1.5], None))
        self.assertEqual(latency.measure(path), [])

    # The realistic cases (see realistic()): with a 3 ms attack, other notes in the click template and noise, a
    # delay comes out within 3 ms of the truth (measured spread of the method, see the report); the click itself
    # must be found to the sample.
    def check_delays(self, pairs, clicks, delays):
        self.assertEqual(len(pairs), len(delays))
        errs = []
        for (c, o), t, d in zip(pairs, clicks, delays, strict=True):
            self.assertAlmostEqual(c, t, delta=0.0005)          # the beeper click itself
            errs.append(1000.0 * (o - c - d))
        for e in errs:
            self.assertTrue(-3.5 <= e <= 3.5, errs)
        self.assertTrue(-1.0 <= statistics.median(errs) <= 1.5, errs)

    def delays(self, n, lo, hi, seed):
        rnd = random.Random(seed)
        return [rnd.uniform(lo, hi) for _ in range(n)]

    def test_release_clack_during_note_is_rejected(self):
        d = self.delays(8, 0.012, 0.017, 1)
        x, clicks = realistic(22050, 8, d)
        res = latency.analyse(self.wav("release.wav", 22050, x))
        self.check_delays(res["pairs"], clicks, d)
        self.assertGreaterEqual(sum(1 for _, why in res["rejected"] if "during a note" in why), 8)

    def test_key_clack_before_the_click(self):
        d = self.delays(8, 0.012, 0.017, 2)
        x, clicks = realistic(22050, 8, d, press_clack=(1, 4, 6), release_clack=False)
        res = latency.analyse(self.wav("clack.wav", 22050, x))
        self.check_delays(res["pairs"], clicks, d)              # timed from the click, not the clack 3 ms earlier
        self.assertGreaterEqual(sum(1 for _, why in res["rejected"] if "not the click" in why), 3)
        self.assertTrue(res["alternating"])
        self.assertTrue(res["subtracted"])

    def test_click_echo_is_not_the_note(self):
        # the click comes back 15.5 ms later (as in the owner recordings); notes after it must still be timed
        d = self.delays(8, 0.018, 0.022, 3)
        x, clicks = realistic(22050, 8, d, release_clack=False)
        res = latency.analyse(self.wav("echo.wav", 22050, x))
        self.check_delays(res["pairs"], clicks, d)

    def test_click_at_the_end_of_the_file(self):
        # a transient 1 ms before the end: no click template can be cut from it (review, Task 13 round 1)
        rnd = random.Random(5)
        x = [rnd.gauss(0.0, 0.0015) for _ in range(22050)]
        for i in range(22050 - 22, 22050):
            x[i] += 0.3
        res = latency.analyse(self.wav("edge.wav", 22050, x))
        self.assertEqual(res["pairs"], [])

    def test_low_snr(self):
        # the owner recordings: the note only ~10 dB above room noise (mostly under 600 Hz) in its band. Here the
        # method pairs about half the notes, and reads a delay -3..+8 ms from the truth (median about +1 ms):
        # an honest tolerance, measured with this generator (see the Task 13 report).
        d = self.delays(12, 0.012, 0.021, 7)
        x, clicks = realistic(22050, 12, d, room=0.03, seed=1)
        res = latency.analyse(self.wav("lowsnr.wav", 22050, x))
        self.assertGreaterEqual(len(res["pairs"]), 3)
        errs = []
        for c, o in res["pairs"]:
            k = min(range(12), key=lambda i: abs(clicks[i] - c))
            self.assertLess(abs(clicks[k] - c), 0.0005)        # still the beeper click
            errs.append(1000.0 * (o - c - d[k]))
        for e in errs:
            self.assertTrue(-3.0 <= e <= 8.0, errs)

    def test_stats_nearest_rank(self):
        st = latency.stats([float(v) for v in range(1, 21)])
        self.assertEqual(st["median"], 10.5)
        self.assertEqual(st["p95"], 19.0)
        self.assertEqual(st["max"], 20.0)
        self.assertEqual(st["n"], 20)


if __name__ == "__main__":
    unittest.main()
