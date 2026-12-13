#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The packer of a release (spec 7): the Pi loader and nextboxd appended to the app NEX as its payload.

    nbpack.py pack --nex N --bin B --loader L --fwid F --version V --out O [--comp xz|gz] [--corrupt-for-test]
    nbpack.py verify FILE [--version V] [--fwid F]

The payload (proto/nbpl.h) follows the NEX's last bank: the 128-byte header, the loader (zlib, level 9, of minify's
text, at most NBPL_S2_MAX bytes), then the binary (xz: CHECK_CRC32, one LZMA2 filter, preset 9 extreme, a 1 MiB
dictionary, no BCJ; or gzip); the file ends there. APPCRC is the CRC-32 of the NEX before the payload (zlib.crc32,
the polynomial of proto/crc32.c).

pack makes the file and then verifies it (the CLI writes nothing that does not verify): verify checks the header, the
APPCRC, the lengths up to the end of the file, that the loader decompresses and compiles, that the binary unpacks
(memlimit 2 MiB) to the header's length and SHA-256, and that the binary holds the header's version (nextboxd is built
with it: NEXTBOXD_VERSION). --corrupt-for-test flips one byte in the middle of the binary's stream after the header is
made, for the failure screen of the install (the Pi reports it damaged); its version need not be in the binary.

