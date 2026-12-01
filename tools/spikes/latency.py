#!/usr/bin/env python3
"""Spike 1c: key-to-sound latency from a recording of the Next's audio output.

The spike app (next/spike) toggles the beeper (port 0xFE bit 4) on every note-on it pushes, so a recording holds,
for each note, a beeper click (the moment the key scan saw the key) and, some ms later, sloopd's note. Both reach
the recorder by the same path (line-in, or a microphone near the speaker), so their distance is the latency from
the event push to the sound.

    python3 tools/spikes/latency.py rec.wav

Method (stdlib only): mix to mono, high-pass at 200 Hz (removes the slow decay of the beeper step through the
AC-coupled output, keeps the note), take the peak of |signal| in 0.25 ms blocks, and set the floor at the 20th
percentile of the blocks. A rise more than --db (20) dB above the floor that is back under the threshold within
--click-ms (5) is a click; the next rise within --window-ms (50) is its note, which lasts until 30 ms of quiet.
Onsets are the first sample over the threshold.

Play single notes, short, about 1 s apart: a click on top of a note still sounding is not seen.
Record lossless (WAV, AIFF or Apple Lossless, converted with afconvert -f WAVE -d LEI16 in.m4a rec.wav): AAC smears
the note onset forward by milliseconds (a test round trip through AAC moved the median from 11.4 to 3.2 ms).
"""
import argparse
import math
import statistics
import struct
import sys

BLOCK_S = 0.00025
QUIET_BLOCKS = 4          # 1 ms under the threshold ends a click
NOTE_QUIET_MS = 30.0      # a note ends after 30 ms under the threshold
HP_HZ = 200.0
SCAN_MS = 1.0             # the app scans every ~1 ms ...
DEBOUNCE_MS = 2.0         # ... and needs two equal scans
GATE_MS = 15.0


