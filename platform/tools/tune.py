#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make tune FILE=song.mid: plays a Standard MIDI File on the app's four tracks, run on the Pi.

The notes go into the NBNX event ring on time, as the Z80 writes a key (smoke.push_event: entry, then head, CPU
paused), so nextboxd plays them as if they were played on the Next's keys. MIDI channels map to tracks 0..3:

  - by default the drum channel (10) goes to the drum track (--drums, 3) and the three busiest other channels to
    the other tracks, busiest first; the remaining channels are left out;
  - --map 1:0,2:1,10:3 sets it by hand (MIDI channels 1..16, tracks 0..3).

--list prints the channels with their note counts and the map, and plays nothing (it needs no Pi, so it also runs
on the Mac: python3 platform/tools/tune.py --list song.mid). --transpose moves the melodic tracks (not the drums),
--speed scales the tempo, --start and --length cut a part (in seconds of the file). Ctrl-C stops and lets every
held note go.

A note-on of a note the track already holds is sent as note-off then note-on, so a track never holds a note twice.
Formats 0 and 1 are read; SMPTE time division and format 2 are refused.

SAFETY: as with smoke, nobody plays keys on the Next while a tune plays: the app's keyboard interrupt is the
ring's other writer.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "nxdev"))
import pidbg  # noqa: E402
import smoke  # noqa: E402

DEFAULT_TEMPO = 500000   # microseconds per quarter note (120 BPM) until a tempo event
DRUM_CHANNEL = 9         # MIDI channel 10, counted from 0
TRACKS = 4
DATA_LEN = {0x80: 2, 0x90: 2, 0xA0: 2, 0xB0: 2, 0xC0: 1, 0xD0: 1, 0xE0: 2}


class MidiError(Exception):
    pass


def _vlq(data, i):
    v = 0
    for _ in range(4):
        if i >= len(data):
            raise MidiError("file ends inside a variable-length number")
        b = data[i]
        i += 1
        v = v << 7 | b & 0x7F
        if not b & 0x80:
            return v, i
    raise MidiError("variable-length number longer than 4 bytes")


def _track(data):
    """One MTrk chunk as a list of (tick, 'on' or 'off', channel, note, velocity) and (tick, 'tempo', us, 0); a
    note-on of velocity 0 is an 'off'."""
    out, tick, i, status = [], 0, 0, 0
    while i < len(data):
        delta, i = _vlq(data, i)
        tick += delta
        if i >= len(data):
            raise MidiError("file ends after a delta time")
        b = data[i]
        if b == 0xFF:                                   # meta: type, length, data
            if i + 1 >= len(data):
                raise MidiError("file ends inside a meta event")
            kind = data[i + 1]
            n, j = _vlq(data, i + 2)
            if kind == 0x51 and n == 3:
                out.append((tick, "tempo", int.from_bytes(data[j:j + 3], "big"), 0))
            if kind == 0x2F:
                break
            i = j + n
            continue
        if b in (0xF0, 0xF7):                           # sysex: length, data
            n, j = _vlq(data, i + 1)
            i = j + n
            continue
        if b & 0x80:
            status = b
            i += 1
        elif not status:
            raise MidiError("data byte 0x%02X with no running status" % b)
        kind, ch = status & 0xF0, status & 0x0F
        if kind not in DATA_LEN:
            raise MidiError("unknown status byte 0x%02X" % status)
        d = data[i:i + DATA_LEN[kind]]
        if len(d) < DATA_LEN[kind]:
            raise MidiError("file ends inside an event")
        i += DATA_LEN[kind]
        if kind == 0x90 and d[1]:
            out.append((tick, "on", ch, d[0], d[1]))
        elif kind in (0x80, 0x90):
            out.append((tick, "off", ch, d[0], 0))
    return out


def parse(data):
    """A Standard MIDI File as (division, [track events]); see _track for the events."""
    if data[:4] != b"MThd" or len(data) < 14:
        raise MidiError("not a Standard MIDI File (no MThd header)")
    hlen = int.from_bytes(data[4:8], "big")
    fmt, ntrks, division = (int.from_bytes(data[8 + 2 * k:10 + 2 * k], "big") for k in range(3))
    if fmt == 2:
        raise MidiError("format 2 (independent sequences) is not supported")
    if division & 0x8000:
        raise MidiError("SMPTE time division is not supported")
    if not division:
        raise MidiError("time division 0")
    tracks, i = [], 8 + hlen
    while i + 8 <= len(data) and len(tracks) < ntrks:
        cid, n = data[i:i + 4], int.from_bytes(data[i + 4:i + 8], "big")
        if cid == b"MTrk":
            tracks.append(_track(data[i + 8:i + 8 + n]))
        i += 8 + n
    return division, tracks


def timeline(division, tracks):
    """All notes in time order as (seconds, channel, note, velocity), velocity 0 a note-off; the tempo map of
    every track applies (format 1 keeps it in the first track)."""
    merged = sorted(((ev[0], k, n, ev) for k, t in enumerate(tracks) for n, ev in enumerate(t)),
                    key=lambda x: x[:3])
    out, tempo, last_tick, secs = [], DEFAULT_TEMPO, 0, 0.0
    for tick, _, _, ev in merged:
        secs += (tick - last_tick) * tempo / division / 1e6
        last_tick = tick
        if ev[1] == "tempo":
            tempo = ev[2]
        else:
            out.append((secs, ev[2], ev[3], ev[4] if ev[1] == "on" else 0))
    return out


def counts(notes):
    """Note-ons per MIDI channel (0..15)."""
    c = {}
    for _, ch, _, vel in notes:
        if vel:
            c[ch] = c.get(ch, 0) + 1
    return c


