#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate sloop_canned.h: canned page images (proto/sloop_page.h) for the PAGES_CANNED build of the Next app.

usage: gen_canned.py OUT [--screens ENV,FX,EDIT,GLO]

The images hold the values of the mockup firmware/sloop/docs/mockups/m5b-sound.html (track 1, ANALOG's MONO BASS),
so the card screen (next/pages.c) can be compared with it on the KS3 without the Pi (owner checkpoint O1 of plan 5b).
The screens, by the mockup's numbers: ENV (1), LFO (2), FX (3), SEL (4), EDIT (5, ANALOG), EDIT4 (5b, FM6 on track
2), ARP (6), GLO (7), FX6 (9, the drum track). The graphs are numbers as the Pi makes them: the ENV curve as
sloop_page.c pg_adsr makes it from the mockup's ATK DEC SUS REL, the sends and the slicer pattern of the mockup.

The header holds PG_CANNED_N and PG_CANNED: the images one after the other, each a run of zeros written as 0 and its
length (1..255), any other byte as itself (a decoder knows the length of an image from its header: 8 + 144 x the
card count). No apostrophes in the output (z88dk).
"""
import argparse
import sys

VER, HDR, CARD, VAL, GDATA = 1, 8, 144, 24, 112
BTN = {"ENV": 0, "LFO": 1, "FX": 2, "SEL": 3, "EDIT": 4, "ARP": 5, "GLO": 6, "HOME": 7}
GR_NONE, GR_CURVE, GR_BARS, GR_PATTERN, GR_SCALE = 0, 1, 2, 3, 4
CF_GLOBAL, VF_EMPTY, HF_DRUM = 0x01, 0x01, 0x01
ENGINE_DRUMS = 0xFF   # sloop_state.h SLS_ENGINE_DRUMS


def adsr(atk, dec, sus, rel):
    """The 32 heights 0..63 of the ENV curve, as sloop_page.c pg_adsr makes them (ui_draw.c graph_adsr)."""
    a, d, r = 4 + atk * 50 // 127, 6 + dec * 50 // 127, 6 + rel * 60 // 127
    s = sus * 1000 // 127
    x0, x1, x3 = 6, 6 + a, 232 - r
    lv = [0] * 240

    def line(xa, ya, xb, yb):
        for x in range(xa, xb + 1):
            y = max(ya, yb) if xb == xa else ya + (yb - ya) * (x - xa) // (xb - xa)
            if 0 <= x < 240 and y > lv[x]:
                lv[x] = y

    line(x0, 0, x1, 1000)
    px, py, e = x1, 1000, 32768
    for i in range(1, d + 1):
        e = (e * (32768 - 150733 // d)) >> 15
        lvl = s + ((1000 - s) * e >> 15)
        line(px, py, x1 + i, lvl)
        px, py = x1 + i, lvl
    line(px, py, x3, s)
    px, py, e = x3, s, 32768
    for i in range(1, r + 1):
        e = (e * (32768 - 150733 // r)) >> 15
        line(px, py, x3 + i, s * e >> 15)
        px, py = x3 + i, s * e >> 15
    out, frm = [], x0
    for j in range(32):
        x, m = x0 + j * (232 - x0) // 31, 0
        while frm <= x:
            m = max(m, lv[frm])
            frm += 1
        out.append(m * 63 // 1000)
    return out


def lfo_tri():
    """Two cycles of a triangle, 32 points, 0..63 (the mockup's LFO wave)."""
    out = []
    for j in range(32):
        ph = (j % 16) / 16
        w = ph * 4 if ph < 0.25 else 2 - ph * 4 if ph < 0.75 else ph * 4 - 4
        out.append(round((w + 1) * 63 / 2))
    return out


def sends(*v):
    return [len(v)] + [x * 63 // 127 for x in v]


def pattern(mask, cur, mode, depth):
    return [mask & 0xFF, mask >> 8, cur, mode, depth]


def scale(mask, root):
    return [mask & 0xFF, mask >> 8, root]


AMIN = 0b10110101101  # A minor from A: A B C D E F G
AMIN_ABS = sum(1 << ((9 + d) % 12) for d in range(12) if (AMIN >> d) & 1)

# Each screen: button, track, flags, cards; a card: title, flags, graph, gdata, values; a value (label, text, unit) or
# None for an empty place. A card of fewer values has them first (its count is the last value given).
SCREENS = {
    "ENV": ("ENV", 0, 0, [
        ("ENV", 0, GR_CURVE, adsr(0, 60, 70, 20),
         [("ATK", "1.0", "MS"), ("DEC", "78", "MS"), ("SUS", "55", "%"), ("REL", "4.3", "MS")]),
        ("ENV DEST", 0, GR_NONE, [], [("FLT", "+68", "%"), ("PIT", "0", "%"), ("SHP", "0", "%"), ("ESYNC", "OFF", "")]),
    ]),
    "LFO": ("LFO", 0, 0, [
        ("LFO", 0, GR_CURVE, lfo_tri(),
         [("RATE", "2.21", "HZ"), ("WAVE", "TRI", ""), ("PHS", "0", ""), ("FADE", "1.0", "MS")]),
        ("LFO 2", 0, GR_CURVE, lfo_tri(), [("SYNC", "OFF", ""), ("TRIG", "NOTE", ""), ("POL", "BI", "")]),
        ("LFO DEST", 0, GR_NONE, [], [("PIT", "0", "%"), ("FLT", "+25", "%"), ("SHP", "0", "%"), ("AMP", "0", "%")]),
    ]),
    "FX": ("FX", 0, 0, [
        ("FX", 0, GR_BARS, sends(10, 0, 25, 20),
         [("DST", "8", "%"), ("CHO", "0", "%"), ("DLY", "20", "%"), ("REV", "16", "%")]),
        ("FILTER", 0, GR_NONE, [], [("FILT", "LP25", "%")]),
        ("SLICER", 0, GR_PATTERN, pattern(0x5249, 5, 1, 95),
         [("SLCR", "GATE", ""), ("PAT", "3", ""), ("RATE", "1/16", ""), ("DEPTH", "75", "%")]),
        ("INSERT", 0, GR_NONE, [],
         [("INSRT", "SOFT", ""), ("DRIVE", "50", "%"), ("TONE", "3.4", "KHZ"), ("LEVEL", "-8.0", "DB")]),
        ("INSERT 2", 0, GR_NONE, [], [("MIX", "100", "%")]),
        ("DLY", CF_GLOBAL, GR_NONE, [],
         [("TIME", "1/8", ""), ("FDBK", "50", "%"), ("COLR", "55", "%"), ("MIX", "71", "%")]),
        ("REV/CHO", CF_GLOBAL, GR_NONE, [],
         [("SIZE", "71", "%"), ("DAMP", "47", "%"), ("CRT", "0.41", "HZ"), ("CDP", "47", "%")]),
    ]),
    "SEL": ("SEL", 0, 0, [
        ("SEL", 0, GR_SCALE, scale(AMIN_ABS, 9),
         [("ROOT", "A", ""), ("SCL", "MIN", ""), ("QNT", "SNAP", ""), ("CHORD", "OFF", "")]),
        ("SEL 2", 0, GR_SCALE, scale(AMIN_ABS, 9), [("TRN", "-24", "ST"), ("STRUM", "0", ""), ("VLEAD", "OFF", "")]),
    ]),
    "EDIT": ("EDIT", 0, 0, [
        ("OSC", 0, GR_NONE, [], [("WAVE", "SAW", ""), ("DTN", "4", "CT"), ("MIX", "50", "%"), ("NOIS", "0", "%")]),
        ("FLT", 0, GR_NONE, [], [("CUT", "322", "HZ"), ("RES", "28", "%"), ("DRV", "24", "%"), ("KTR", "50", "%")]),
        ("FILTER", 0, GR_NONE, [], [("TYPE", "LP", ""), ("CUT", "322", "HZ"), ("RES", "28", "%"), ("KTR", "50", "%")]),
        ("VOICE", 0, GR_NONE, [],
         [("VCE", "MONO", ""), ("GLD", "1.0", "MS"), ("GLMOD", "RATE", ""), ("PRIO", "LAST", "")]),
        ("VOICE 2", 0, GR_NONE, [],
         [("ALLOC", "ROT", ""), ("DTUNE", "40", ""), ("PAN", "0", "%"), ("MUTE", "OFF", "")]),
    ]),
    "EDIT4": ("EDIT", 1, 0, [
        ("OPS", 0, GR_NONE, [], [("ALG", "PAT", ""), ("FB", "0", ""), ("MLVL", "0", "%"), ("MRAT", "0", "")]),
        ("PATCH", 0, GR_NONE, [], [("MEG", "0", "%"), ("VMOD", "0", ""), ("DTUN", "0", "%"), ("PTCH", "F1", "")]),
        ("VOICE", 0, GR_NONE, [],
         [("VCE", "POLY", ""), ("GLD", "1.0", "MS"), ("GLMOD", "RATE", ""), ("PRIO", "LAST", "")]),
        ("VOICE 2", 0, GR_NONE, [],
         [("ALLOC", "ROT", ""), ("DTUNE", "40", ""), ("PAN", "0", "%"), ("MUTE", "OFF", "")]),
    ]),
    "ARP": ("ARP", 0, 0, [
        ("ARP", 0, GR_NONE, [], [("MODE", "UP", ""), ("RATE", "1/16", ""), ("OCT", "1", ""), ("GATE", "50", "%")]),
        ("ARP 2", 0, GR_NONE, [], [("SWG", "0", ""), ("PROB", "100", "%"), ("HOLD", "OFF", ""), ("ORD", "NOTE", "")]),
    ]),
    "GLO": ("GLO", 0, 0, [
        ("GLOBAL", CF_GLOBAL, GR_NONE, [],
         [("BPM", "101", ""), ("SWING", "12", "%"), ("CLICK", "ON", ""), ("TUNE", "0", "CT")]),
        ("MASTER", CF_GLOBAL, GR_NONE, [],
         [("DUST", "9", "%"), ("DUCK", "16", "%"), ("FILT", "OFF", ""), ("ROLL", "1/16", "")]),
        ("DRUMS", CF_GLOBAL, GR_NONE, [], [None, ("LVL", "100", ""), ("REV", "16", ""), ("DLY", "0", "")]),
        ("TEXTURE", CF_GLOBAL, GR_NONE, [],
         [("SRC", "VINYL", ""), ("LEVEL", "50", "%"), ("TONE", "OFF", ""), ("MOVE", "31", "%")]),
        ("TEXTURE 2", CF_GLOBAL, GR_NONE, [], [("RATE", "4BAR", ""), ("WHEN", "PLAY", ""), ("DUCK", "OFF", "")]),
    ]),
    "FX6": ("FX", 3, HF_DRUM, [
        ("FILTER", 0, GR_NONE, [], [("FILT", "HP21", "%")]),
        ("SLICER", 0, GR_PATTERN, pattern(0x0F0F, 2, 2, 127),
         [("SLCR", "STUT", ""), ("PAT", "6", ""), ("RATE", "1/16", ""), ("DEPTH", "100", "%")]),
        ("INSERT", 0, GR_NONE, [],
         [("INSRT", "CRUSH", ""), ("BITS", "9", ""), ("RATE", "11K", "HZ"), ("LPF", "3.4", "KHZ")]),
        ("INSERT 2", 0, GR_NONE, [], [("MIX", "50", "%")]),
        ("DLY", CF_GLOBAL, GR_NONE, [],
         [("TIME", "1/8", ""), ("FDBK", "50", "%"), ("COLR", "55", "%"), ("MIX", "71", "%")]),
        ("REV/CHO", CF_GLOBAL, GR_NONE, [],
         [("SIZE", "71", "%"), ("DAMP", "47", "%"), ("CRT", "0.41", "HZ"), ("CDP", "47", "%")]),
    ]),
}
DEFAULT = "ENV,FX,EDIT,GLO"


def field(s, n):
    b = s.encode("ascii")[:n]
    return b + bytes(n - len(b))


def image(name):
    """The page image of screen name, as the Pi writes it."""
    btn, track, flags, cards = SCREENS[name]
    out = bytearray(HDR + CARD * len(cards))
    engine = ENGINE_DRUMS if flags & HF_DRUM else 9 if track == 1 else 0   # FM6 on track 2, else ANALOG
    out[0:6] = bytes([VER, BTN[btn], track, engine, len(cards), flags])
    for c, (title, cflags, graph, gdata, vals) in enumerate(cards):
        o = HDR + CARD * c
        out[o:o + 10] = field(title, 10)
        out[o + 10] = len(vals)
        out[o + 11] = cflags
        out[o + 12] = graph
        out[o + GDATA:o + GDATA + len(gdata)] = bytes(gdata)
        for i in range(4):
            v = o + 16 + VAL * i
            if i >= len(vals) or vals[i] is None:
                out[v + 23] = VF_EMPTY
                continue
            label, text, unit = vals[i]
            out[v:v + 12] = field(label, 12)
            out[v + 12:v + 19] = field(text, 7)
            out[v + 19:v + 23] = field(unit, 4)
    return bytes(out)


def rle(data):
    """Zero runs as 0 and their length (1..255), any other byte as itself."""
    out, i = bytearray(), 0
    while i < len(data):
        if data[i]:
            out.append(data[i])
            i += 1
            continue
        n = 0
        while i < len(data) and not data[i] and n < 255:
            n += 1
            i += 1
        out += bytes([0, n])
    return bytes(out)


def unrle(data):
    """The images of a canned stream, back."""
    out, img, i = [], bytearray(), 0
    while i < len(data):
        if data[i]:
            img.append(data[i])
            i += 1
        else:
            img += bytes(data[i + 1])
            i += 2
        if len(img) > 4 and len(img) >= HDR + CARD * img[4]:
            out.append(bytes(img))
            img = bytearray()
    return out


def render(names):
    stream = b"".join(rle(image(n)) for n in names)
    lines = ["/* SPDX-License-Identifier: GPL-3.0-only */",
             f"/* Generated by gen_canned.py: the canned page images {', '.join(names)} (the mockup m5b-sound.html), "
             "zero runs",
             " * as 0 and their length. Do not edit. */",
             "#ifndef SLOOP_CANNED_H", "#define SLOOP_CANNED_H", "#include <stdint.h>", "",
             f"#define PG_CANNED_N {len(names)}", "",
             "static const uint8_t PG_CANNED[] = {"]
    for k in range(0, len(stream), 16):
        lines.append("    " + ", ".join("0x%02X" % b for b in stream[k:k + 16]) + ",")
    lines += ["};", "", "#endif", ""]
    return "\n".join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description="canned page images for the PAGES_CANNED build")
    ap.add_argument("out")
    ap.add_argument("--screens", default=DEFAULT, help=f"comma separated, of {', '.join(SCREENS)} (default {DEFAULT})")
    args = ap.parse_args(argv)
    names = [n for n in args.screens.split(",") if n]
    bad = [n for n in names if n not in SCREENS]
    if bad or not names:
        ap.error(f"unknown screens: {', '.join(bad) or '(none)'}")
    with open(args.out, "w") as f:
        f.write(render(names))
    return 0


if __name__ == "__main__":
    sys.exit(main())
