#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Spike 1c: key-to-sound latency from a recording of the Next's audio output.

The spike app (next/spike) toggles the beeper (port 0xFE bit 4) on every note-on it pushes, so a recording holds,
for each note, a beeper click (the moment the key scan saw the key) and, some ms later, nextboxd's note. Both reach
the recorder by the same path (line-in, or headphones held to a microphone), so their distance is the latency from
the event push to the sound.

    python3 tools/spikes/latency.py rec.wav [-v]

Method (stdlib only), shaped by the owner's recordings of Task 13 (headphones on the MacBook microphone: about
10 dB of note above a room-noise floor, key clacks, and a click that rings for ~17 ms with an echo at +15.5 ms):

1. Band-pass 200-2000 Hz, zero phase (no room rumble), to find the notes; high-pass 3 kHz, causal, for the
   transients; high-pass 150 Hz, causal, for the onsets.
2. A note is a rise of the band envelope (5 ms RMS) above the floor (its 10th percentile) + 6 dB after at least
   20 ms of quiet, reaching +9 dB within 30 ms and staying up for 100 ms. Nothing starts while a note sounds: a
   transient then (a key-release clack) is rejected.
3. The click candidates are the transients (bursts of |high-pass| above 8x its median) from 30 ms before to
   20 ms after the start of the rise. The click is the candidate that best matches the click template (the mean of
   the first candidates, each flipped to the template polarity), so a key clack just before it is rejected.
4. When both click polarities are common (the beeper toggle alternates them), the median of the OTHER clicks'
   responses (signs restored, aligned to the sample, the first --click-ms 20 ms: the click, its ringing and echo)
   is subtracted from each note. Otherwise nothing is subtracted (a click of fixed polarity cannot be told from a
   note locked to it).
5. The note onset is where what is left rises --db (9) above its quietest level just before the click, after the
   click remnant has died down, and goes on into a note: the first sample over that level, within --window-ms.

The thresholds of step 2 (+6 dB, +9 dB, 1.6x for 90 % of 100 ms) and the transient level (8x) were fitted to the two
owner recordings of Task 13; they are not general. On those recordings (note ~10 dB above the noise) the onsets are
noise-limited: see docs/spikes/1c-latency.md before trusting a p95 from a microphone recording.

