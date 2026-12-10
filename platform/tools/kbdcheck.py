#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make kbdcheck: read the result of the kbdtest Next app, run on the Pi.

kbdtest (next/kbdtest/kbdtest.c) runs the keyboard library's cases on the Next and writes, at offset 0x1F00 of its
mailbox page (named by NR 0x7F): the bytes KBDT, the pass count, the fail count and the index of the first failing
case (0xFF = none). kbdcheck reads it through the Pi debug link, prints "kbdtest OK n/n" or the failing case, and
exits non-zero on failure. Needs kbdtest running (make run-next APP=kbdtest).
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "nxdev"))
import pidbg  # noqa: E402

NR_MAILBOX = 0x7F
MAGIC = b"SLNX"
RESULT_OFF = 0x1F00
RESULT_MAGIC = b"KBDT"
TRIES = 20           # the result is read up to this often, 0.1 s apart (kbdtest writes it right after mb_open)
TRY_S = 0.1
# kbdtest.c CASES, in order
CASES = ("on_off", "octave", "off_after_octave", "off_after_track", "off_after_map", "cs_blocks_on",
         "ss_blocks_on", "notes_off_flag", "fixed_map", "ui_ring", "ui_full", "extended_rows", "d2_is_kbd_ev_d2",
         "d2_default_is_vel", "hold_bit_set_while_held", "hold_change_sends_ctl", "hold_key_sends_no_note",
         "no_ctl_without_notes_flag", "fixed_keeps_bit7")


class KbdcheckError(Exception):
    pass


def find_page(dbg):
    page = dbg.nr_read(NR_MAILBOX)
    if page in pidbg.BRAM_PAGES:
        raise KbdcheckError("NR 0x7F = page %d, which is BRAM: never a mailbox page" % page)
    try:
        pidbg.page_phys(page)
    except ValueError as e:
        raise KbdcheckError("NR 0x7F = %d: %s" % (page, e)) from e
    magic = dbg.mem_read(page, 0, 4)
    if magic != MAGIC:
        raise KbdcheckError("no SLNX mailbox at NR 0x7F = page %d (found %r): is kbdtest running?" % (page, magic))
    return page


def read_result(dbg, page, sleep):
    for i in range(TRIES):
        if i:
            sleep(TRY_S)
        data = dbg.mem_read(page, RESULT_OFF, 7)
        if data[:4] == RESULT_MAGIC:
            return data[4], data[5], data[6]
    raise KbdcheckError("no kbdtest result at page %d offset 0x%04X (found %r): is kbdtest running?"
                        % (page, RESULT_OFF, data[:4]))


def case_name(i):
    return CASES[i] if i < len(CASES) else "case %d" % i


def kbdcheck(dbg, out, sleep):
    page = find_page(dbg)
    passed, failed, first = read_result(dbg, page, sleep)
    total = passed + failed
    if failed:
        print("kbdtest FAILED %d/%d: first failing case %d (%s)" % (passed, total, first, case_name(first)), file=out)
        return 1
    if total != len(CASES):
        print("kbdtest FAILED: it ran %d cases, kbdcheck knows %d (rebuild both)" % (total, len(CASES)), file=out)
        return 1
    print("kbdtest OK %d/%d" % (passed, total), file=out)
    return 0


def main(argv=None, dbg=None, out=None, sleep=time.sleep):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="kbdcheck", description=__doc__.split("\n\n")[0])
    ap.parse_args(argv)
    try:
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return kbdcheck(dbg, out, sleep)
    except (KbdcheckError, pidbg.PiDbgError) as e:
        print("kbdtest FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
