# SPDX-License-Identifier: MIT
"""nxdev push: load a .nex into the Next through the resident dev launcher (nbdev.nex).

The launcher (next/launcher/nbdev.c) allocates one 8 KB "dev page" from
NextZXOS and publishes its page number in NR 0x7F. Dev page layout:

  +0x000  magic "SLDV"
  +0x004  state: 0 ready, 1 load requested, 2 jumped, 3 parked
  +0x005  number of reserved pages (0..16)
  +0x006  up to 16 reserved page numbers (just the dev page today)
  +0x016  palette flag: 1 if +0x400 holds a palette for this load (written by push)
  +0x018  address of the launcher's spin instruction (jr $), little-endian
  +0x200  the 512-byte NEX header being loaded (written by push)
  +0x400  the 512-byte NEX palette, when the flag is 1 (written by push)

Hand-off (the Pi does the final step while the CPU is paused,
because the launcher can't remap the memory it is running from):

  1. push checks for the launcher and for collisions, copies the header (and
     palette) into the dev page, and sets state 1;
  2. the launcher applies the border and palette, sets state 3 and spins in
     di + jr $ (not HALT: setting PC over the debug link may not clear the
     Z80's halt flip-flop);
  3. push waits for state 3, pauses the CPU, single-steps it (at most
     MAX_STEPS) until PC is the spin address, so PC is never replaced in the
     middle of an instruction; then it writes every bank (PiDbg.mem_write:
     bank 5 and page 14 go to the ULA BRAM, where the CPU sees them), sets MMU slots
     like the NEX loader (NR 0x50-0x57 = FF FF 0A 0B 04 05 00 01: ROM, banks
     5, 2, 0; if the header's entry bank is non-zero it goes in slots 6/7
     instead of bank 0), writes SP and PC; then it steps over the stale fetch (below),
     sets state 2 and resumes.

The stale fetch: after PC is written, the Z80 still executes one instruction fetched at the OLD
PC (the spin address) from the NEW memory before the written PC takes effect. The banks overwrite
the spin bytes with the app's, so whatever the app has there runs: a RET (0xC9) there once
popped a word from the new SP and jumped into NextZXOS. push therefore puts a NOP at the spin
address (as the final MMU maps it), single-steps once while paused (the NOP is that stale
instruction), checks PC left the spin and is in the entry region (nex.pc <= PC < nex.pc +
ENTRY_REGION), writes the app's byte back and only then sets state 2 and resumes.
Measured on the KS3: one step after the PC write left PC at nex.pc + 2 (the stale NOP, di, and the
FD prefix of push iy). Debug-link steps are not whole instructions (prefixes and multi-byte
instructions take several, and the reported PC can repeat), so the exact PC is not checked;
resuming from a stepped PC continues correctly. A spin address that the final MMU maps to ROM
or a reserved page cannot be neutralised: that push is refused before anything is written.

The launcher's own code may be overwritten by the banks: it never runs again after
parking. Only the dev page is reserved.
"""
import sys
import time
from collections import namedtuple

from pidbg import page_phys, REG_SPH, REG_SPL

NR_DEV_PAGE = 0x7F
DEV_MAGIC = b"SLDV"
OFF_STATE = 0x004
OFF_NRES = 0x005
OFF_RES = 0x006
MAX_RES = 16
OFF_PALFLAG = 0x016
OFF_SPIN = 0x018
DEV_FIXED = 0x01A          # bytes read by _find_launcher
OFF_HEADER = 0x200
OFF_PALETTE = 0x400

ST_READY, ST_LOAD, ST_JUMPED, ST_PARKED = 0, 1, 2, 3

ALPINENEXT_PAGES = {32: "page 32 (AlpineNext doorbell)",
                    40: "pages 40-43 (.xspi staging)", 41: "pages 40-43 (.xspi staging)",
                    42: "pages 40-43 (.xspi staging)", 43: "pages 40-43 (.xspi staging)"}

MAX_BANK = 112             # NEX banks 0..111
ENTRY_REGION = 16          # after the stale-fetch step PC must be in [nex.pc, nex.pc + ENTRY_REGION)
MAX_STEPS = 16             # single steps allowed to reach the spin instruction
POLL_S = 0.005
LEFT_PAUSED = "CPU left paused; run nxdev reset"


class PushError(Exception):
    pass


PushResult = namedtuple("PushResult", "page steps")  # steps: single steps taken to reach the spin


def _find_launcher(dbg):
    """Return (dev page, reserved pages, spin address) or raise PushError. The dev page is read and written
    through PiDbg.mem_read/mem_write, routed as the CPU sees memory (the launcher's allocator does not exclude
    the BRAM pages 10, 11 and 14 yet)."""
    page = dbg.nr_read(NR_DEV_PAGE)
    try:
        page_phys(page)
    except ValueError:
        raise PushError("launcher not running") from None
    hdr = dbg.mem_read(page, 0, DEV_FIXED)
    if hdr[0:4] != DEV_MAGIC or hdr[OFF_NRES] > MAX_RES:
        raise PushError("launcher not running")
    reserved = list(hdr[OFF_RES:OFF_RES + hdr[OFF_NRES]])
    spin = int.from_bytes(hdr[OFF_SPIN:OFF_SPIN + 2], "little")
    if spin == 0:
        raise PushError("launcher gives no spin address (old nbdev.nex? reinstall it)")
    return page, reserved, spin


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
    if not 0 <= eb < MAX_BANK:
        raise PushError("entry bank %d out of range (0..%d)" % (eb, MAX_BANK - 1))
    top = (2 * eb, 2 * eb + 1) if eb else (0x00, 0x01)
    return [0xFF, 0xFF, 0x0A, 0x0B, 0x04, 0x05] + list(top)