Play single notes about 1 s apart and let each note end before the next. Record lossless (WAV, AIFF or Apple
Lossless, converted with afconvert -f WAVE -d LEI16 in.m4a rec.wav): AAC smears the onsets by milliseconds.
"""
import argparse
import math
import statistics
import struct
import sys

SCAN_MS = 1.0             # the app scans every ~1 ms ...
DEBOUNCE_MS = 2.0         # ... and needs two equal scans
GATE_MS = 15.0
CLICK_WIN = (-0.030, 0.020)   # click candidates around the start of a note rise (s; the zero-phase rise leads)
TEMPLATE_S = (-0.001, 0.003)  # the part of a candidate matched against the click template (s)
ALTERNATING = 0.7         # share of neighbouring clicks of opposite polarity reported as alternating
BAND = (200.0, 2000.0)    # the note band (Hz), zero phase, for finding notes
DET_HP = 150.0            # causal high-pass for the onsets (Hz): removes room rumble, delays a note < 0.5 ms
HF_K = 8.0                # a transient: |high-pass 3 kHz| above HF_K x its median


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


def _biquad(x, b0, b1, b2, a1, a2):
    y, x1, x2, y1, y2 = [0.0] * len(x), 0.0, 0.0, 0.0, 0.0
    for i, v in enumerate(x):
        o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, o
        y[i] = o
    return y


def _filter(x, rate, hz, kind, order=4):
    """Butterworth-Q biquads (RBJ cookbook), order/2 of them in cascade."""
    w = 2 * math.pi * hz / rate
    alpha, cw = math.sin(w) / (2 * 0.7071067811865476), math.cos(w)
    if kind == "hp":
        b = ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2)
    else:
        b = ((1 - cw) / 2, 1 - cw, (1 - cw) / 2)
    a0 = 1 + alpha
    for _ in range(order // 2):
        x = _biquad(x, b[0] / a0, b[1] / a0, b[2] / a0, -2 * cw / a0, (1 - alpha) / a0)
    return x


def _filtfilt(x, rate, hz, kind):
    """Zero phase (forward, then backward): no group delay between the click and the note."""
    return _filter(_filter(x, rate, hz, kind)[::-1], rate, hz, kind)[::-1]


def _trailing_rms(x, n):
    """RMS of the n samples up to and including each one."""
    c = [0.0]
    for v in x:
        c.append(c[-1] + v * v)
    return [math.sqrt(max(0.0, c[i + 1] - c[max(0, i + 1 - n)]) / n) for i in range(len(x))]


def _rms(x, n):
    """Centred running RMS over n samples."""
    c = [0.0]
    for v in x:
        c.append(c[-1] + v * v)
    h, last = n // 2, len(x)
    return [math.sqrt(max(0.0, c[min(last, i + h)] - c[max(0, i - h)]) / n) for i in range(last)]


def _bursts(a, thr, lo, hi, rate):
    """Starts of the runs of a[i] > thr in [lo, hi); a run ends after 1 ms under thr / 2."""
    out, i, gap = [], max(0, lo), int(0.001 * rate)
    hi = min(len(a), hi)
    while i < hi:
        if a[i] > thr:
            out.append(i)
            quiet = 0
            while i < len(a) and quiet < gap:
                quiet = quiet + 1 if a[i] < thr / 2 else 0
                i += 1
        else:
            i += 1
    return out


def _ncc(u, v):
    if u is None or v is None:                       # a segment cut off by the start or end of the file
        return 0.0
    d = math.sqrt(sum(a * a for a in u) * sum(b * b for b in v))
    return sum(a * b for a, b in zip(u, v, strict=True)) / d if d else 0.0


def analyse(path, db=9.0, window_ms=50.0, click_ms=20):
    """dict: pairs [(click_s, note_s)], rejected [(time_s, reason)], clicks_without_note, notes_without_click,
    alternating (bool), subtracted (bool), signs (+1/-1 per accepted click)."""
    rate, x = read_mono(path)
    band = _filtfilt(_filtfilt(x, rate, BAND[0], "hp"), rate, BAND[1], "lp")
    hf = [abs(v) for v in _filter(x, rate, 3000.0, "hp")]    # causal: nothing before the click
    det = _filter(x, rate, DET_HP, "hp", order=2)   # click subtraction and onsets: little group delay
    ms = int(0.001 * rate)
    env = _rms(band, 5 * ms)
    grid = env[::ms] or [0.0]
    floor = sorted(grid)[len(grid) // 10] or 1e-9
    hfl = sorted(hf[::ms])[len(hf[::ms]) // 2] or 1e-9
    n = len(x)
    rejected, rises, ends, quiet = [], [], [], 0
    i = 0
    while i < n:                                     # 1. note rises, from quiet
        if env[i] < 2 * floor:
            quiet += 1
            i += 1
            continue
        up = env[i:i + 30 * ms]
        hold = env[i:i + 100 * ms]
        if quiet >= 20 * ms and up and max(up) > 2.8 * floor and \
                sum(1 for v in hold if v > 1.6 * floor) >= 0.9 * len(hold):
            j, q = i, 0                              # the note sounds until 20 ms of quiet (the gap between
            while j < n and q < 20 * ms:             # the click and the note is shorter)
                q = q + 1 if env[j] < 2 * floor else 0
                j += 1
            j -= q
            rises.append(i)
            ends.append(j)
            i, quiet = j, 0
            continue
        quiet, i = 0, i + 1
    lone = 0
    cand = []                                        # 2. click candidates per rise
    for r0 in rises:
        c = _bursts(hf, HF_K * hfl, r0 + int(CLICK_WIN[0] * rate), r0 + int(CLICK_WIN[1] * rate), rate)
        if c:
            cand.append((r0, c))
        else:
            lone += 1
            rejected.append((r0 / rate, "note rise without a click"))
    t0, t1 = int(TEMPLATE_S[0] * rate), int(TEMPLATE_S[1] * rate)

    def seg(s, a=t0, b=t1):
        return band[max(0, s + a):s + b] if s + a >= 0 and s + b <= n else None

    # the template from the rises with one candidate only (no clack to confuse it), else from every first one
    first = [seg(c[0]) for _, c in cand if len(c) == 1 and seg(c[0]) is not None]
    if len(first) < 2:
        first = [seg(c[0]) for _, c in cand if seg(c[0]) is not None]
    tmpl = None
    if first:                                        # 3. the click template, polarity-aligned
        tmpl = first[0]
        for _ in range(3):
            acc = [0.0] * len(tmpl)
            for u in first:
                sg = 1.0 if _ncc(u, tmpl) >= 0 else -1.0
                acc = [a + sg * v for a, v in zip(acc, u, strict=True)]
            tmpl = [a / len(first) for a in acc]
    clicks = []
    for _r0, c in cand:                              # every sample of every burst may be the click's start
        thr = HF_K * hfl
        pos = [k for b in c for k in range(b, min(n, b + 5 * ms)) if hf[k] > thr / 2]
        best = max(pos, key=lambda k: abs(_ncc(seg(k), tmpl)) if seg(k) is not None else -1.0)
        for b in c:
            if abs(b - best) > ms:
                rejected.append((b / rate, "transient near a note, not the click"))
        clicks.append(best)
    for r0, r1 in zip(rises, ends, strict=True):     # transients while a note sounds: release clacks etc.
        for b in _bursts(hf, HF_K * hfl, r0 + int((window_ms + 20) / 1000.0 * rate), r1, rate):
            rejected.append((b / rate, "transient during a note"))
    signs = [1.0 if _ncc(seg(c), tmpl) >= 0 else -1.0 for c in clicks]
    # strict=False on purpose: neighbour pairs, signs[1:] is one shorter than signs
    flips = sum(1 for a, b in zip(signs, signs[1:], strict=False) if a != b)
    alternating = len(signs) >= 3 and flips >= ALTERNATING * (len(signs) - 1)
    # subtracting is safe when both polarities are common: a note (not locked to the toggle) then averages out
    balanced = len(signs) >= 2 and min(signs.count(1.0), signs.count(-1.0)) >= 0.25 * len(signs)
    lo, hi = int(0.010 * rate), int(window_ms / 1000.0 * rate) + 10 * ms
    found = list(clicks)                             # the reported click times (before the alignment below)
    if balanced:                                     # align the clicks to their mean, to the sample
        click_part = range(lo - ms, lo + 5 * ms)    # the click edge: a note in it would pull the alignment
        for _ in range(2):
            ok = [(c, sg) for c, sg in zip(clicks, signs, strict=True) if c - lo - ms >= 0 and c + hi + ms <= n]
            if not ok:
                break
            mean = [sum(sg * det[c - lo + k] for c, sg in ok) / len(ok) for k in click_part]
            moved = []
            for c, sg in zip(clicks, signs, strict=True):
                if c - lo - ms < 0 or c + hi + ms > n:
                    moved.append(c)
                    continue
                moved.append(max(range(c - ms // 2, c + ms // 2 + 1), key=lambda d: sg * sum(
                    det[d - lo + k] * m for k, m in zip(click_part, mean, strict=True))))
            clicks = moved
    segs = None
    if balanced:                                     # 4. subtract the click (ringing, echo): both polarities
        segs = [[sg * v for v in det[c - lo:c + hi]] if c - lo >= 0 and c + hi <= n else None
                for c, sg in zip(clicks, signs, strict=True)]
        if sum(1 for g in segs if g) < 2:
            segs = None
    end = lo + int(window_ms / 1000.0 * rate)
    def onset_in(res):                               # 5. the note onset in what is left (index in res, or None)
        e = _trailing_rms(res, ms)
        e2 = _rms(res, 2 * ms)
        e4 = _trailing_rms(res, 4 * ms)              # a period of a ~250 Hz note: no dips at zero crossings
        pre = min(e[k] for k in range(2 * ms, lo - ms, ms // 2 or 1))   # the quietest 1 ms before the click
        thr = pre * 10 ** (db / 20.0)
        j = lo + 2 * ms
        while j < len(e) and e[j] > thr:             # the click remnant
            j += 1
        while j < end and j + 9 * ms < len(e4):
            if e[j] > thr and min(e2[j:j + 4 * ms]) > thr / 2 and min(e4[j + 4 * ms:j + 9 * ms]) > thr:
                # a rise that goes on into a note (not a remnant that dies before the note comes)
                k = max(lo, j - ms)                  # the first sample over thr in the 1 ms that crossed
                while k < j and abs(res[k]) <= thr:
                    k += 1
                return k
            j += 1
        return None

    raw = [det[c - lo:c + hi] if c - lo >= 0 and c + hi <= n else None for c in clicks]
    onsets = [onset_in(r) if r is not None else None for r in raw]
    if segs:
        # the median of the OTHER clicks: the click is in all of them, their notes (other phases, other times) are
        # not; only over the click response (click_ms), so later notes of the others are not subtracted
        taper = [1.0 if t < lo + click_ms * ms else max(0.0, 1.0 - (t - lo - click_ms * ms) / (2.0 * ms))
                 for t in range(lo + hi)]
        for i, (r, sg) in enumerate(zip(raw, signs, strict=True)):
            if r is None:
                continue
            others = [g for k, g in enumerate(segs) if k != i and g is not None]
            tm = [statistics.median(col) * taper[t] for t, col in enumerate(zip(*others, strict=True))]
            onsets[i] = onset_in([v - sg * t for v, t in zip(r, tm, strict=True)])
    pairs, lost = [], 0
    for c0, c, o in zip(found, clicks, onsets, strict=True):
        if o is None:
            lost += 1
            rejected.append((c0 / rate, "click without a note within %.0f ms" % window_ms))
        else:
            pairs.append((c0 / rate, (c - lo + o) / rate))
    rejected.sort()
    return {"pairs": pairs, "rejected": rejected, "clicks_without_note": lost, "notes_without_click": lone,
            "alternating": alternating, "subtracted": segs is not None, "signs": signs}


def measure(path, db=9.0, window_ms=50.0, click_ms=20):
    """[(click_s, note_s)] for each click followed by its note."""
    return analyse(path, db, window_ms, click_ms)["pairs"]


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
    ap.add_argument("--db", type=float, default=9.0, help="rise of the note above the level before its click (dB)")
    ap.add_argument("--window-ms", type=float, default=50.0, help="a note must start this soon after its click")
    ap.add_argument("--click-ms", type=int, default=20, help="length of the click response to subtract (ms)")
    ap.add_argument("-v", "--verbose", action="store_true", help="print every pair and every rejected candidate")
    a = ap.parse_args(argv)
    try:
        res = analyse(a.wav, a.db, a.window_ms, a.click_ms)
    except (OSError, ValueError, struct.error) as e:
        print("%s: %s (convert on the Mac: afconvert -f WAVE -d LEI16 rec.m4a rec.wav)" % (a.wav, e))
        return 2
    delays = [1000.0 * (n - c) for c, n in res["pairs"]]
    if a.verbose:
        for (c, n), d in zip(res["pairs"], delays, strict=True):
            print("click %8.3f s  note %8.3f s  %6.2f ms" % (c, n, d))
        for t, why in res["rejected"]:
            print("rejected %8.3f s  %s" % (t, why))
    st = stats(delays)
    print("pairs %d (clicks without a note %d, note rises without a click %d, other candidates rejected %d)" % (
        st["n"], res["clicks_without_note"], res["notes_without_click"],
        sum(1 for _, w in res["rejected"] if "without" not in w)))
    print("click polarity %s; click template %s" % (
        "alternates (the beeper toggle)" if res["alternating"] else "does NOT alternate: check the clicks",
        "subtracted" if res["subtracted"] else "not subtracted"))
    if not st["n"]:
        return 1
    print("click -> note: median %.2f ms, p95 %.2f ms, max %.2f ms" % (st["median"], st["p95"], st["max"]))
    e2e = st["p95"] + SCAN_MS + DEBOUNCE_MS
    print("end to end p95 = %.2f + %.0f ms scan + %.0f ms debounce = %.2f ms: gate %.0f ms %s" % (
        st["p95"], SCAN_MS, DEBOUNCE_MS, e2e, GATE_MS, "PASS" if e2e <= GATE_MS else "FAIL"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
