#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Probe ZEsarUX's ZRCP (remote command protocol) for what Plan 2's zrcp back-end needs.

Start ZEsarUX first, e.g.
  /Applications/zesarux.app/Contents/MacOS/zesarux --noconfigfile --machine TBBlue \
      --vo null --ao null --enable-remoteprotocol
then: python3 tools/spikes/zrcp_probe.py [host] [port]

Prints one yes/no line per capability with the exact command strings used.
Numbers: ZRCP takes decimal or a trailing H for hex ("130000H"); a 0x prefix is NOT
understood (it silently parses as 0), so every address here is written NNNNH.
"""
import socket
import sys

PROMPT = b"command> "


class Zrcp:
    def __init__(self, host="127.0.0.1", port=10000):
        self.s = socket.create_connection((host, port), timeout=5)
        self._read()  # banner + first prompt

    def _read(self):
        buf = b""
        while not buf.endswith(PROMPT):
            d = self.s.recv(65536)
            if not d:
                break
            buf += d
        return buf

    def cmd(self, text):
        self.s.sendall(text.encode() + b"\n")
        out = self._read().decode(errors="replace")
        if out.endswith("command> "):
            out = out[:-len("command> ")]
        return out.strip()

    def close(self):
        try:
            self.s.sendall(b"quit\n")
        finally:
            self.s.close()


results = []


def check(name, cmds, ok, detail=""):
    results.append((name, bool(ok), cmds, detail))


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    z = Zrcp(host, port)

    helptext = z.cmd("help")
    version = z.cmd("get-version")
    machine = z.cmd("get-current-machine")
    print("ZEsarUX version:", version, "| machine:", machine)

    names = {ln.split()[0] for ln in helptext.splitlines() if ln and not ln.startswith(" ")}
    for need in ("read-memory", "write-memory-raw", "set-memory-zone", "tbblue-get-register",
                 "tbblue-set-register", "get-registers", "get-memory-zones", "get-memory-pages"):
        check("help lists " + need, [need], need in names)

    # Physical (Next SRAM-style) addressing: zone 0 "Machine RAM", 2 MB; address of
    # 8 KB page p is 0x40000 + p*0x2000 (verified against a mapped write to page 11).
    zones = z.cmd("get-memory-zones")
    check("zone 0 is 2 MB machine RAM", ["get-memory-zones"], "Zone: 0 Name: Machine RAM Size: 2097152" in zones)
    z.cmd("set-memory-zone 0")
    page120 = 0x40000 + 120 * 0x2000
    a = "%XH" % page120
    old = z.cmd("read-memory %s 2" % a)
    z.cmd("write-memory-raw %s a55a" % a)
    got = z.cmd("read-memory %s 2" % a)
    z.cmd("write-memory-raw %s %s" % (a, old))
    back = z.cmd("read-memory %s 2" % a)
    check("physical page 120 read/write (zone 0)",
          ["set-memory-zone 0", "write-memory-raw %s a55a" % a, "read-memory %s 2" % a],
          got == "A55A" and back == old, "wrote A55A, read %s, restored %s" % (got, back))

    # Cross-check the zone-0 mapping: write through the Z80's mapped view at 0x7530
    # (slot 3, page 11 per get-memory-pages), then read the physical address.
    pages = z.cmd("get-memory-pages")
    z.cmd("set-memory-zone -1")
    z.cmd("write-memory-raw 30000 c3d4")  # 30000 = 0x7530
    z.cmd("set-memory-zone 0")
    phys = z.cmd("read-memory %XH 2" % (0x40000 + 11 * 0x2000 + 0x1530))
    check("zone 0 page p = 0x40000 + p*0x2000 (mapped write seen at page 11)",
          ["set-memory-zone -1", "write-memory-raw 30000 c3d4", "set-memory-zone 0",
           "read-memory 57530H 2"], phys == "C3D4" and "A11" in pages,
          "pages: %s; read %s" % (pages, phys))

    # NR 0x7F and NR 0xA0 (decimal 127 / 160; values decimal or H)
    old7f = z.cmd("tbblue-get-register 127")
    new7f = "6CH" if old7f != "6CH" else "93H"
    z.cmd("tbblue-set-register 127 %s" % new7f)
    r = z.cmd("tbblue-get-register 127")
    z.cmd("tbblue-set-register 127 %s" % old7f)
    check("NR 0x7F read/write", ["tbblue-get-register 127", "tbblue-set-register 127 %s" % new7f],
          r == new7f, "old %s, after set %s: %s" % (old7f, new7f, r))
    olda0 = z.cmd("tbblue-get-register 160")
    newa0 = "%02XH" % (int(olda0.rstrip("H"), 16) ^ 0x02)  # toggle bit 1
    z.cmd("tbblue-set-register 160 %s" % newa0)
    r = z.cmd("tbblue-get-register 160")
    z.cmd("tbblue-set-register 160 %s" % olda0)
    check("NR 0xA0 read/write", ["tbblue-get-register 160", "tbblue-set-register 160 %s" % newa0],
          r == newa0, "old %s, after set %s: %s" % (olda0, newa0, r))

    regs = z.cmd("get-registers")
    check("CPU registers", ["get-registers"], "PC=" in regs and "SP=" in regs, regs[:60])

    z.cmd("set-memory-zone -1")
    z.close()

    print()
    print("%-5s %-62s %s" % ("works", "capability", "commands"))
    for name, ok, cmds, detail in results:
        print("%-5s %-62s %s" % ("yes" if ok else "NO", name, "; ".join(cmds)))
        if detail:
            print("      " + detail)
    return 0 if all(r[1] for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
