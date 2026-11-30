#!/usr/bin/env python3
"""nxdev: dev tools for the ZX Spectrum Next over the Pi debug control link."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pidbg  # noqa: E402


def cmd_status(dbg, out=None):
    out = out or sys.stdout
    ver, caps = dbg.version()
    if ver in (0x00, 0xFF):
        print("not connected", file=out)
        return 1
    print("version=%d caps=0x%02X (%s)" % (ver >> 4, caps, ", ".join(pidbg.cap_names(caps))), file=out)
    st = dbg.status()
    print("status: had_reset=%d busrq=%s dma_active=%d halted=%d error=%d hotkeys=0x%02X" % (
        st.had_reset, format(st.busrq, "02b"), st.dma_active, st.halted, st.error, st.hotkeys), file=out)
    return 0


def cmd_reset(dbg, out=None):
    out = out or sys.stdout
    dbg.system(pidbg.SYS_SOFT_RESET)
    print("soft reset sent", file=out)
    return 0


def main(argv=None, xfer=None):
    ap = argparse.ArgumentParser(prog="nxdev")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status", help="show version, capabilities and CPU status")
    sub.add_parser("reset", help="send a SYSTEM soft reset")
    args = ap.parse_args(argv)
    dbg = pidbg.PiDbg(xfer or pidbg.SpidevXfer())
    return {"status": cmd_status, "reset": cmd_reset}[args.cmd](dbg)


if __name__ == "__main__":
    sys.exit(main())
