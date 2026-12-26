#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Draw the diagrams of the manual's synthesis basics (docs/manual/synthesis-basics.md) as SVG files.

    diagrams.py OUTDIR

writes OUTDIR/syn-<name>.svg for each diagram of FIGURES (`make diagrams`: docs/manual/images). The curves are
computed (the waves, the filter responses, the envelope), so the files are made here and not by hand; test_diagrams
checks that the committed files are what this script draws now. Every diagram is 640 units wide, as the screenshots
are, so it prints at the text width of the PDF with its text at about the size of a caption.

The colours are those of the site (site/static/css/site.css): the ink, a darker accent (the site's #ff8b5d is for
dark backgrounds) and the muted grey, as presentation attributes, so a renderer without CSS (the PDF's) draws the
light colours; a style block gives the dark ones under prefers-color-scheme: dark, as the site and GitHub show them.
The keyboards keep their own black and white in both. Python stdlib only.
"""
import math
import os
import sys

W = 640
FONT = "Inter, 'Helvetica Neue', Arial, sans-serif"
# role: (light, dark)
COLOURS = {
    "ink": ("#181d16", "#ececea"),
    "acc": ("#c2501c", "#ff8b5d"),
    "mut": ("#737b6f", "#b3b3b3"),
    "tint": ("#c2501c26", "#ff8b5d33"),
    "shade": ("#181d160d", "#ececea12"),
}
KEY_WHITE, KEY_BLACK, KEY_DOT = "#fbfbfa", "#181d16", "#c2501c"


def num(v):
    s = ("%.1f" % v).rstrip("0").rstrip(".")
    return "0" if s == "-0" else s


def esc(t):
    return t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class Svg:
    def __init__(self, h):
        self.h = h
        self.items = []

    def _el(self, tag, attrs, stroke=None, fill=None, body=None):
        cls = []
        if stroke in COLOURS:
            attrs["stroke"] = COLOURS[stroke][0]
            cls.append("s-" + stroke)
        elif stroke:
            attrs["stroke"] = stroke
        if fill in COLOURS:
            attrs["fill"] = COLOURS[fill][0]
            cls.append("f-" + fill)
        else:
            attrs["fill"] = fill or "none"
        if cls:
            attrs["class"] = " ".join(cls)
        out = " ".join('%s="%s"' % (k, num(v) if isinstance(v, float | int) else v) for k, v in attrs.items())
        self.items.append("<%s %s%s" % (tag, out, ">%s</%s>" % (body, tag) if body is not None else "/>"))

    def line(self, x1, y1, x2, y2, s="ink", w=1.5, dash=None):
        a = {"x1": x1, "y1": y1, "x2": x2, "y2": y2, "stroke-width": w}
        if dash:
            a["stroke-dasharray"] = dash
        self._el("line", a, stroke=s)

    def poly(self, pts, s="acc", w=2, fill=None, close=False, dash=None, join="round"):
        a = {"points": " ".join("%s,%s" % (num(x), num(y)) for x, y in pts)}
        if s:
            a["stroke-width"] = w
            a["stroke-linejoin"] = join
            if dash:
                a["stroke-dasharray"] = dash
        self._el("polygon" if close else "polyline", a, stroke=s, fill=fill)

    def rect(self, x, y, w, h, s="ink", fill=None, rx=0, sw=1.5):
        a = {"x": x, "y": y, "width": w, "height": h}
        if rx:
            a["rx"] = rx
        if s:
            a["stroke-width"] = sw
        self._el("rect", a, stroke=s, fill=fill)

    def circle(self, cx, cy, r, fill="acc", s=None, sw=1.5):
        a = {"cx": cx, "cy": cy, "r": r}
        if s:
            a["stroke-width"] = sw
        self._el("circle", a, stroke=s, fill=fill)

    def text(self, x, y, t, size=13, anchor="start", fill="ink", bold=False):
        a = {"x": x, "y": y, "font-size": size}
        if anchor != "start":
            a["text-anchor"] = anchor
        if bold:
            a["font-weight"] = 600
        self._el("text", a, fill=fill, body=esc(t))

    def arrow(self, x1, y1, x2, y2, s="ink", w=1.5, dash=None, head=7):
        """A line from (x1, y1) with a filled head at (x2, y2)"""
        d = math.hypot(x2 - x1, y2 - y1)
        ux, uy = (x2 - x1) / d, (y2 - y1) / d
        bx, by = x2 - ux * head, y2 - uy * head
        self.line(x1, y1, bx, by, s, w, dash)
        px, py = -uy * head * 0.5, ux * head * 0.5
        self.poly([(x2, y2), (bx + px, by + py), (bx - px, by - py)], s=None, fill=s, close=True)

    def bracket(self, x1, x2, y, label=None, size=11, s="ink"):
        """A span from x1 to x2 at y, its ends ticked up, and its label under it"""
        self.poly([(x1, y - 5), (x1, y), (x2, y), (x2, y - 5)], s=s, w=1.2, join="miter")
        if label:
            self.text((x1 + x2) / 2, y + 14, label, size)

    def render(self):
        dark = "".join(".s-%s{stroke:%s}.f-%s{fill:%s}" % (k, d, k, d) for k, (_, d) in COLOURS.items())
        head = ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
                'font-family="%s">' % (W, self.h, W, self.h, FONT))
        style = "<style>@media (prefers-color-scheme: dark){%s}</style>" % dark
        return "\n".join([head, style] + self.items + ["</svg>"]) + "\n"


def curve(fn, x, y, w, h, t0=0.0, t1=1.0, n=240):
    """The points of fn(t), t from t0 to t1, its value -1..1 drawn across the box x, y, w, h (1 at the top)"""
    pts = []
    for i in range(n + 1):
        t = t0 + (t1 - t0) * i / n
        pts.append((x + w * i / n, y + h / 2 - fn(t) * h / 2))
    return pts


def steps_pts(segs, x, y, w, h, span):
    """The points of a wave made of flat and sloped pieces: segs is a list of (t, value), t from 0 to span"""
    return [(x + w * t / span, y + h / 2 - v * h / 2) for t, v in segs]


def rand(seed):
    """A fixed series of numbers 0..1 (an LCG), so the noise and the random steps draw the same each time"""
    while True:
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        yield seed / 0x7FFFFFFF


def tri(t):
    return 1 - 4 * abs((t + 0.25) % 1 - 0.5)


def wave_points(kind, x, y, w, h, cycles):
    if kind == "SIN":
        return curve(lambda t: math.sin(2 * math.pi * t), x, y, w, h, 0, cycles)
    if kind == "TRI":
        return curve(tri, x, y, w, h, 0, cycles, n=int(cycles * 4))
    if kind == "SQR":
        segs = []
        for c in range(int(cycles)):
            segs += [(c, 1), (c + 0.5, 1), (c + 0.5, -1), (c + 1, -1)]
        segs.append((cycles, 1))
        return steps_pts(segs, x, y, w, h, cycles)
    if kind == "SAW":
        segs = []
        for c in range(int(cycles)):
            segs += [(c, -1), (c + 1, 1), (c + 1, -1)]
        return steps_pts(segs[:-1], x, y, w, h, cycles)
    if kind == "PWM":
        segs = []
        for c, duty in enumerate((0.5, 0.32, 0.16)):
            segs += [(c, 1), (c + duty, 1), (c + duty, -1), (c + 1, -1), (c + 1, 1)]
        return steps_pts(segs[:-1], x, y, w, h, 3)
    if kind == "S&H":
        r = rand(7)
        segs, prev = [], None
        for c in range(6):
            v = next(r) * 1.8 - 0.9
            if prev is not None:
                segs.append((c, v))
            segs += [(c, v), (c + 1, v)]
            prev = v
        return steps_pts(segs, x, y, w, h, 6)
    raise ValueError(kind)


def wave_row(names, cycles):
    s = Svg(104)
    pw = W / len(names)
    for i, name in enumerate(names):
        x = i * pw + 12
        s.line(x, 44, x + pw - 24, 44, "mut", 1, "2 3")
        s.poly(wave_points(name, x, 14, pw - 24, 60, cycles.get(name, 2)), "acc", 2)
        s.text(i * pw + pw / 2, 96, name, 13, "middle", bold=True)
    return s


def fig_chain():
    s = Svg(150)
    boxes = [("OSCILLATOR", "the raw tone"), ("FILTER", "its colour"), ("LEVEL", "its loudness"),
             ("EFFECTS", "the finish")]
    for i, (name, sub) in enumerate(boxes):
        x = 8 + i * 144
        s.rect(x, 20, 112, 50, "ink", "shade", rx=6)
        s.text(x + 56, 41, name, 13, "middle", bold=True)
        s.text(x + 56, 59, sub, 11, "middle")
        if i < 3:
            s.arrow(x + 114, 45, x + 142, 45)
    s.arrow(562, 45, 592, 45)
    s.rect(596, 37, 9, 16, None, "ink")
    s.poly([(605, 37), (620, 26), (620, 64), (605, 53)], None, fill="ink", close=True)
    for i, (name, sub) in ((1, ("LFO", "moves it")), (2, ("ENVELOPE", "shapes it in time"))):
        x = 8 + i * 144
        s.rect(x, 100, 112, 44, "acc", rx=6)
        s.text(x + 56, 119, name, 13, "middle", bold=True)
        s.text(x + 56, 135, sub, 11, "middle")
        s.arrow(x + 56, 98, x + 56, 73, "acc", 1.5, "4 3")
    return s


def fig_waves():
    return wave_row(["SIN", "TRI", "SQR", "SAW", "PWM"], {"PWM": 3})


def fig_detune():
    s = Svg(184)
    s.text(4, 14, "Two oscillators, a little out of tune", 12)
    f1, f2 = 14, 16
    s.poly(curve(lambda t: math.sin(2 * math.pi * f1 * t), 4, 22, 632, 50, n=900), "ink", 1.2)
    s.poly(curve(lambda t: math.sin(2 * math.pi * f2 * t), 4, 22, 632, 50, n=900), "acc", 1.5)
    s.text(4, 104, "Together they beat: louder, softer, louder again", 12)
    for sign in (1, -1):
        s.poly(curve(lambda t, g=sign: g * abs(math.cos(math.pi * (f2 - f1) * t)), 4, 112, 632, 64, n=200),
               "mut", 1, dash="4 3")
    both = curve(lambda t: (math.sin(2 * math.pi * f1 * t) + math.sin(2 * math.pi * f2 * t)) / 2,
                 4, 112, 632, 64, n=900)
    s.poly(both, "acc", 1.5)
    return s


def response(kind, x, q):
    r = 10 ** ((x - 0.5) * 3)
    den = math.hypot(1 - r * r, r / q)
    mag = {"LP": 1 / den, "HP": r * r / den, "BP": (r / q) / den}[kind]
    return 20 * math.log10(max(mag, 1e-6))


def fig_filters():
    s = Svg(144)
    top, bot = 14, -30
    py, ph = 24, 96

    def ys(db):
        return py + (top - max(bot, min(top, db))) / (top - bot) * ph
    for i, (kind, title) in enumerate((("LP", "LP: low-pass"), ("HP", "HP: high-pass"), ("BP", "BP: band-pass"))):
        x0 = i * 216
        px, pw = x0 + 8, 188
        s.text(x0 + 8, 14, title, 12, bold=True)
        cx = px + pw / 2
        s.line(cx, py, cx, py + ph, "mut", 1, "3 3")
        q = 1.5 if kind == "BP" else 0.707
        pts = [(px + pw * j / 160, ys(response(kind, j / 160, q))) for j in range(161)]
        s.poly([(px, py + ph)] + pts + [(px + pw, py + ph)], None, fill="tint", close=True)
        s.poly(pts, "acc", 2)
        if kind == "LP":
            res = [(px + pw * j / 160, ys(response(kind, j / 160, 4))) for j in range(161)]
            s.poly(res, "acc", 1.5, dash="4 3")
            peak = min(res, key=lambda p: p[1])
            s.text(peak[0] + 8, peak[1] + 4, "RES", 11)
        s.line(px, py, px, py + ph, "ink", 1)
        s.line(px, py + ph, px + pw, py + ph, "ink", 1)
        s.text(px, 136, "low", 11)
        s.text(cx, 136, "CUT", 11, "middle", bold=True)
        s.text(px + pw, 136, "high", 11, "end")
    return s


def fig_adsr():
    s = Svg(206)
    base = 150
    pts = [(40, base), (130, 30), (230, 80), (450, 80), (600, base)]
    s.poly(pts + [(40, base)], None, fill="tint", close=True)
    for x in (130, 230, 450):
        s.line(x, 26, x, base, "mut", 1, "3 3")
    s.poly(pts, "acc", 2.5)
    s.line(40, 22, 40, base, "ink", 1)
    s.line(40, base, 624, base, "ink", 1)
    s.text(340, 72, "SUS: the level held", 12, "middle", bold=True)
    for x, label in ((85, "ATK"), (180, "DEC"), (525, "REL")):
        s.text(x, 168, label, 12, "middle", bold=True)
    s.line(40, 184, 450, 184, "mut", 3)
    s.line(40, 178, 40, 190, "ink", 1.5)
    s.line(450, 178, 450, 190, "ink", 1.5)
    s.text(44, 202, "key down", 11)
    s.text(450, 202, "key up", 11, "middle")
    s.text(245, 178, "the key is held", 11, "middle")
    return s


def fig_lfo():
    s = Svg(192)
    x, w = 84, 540
    lfo_cycles = 1.5
    s.text(x, 14, "The LFO: a wave too slow to hear", 12)
    s.line(x, 50, x + w, 50, "mut", 1, "2 3")
    s.poly(curve(lambda t: math.sin(2 * math.pi * lfo_cycles * t), x, 22, w, 56), "acc", 2.5)
    s.line(70, 24, 70, 76, "ink", 1.2)
    for y in (22, 78):
        s.line(65, y, 75, y, "ink", 1.2)
    s.text(62, 54, "depth", 11, "end")
    period = w / lfo_cycles
    p0 = x + period / 4
    s.bracket(p0, p0 + period, 90, None)
    s.text(p0 + period / 2, 104, "RATE: how fast one cycle goes by", 11, "middle")
    s.text(x, 128, "Sent to the pitch, a vibrato: the tone's repeats bunch up and spread out", 12)
    f0, dev = 30, 0.5

    def tone(t):
        ph = f0 * (t - dev / (2 * math.pi * lfo_cycles) * math.cos(2 * math.pi * lfo_cycles * t))
        return math.sin(2 * math.pi * ph)
    s.poly(curve(tone, x, 136, w, 48, n=1600), "ink", 1.2)
    return s


def fig_lfo_waves():
    return wave_row(["SIN", "TRI", "SAW", "SQR", "S&H"], {"S&H": 6, "PWM": 3})


def fig_echoes():
    s = Svg(162)
    base = 124
    s.text(4, 14, "DLY: echoes on the beat", 12, bold=True)
    s.line(8, base, 300, base, "ink", 1)
    for k in range(5):
        bx = 20 + 56 * k
        s.line(bx, base, bx, base + 5, "mut", 1)
        s.line(bx, base, bx, base - 84 * 0.6 ** k, "ink" if k == 0 else "acc", 5)
    s.bracket(76, 132, 140, "TIME")
    s.text(14, 154, "the sound", 11)
    s.text(300, 154, "FDBK: how many follow", 11, "end")
    x0 = 336
    s.text(x0 + 4, 14, "REV: the reflections of a room", 12, bold=True)
    s.line(x0 + 8, base, x0 + 300, base, "ink", 1)
    s.line(x0 + 20, base, x0 + 20, base - 84, "ink", 5)
    r = rand(3)
    for i in range(88):
        env = math.exp(-i / 30)
        sparse = i < 12 and i % 3
        h = 0 if sparse else 70 * env * (0.35 + 0.65 * next(r))
        if h > 0.5:
            s.line(x0 + 32 + i * 3, base, x0 + 32 + i * 3, base - h, "acc", 1.3)
    s.text(x0 + 14, 154, "the sound", 11)
    s.text(x0 + 300, 154, "they fade slowly", 11, "end")
    return s


def fig_drive_crush():
    s = Svg(120)

    def sine(t):
        return math.sin(2 * math.pi * t)

    def drive(t):
        return math.tanh(4 * sine(t)) / math.tanh(4)
    panels = [("the sound", None), ("DST: driven until it clips", drive), ("CRUSH: fewer bits, a lower rate", None)]
    for i, (title, fn) in enumerate(panels):
        x0 = i * 220
        bx, by, bw, bh = x0 + 4, 26, 192, 84
        s.text(x0 + 4, 14, title, 12, bold=True)
        s.line(bx, by + bh / 2, bx + bw, by + bh / 2, "mut", 1, "2 3")
        if i == 0:
            s.poly(curve(sine, bx, by, bw, bh, 0, 1.5), "acc", 2)
            continue
        s.poly(curve(sine, bx, by, bw, bh, 0, 1.5), "mut", 1, dash="3 3")
        if fn:
            s.poly(curve(fn, bx, by, bw, bh, 0, 1.5), "acc", 2)
            continue
        n = 14
        segs = []
        for k in range(n):
            t = 1.5 * k / n
            v = round(sine(t) * 2) / 2
            segs += [(t, v), (1.5 * (k + 1) / n, v)]
        s.poly(steps_pts(segs, bx, by, bw, bh, 1.5), "acc", 2, join="miter")
    return s


def fig_sends():
    s = Svg(214)

    def box(x, y, w, name, sub, stroke="ink"):
        s.rect(x, y, w, 44, stroke, "shade", rx=6)
        s.text(x + w / 2, y + 19, name, 13, "middle", bold=True)
        s.text(x + w / 2, y + 35, sub, 11, "middle")
    box(8, 94, 96, "TRACK", "one of four")
    s.arrow(106, 116, 134, 116)
    box(136, 94, 96, "INSERT", "its own effect")
    s.line(234, 116, 300, 116)
    s.circle(300, 116, 3.5, "ink")
    s.text(404, 14, "for the whole song", 12, "middle")
    s.line(300, 48, 300, 200)
    for cy, (name, sub), w in ((48, ("CHO", "chorus"), 1.5), (100, ("DLY", "delay"), 3), (152, ("REV", "reverb"), 5)):
        s.arrow(300, cy, 350, cy, "acc", w, head=7 + w)
        box(352, cy - 22, 104, name, sub)
        s.arrow(458, cy, 518, 116 + (cy - 100) * 0.4)
    s.text(326, 40, "sends", 11, "middle")
    s.line(300, 200, 572, 200)
    s.arrow(572, 200, 572, 140)
    s.text(436, 194, "dry", 11, "middle")
    s.rect(520, 76, 104, 62, "ink", "shade", rx=6)
    s.text(572, 104, "MIX", 13, "middle", bold=True)
    s.text(572, 120, "to the speakers", 11, "middle")
    return s


def fig_duck():
    s = Svg(144)
    x, w = 64, 568
    beat = w / 8
    s.text(52, 44, "kick", 12, "end")
    s.text(52, 104, "synths", 12, "end")
    s.line(x, 56, x + w, 56, "ink", 1)
    for k in range(8):
        s.line(x + 8 + k * beat, 56, x + 8 + k * beat, 24, "ink", 5)

    def level(px):
        t = (px - x - 8) / beat
        if t < 0:
            return 1
        tk = t - math.floor(t)
        return 1 - 0.75 * min(1, tk / 0.04) * math.exp(-max(0, tk - 0.04) / 0.22)
    base, hh = 130, 56
    pts = [(px, base - hh * level(px)) for px in [x + i * w / 560 for i in range(561)]]
    s.poly([(x, base)] + pts + [(x + w, base)], None, fill="tint", close=True)
    s.poly(pts, "acc", 2)
    s.line(x, base, x + w, base, "ink", 1)
    return s


def fig_voices():
    s = Svg(236)
    a0, b0, a1, b1 = 90, 280, 430, 590
    rows = ["KEYS", "POLY", "MONO", "LEG", "UNI", "GLD"]

    def lanes(r):
        top = 8 + r * 34
        return top + 22, top + 8

    def bar(x1, x2, y, fill="acc", s_=None, h=7):
        s.rect(x1, y - h / 2, x2 - x1, h, s_, fill, rx=2, sw=1)

    def start(x, y):
        s.circle(x, y, 4.5, "ink")
    for r, name in enumerate(rows):
        lo, hi = lanes(r)
        s.text(60, lo - 2, name, 12, "end", bold=True)
        if r:
            s.line(72, lo + 12, 630, lo + 12, "mut", 0.5)
    lo, hi = lanes(0)
    bar(a0, a1, lo, None, "ink")
    bar(b0, b1, hi, None, "ink")
    s.text(a1 + 6, lo + 4, "key 1", 11)
    s.text(b0 - 6, hi + 4, "key 2", 11, "end")
    lo, hi = lanes(1)
    bar(a0, a1, lo)
    bar(b0, b1, hi)
    start(a0, lo)
    start(b0, hi)
    lo, hi = lanes(2)
    bar(a0, b0 - 2, lo)
    bar(b0, b1, hi)
    start(a0, lo)
    start(b0, hi)
    lo, hi = lanes(3)
    s.poly([(a0, lo), (b0, lo), (b0, hi), (b1, hi)], "acc", 7, join="miter")
    start(a0, lo)
    lo, hi = lanes(4)
    for d in (-3, 0, 3):
        bar(a0, a1, lo + d, h=2)
        bar(b0, b1, hi + d, h=2)
    start(a0, lo)
    start(b0, hi)
    lo, hi = lanes(5)
    s.poly([(a0, lo), (b0, lo), (b0 + 60, hi), (b1, hi)], "acc", 7)
    start(a0, lo)
    s.circle(78, 226, 4.5, "ink")
    s.text(88, 230, "a note starts, and its envelope with it", 11)
    s.text(630, 230, "time \u2192", 11, "end")
    return s


def fig_fm():
    s = Svg(120)
    titles = ["a modulator", "wobbles the pitch of a carrier", "the result: a new tone"]
    fns = [lambda t: math.sin(2 * math.pi * 3 * t),
           lambda t: math.sin(2 * math.pi * 3 * t),
           lambda t: math.sin(2 * math.pi * 3 * t + 2.6 * math.sin(2 * math.pi * 3 * t))]
    for i, (title, fn) in enumerate(zip(titles, fns, strict=True)):
        x0 = i * 220
        s.text(x0 + 4, 14, title, 12, bold=True)
        s.line(x0 + 4, 68, x0 + 196, 68, "mut", 1, "2 3")
        s.poly(curve(fn, x0 + 4, 26, 192, 84, n=480), "ink" if i < 2 else "acc", 2)
    for x in (198, 418):
        s.arrow(x, 68, x + 24, 68, "mut", 2, head=8)
    return s


def fig_grain():
    s = Svg(190)
    x, w = 4, 632
    s.text(x, 14, "The recording", 12)

    def rec(t):
        env = (math.sin(math.pi * min(1, t / 0.45)) if t < 0.45 else 0.25 + 0.7 * math.sin(math.pi * (t - 0.45) / 0.55))
        return env * (0.6 * math.sin(2 * math.pi * 61 * t) + 0.4 * math.sin(2 * math.pi * 97 * t + 1))
    s.line(x, 52, x + w, 52, "mut", 1, "2 3")
    s.poly(curve(rec, x, 22, w, 60, n=1600), "mut", 1)
    gx, gw = 220, 40
    s.rect(gx, 20, gw, 64, "acc", "tint", sw=1.5)
    s.text(gx - 6, 100, "POS", 11, "end", bold=True)
    s.bracket(gx, gx + gw, 92, None)
    s.text(gx + gw / 2, 106, "SIZE", 11, "middle", bold=True)
    s.text(x, 132, "The grains, played over each other as a cloud: DENS sets how many", 12)
    s.line(x, 164, x + w, 164, "mut", 1, "2 3")
    r = rand(11)
    k = 0
    while True:
        c = 30 + k * 30 + next(r) * 14
        if c + gw / 2 > x + w:
            break
        amp = 0.55 + 0.45 * next(r)
        off = next(r)
        pts, env = [], []
        for j in range(61):
            u = j / 60
            hann = math.sin(math.pi * u) ** 2
            pts.append((c - gw / 2 + u * gw, 164 - amp * hann * math.sin(2 * math.pi * (3.5 * u + off)) * 24))
            env.append((c - gw / 2 + u * gw, 164 - amp * hann * 24))
        s.poly(env, "mut", 0.8)
        s.poly(pts, "acc", 1.3)
        k += 1
    return s


WHITE_NAMES = "CDEFGAB"
BLACK_AFTER = {0: "C#", 1: "D#", 3: "F#", 4: "G#", 5: "A#"}


def keyboard(s, x0, y, n_white, kw, kh, bw, bh, first_octave=None, black_names=False):
    """White keys from C, n_white of them; returns the centre x of each white key"""
    centres = []
    for i in range(n_white):
        x = x0 + i * kw
        s.rect(x, y, kw, kh, KEY_BLACK, KEY_WHITE, rx=2, sw=1)
        centres.append(x + kw / 2)
        if first_octave is not None:
            name = WHITE_NAMES[i % 7]
            if name == "C":
                name = "C%d" % (first_octave + i // 7)
            s.text(x + kw / 2, y + kh - 8, name, 12, "middle", fill=KEY_BLACK, bold=name.startswith("C"))
    for i in range(n_white - 1):
        if i % 7 in BLACK_AFTER:
            bx = x0 + (i + 1) * kw - bw / 2
            s.rect(bx, y, bw, bh, None, KEY_BLACK, rx=2)
            if black_names:
                s.text(bx + bw / 2, y + bh - 8, BLACK_AFTER[i % 7], 9, "middle", fill=KEY_WHITE)
    return centres


def fig_keyboard():
    s = Svg(144)
    x0, kw = 12, 44
    keyboard(s, x0, 34, 14, kw, 104, 26, 62, first_octave=3, black_names=True)
    for o, label in ((0, "an octave: C3 to B3"), (1, "the next octave up: C4 to B4")):
        a, b = x0 + o * 7 * kw + 2, x0 + (o + 1) * 7 * kw - 2
        s.poly([(a, 28), (a, 22), (b, 22), (b, 28)], "ink", 1.2, join="miter")
        s.text((a + b) / 2, 14, label, 12, "middle")
    return s


def fig_chords():
    s = Svg(134)
    panels = [("the C major scale", range(8)), ("C major: C, E, G", (0, 2, 4)), ("A minor: A, C, E", (5, 7, 9))]
    for i, (title, keys) in enumerate(panels):
        x0 = i * 220
        s.text(x0, 14, title, 12, bold=True)
        cs = keyboard(s, x0, 24, 10, 20, 80, 12, 48)
        for k in keys:
            s.circle(cs[k], 92, 5, KEY_DOT)
            s.text(cs[k], 122, WHITE_NAMES[k % 7], 11, "middle")
    return s


def fig_steps():
    s = Svg(160)
    x0, sw, gap, bgap = 22, 32, 4, 12
    on = {0, 3, 4, 6, 8, 11, 12, 14}
    xs = []
    for i in range(16):
        x = x0 + i * (sw + gap) + (i // 4) * (bgap - gap)
        xs.append(x + sw / 2)
        if i in on:
            s.rect(x, 22, sw, 32, None, "acc", rx=3)
        else:
            s.rect(x, 22, sw, 32, "mut", None, rx=3, sw=1.2)
    for b in range(4):
        s.text((xs[b * 4] + xs[b * 4 + 3]) / 2, 14, "beat %d" % (b + 1), 12, "middle", bold=True)
    s.text(x0, 70, "one bar: 16 steps, 4 to a beat; a filled step plays", 11)
    for y, label, swing in ((106, "straight", False), (144, "with swing: every second step a little late", True)):
        s.text(x0, y - 14, label, 12)
        s.line(x0, y, xs[-1] + sw / 2, y, "mut", 1)
        for i, cx in enumerate(xs):
            if swing and i % 2:
                s.circle(cx, y, 4, None, "mut", 1)
                s.circle(cx + 12, y, 5, "acc")
            else:
                s.circle(cx, y, 5, "acc")
    return s


def fig_arp():
    s = Svg(124)
    lanes = {"C": 106, "E": 78, "G": 50}
    for i, title in enumerate(("a chord: all at once", "an arpeggio, UP: one note after another")):
        x0 = i * 340
        s.text(x0 + 4, 14, title, 12, bold=True)
        px = x0 + 30
        for name, y in lanes.items():
            s.text(x0 + 6, y + 4, name, 11)
            s.line(px, y, px + 270, y, "mut", 0.5)
        for b in range(4):
            s.line(px + b * 90, 32, px + b * 90, 118, "mut", 1, "2 3")
        if i == 0:
            for y in lanes.values():
                s.rect(px + 2, y - 6, 264, 12, None, "acc", rx=3)
        else:
            order = ["C", "E", "G"]
            for k in range(12):
                s.rect(px + 2 + k * 22.5, lanes[order[k % 3]] - 6, 19, 12, None, "acc", rx=3)
    return s


def fig_pan():
    s = Svg(126)
    for i, (title, pos, lvl) in enumerate((("turned left", 0, (1, 0)), ("in the middle", 0.5, (0.71, 0.71)),
                                           ("turned right", 1, (0, 1)))):
        x0 = i * 220
        s.text(x0 + 100, 14, title, 12, "middle", bold=True)
        s.line(x0 + 40, 34, x0 + 160, 34, "mut", 2)
        s.text(x0 + 28, 38, "L", 11, "middle")
        s.text(x0 + 172, 38, "R", 11, "middle")
        s.circle(x0 + 40 + 120 * pos, 34, 6, "acc")
        for j, side in enumerate("LR"):
            bx = x0 + 70 + j * 36
            if lvl[j]:
                s.rect(bx, 104 - 52 * lvl[j], 24, 52 * lvl[j], None, "acc", rx=2)
            s.line(bx - 4, 104, bx + 28, 104, "ink", 1)
            s.text(bx + 12, 120, side, 11, "middle")
    return s


FIGURES = {
    "chain": fig_chain,
    "waves": fig_waves,
    "detune": fig_detune,
    "filters": fig_filters,
    "adsr": fig_adsr,
    "lfo": fig_lfo,
    "lfo-waves": fig_lfo_waves,
    "echoes": fig_echoes,
    "drive-crush": fig_drive_crush,
    "sends": fig_sends,
    "duck": fig_duck,
    "voices": fig_voices,
    "fm": fig_fm,
    "grain": fig_grain,
    "keyboard": fig_keyboard,
    "chords": fig_chords,
    "steps": fig_steps,
    "arp": fig_arp,
    "pan": fig_pan,
}


def render_all():
    """{file name: SVG text} of every diagram"""
    return {"syn-%s.svg" % name: fn().render() for name, fn in FIGURES.items()}


def main(argv):
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    os.makedirs(argv[0], exist_ok=True)
    for name, text in render_all().items():
        with open(os.path.join(argv[0], name), "w") as f:
            f.write(text)
    print("%s: %d diagrams" % (argv[0], len(FIGURES)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