vercmp is the version order of the install (row 244), as proto/nbver.c nbv_cmp gives it (proto/nbver_cases.txt).
"""
import argparse
import ast
import hashlib
import lzma
import re
import sys
import zlib

import nexfile

# nbpl.h (test_nbpack checks them): the payload header
MAGIC = b"NBPL"
H_FMT, H_COMP, H_FWID, H_VER, H_S2LEN, H_ZLEN, H_BINLEN, H_APPCRC, H_SHA, HDR = 4, 5, 8, 16, 48, 52, 56, 60, 64, 128
FMT, COMP_XZ, COMP_GZ = 1, 1, 2
FWID_LEN, VER_LEN, S2_MAX = 8, 32, 4000
# the bytes of the header that hold something; the rest must be zero
USED = set(range(0, 6)) | set(range(H_FWID, H_S2LEN + 2)) | set(range(H_ZLEN, H_SHA + 32))

XZ_FILTERS = [{"id": lzma.FILTER_LZMA2, "preset": 9 | lzma.PRESET_EXTREME, "dict_size": 1 << 20}]
UNPACK_MEMLIMIT = 2 << 20
COMPS = {"xz": COMP_XZ, "gz": COMP_GZ}

FWID_RE = re.compile(r"[A-Za-z0-9_]{1,8}", re.ASCII)
VER_RE = re.compile(r"[A-Za-z0-9._-]{1,32}", re.ASCII)
ORDER_RE = re.compile(r"v([0-9]+)\.([0-9]+)\.([0-9]+)(?:-([0-9]+)-g[0-9a-f]+)?(?:-dirty)?", re.ASCII)


def check_fwid(fwid):
    if not isinstance(fwid, str) or not FWID_RE.fullmatch(fwid):
        raise ValueError("firmware id %r is not [A-Za-z0-9_]{1,8}" % (fwid,))


def check_version(version):
    if not isinstance(version, str) or not VER_RE.fullmatch(version):
        raise ValueError("version %r is not [A-Za-z0-9._-]{1,32}" % (version,))
    if ".." in version:
        raise ValueError("version %r holds '..' (AlpineNext's persist skips such paths)" % (version,))


def minify(src):
    """The loader as it travels: docstrings dropped (comments go with the parse), then ast.unparse."""
    tree = ast.parse(src)
    for node in ast.walk(tree):
        body = getattr(node, "body", None)
        if (isinstance(body, list) and body and isinstance(body[0], ast.Expr)
                and isinstance(body[0].value, ast.Constant) and isinstance(body[0].value.value, str)):
            node.body = body[1:] or [ast.Pass()]
    return ast.unparse(tree)


def loader_blob(src):
    """zlib, level 9, of minify(src); refused over NBPL_S2_MAX bytes."""
    blob = zlib.compress(minify(src).encode(), 9)
    if len(blob) > S2_MAX:
        raise ValueError("the loader is %d bytes compressed, over %d (NBPL_S2_MAX)" % (len(blob), S2_MAX))
    return blob


def compress(binary, comp):
    if comp == COMP_XZ:
        return lzma.compress(binary, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32, filters=XZ_FILTERS)
    if comp == COMP_GZ:
        o = zlib.compressobj(9, zlib.DEFLATED, 31)
        return o.compress(binary) + o.flush()
    raise ValueError("unknown compression %r" % (comp,))


def build_payload(binary, loader, fwid, version, appcrc, comp=COMP_XZ):
    """The payload: the header, `loader` (already compressed, loader_blob), the compressed binary."""
    check_fwid(fwid)
    check_version(version)
    if len(loader) > S2_MAX:
        raise ValueError("the loader is %d bytes, over %d (NBPL_S2_MAX)" % (len(loader), S2_MAX))
    z = compress(binary, comp)
    h = bytearray(HDR)
    h[0:4] = MAGIC
    h[H_FMT] = FMT
    h[H_COMP] = comp
    h[H_FWID:H_FWID + len(fwid)] = fwid.encode()
    h[H_VER:H_VER + len(version)] = version.encode()
    h[H_S2LEN:H_S2LEN + 2] = len(loader).to_bytes(2, "little")
    h[H_ZLEN:H_ZLEN + 4] = len(z).to_bytes(4, "little")
    h[H_BINLEN:H_BINLEN + 4] = len(binary).to_bytes(4, "little")
    h[H_APPCRC:H_APPCRC + 4] = (appcrc & 0xFFFFFFFF).to_bytes(4, "little")
    h[H_SHA:H_SHA + 32] = hashlib.sha256(binary).digest()
    return bytes(h) + loader + z


def pack(nex, binary, loader_src, fwid, version, comp=COMP_XZ):
    """The release file: the NEX (no loading screen or palette, nothing after its banks) and its payload."""
    check_fwid(fwid)
    check_version(version)
    n = nexfile.NexFile.parse(nex)
    if n.flags:
        raise ValueError("the NEX has loading screen flags 0x%02X (a palette or a screen): its banks must come first"
                         % n.flags)
    if n.payload_offset != len(nex):
        raise ValueError("the NEX has %d bytes after its banks (packed already?)" % (len(nex) - n.payload_offset))
    return bytes(nex) + build_payload(binary, loader_blob(loader_src), fwid, version, zlib.crc32(nex), comp)


def _field(h, at, size, what, pattern):
    raw = h[at:at + size]
    text = raw.rstrip(b"\0")
    if b"\0" in text:
        raise ValueError("the %s field has a NUL inside" % what)
    try:
        s = text.decode("ascii")
    except UnicodeDecodeError:
        raise ValueError("the %s is not ASCII" % what) from None
    if not pattern.fullmatch(s):
        raise ValueError("the %s %r is not %s" % (what, s, pattern.pattern))
    return s


def _unpack(z, comp):
    if comp == COMP_XZ:
        if z[:8] != b"\xFD7zXZ\x00\x00\x01":
            raise ValueError("the xz stream does not start with an xz header with the CRC32 check")
        d = lzma.LZMADecompressor(format=lzma.FORMAT_XZ, memlimit=UNPACK_MEMLIMIT)
        try:
            b = d.decompress(z)
        except lzma.LZMAError as e:
            raise ValueError("the xz stream is damaged: %s" % e) from None
        what = "xz"
    else:
        d = zlib.decompressobj(31)
        try:
            b = d.decompress(z) + d.flush()
        except zlib.error as e:
            raise ValueError("the gzip stream is damaged: %s" % e) from None
        what = "gzip"
    if not d.eof or d.unused_data:
        raise ValueError("the %s stream does not end where the file ends" % what)
    return b


def verify(data, version=None, fwid=None, binary_version=True):
    """Checks a packed file; returns its fields, or raises ValueError naming the first fault. binary_version=False:
    the binary need not hold the header's version (the --corrupt-for-test file, whose version is made up)."""
    data = bytes(data)
    n = nexfile.NexFile.parse(data)
    off = n.payload_offset
    h = data[off:off + HDR]
    if len(h) < HDR:
        raise ValueError("no payload after the banks (%d bytes there)" % len(h))
    if h[:4] != MAGIC:
        raise ValueError("no NBPL payload header after the banks")
    if h[H_FMT] != FMT:
        raise ValueError("unknown payload format %d" % h[H_FMT])
    if h[H_COMP] not in (COMP_XZ, COMP_GZ):
        raise ValueError("unknown compression %d" % h[H_COMP])
    bad = [i for i in range(HDR) if i not in USED and h[i]]
    if bad:
        raise ValueError("the payload header has bytes that must be zero at %s" % bad[:8])
    fw = _field(h, H_FWID, FWID_LEN, "firmware id", FWID_RE)
    ver = _field(h, H_VER, VER_LEN, "version", VER_RE)
    check_version(ver)
    if fwid is not None and fw != fwid:
        raise ValueError("the firmware id is %r, not %r" % (fw, fwid))
    if version is not None and ver != version:
        raise ValueError("the version is %r, not %r" % (ver, version))
    s2len = int.from_bytes(h[H_S2LEN:H_S2LEN + 2], "little")
    zlen = int.from_bytes(h[H_ZLEN:H_ZLEN + 4], "little")
    binlen = int.from_bytes(h[H_BINLEN:H_BINLEN + 4], "little")
    appcrc = int.from_bytes(h[H_APPCRC:H_APPCRC + 4], "little")
    if s2len > S2_MAX:
        raise ValueError("the loader length %d is over %d (NBPL_S2_MAX)" % (s2len, S2_MAX))
    end = off + HDR + s2len + zlen
    if end != len(data):
        raise ValueError("the lengths end the payload at %d, the file ends at %d" % (end, len(data)))
    if zlib.crc32(data[:off]) != appcrc:
        raise ValueError("APPCRC 0x%08X is not the CRC-32 of the app banks (0x%08X)" % (appcrc, zlib.crc32(data[:off])))
    d = zlib.decompressobj()
    try:
        text = d.decompress(data[off + HDR:off + HDR + s2len])
    except zlib.error as e:
        raise ValueError("the loader does not decompress: %s" % e) from None
    if not d.eof or d.unused_data:
        raise ValueError("the loader's zlib stream does not end at its length")
    try:
        compile(text, "nbboot", "exec")
    except (SyntaxError, ValueError) as e:
        raise ValueError("the loader does not compile: %s" % e) from None
    b = _unpack(data[off + HDR + s2len:end], h[H_COMP])
    if len(b) != binlen:
        raise ValueError("the binary unpacks to %d bytes, the header says %d" % (len(b), binlen))
    sha = hashlib.sha256(b).digest()
    if sha != h[H_SHA:H_SHA + 32]:
        raise ValueError("the binary's SHA-256 is not the header's")
    if binary_version and ver.encode() not in b:
        raise ValueError("the binary does not hold its version %r (NEXTBOXD_VERSION)" % ver)
    return {"fwid": fw, "version": ver, "comp": "xz" if h[H_COMP] == COMP_XZ else "gz", "payload_offset": off,
            "appcrc": appcrc, "s2len": s2len, "loader_len": len(text), "zlen": zlen, "binlen": binlen,
            "sha256": sha.hex(), "size": len(data)}


