#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate sloop_canned.h: canned page images (proto/sloop_page.h) for the PAGES_CANNED build of the Next app.

usage: gen_canned.py OUT [--screens ENVLFO,FX,EDIT,GLO]

The images hold the values of the mockups firmware/sloop/docs/mockups/m5b-sound.html and m5b-pages-o2.html (track 1,
ANALOG's MONO BASS), with the widths of each value the Pi sends, so the card screen (next/pages.c) can be compared with
them on the KS3 without the Pi (owner checkpoints O1 and O2 of plan 5b). The screens of O2: ENVLFO (ENV + LFO), SELARP
(SEL + ARP), FX, EDIT (ANALOG), EDIT4 (FM6 on track 2), GLO, FX6 (the drum track). The graphs are numbers as the Pi
makes them: the ENV curve as sloop_page.c pg_adsr makes it from the mockup's ATK DEC SUS REL, the sends and the
slicer pattern of the mockup.

The header holds PG_CANNED_N and PG_CANNED: the images one after the other, each a run of zeros written as 0 and its
length (1..255), any other byte as itself (a decoder knows the length of an image from its header: 8 + 144 x the
card count). No apostrophes in the output (z88dk).
"""
import argparse
import sys

VER, HDR, CARD, VAL, GDATA = 1, 8, 144, 24, 112
BTN = {"ENV": 0, "LFO": 1, "FX": 2, "SEL": 3, "EDIT": 4, "ARP": 5, "GLO": 6, "HOME": 7}
GR_NONE, GR_CURVE, GR_BARS, GR_PATTERN, GR_SCALE = 0, 1, 2, 3, 4
CF_GLOBAL, CF_JOIN, VF_EMPTY, HF_DRUM = 0x01, 0x02, 0x01, 0x01
VF_TMAX_SHIFT, VF_UMAX_SHIFT = 2, 5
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

# Each screen: button (the screen, SLG_H_BTN), track, flags, cards; a card: title, flags, graph, gdata, values; a value
# (label, text, unit) or None for an empty place. A card of fewer values has them first (its count is the last value
# given). The family of a card (SLG_C_FAM) is the button of the screen, or the second family of a screen of two (FAM2:
# LFO, ARP) from the card that names it on; a card continues the one before (SLG_CF_JOIN) as the Pi says (JOIN).
ENV_CARDS = [
    ("ENV", 0, GR_CURVE, adsr(0, 60, 70, 20),
     [("ATK", "1.0", "MS"), ("DEC", "78", "MS"), ("SUS", "55", "%"), ("REL", "4.3", "MS")]),
    ("ENV DEST", 0, GR_NONE, [], [("FLT", "+68", "%"), ("PIT", "0", "%"), ("SHP", "0", "%"), ("ESYNC", "OFF", "")]),
]
LFO_CARDS = [
    ("LFO", 0, GR_CURVE, lfo_tri(),
     [("RATE", "2.21", "HZ"), ("WAVE", "TRI", ""), ("PHS", "0", ""), ("FADE", "1.0", "MS")]),
    ("LFO 2", 0, GR_CURVE, lfo_tri(), [("SYNC", "OFF", ""), ("TRIG", "NOTE", ""), ("POL", "BI", "")]),
    ("LFO DEST", 0, GR_NONE, [], [("PIT", "0", "%"), ("FLT", "+25", "%"), ("SHP", "0", "%"), ("AMP", "0", "%")]),
]
SEL_CARDS = [
    ("SEL", 0, GR_SCALE, scale(AMIN_ABS, 9),
     [("ROOT", "A", ""), ("SCL", "MIN", ""), ("QNT", "SNAP", ""), ("CHORD", "OFF", "")]),
    ("SEL 2", 0, GR_SCALE, scale(AMIN_ABS, 9), [("TRN", "-24", "ST"), ("STRUM", "0", ""), ("VLEAD", "OFF", "")]),
]
ARP_CARDS = [
    ("ARP", 0, GR_NONE, [], [("MODE", "UP", ""), ("RATE", "1/16", ""), ("OCT", "1", ""), ("GATE", "50", "%")]),
    ("ARP 2", 0, GR_NONE, [], [("SWG", "0", ""), ("PROB", "100", "%"), ("HOLD", "OFF", ""), ("ORD", "NOTE", "")]),
]
FX_SONG = [
    ("DLY", CF_GLOBAL, GR_NONE, [],
     [("TIME", "1/8", ""), ("FDBK", "50", "%"), ("COLR", "55", "%"), ("MIX", "71", "%")]),
    ("REV/CHO", CF_GLOBAL, GR_NONE, [],
     [("SIZE", "71", "%"), ("DAMP", "47", "%"), ("CRT", "0.41", "HZ"), ("CDP", "47", "%")]),
]
VOICE_CARDS = [
    ("VOICE", 0, GR_NONE, [], [("VCE", "MONO", ""), ("GLD", "1.0", "MS"), ("GLMOD", "RATE", ""), ("PRIO", "LAST", "")]),
    ("VOICE 2", 0, GR_NONE, [], [("ALLOC", "ROT", ""), ("DTUNE", "40", ""), ("PAN", "0", "%"), ("MUTE", "OFF", "")]),
]
SCREENS = {
    "ENVLFO": ("ENV", 0, 0, ENV_CARDS + LFO_CARDS),
    "SELARP": ("SEL", 0, 0, SEL_CARDS + ARP_CARDS),
    "FX": ("FX", 0, 0, [
        ("FX", 0, GR_BARS, sends(10, 0, 25, 20),
         [("DST", "8", "%"), ("CHO", "0", "%"), ("DLY", "20", "%"), ("REV", "16", "%")]),
        ("FILTER", 0, GR_NONE, [], [("FILT", "LP25", "%")]),
        ("SLICER", 0, GR_PATTERN, pattern(0x5249, 5, 1, 95),
         [("SLCR", "GATE", ""), ("PAT", "3", ""), ("RATE", "1/16", ""), ("DEPTH", "75", "%")]),
        ("INSERT", 0, GR_NONE, [],
         [("INSRT", "SOFT", ""), ("DRIVE", "50", "%"), ("TONE", "3.4", "KHZ"), ("LEVEL", "-8.0", "DB")]),
        ("INSERT 2", 0, GR_NONE, [], [("MIX", "100", "%")]),
    ] + FX_SONG),
    "EDIT": ("EDIT", 0, 0, [
        ("OSC", 0, GR_NONE, [], [("WAVE", "SAW", ""), ("DTN", "4", "CT"), ("MIX", "50", "%"), ("NOIS", "0", "%")]),
        ("FLT", 0, GR_NONE, [], [("CUT", "322", "HZ"), ("RES", "28", "%"), ("DRV", "24", "%"), ("KTR", "50", "%")]),
        ("FILTER", 0, GR_NONE, [], [("TYPE", "LP", ""), ("CUT", "322", "HZ"), ("RES", "28", "%"), ("KTR", "50", "%")]),
    ] + VOICE_CARDS),
    "EDIT4": ("EDIT", 1, 0, [
        ("OPS", 0, GR_NONE, [], [("ALG", "PAT", ""), ("FB", "0", ""), ("MLVL", "0", "%"), ("MRAT", "0", "")]),
        ("PATCH", 0, GR_NONE, [], [("MEG", "0", "%"), ("VMOD", "0", ""), ("DTUN", "0", "%"), ("PTCH", "F1", "")]),
        ("VOICE", 0, GR_NONE, [],
         [("VCE", "POLY", ""), ("GLD", "1.0", "MS"), ("GLMOD", "RATE", ""), ("PRIO", "LAST", "")]),
        VOICE_CARDS[1],
    ]),
    "GLO": ("GLO", 0, 0, [
        ("GLOBAL", CF_GLOBAL, GR_NONE, [],
         [("BPM", "101", "BPM"), ("SWING", "12", ""), ("CLICK", "ON", ""), ("TUNE", "0", "")]),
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
    ] + FX_SONG),
}
FAM2 = {"LFO": "LFO", "ARP": "ARP"}
JOIN = {("ENV", "ENV DEST"), ("LFO", "LFO 2"), ("INSERT", "INSERT 2"), ("SEL", "SEL 2"), ("VOICE", "VOICE 2"),
        ("TEXTURE", "TEXTURE 2"), ("ARP", "ARP 2")}
# The widest text and unit of each value (SLG_VF_TMAX, UMAX) as the Pi sends them (sloop_page.c pg_widths, over the
# range of its descriptor), by card and label; INSERT by its type (SOFT, CRUSH)
WIDTHS = {
    "ENV": {"ATK": (4, 2), "DEC": (4, 2), "SUS": (3, 1), "REL": (4, 2)},
    "ENV DEST": {"FLT": (4, 1), "PIT": (4, 1), "SHP": (4, 1), "ESYNC": (3, 0)},
    "LFO": {"RATE": (4, 2), "WAVE": (3, 0), "PHS": (3, 0), "FADE": (4, 2)},
    "LFO 2": {"SYNC": (4, 0), "TRIG": (4, 0), "POL": (3, 0)},
    "LFO DEST": {"PIT": (4, 1), "FLT": (4, 1), "SHP": (4, 1), "AMP": (3, 1)},
    "SEL": {"ROOT": (2, 0), "SCL": (5, 0), "QNT": (5, 0), "CHORD": (5, 0)},
    "SEL 2": {"TRN": (3, 2), "STRUM": (3, 0), "VLEAD": (3, 0)},
    "ARP": {"MODE": (5, 0), "RATE": (4, 0), "OCT": (1, 0), "GATE": (3, 1)},
    "ARP 2": {"SWG": (3, 0), "PROB": (3, 1), "HOLD": (3, 0), "ORD": (4, 0)},
    "FX": {"DST": (3, 1), "CHO": (3, 1), "DLY": (3, 1), "REV": (3, 1)},
    "FILTER": {"FILT": (5, 1), "TYPE": (2, 0), "CUT": (3, 3), "RES": (3, 1), "KTR": (3, 1)},
    "SLICER": {"SLCR": (4, 0), "PAT": (2, 0), "RATE": (4, 0), "DEPTH": (3, 1)},
    "INSERT": {"INSRT": (5, 0), "DRIVE": (3, 1), "TONE": (3, 3), "LEVEL": (4, 2), "BITS": (2, 0), "RATE": (4, 2),
               "LPF": (3, 3)},
    "INSERT 2": {"MIX": (3, 1)},
    "DLY": {"TIME": (5, 0), "FDBK": (3, 1), "COLR": (3, 1), "MIX": (3, 1)},
    "REV/CHO": {"SIZE": (3, 1), "DAMP": (3, 1), "CRT": (4, 2), "CDP": (3, 1)},
    "OSC": {"WAVE": (3, 0), "DTN": (3, 2), "MIX": (3, 1), "NOIS": (3, 1)},
    "FLT": {"CUT": (3, 3), "RES": (3, 1), "DRV": (3, 1), "KTR": (3, 1)},
    "VOICE": {"VCE": (4, 0), "GLD": (4, 2), "GLMOD": (4, 0), "PRIO": (4, 0)},
    "VOICE 2": {"ALLOC": (5, 0), "DTUNE": (3, 0), "PAN": (4, 1), "MUTE": (3, 0)},
    "OPS": {"ALG": (3, 0), "FB": (2, 0), "MLVL": (4, 1), "MRAT": (3, 0)},
    "PATCH": {"MEG": (4, 1), "VMOD": (2, 0), "DTUN": (3, 1), "PTCH": (3, 0)},
    "GLOBAL": {"BPM": (3, 3), "SWING": (3, 0), "CLICK": (3, 0), "TUNE": (3, 0)},
    "MASTER": {"DUST": (3, 1), "DUCK": (3, 1), "FILT": (5, 1), "ROLL": (4, 0)},
    "DRUMS": {"LVL": (3, 0), "REV": (3, 0), "DLY": (3, 0)},
    "TEXTURE": {"SRC": (5, 0), "LEVEL": (3, 1), "TONE": (5, 1), "MOVE": (3, 1)},
    "TEXTURE 2": {"RATE": (5, 0), "WHEN": (5, 0), "DUCK": (3, 0)},
}
DEFAULT = "ENVLFO,FX,EDIT,GLO"


def field(s, n):
    b = s.encode("ascii")[:n]
    return b + bytes(n - len(b))


def image(name):
    """The page image of screen name, as the Pi writes it."""
    btn, track, flags, cards = SCREENS[name]
    out = bytearray(HDR + CARD * len(cards))
    engine = ENGINE_DRUMS if flags & HF_DRUM else 9 if track == 1 else 0   # FM6 on track 2, else ANALOG
    out[0:6] = bytes([VER, BTN[btn], track, engine, len(cards), flags])
    fam = BTN[btn]
    for c, (title, cflags, graph, gdata, vals) in enumerate(cards):
        o = HDR + CARD * c
        fam = BTN[FAM2[title]] if title in FAM2 else fam
        join = c > 0 and (cards[c - 1][0], title) in JOIN
        out[o:o + 10] = field(title, 10)
        out[o + 10] = len(vals)
        out[o + 11] = cflags | (CF_JOIN if join else 0)
        out[o + 12] = graph
        out[o + 13] = fam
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
            tm, um = WIDTHS[title][label]
            out[v + 23] = tm << VF_TMAX_SHIFT | um << VF_UMAX_SHIFT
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
             f"/* Generated by gen_canned.py: the canned page images {', '.join(names)} (the mockups of m5b), "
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