def read_mono(path):
    """(rate, [float]) from a WAV of 8, 16, 24 or 32-bit PCM or 32-bit float, any number of channels (averaged).
    A small RIFF reader: the wave module refuses float samples or reads them as integers."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a WAV file")
    fmt = pcm = None
    pos = 12
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt = body
        elif cid == b"data":
            pcm = body
        pos += 8 + size + (size & 1)
    if fmt is None or pcm is None:
        raise ValueError("no fmt or data chunk")
    tag, ch, rate = struct.unpack("<HHI", fmt[:8])
    bits = struct.unpack("<H", fmt[14:16])[0]
    if tag == 0xFFFE and len(fmt) >= 26:          # WAVE_FORMAT_EXTENSIBLE: the real tag opens the subformat GUID
        tag = struct.unpack("<H", fmt[24:26])[0]
    width = bits // 8
    if (tag, bits) == (3, 32):
        vals = [v[0] for v in struct.iter_unpack("<f", pcm[:len(pcm) // 4 * 4])]
    elif tag == 1 and width in (1, 2, 3, 4):
        full = float(1 << (bits - 1))
        if width == 1:
            vals = [(b - 128) / full for b in pcm]
        elif width == 2:
            vals = [v[0] / full for v in struct.iter_unpack("<h", pcm[:len(pcm) // 2 * 2])]
        elif width == 4:
            vals = [v[0] / full for v in struct.iter_unpack("<i", pcm[:len(pcm) // 4 * 4])]
        else:
            vals = [int.from_bytes(pcm[i:i + 3], "little", signed=True) / full for i in range(0, len(pcm) - 2, 3)]
    else:
        raise ValueError("format %d with %d bits: use PCM or 32-bit float" % (tag, bits))
    n = len(vals) // ch
    if ch == 1:
        return rate, vals[:n]
    return rate, [sum(vals[i * ch:(i + 1) * ch]) / ch for i in range(n)]


def highpass(x, rate, hz=HP_HZ):
    rc = 1.0 / (2 * math.pi * hz)
    a = rc / (rc + 1.0 / rate)
    y, prev_x, prev_y = [0.0] * len(x), x[0] if x else 0.0, 0.0
    for i, v in enumerate(x):
        prev_y = a * (prev_y + v - prev_x)
        prev_x = v
        y[i] = prev_y
    return y


def envelope(z, rate, db):
    """(block size, block peaks, threshold): peak |z| per 0.25 ms block; threshold = db above the floor."""
    b = max(1, int(round(BLOCK_S * rate)))
    env = [max(abs(v) for v in z[i:i + b]) for i in range(0, len(z), b)]
    srt = sorted(env) or [0.0]
    floor = srt[len(srt) // 5] or min((v for v in srt if v > 0), default=1e-9)
    return b, env, floor * 10 ** (db / 20.0)


def measure(path, db=20.0, click_ms=5.0, window_ms=50.0, unpaired=False):
    """[(click_s, note_s)] for each click followed by a note within window_ms.
    With unpaired=True: (pairs, clicks without a note, notes without a click).

    One pass over the block envelope. Idle: a rise that is back under the threshold (for 1 ms) within click_ms
    is a click, a longer one a note without a click. After a click, the next rise within window_ms is its note.
    A note lasts until NOTE_QUIET_MS under the threshold (a low note dips under it at each zero crossing), and
    nothing starts while it lasts."""
    rate, x = read_mono(path)
    z = highpass(x, rate)
    b, env, thr = envelope(z, rate, db)
    nb = len(env)
    note_quiet = int(NOTE_QUIET_MS / 1000.0 / BLOCK_S)

    def onset(i):
        s0 = i * b
        return next((k for k in range(s0, min(len(z), s0 + b)) if abs(z[k]) > thr), s0) / rate

    def note_end(i):             # first block after the note at i has been quiet for note_quiet blocks
        quiet = 0
        while i < nb and quiet < note_quiet:
            quiet = quiet + 1 if env[i] <= thr else 0
            i += 1
        return i

    pairs, lost, lone, i = [], 0, 0, 0
    while i < nb:
        if env[i] <= thr:
            i += 1
            continue
        last, quiet, j = i, 0, i + 1
        while j < nb and quiet < QUIET_BLOCKS:
            if env[j] > thr:
                last, quiet = j, 0
            else:
                quiet += 1
            j += 1
        if (last - i + 1) * b / rate > click_ms / 1000.0:
            lone += 1
            i = note_end(i)
            continue
        c = onset(i)
        deadline = c + window_ms / 1000.0
        while j < nb and env[j] <= thr:
            j += 1
        if j < nb and onset(j) <= deadline:
            pairs.append((c, onset(j)))
            i = note_end(j)
        else:
            lost += 1
            i = j if j < nb else nb
    if unpaired:
        return pairs, lost, lone
    return pairs


def stats(delays_ms):
    """median, p95 (nearest rank), max and n of the delays."""
    s = sorted(delays_ms)
    n = len(s)
    if not n:
        return {"n": 0, "median": float("nan"), "p95": float("nan"), "max": float("nan")}
    return {"n": n, "median": statistics.median(s), "p95": s[max(0, math.ceil(0.95 * n) - 1)], "max": s[-1]}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("wav")
    ap.add_argument("--db", type=float, default=20.0, help="rise above the floor that starts an event (dB)")
    ap.add_argument("--click-ms", type=float, default=5.0, help="longest event counted as a click (ms)")
    ap.add_argument("--window-ms", type=float, default=50.0, help="a note must start this soon after its click")
    ap.add_argument("-v", "--verbose", action="store_true", help="print every pair")
    a = ap.parse_args(argv)
    try:
        pairs, lost_clicks, lone_notes = measure(a.wav, a.db, a.click_ms, a.window_ms, unpaired=True)
    except (OSError, ValueError, struct.error) as e:
        print("%s: %s (convert on the Mac: afconvert -f WAVE -d LEI16 rec.m4a rec.wav)" % (a.wav, e))
        return 2
    delays = [1000.0 * (n - c) for c, n in pairs]
    if a.verbose:
        for (c, n), d in zip(pairs, delays):
            print("click %8.3f s  note %8.3f s  %6.2f ms" % (c, n, d))
    st = stats(delays)
    print("pairs %d (clicks without a note %d, notes without a click %d)" % (st["n"], lost_clicks, lone_notes))
    if not st["n"]:
        return 1
    print("click -> note: median %.2f ms, p95 %.2f ms, max %.2f ms" % (st["median"], st["p95"], st["max"]))
    e2e = st["p95"] + SCAN_MS + DEBOUNCE_MS
    print("end to end p95 = %.2f + %.0f ms scan + %.0f ms debounce = %.2f ms: gate %.0f ms %s" % (
        st["p95"], SCAN_MS, DEBOUNCE_MS, e2e, GATE_MS, "PASS" if e2e <= GATE_MS else "FAIL"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
