#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Does SPI traffic from the Pi slow the Z80? (spec section 10: "SPI traffic slows the Z80 (bus arbitration)").

Run on the Pi while the spike app runs on the Next. The app counts the spins of its idle loop in `idle_spins`
(uint32 in bank 2; its address is `_idle_spins` in build/next/spike.map). Every spin touches SRAM (the counter and
kbd_ticks), so if the Pi's SPI memory accesses stall the Z80, each spin takes longer and the rate falls by at least
the same fraction. This prints the rate over `windows` windows of `seconds` each, optionally while a background
thread reads SRAM or BRAM over SPI as fast as it can (read only: SRAM page 100, or the screen in BRAM).

  python3 busload.py 0xA90E [--seconds 10] [--windows 3] [--load none|sram|bram]

Compare the rates with nextboxd stopped and attached, with and without --load.
"""
import argparse
import os
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "nxdev"))
sys.path.insert(0, "/opt/nextbox/nxdev")
import pidbg  # noqa: E402


def bank2_read(dbg, addr, n):
    """Read n bytes at Z80 address addr in bank 2 (0x8000-0xBFFF: pages 4 and 5)."""
    if not 0x8000 <= addr <= 0xC000 - n:
        raise ValueError("address 0x%04X is not in bank 2" % addr)
    return dbg.mem_read(4 + (addr - 0x8000) // 0x2000, (addr - 0x8000) % 0x2000, n)


def read_counter(dbg, addr, clock=time.monotonic):
    """The counter and the time it was read. The Z80 may be half-way through updating the 4 bytes, so take the
    second of two reads that are ordered and close together."""
    while True:
        a = int.from_bytes(bank2_read(dbg, addr, 4), "little")
        b = int.from_bytes(bank2_read(dbg, addr, 4), "little")
        if 0 <= b - a < 2000:
            return b, clock()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("addr", type=lambda s: int(s, 16), help="address of idle_spins (hex), from spike.map")
    ap.add_argument("--seconds", type=float, default=10.0)
    ap.add_argument("--windows", type=int, default=3)
    ap.add_argument("--load", choices=("none", "sram", "bram"), default="none")
    args = ap.parse_args(argv)
    dbg = pidbg.PiDbg(pidbg.SpidevXfer())
    stop, moved = threading.Event(), [0]

    def hammer():
        d2 = pidbg.PiDbg(pidbg.SpidevXfer())
        while not stop.is_set():
            if args.load == "sram":
                d2.sram_read(pidbg.page_phys(100), pidbg.SRAM_CHUNK)
            else:
                d2.bram_read(0x0000, pidbg.BRAM_CHUNK)
            moved[0] += pidbg.SRAM_CHUNK if args.load == "sram" else pidbg.BRAM_CHUNK

    if args.load != "none":
        threading.Thread(target=hammer, daemon=True).start()
        time.sleep(1)
    rates = []
    for w in range(args.windows):
        m0 = moved[0]
        v0, t0 = read_counter(dbg, args.addr)
        time.sleep(args.seconds)
        v1, t1 = read_counter(dbg, args.addr)
        rates.append((v1 - v0) / (t1 - t0))
        print("load=%s window %d: idle_spins %.1f /s, SPI bulk %.1f KB/s"
              % (args.load, w, rates[-1], (moved[0] - m0) / (t1 - t0) / 1000), flush=True)
    stop.set()
    print("load=%s mean %.1f /s" % (args.load, sum(rates) / len(rates)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
