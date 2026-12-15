#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Repackage a .sloopsong (the editor's song file) as a .nxb (the app's song file).

    song2nxb.py IN.sloopsong OUT.nxb

The layout is that of pi/src/sloop_files.h: NXB1, SONG, LOOP, the present SECA..SECD, then CRC  (CRC-32 of every
byte before it). Object 0 is the loop, objects 2..5 the sections, the order is 36 bytes. Exit 0, or exit 1 with
"song2nxb: IN: reason" on stderr and no OUT written.
"""
import base64
import binascii
import json
import os
import struct
import sys
import tempfile
import zlib

APPVER = 0x0400           # SLA_VERSION
PROJ_LEN = 3816           # NXB_PROJ_LEN
ORDER_LEN = 36            # NXB_SONG_LEN
SECTION_IDS = (2, 3, 4, 5)


class SongError(Exception):
    pass


def fnv1a(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def _chunk(tag, data):
    return tag + struct.pack("<I", len(data)) + data


def _check_project(i, d):
    if len(d) != PROJ_LEN:
        raise SongError(f"object {i}: length {len(d)}, not {PROJ_LEN}")
    if d[:8] != struct.pack("<4sI", b"6NUF", PROJ_LEN):
        raise SongError(f"object {i}: FUN6 magic")
    if struct.unpack_from("<I", d, PROJ_LEN - 4)[0] != fnv1a(d[:-4]):
        raise SongError(f"object {i}: FNV")


def _b64(what, v):
    if not isinstance(v, str):
        raise SongError(f"{what} is not a string")
    try:
        return base64.b64decode(v, validate=True)
    except (binascii.Error, ValueError):
        raise SongError(f"{what} is not base64") from None


def song_to_nxb(song):
    if not isinstance(song, dict) or song.get("format") != "sloop-song":
        raise SongError("format is not sloop-song")
    if song.get("version") != 1:
        raise SongError("version is not 1")
    objects = song.get("objects")
    if not isinstance(objects, list):
        raise SongError("objects is not a list")
    objs = {}
    for o in objects:
        if not isinstance(o, dict):
            raise SongError("an object is not a dict")
        i = o.get("id")
        if i not in (0,) + SECTION_IDS:
            raise SongError(f"object id {i} is not 0 or 2..5")
        d = _b64(f"object {i}: data", o.get("data", ""))
        if o.get("len") != len(d):
            raise SongError(f"object {i}: len {o.get('len')} is not {len(d)} bytes")
        crc = o.get("crc")
        if d and (not isinstance(crc, int) or zlib.crc32(d) != crc & 0xFFFFFFFF):
            raise SongError(f"object {i}: CRC")
        if d:
            _check_project(i, d)
        objs[i] = d
    if not objs.get(0):
        raise SongError("no object 0 (the loop)")
    order = _b64("order", song.get("order") or "")
    if len(order) != ORDER_LEN:
        raise SongError(f"order is {len(order)} bytes, not {ORDER_LEN}")
    mask = sum(1 << s for s, i in enumerate(SECTION_IDS) if objs.get(i))
    out = _chunk(b"NXB1", bytes([1, mask]) + struct.pack("<H", APPVER) + b"fm1\0\0\0\0\0" + bytes(4))
    out += _chunk(b"SONG", order) + _chunk(b"LOOP", objs[0])
    for s, i in enumerate(SECTION_IDS):
        if (mask >> s) & 1:
            out += _chunk(b"SEC" + bytes([65 + s]), objs[i])
    return out + _chunk(b"CRC ", struct.pack("<I", zlib.crc32(out)))


def main(argv):
    if len(argv) != 3:
        sys.stderr.write("usage: song2nxb.py IN.sloopsong OUT.nxb\n")
        return 2
    src, dst = argv[1], argv[2]
    try:
        with open(src, "rb") as f:
            try:
                song = json.loads(f.read())
            except ValueError:
                raise SongError("not JSON") from None
        img = song_to_nxb(song)
    except (OSError, SongError) as e:
        sys.stderr.write(f"song2nxb: {src}: {e}\n")
        return 1
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(os.path.abspath(dst)), suffix=".tmp")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(img)
        os.replace(tmp, dst)
    except OSError as e:
        if os.path.exists(tmp):
            os.unlink(tmp)
        sys.stderr.write(f"song2nxb: {src}: {e}\n")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