def corrupt(data):
    """The file with one byte in the middle of the binary's stream flipped; the header as made."""
    data = bytearray(data)
    off = nexfile.NexFile.parse(bytes(data)).payload_offset
    h = data[off:off + HDR]
    s2len = int.from_bytes(h[H_S2LEN:H_S2LEN + 2], "little")
    zlen = int.from_bytes(h[H_ZLEN:H_ZLEN + 4], "little")
    data[off + HDR + s2len + zlen // 2] ^= 0xFF
    return bytes(data)


def _key(v):
    """The order key (X, Y, Z, N) of a version, None when it does not parse. As nbv_cmp: at most VER_LEN
    characters are read."""
    m = ORDER_RE.fullmatch(v[:VER_LEN])
    if not m:
        return None
    k = tuple(int(g or 0) for g in m.groups())
    return k if max(k) <= 65535 else None


def vercmp(a, b):
    """The order of a download `a` against the installed `b`: "lower", "same", "higher" or "unknown"."""
    ka, kb = _key(a), _key(b)
    if ka is None or kb is None:
        return "unknown"
    return "lower" if ka < kb else "higher" if ka > kb else "same"


def _read(path, mode="rb"):
    with open(path, mode) as f:
        return f.read()


def main(argv=None):
    ap = argparse.ArgumentParser(prog="nbpack.py", description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pack", help="make a release file")
    p.add_argument("--nex", required=True)
    p.add_argument("--bin", required=True)
    p.add_argument("--loader", required=True)
    p.add_argument("--fwid", required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--comp", choices=sorted(COMPS), default="xz")
    p.add_argument("--corrupt-for-test", action="store_true")
    v = sub.add_parser("verify", help="check a release file")
    v.add_argument("file")
    v.add_argument("--version")
    v.add_argument("--fwid")
    a = ap.parse_args(argv)
    try:
        if a.cmd == "pack":
            out = pack(_read(a.nex), _read(a.bin), _read(a.loader, "r"), a.fwid, a.version, COMPS[a.comp])
            info = verify(out, a.version, a.fwid, binary_version=not a.corrupt_for_test)
            if a.corrupt_for_test:
                out = corrupt(out)
            with open(a.out, "wb") as f:
                f.write(out)
            print("%s: %d bytes: app %d, header %d, loader %d (%d as text), %s %d (nextboxd %d)%s"
                  % (a.out, len(out), info["payload_offset"], HDR, info["s2len"], info["loader_len"], a.comp,
                     info["zlen"], info["binlen"], ", CORRUPTED FOR TEST" if a.corrupt_for_test else ""))
        else:
            info = verify(_read(a.file), a.version, a.fwid)
            print("%s: ok: %s %s, %s, %d bytes, nextboxd %d bytes, sha256 %s"
                  % (a.file, info["fwid"], info["version"], info["comp"], info["size"], info["binlen"],
                     info["sha256"]))
    except (OSError, ValueError) as e:
        print("nbpack %s: %s" % (a.cmd, e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