def auto_map(c, drums=3):
    """Channel -> track: the drum channel to `drums`, the busiest other channels to the other tracks."""
    m = {DRUM_CHANNEL: drums} if DRUM_CHANNEL in c else {}
    free = [t for t in range(TRACKS) if t != drums]
    melodic = sorted((ch for ch in c if ch != DRUM_CHANNEL), key=lambda ch: (-c[ch], ch))
    m.update(zip(melodic, free, strict=False))
    return m


def parse_map(text):
    """'1:0,2:1,10:3' (MIDI channels 1..16 : tracks 0..3) as {channel 0..15: track}."""
    m = {}
    for item in text.split(","):
        ch, sep, tr = item.partition(":")
        try:
            ch, tr = int(ch), int(tr)
        except ValueError:
            raise MidiError("bad --map item %r: use channel:track, e.g. 10:3" % item) from None
        if not sep or not 1 <= ch <= 16 or not 0 <= tr < TRACKS:
            raise MidiError("bad --map item %r: channels 1..16, tracks 0..%d" % (item, TRACKS - 1))
        m[ch - 1] = tr
    return m


def schedule(notes, chmap, drums=3, transpose=0, speed=1.0, start=0.0, length=None):
    """The ring events as (seconds from the start, status, note, velocity), in time order. Notes before `start`
    are left out; at `start + length` every held note is let go and the rest is left out."""
    end = None if length is None else start + length
    held, out = set(), []

    def emit(t, kind, track, note, vel):
        out.append(((t - start) / speed, kind | track, note, vel))

    for t, ch, note, vel in notes:
        if ch not in chmap or t < start:
            continue
        if end is not None and t >= end:
            break
        track = chmap[ch]
        n = note if track == drums else note + transpose
        if not 0 <= n <= 127:
            continue
        key = (track, n)
        if vel:
            if key in held:
                emit(t, smoke.EV_OFF, track, n, 0)
            held.add(key)
            emit(t, smoke.EV_ON, track, n, min(vel, 127))
        elif key in held:
            held.discard(key)
            emit(t, smoke.EV_OFF, track, n, 0)
    stop = end if end is not None else (out[-1][0] * speed + start if out else start)
    for track, n in sorted(held):
        emit(stop, smoke.EV_OFF, track, n, 0)
    return out


def play(dbg, page, events, sleep, clock):
    """Write the events into the ring, each at its time from now; Ctrl-C (KeyboardInterrupt) lets every held note
    go, then raises again."""
    held = set()
    t0 = clock()
    try:
        for t, status, note, vel in events:
            wait = t0 + t - clock()
            if wait > 0:
                sleep(wait)
            smoke.push_event(dbg, page, status, note, vel, sleep)
            if status & 0xF0 == smoke.EV_ON:
                held.add((status & 0x0F, note))
            else:
                held.discard((status & 0x0F, note))
    except KeyboardInterrupt:
        for track, note in sorted(held):
            smoke.push_event(dbg, page, smoke.EV_OFF | track, note, 0, lambda s: None)
        raise


def describe(c, chmap, events, out):
    for ch in sorted(c):
        tr = chmap.get(ch)
        print("  channel %2d: %5d notes -> %s" % (ch + 1, c[ch], "left out" if tr is None else "track %d" % tr),
              file=out)
    secs = events[-1][0] if events else 0.0
    print("tune: %d events, %.1f s" % (len(events), secs), file=out, flush=True)


def main(argv=None, dbg=None, out=None, sleep=time.sleep, clock=time.monotonic):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="tune", description=__doc__.split("\n\n")[0])
    ap.add_argument("file", help="a Standard MIDI File (.mid)")
    ap.add_argument("--map", help="channel:track list, MIDI channels 1..16, e.g. 1:0,2:1,10:3")
    ap.add_argument("--drums", type=int, default=3, choices=range(TRACKS), help="the drum track (default 3)")
    ap.add_argument("--transpose", type=int, default=0, help="semitones for the melodic tracks")
    ap.add_argument("--speed", type=float, default=1.0, help="tempo factor, 2 = twice as fast")
    ap.add_argument("--start", type=float, default=0.0, help="start at this second of the file")
    ap.add_argument("--length", type=float, help="play this many seconds of the file")
    ap.add_argument("--list", action="store_true", help="print the channels and the map, play nothing")
    ap.add_argument("--sock", default=smoke.STATS_SOCK, help="nextboxd's stats socket")
    args = ap.parse_args(argv)
    if args.speed <= 0:
        ap.error("--speed must be above 0")
    try:
        with open(args.file, "rb") as f:
            notes = timeline(*parse(f.read()))
        c = counts(notes)
        chmap = parse_map(args.map) if args.map else auto_map(c, args.drums)
        events = schedule(notes, chmap, args.drums, args.transpose, args.speed, args.start, args.length)
        describe(c, chmap, events, out)
        if args.list:
            return 0
        if not events:
            print("tune: nothing to play", file=out)
            return 1
        before = smoke.read_stats(args.sock)
        if before.get("attached") != 1:
            raise smoke.SmokeError("nextboxd is not attached: start the app first")
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        page = smoke.find_mailbox(dbg, before)
        print("tune: playing on page %d; Ctrl-C stops" % page, file=out, flush=True)
        try:
            play(dbg, page, events, sleep, clock)
        except KeyboardInterrupt:
            print("tune: stopped", file=out)
            return 130
        after = smoke.read_stats(args.sock)
        print("tune: done (events %d -> %d, xruns=%d, ev_dropped=%d)" % (
            before.get("events", 0), after.get("events", 0), after.get("xruns", 0), after.get("ev_dropped", 0)),
            file=out)
        return 0
    except OSError as e:
        print("tune: %s" % e, file=out)
        return 1
    except (MidiError, smoke.SmokeError, pidbg.PiDbgError) as e:
        print("tune FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
