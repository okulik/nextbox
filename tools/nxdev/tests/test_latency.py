import math
import os
import random
import struct
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "spikes"))
import latency  # noqa: E402


def synth(rate, clicks, delay_s, tone_hz=330.0, noise=0.002, seed=1, length_s=None):
    """Mono float samples: a beeper click (a step through an AC-coupled output: a fast exponential) at each
    time in clicks, a plucked tone (instant attack, exponential decay) delay_s later, plus white noise."""
    length_s = length_s or clicks[-1] + 1.0
    n = int(length_s * rate)
    x = [0.0] * n
    for t in clicks:
        c = int(round(t * rate))
        for i in range(c, min(n, c + int(0.05 * rate))):
            x[i] += 0.3 * math.exp(-(i - c) / (0.005 * rate))
        if delay_s is not None:
            s = int(round((t + delay_s) * rate))
            for i in range(s, min(n, s + int(0.3 * rate))):
                k = i - s
                x[i] += 0.4 * math.exp(-k / (0.15 * rate)) * math.sin(2 * math.pi * tone_hz * k / rate)
    rnd = random.Random(seed)
    return [v + rnd.gauss(0.0, noise) for v in x]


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
        for (c, _), t in zip(pairs, clicks):
            self.assertAlmostEqual(c, t, delta=0.0005)
        delays = [1000.0 * (o - c) for c, o in pairs]
        st = latency.stats(delays)
        self.assertAlmostEqual(st["median"], 9.0, delta=0.2)
        self.assertLessEqual(st["p95"], st["max"])

    def test_stereo_24bit_and_varied_delays(self):
        clicks = [0.4, 1.4, 2.4]
        delays = [0.006, 0.012, 0.020]
        x = [0.0] * int(3.4 * 44100)
        for t, d in zip(clicks, delays):
            for i, v in enumerate(synth(44100, [t], d, noise=0.0, length_s=3.4)):
                x[i] += v
        rnd = random.Random(2)
        x = [v + rnd.gauss(0.0, 0.002) for v in x]
        path = self.wav("rec24.wav", 44100, x, channels=2, width=3)
        got = [1000.0 * (o - c) for c, o in latency.measure(path)]
        self.assertEqual(len(got), 3)
        for g, d in zip(got, delays):
            self.assertAlmostEqual(g, 1000.0 * d, delta=0.2)

    def test_low_note_is_one_note(self):
        # C3 dips under the threshold at each zero crossing as it decays: still one note per click
        path = self.wav("low.wav", 48000, synth(48000, [0.5, 1.5, 2.5], 0.009, tone_hz=131.0))
        pairs, lost, lone = latency.measure(path, unpaired=True)
        self.assertEqual((len(pairs), lost, lone), (3, 0, 0))
        for c, o in pairs:
            self.assertAlmostEqual(1000.0 * (o - c), 9.0, delta=0.3)

    def test_float32_wav(self):
        # what a Mac recorder (or afconvert -d LEF32) writes: IEEE float, which the wave module refuses or reads as integers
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
        self.assertEqual(latency.measure(path, unpaired=True)[1], 2)

    def test_stats_nearest_rank(self):
        st = latency.stats([float(v) for v in range(1, 21)])
        self.assertEqual(st["median"], 10.5)
        self.assertEqual(st["p95"], 19.0)
        self.assertEqual(st["max"], 20.0)
        self.assertEqual(st["n"], 20)


if __name__ == "__main__":
    unittest.main()
