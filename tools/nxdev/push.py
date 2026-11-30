"""nxdev push: load a .nex into the Next through the resident dev launcher (sloopdev.nex).

The launcher (next/launcher/sloopdev.c) allocates one 8 KB "dev page" from
NextZXOS and publishes its page number in NR 0x7F. Dev page layout:

  +0x000  magic "SLDV"
  +0x004  state: 0 ready, 1 load requested, 2 jumped, 3 parked
  +0x005  number of reserved pages (0..16)
  +0x006  up to 16 reserved page numbers (just the dev page today)
  +0x016  palette flag: 1 if +0x400 holds a palette for this load (written by push)
  +0x200  the 512-byte NEX header being loaded (written by push)
  +0x400  the 512-byte NEX palette, when the flag is 1 (written by push)

Hand-off (controller ruling F: the Pi does the final step while the CPU is paused,
because the launcher can't remap the memory it is running from):

  1. push checks for the launcher and for collisions, copies the header (and
     palette) into the dev page, and sets state 1;
  2. the launcher applies the border and palette, sets state 3 and spins in
     di + jr $ (not HALT: setting PC over the debug link may not clear the
     Z80's halt flip-flop);
  3. push waits for state 3, pauses the CPU, writes every bank, sets MMU slots
     like the NEX loader (NR 0x50-0x57 = FF FF 0A 0B 04 05 00 01: ROM, banks
     5, 2, 0; if the header's entry bank is non-zero it goes in slots 6/7
     instead of bank 0), writes SP and PC, sets state 2 and resumes.

The launcher's own code may be overwritten by the banks: it never runs again after
parking. Only the dev page is reserved.
"""
import time

from pidbg import PiDbgError, page_phys, REG_SPH, REG_SPL

NR_DEV_PAGE = 0x7F
DEV_MAGIC = b"SLDV"
OFF_STATE = 0x004
OFF_NRES = 0x005
OFF_RES = 0x006
MAX_RES = 16
OFF_PALFLAG = 0x016
OFF_HEADER = 0x200
OFF_PALETTE = 0x400

ST_READY, ST_LOAD, ST_JUMPED, ST_PARKED = 0, 1, 2, 3

ALPINENEXT_PAGES = {32: "page 32 (AlpineNext doorbell)",
                    40: "pages 40-43 (.xspi staging)", 41: "pages 40-43 (.xspi staging)",
                    42: "pages 40-43 (.xspi staging)", 43: "pages 40-43 (.xspi staging)"}

POLL_S = 0.005


class PushError(Exception):
    pass


def _find_launcher(dbg):
    """Return (dev page, physical address, reserved pages) or raise PushError."""
    page = dbg.nr_read(NR_DEV_PAGE)
    try:
        phys = page_phys(page)
    except ValueError:
        raise PushError("launcher not running")
    hdr = dbg.sram_read(phys, OFF_RES + MAX_RES)
    if hdr[0:4] != DEV_MAGIC or hdr[OFF_NRES] > MAX_RES:
        raise PushError("launcher not running")
    reserved = list(hdr[OFF_RES:OFF_RES + hdr[OFF_NRES]])
    return page, phys, reserved


def check_banks(nex, reserved):
    """Raise PushError naming the first bank that would overwrite a protected page."""
    for bank, _ in nex.banks:
        for p in (2 * bank, 2 * bank + 1):
            if p in reserved:
                raise PushError("bank %d (pages %d-%d) overlaps reserved page %d (launcher dev page)"
                                % (bank, 2 * bank, 2 * bank + 1, p))
            if p in ALPINENEXT_PAGES:
                raise PushError("bank %d (pages %d-%d) overlaps %s"
                                % (bank, 2 * bank, 2 * bank + 1, ALPINENEXT_PAGES[p]))


def mmu_pages(nex):
    """NR 0x50-0x57 values for the start of the program (as the NEX loader sets them)."""
    eb = nex.entry_bank
    top = (2 * eb, 2 * eb + 1) if eb else (0x00, 0x01)
    return [0xFF, 0xFF, 0x0A, 0x0B, 0x04, 0x05] + list(top)


def _wait_state(dbg, phys, want, timeout_s):
    end = time.monotonic() + timeout_s
    while True:
        st = dbg.sram_read(phys + OFF_STATE, 1)[0]
        if st == want:
            return st
        if time.monotonic() >= end:
            return st
        time.sleep(POLL_S)


def push(dbg, nex, timeout_s=5.0):
    """Load `nex` (a NexFile) through the dev launcher and start it."""
    page, phys, reserved = _find_launcher(dbg)
    check_banks(nex, reserved)
    if len(nex.header) != 512:
        raise PushError("NEX header missing")

    st = _wait_state(dbg, phys, ST_READY, timeout_s)
    if st != ST_READY:
        raise PushError("launcher not ready (state %d) after %.1f s: is an app still running? "
                        "Start sloopdev on the Next" % (st, timeout_s))

    # The launcher only reads these after it sees state 1.
    dbg.sram_write(phys + OFF_HEADER, nex.header)
    if nex.palette is not None:
        dbg.sram_write(phys + OFF_PALETTE, nex.palette)
    dbg.sram_write(phys + OFF_PALFLAG, bytes([1 if nex.palette is not None else 0]))
    dbg.sram_write(phys + OFF_STATE, bytes([ST_LOAD]))

    st = _wait_state(dbg, phys, ST_PARKED, timeout_s)
    if st != ST_PARKED:
        dbg.sram_write(phys + OFF_STATE, bytes([ST_READY]))  # withdraw the request
        raise PushError("launcher did not park (state %d) within %.1f s" % (st, timeout_s))

    dbg.cpu_pause()
    try:
        dbg.wait_paused()
    except PiDbgError as e:
        dbg.cpu_resume()  # nothing written yet: the launcher is still parked
        raise PushError(str(e))
    # From here on a failure leaves the CPU paused: memory is half written and
    # resuming would run garbage. `nxdev reset` recovers.
    try:
        for bank, data in nex.banks:
            dbg.sram_write(page_phys(2 * bank), data)  # 16 KB = pages 2b and 2b+1
        for i, v in enumerate(mmu_pages(nex)):
            dbg.nr_write(0x50 + i, v)
        dbg.reg_write(REG_SPH, nex.sp >> 8 & 0xFF)
        dbg.reg_write(REG_SPL, nex.sp & 0xFF)
        dbg.pc_write(nex.pc)
        dbg.sram_write(phys + OFF_STATE, bytes([ST_JUMPED]))
    except PiDbgError as e:
        raise PushError("%s (CPU left paused; run nxdev reset)" % e)
    dbg.cpu_resume()
    return page