def _spin_page(spin, mmu):
    """(8 KB page, offset) holding the logical address `spin` under the final MMU, or PushError."""
    page = mmu[spin >> 13]
    ok = page < 0xE0
    if ok:
        try:
            page_phys(page)
        except ValueError:
            ok = False
    if not ok:
        raise PushError("launcher spin address 0x%04X maps to ROM or a reserved page (%d) in the program's "
                        "MMU setup (the stale fetch there cannot be neutralised)" % (spin, page))
    return page, spin & 0x1FFF


def _state(dbg, page):
    return dbg.mem_read(page, OFF_STATE, 1)[0]


def _wait_state(dbg, page, want, timeout_s):
    end = time.monotonic() + timeout_s
    while True:
        st = _state(dbg, page)
        if st == want:
            return st
        if time.monotonic() >= end:
            return st
        time.sleep(POLL_S)


def _reach_spin(dbg, spin):
    """With the CPU paused, single-step until PC is the spin instruction; return the steps taken."""
    for i in range(MAX_STEPS + 1):
        pc = dbg.pc_read()
        if pc == spin:
            return i
        if i == MAX_STEPS:
            break
        dbg.cpu_step()
        dbg.wait_paused()
    raise PushError("CPU did not reach the launcher's spin loop at 0x%04X (PC=0x%04X after %d steps)"
                    % (spin, pc, MAX_STEPS))


def push(dbg, nex, timeout_s=5.0):
    """Load `nex` (a NexFile) through the dev launcher and start it."""
    # Everything that can refuse the push runs before the first write.
    page, reserved, spin = _find_launcher(dbg)
    check_banks(nex, reserved)
    mmu = mmu_pages(nex)
    if len(nex.header) != 512:
        raise PushError("NEX header missing")
    spin_page, spin_off = _spin_page(spin, mmu)

    st = _state(dbg, page)
    if st in (ST_JUMPED, ST_PARKED):
        # Neither goes back to 0 by itself: an app runs, or a push died after parking.
        raise PushError("launcher not ready (state %d); restart it / nxdev reset" % st)
    if st != ST_READY:
        st = _wait_state(dbg, page, ST_READY, timeout_s)
        if st != ST_READY:
            raise PushError("launcher not ready (state %d) after %.1f s; restart it / nxdev reset"
                            % (st, timeout_s))

    paused = False
    try:
        # The launcher only reads these after it sees state 1.
        dbg.mem_write(page, OFF_HEADER, nex.header)
        if nex.palette is not None:
            dbg.mem_write(page, OFF_PALETTE, nex.palette)
        dbg.mem_write(page, OFF_PALFLAG, bytes([1 if nex.palette is not None else 0]))
        dbg.mem_write(page, OFF_STATE, bytes([ST_LOAD]))

        st = _wait_state(dbg, page, ST_PARKED, timeout_s)
        if st != ST_PARKED:
            raise PushError("launcher did not park (state %d) within %.1f s" % (st, timeout_s))

        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            steps = _reach_spin(dbg, spin)
        except BaseException as e:
            # Nothing written yet: let the launcher spin. It stays in state 3, so
            # the next push says to restart it.
            dbg.cpu_resume()
            if isinstance(e, Exception) and not isinstance(e, PushError):
                raise PushError("%s: %s (nothing written; launcher parked: restart it / nxdev reset)"
                                % (type(e).__name__, e)) from e
            raise
        paused = True
    finally:
        if not paused:
            _withdraw(dbg, page)

    # From here on a failure leaves the CPU paused: memory is half written and
    # resuming would run garbage. `nxdev reset` recovers.
    try:
        for bank, data in nex.banks:
            # 16 KB = pages 2b and 2b+1, routed as the CPU sees them: bank 5 and
            # page 14 (bank 7's first half) are in the ULA BRAM, the rest in SRAM.
            dbg.mem_write(2 * bank, 0, data)
        for i, v in enumerate(mmu):
            dbg.nr_write(0x50 + i, v)
        dbg.reg_write(REG_SPH, nex.sp >> 8 & 0xFF)
        dbg.reg_write(REG_SPL, nex.sp & 0xFF)
        dbg.pc_write(nex.pc)
        # Step over the stale fetch at the old PC (see the module docstring).
        app_byte = dbg.mem_read(spin_page, spin_off, 1)
        dbg.mem_write(spin_page, spin_off, b"\x00")
        dbg.cpu_step()
        dbg.wait_paused()
        pc = dbg.pc_read()
        if pc == spin or not 0 <= (pc - nex.pc) & 0xFFFF < ENTRY_REGION:
            raise PushError("PC is 0x%04X after the stale-fetch step, expected 0x%04X..0x%04X (%s)"
                            % (pc, nex.pc, nex.pc + ENTRY_REGION - 1, LEFT_PAUSED))
        dbg.mem_write(spin_page, spin_off, app_byte)
        dbg.mem_write(page, OFF_STATE, bytes([ST_JUMPED]))
    except KeyboardInterrupt:
        print("push: interrupted; " + LEFT_PAUSED, file=sys.stderr)
        raise
    except BaseException as e:
        raise PushError("%s: %s (%s)" % (type(e).__name__, e, LEFT_PAUSED)) from e
    dbg.cpu_resume()
    return PushResult(page, steps)


def _withdraw(dbg, page):
    """Take back a load request the launcher hasn't acted on (state 1 -> 0)."""
    try:
        if _state(dbg, page) == ST_LOAD:
            dbg.mem_write(page, OFF_STATE, bytes([ST_READY]))
    except Exception:
        pass  # best effort: the original error matters more
