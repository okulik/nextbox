"""nxdev dzrp: a DeZog Remote Protocol (DZRP) server for the real ZX Next, over the Pi debug SPI link.

DeZog connects over TCP and speaks DZRP (DeZog design/DeZogProtocol.md). Each request is done with
the Pi debug control commands (PiDbg). Findings, the supported command list and the hardware
results are in docs/spikes/dzrp.md.

Which DeZog remote talks to this:
  - DeZog 3.7.x (the Marketplace release): remoteType "cspect" (a socket DZRP remote; its "zxnext"
    remote is serial only). It always uses DZRP "normal mode": CMD_ADD/REMOVE_BREAKPOINT and
    CMD_CONTINUE with up to two temporary breakpoints for stepping.
  - DeZog 3.8 (main branch, not released yet): remoteType "zxnext" with hostname/port, or "dzrp".
    It asks CMD_GET_SUPPORTED_COMMANDS and uses normal mode because CMD_ADD_BREAKPOINT is listed.
  - "Simple mode" (CMD_SET_BREAKPOINTS/CMD_RESTORE_MEM, as for dezogif on a serial ZX Next) works too.

Memory: a CPU address goes through its 8 KB slot's MMU register (NR 0x50 + slot) to a page, then
PiDbg.mem_read/mem_write (pages 10, 11, 14 are the ULA BRAM). A slot holding 0xFF shows the ROM
selected by NR 0x8E; reads return it from the ROM area of SRAM, writes are refused. Reserved pages
(32, 40-43) read as zeros and refuse writes. A write is checked whole before the first byte goes
out: a refused write writes nothing.

Breakpoints ("method A", see dzrp.md): the instruction is patched with JR $ (18 FE). Interrupts
stay live (pushed apps run with IFF1 = 1), the ISR returns to the loop, and the program spins.
While patches are in memory the bridge pauses the CPU every poll_ms, reads PC and resumes; PC on
a patched address (with that page mapped in its slot) is a hit. On a hit the CPU stays paused,
the patches come out (normal mode) and NTF_PAUSE goes to DeZog. Patches exist only while the
program runs (normal mode), so DeZog always reads and disassembles the real code. Two patches may
not overlap: a breakpoint whose JR $ would cover another's first byte is refused (ID 0).

Continuing from an address under a patch first single-steps the original instruction ("step
off"). If that step takes an interrupt instead (the stack then holds the address itself), a
return trap (JR $ at that address) catches the ISR's return, and the step is retried.
"""
import fcntl
import os
import selectors
import socket
import struct
import time

import pidbg
from pidbg import (PiDbgError, PAGE_SIZE,
                   REG_A, REG_F, REG_B, REG_C, REG_D, REG_E, REG_H, REG_L,
                   REG_AP, REG_FP, REG_BP, REG_CP, REG_DP, REG_EP, REG_HP, REG_LP,
                   REG_IXH, REG_IXL, REG_IYH, REG_IYL, REG_SPH, REG_SPL, REG_PCH, REG_PCL,
                   REG_I, REG_R, REG_FLAGS)

DZRP_VERSION = (2, 2, 0)
MACHINE_ZXNEXT = 4
PROGRAM_NAME = "nxdev dzrp 1.0 (KS3 Pi debug SPI)"

CMD_INIT = 1
CMD_CLOSE = 2
CMD_GET_REGISTERS = 3
CMD_SET_REGISTER = 4
CMD_WRITE_BANK = 5              # DZRP < 2.2 (DeZog 3.7)
CMD_CONTINUE = 6
CMD_PAUSE = 7
CMD_READ_MEM = 8                # DZRP < 2.2 (DeZog 3.7)
CMD_WRITE_MEM = 9
CMD_SET_SLOT = 10
CMD_GET_NEXTREG = 11            # was CMD_GET_TBBLUE_REG
CMD_SET_BORDER = 12             # DZRP < 2.2 (DeZog 3.7)
CMD_SET_BREAKPOINTS = 13
CMD_RESTORE_MEM = 14
CMD_LOOPBACK = 15
CMD_GET_SPRITES_PALETTE = 16
CMD_GET_SPRITES_CLIP_WINDOW_AND_CONTROL = 17
CMD_GET_SPRITES = 18
CMD_GET_SPRITE_PATTERNS = 19
CMD_READ_PORT = 20
CMD_WRITE_PORT = 21
CMD_EXEC_ASM = 22
CMD_INTERRUPT_ON_OFF = 23
CMD_GET_SUPPORTED_COMMANDS = 24
CMD_READ_BANK_MEM = 25
CMD_WRITE_BANK_MEM = 26
CMD_SET_NEXTREGS = 27
CMD_READ_MEM_BLOCKS = 28
CMD_ENABLE_BREAK_ON_INTERRUPT = 39
CMD_ADD_BREAKPOINT = 40
CMD_REMOVE_BREAKPOINT = 41
CMD_ADD_WATCHPOINT = 42
CMD_REMOVE_WATCHPOINT = 43
CMD_READ_STATE = 50
CMD_WRITE_STATE = 51

NTF_PAUSE = 1

BREAK_NONE = 0          # e.g. a temporary (step) breakpoint
BREAK_MANUAL = 1
BREAK_HIT = 2
BREAK_OTHER = 255

JR_SELF = b"\x18\xFE"   # jr $
NR_MMU0 = 0x50
NR_ALTROM = 0x8C
NR_MEMMAP = 0x8E
ROM_SLOT = 0xFF
N_PAGES = 224
# NextRegs a debugger must not write: they would reset the Next, cut the SPI link or break
# the dev page / mailbox hand-off.
PROTECTED_NR = {0x02: "reset", 0x7F: "dev page / mailbox number", 0xA0: "Pi peripheral enable (SPI link)"}
# DeZog memory-model banks for the ROM halves (ROM0 = the 128K editor ROM, ROM1 = 48K BASIC,
# which is ROM 3 on the Next's +3 layout).
ROM_BANKS = {0xFC: (0, 0x0000), 0xFD: (0, 0x2000), 0xFE: (3, 0x0000), 0xFF: (3, 0x2000)}

STEP_OFF_MAX = 8        # single steps allowed to get clear of the patched bytes
TRAP_RETRIES_MAX = 4    # interrupts in a row while stepping off before giving up
RESET_CHECK_POLLS = 10  # look at STATUS had_reset every this many polls
LOCK_PATH = "/run/nxdev-dzrp.lock"

SUPPORTED = (CMD_INIT, CMD_CLOSE, CMD_GET_REGISTERS, CMD_SET_REGISTER, CMD_WRITE_BANK, CMD_CONTINUE,
             CMD_PAUSE, CMD_READ_MEM, CMD_WRITE_MEM, CMD_SET_SLOT, CMD_GET_NEXTREG, CMD_SET_BREAKPOINTS,
             CMD_RESTORE_MEM, CMD_LOOPBACK, CMD_GET_SUPPORTED_COMMANDS, CMD_READ_BANK_MEM,
             CMD_WRITE_BANK_MEM, CMD_SET_NEXTREGS, CMD_READ_MEM_BLOCKS, CMD_ADD_BREAKPOINT,
             CMD_REMOVE_BREAKPOINT)

# CMD_SET_REGISTER index -> register bytes, high byte first (DeZog's Z80_REG enum)
SET_REG = {
    0: (REG_PCH, REG_PCL), 1: (REG_SPH, REG_SPL), 2: (REG_A, REG_F), 3: (REG_B, REG_C),
    4: (REG_D, REG_E), 5: (REG_H, REG_L), 6: (REG_IXH, REG_IXL), 7: (REG_IYH, REG_IYL),
    8: (REG_AP, REG_FP), 9: (REG_BP, REG_CP), 10: (REG_DP, REG_EP), 11: (REG_HP, REG_LP),
    12: (REG_I, REG_R),
    14: (REG_F,), 15: (REG_A,), 16: (REG_C,), 17: (REG_B,), 18: (REG_E,), 19: (REG_D,),
    20: (REG_L,), 21: (REG_H,), 22: (REG_IXL,), 23: (REG_IXH,), 24: (REG_IYL,), 25: (REG_IYH,),
    26: (REG_FP,), 27: (REG_AP,), 28: (REG_CP,), 29: (REG_BP,), 30: (REG_EP,), 31: (REG_DP,),
    32: (REG_LP,), 33: (REG_HP,), 34: (REG_R,), 35: (REG_I,),
}
GET_REGS = (REG_PCH, REG_PCL, REG_SPH, REG_SPL, REG_A, REG_F, REG_B, REG_C, REG_D, REG_E,
            REG_H, REG_L, REG_IXH, REG_IXL, REG_IYH, REG_IYL, REG_AP, REG_FP, REG_BP, REG_CP,
            REG_DP, REG_EP, REG_HP, REG_LP, REG_R, REG_I, REG_FLAGS)
# REG_FLAGS = {IMode, Halt_FF, IFF2, IFF1} (AlpineNext): the IM field position is not confirmed on
# hardware yet (docs/spikes/launcher.md finding 3); bits 4:3 assumed.
IM_SHIFT = 3

# Opcodes that push a register or an immediate (not the PC): a stack that looks like an
# interrupt took the PC is really this instruction (push qq, push ix/iy, Z80N push nn).
PUSH_OPCODES = {0xC5, 0xD5, 0xE5, 0xF5}
PUSH_PREFIXED = {(0xDD, 0xE5), (0xFD, 0xE5), (0xED, 0x8A)}


class DzrpError(Exception):
    pass


def take_lock(path):
    """Take the single-controller lock (nxdev dzrp, bpbench); returns the fd that holds it."""
    fd = os.open(path, os.O_CREAT | os.O_RDWR, 0o644)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        os.close(fd)
        raise DzrpError("nxdev dzrp or bpbench is already running (%s is locked)" % path)
    return fd


def lock_held(path):
    """True if a breakpoint controller holds the lock (nxdev push must not run under it)."""
    try:
        fd = os.open(path, os.O_RDWR)
    except OSError:
        return False
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return False
    except OSError:
        return True
    finally:
        os.close(fd)        # closing releases a lock taken just to look


class Site:
    """A patch location: CPU address `addr` in physical page `page` at offset `off`."""
    __slots__ = ("addr", "page", "off")

    def __init__(self, addr, page, off):
        self.addr, self.page, self.off = addr, page, off

    @property
    def key(self):
        return (self.page, self.off)

    def __repr__(self):
        return "Site(0x%04X, page %d +0x%04X)" % (self.addr, self.page, self.off)


class Bridge:
    """DZRP command handling on a PiDbg. No sockets: handle() returns the response payload and
    queues notifications in self.out, to be sent after the response."""

    def __init__(self, dbg, poll_s=0.005, log=None):
        self.dbg = dbg
        self.poll_s = poll_s
        self.log = log or (lambda *a: None)
        self.out = []
        # for bpbench / docs: polls, single steps to finish a jr $, step-offs, return traps
        self.stats = {"polls": 0, "finish_jr_steps": 0, "step_offs": 0, "traps": 0}
        self._reset_state()

    def _reset_state(self):
        self.attached = False
        self.running = False
        self.user = {}          # bp id -> (Site, long address bank byte)
        self.next_id = 1
        self.simple = {}        # key -> (Site, bank byte): simple-mode breakpoints, patched until RESTORE_MEM
        self.temp = []          # [Site]: CONTINUE's temporary breakpoints, for this run only
        self.patched = {}       # key -> [Site, original 2 bytes]: what is in memory now
        self.trap = None        # (Site, pc, sp, retries) while waiting for an ISR to return
        self.next_poll = 0.0
        self.polls = 0
        self.reset_base = False     # STATUS had_reset at attach: only a 0 -> 1 change is a reset

    # ------------------------------------------------------------------ helpers

    def _pause(self):
        self.dbg.cpu_pause()
        self.dbg.wait_paused()

    class _Paused:
        def __init__(self, bridge):
            self.b = bridge
            self.paused_here = False

        def __enter__(self):
            if self.b.running:
                self.b._pause()
                self.paused_here = True

        def __exit__(self, *exc):
            if self.paused_here:
                self.b.dbg.cpu_resume()

    def paused(self):
        """Context: the CPU is paused inside (paused briefly if the program runs)."""
        return Bridge._Paused(self)

    def _slots(self):
        return [self.dbg.nr_read(NR_MMU0 + s) for s in range(8)]

    def _rom_number(self):
        m = self.dbg.nr_read(NR_MEMMAP)
        if m & 0x04:
            return None                         # +3 all-RAM paging: no ROM in slots 0/1
        if self.dbg.nr_read(NR_ALTROM) & 0xC0 == 0x80:
            return None                         # alt ROM replaces the ROM for reads: not modelled
        return (m >> 1 & 1) << 1 | (m & 1)

    def _pieces(self, addr, n, slots):
        """Split CPU range (wraps at 64K) into (slot, page, offset, start, length)."""
        out, done = [], 0
        while done < n:
            a = (addr + done) & 0xFFFF
            slot, off = a >> 13, a & 0x1FFF
            k = min(PAGE_SIZE - off, n - done)
            out.append((slot, slots[slot], off, done, k))
            done += k
        return out

    def _overlay(self, buf, page, off, start, k):
        """Show the original bytes where patches sit in (page, off..off+k)."""
        for (p, o), (_, orig) in self.patched.items():
            if p != page:
                continue
            for i in (0, 1):
                if off <= o + i < off + k:
                    buf[start + o + i - off] = orig[i]

    def _page_read(self, page, off, n):
        try:
            return self.dbg.mem_read(page, off, n)
        except ValueError as e:
            self.log("read page %d +0x%04X: %s; zeros returned" % (page, off, e))
            return bytes(n)

    def cpu_read(self, addr, n):
        slots = self._slots()
        buf = bytearray(n)
        rom = None
        for slot, page, off, start, k in self._pieces(addr, n, slots):
            if page == ROM_SLOT and slot < 2:
                if rom is None:
                    rom = self._rom_number()
                if rom is not None:
                    buf[start:start + k] = self.dbg.rom_read(rom, slot * PAGE_SIZE + off, k)
            elif page < N_PAGES:
                buf[start:start + k] = self._page_read(page, off, k)
                self._overlay(buf, page, off, start, k)
        return bytes(buf)

    def bank_read(self, bank, off, n):
        if bank in ROM_BANKS:
            rom, base = ROM_BANKS[bank]
            n = max(0, min(n, 0x4000 - base - off))
            return self.dbg.rom_read(rom, base + off, n) if n else b""
        if bank >= N_PAGES:
            return bytes(n)
        buf = bytearray(self._page_read(bank, off, n))
        done = 0
        while done < n:
            p = bank + (off + done) // PAGE_SIZE
            o = (off + done) % PAGE_SIZE
            k = min(PAGE_SIZE - o, n - done)
            self._overlay(buf, p, o, done, k)
            done += k
        return bytes(buf)

    def _write_plan(self, pieces):
        """pieces: [(page, off, data)]. Raise DzrpError unless every byte can be written."""
        for page, off, data in pieces:
            if page >= N_PAGES:
                raise DzrpError("page %d is ROM or does not exist" % page)
            try:
                list(pidbg.page_route(page, off, len(data)))
            except ValueError as e:
                raise DzrpError(str(e))

    def _write_pieces(self, pieces):
        """Write checked pieces with the CPU paused, keeping live patches in place (the new bytes
        become what a patch restores)."""
        self._write_plan(pieces)
        with self.paused():
            for page, off, data in pieces:
                self.dbg.mem_write(page, off, data)
                for (p, o), entry in self.patched.items():
                    if p != page or not (off - 1 <= o < off + len(data)):
                        continue
                    orig = bytearray(entry[1])
                    for i in (0, 1):
                        if off <= o + i < off + len(data):
                            orig[i] = data[o + i - off]
                    entry[1] = bytes(orig)
                    self.dbg.mem_write(p, o, JR_SELF)

    def cpu_write(self, addr, data):
        slots = self._slots()
        pieces = []
        for slot, page, off, start, k in self._pieces(addr, len(data), slots):
            if page == ROM_SLOT:
                raise DzrpError("0x%04X is ROM (slot %d)" % ((addr + start) & 0xFFFF, slot))
            pieces.append((page, off, data[start:start + k]))
        self._write_pieces(pieces)

    def bank_write(self, bank, off, data):
        self._write_pieces([(bank, off, data)])

    def _pc_sp(self):
        pch, pcl, sph, spl = self.dbg.regs_read((REG_PCH, REG_PCL, REG_SPH, REG_SPL))
        return pch << 8 | pcl, sph << 8 | spl

    def _pc(self):
        return self.dbg.pc_read()

    # ------------------------------------------------------------------ breakpoints

    def _site(self, addr, bank1):
        """Site for a DZRP (long) address: bank1 = bank + 1, or 0 for 'the page mapped now'."""
        addr &= 0xFFFF
        slot, off = addr >> 13, addr & 0x1FFF
        page = bank1 - 1 if bank1 else self.dbg.nr_read(NR_MMU0 + slot)
        if page >= N_PAGES:
            raise DzrpError("0x%04X is in ROM" % addr)
        if off == PAGE_SIZE - 1:
            raise DzrpError("0x%04X: jr $ would straddle two 8 KB slots" % addr)
        try:
            list(pidbg.page_route(page, off, 2))
        except ValueError as e:
            raise DzrpError(str(e))
        return Site(addr, page, off)

    @staticmethod
    def _overlaps(site, others):
        return any(o.page == site.page and abs(o.off - site.off) == 1 for o in others)

    def _run_sites(self):
        """Sites to patch for a run: temporary first, then simple-mode and user breakpoints,
        each skipped if its jr $ would overlap one already chosen."""
        chosen = {}
        for site in list(self.temp) + [s for s, _ in self.simple.values()] + [s for s, _ in self.user.values()]:
            if site.key in chosen:
                continue
            if self._overlaps(site, chosen.values()):
                self.log("breakpoint at 0x%04X overlaps another; not set for this run" % site.addr)
                continue
            chosen[site.key] = site
        return list(chosen.values())

    def _apply(self, sites):
        for site in sites:
            if site.key in self.patched:
                continue
            if self._overlaps(site, [e[0] for e in self.patched.values()]):
                self.log("patch at 0x%04X overlaps another; skipped" % site.addr)
                continue
            orig = self.dbg.mem_read(site.page, site.off, 2)
            self.dbg.mem_write(site.page, site.off, JR_SELF)
            self.patched[site.key] = [site, orig]

    def _unapply(self, keys=None):
        for key in list(self.patched if keys is None else keys):
            entry = self.patched.pop(key, None)
            if entry is None:
                continue
            site, orig = entry
            if self.dbg.mem_read(site.page, site.off, 2) == JR_SELF:
                self.dbg.mem_write(site.page, site.off, orig)
            else:
                self.log("0x%04X was rewritten by the program; left as it is" % site.addr)

    def _unapply_run(self):
        """Take out everything except simple-mode patches (DeZog restores those)."""
        self._unapply([k for k in self.patched if k not in self.simple])

    def _finish_jr(self, pc):
        """Paused with PC between the two bytes of a patch: complete the jr $ so PC is on it."""
        for _ in range(2):
            entry = next((e for e in self.patched.values() if e[0].addr + 1 == pc), None)
            if entry is None or not self._mapped(entry[0]):
                return pc
            self.dbg.cpu_step()
            self.dbg.wait_paused()
            self.stats["finish_jr_steps"] += 1
            pc = self._pc()
        return pc

    def _mapped(self, site):
        return self.dbg.nr_read(NR_MMU0 + (site.addr >> 13)) == site.page

    def _patched_at(self, pc):
        entry = next((e for e in self.patched.values() if e[0].addr == pc), None)
        if entry is not None and self._mapped(entry[0]):
            return entry[0]
        return None

    def _guard(self, sites):
        """CPU paused: if PC is inside the bytes about to change, finish that instruction first."""
        pc = self._pc()
        for site in sites:
            if site.addr < pc < site.addr + 4:
                self.dbg.cpu_step()
                self.dbg.wait_paused()
                return

    def _hit_report(self, site):
        """(reason, address, bank byte) for a stop on `site`."""
        for s, bank1 in list(self.user.values()) + list(self.simple.values()):
            if s.key == site.key and s.addr == site.addr:
                return BREAK_HIT, s.addr, bank1
        return BREAK_NONE, site.addr, 0

    def _ntf(self, reason, addr, bank1, text=""):
        self.out.append(bytes((NTF_PAUSE, reason, addr & 0xFF, addr >> 8 & 0xFF, bank1 & 0xFF))
                        + text.encode("ascii", "replace") + b"\0")

    def _stop(self, reason, addr, bank1, text=""):
        """CPU paused: end the run, take the patches out, tell DeZog."""
        self.running = False
        self.trap = None
        self._unapply_run()
        self.temp = []
        self._ntf(reason, addr, bank1, text)
        self.log("stop: reason %d at 0x%04X %s" % (reason, addr, text))

    def _interrupted(self, pc0, sp0, pc, sp):
        """After a single step from pc0: did the CPU take an interrupt instead of executing it?"""
        if pc == pc0 or sp != (sp0 - 2) & 0xFFFF:
            return False
        if self.cpu_read(sp, 2) != struct.pack("<H", pc0):
            return False
        op = self.cpu_read(pc0, 2)
        if op[0] in PUSH_OPCODES or (op[0], op[1]) in PUSH_PREFIXED:
            return False
        return True

    def _step_off(self, sites):
        """CPU paused, no patches in memory. Single-step until PC is clear of every site's two
        bytes. Returns ("ok", None), ("hit", Site) or ("trap", (pc0, sp0))."""
        slots = self._slots()
        sites = [s for s in sites if slots[s.addr >> 13] == s.page]   # only bytes the CPU sees now
        covered = {s.addr + i for s in sites for i in (0, 1)}
        starts = {s.addr: s for s in sites}
        pc, sp = self._pc_sp()
        if pc not in covered:
            return "ok", None
        self.stats["step_offs"] += 1
        for _ in range(STEP_OFF_MAX):
            pc0, sp0 = pc, sp
            self.dbg.cpu_step()
            self.dbg.wait_paused()
            pc, sp = self._pc_sp()
            if self._interrupted(pc0, sp0, pc, sp):
                return "trap", (pc0, sp0)
            site = starts.get(pc)
            if site is not None and self._mapped(site):
                return "hit", site
            if pc not in covered:
                return "ok", None
        raise DzrpError("could not step clear of the breakpoint at 0x%04X" % pc)

    def _start_run(self, retries=0):
        """CPU paused: step off, patch and resume (or stop at once)."""
        self._unapply()                         # simple-mode patches come out for the step
        sites = self._run_sites()
        try:
            result, info = self._step_off(sites)
        except DzrpError as e:
            self._stop(BREAK_OTHER, self._pc(), 0, str(e))
            return
        if result == "hit":
            self._stop(*self._hit_report(info))
            return
        if result == "trap":
            if retries >= TRAP_RETRIES_MAX:
                self._stop(BREAK_OTHER, info[0], 0, "interrupts kept firing while stepping off")
                return
            pc0, sp0 = info
            slot = pc0 >> 13
            trap = Site(pc0, self.dbg.nr_read(NR_MMU0 + slot), pc0 & 0x1FFF)
            self._apply([trap])
            self.trap = (trap, pc0, sp0, retries + 1)
            self.stats["traps"] += 1
            self.log("interrupt during step off at 0x%04X; trap set" % pc0)
        self._apply(sites)
        self.dbg.cpu_resume()
        self.running = True
        self.next_poll = time.monotonic() + self.poll_s

    def poll_due(self):
        """Seconds until the next poll, or None if there is nothing to watch."""
        if not (self.running and self.patched):
            return None
        return max(0.0, self.next_poll - time.monotonic())

    def poll(self):
        """While running with patches: pause, look at PC, resume unless it is a hit."""
        if not (self.running and self.patched):
            return
        self.next_poll = time.monotonic() + self.poll_s
        self._pause()
        self.polls += 1
        self.stats["polls"] += 1
        if self.polls % RESET_CHECK_POLLS == 0 and self.dbg.status().had_reset and not self.reset_base:
            # The program is gone and NextZXOS may reuse the pages: forget the patches, write nothing.
            self.patched.clear()
            self.simple.clear()
            self.user.clear()
            self._stop(BREAK_OTHER, self._pc(), 0, "the Next was reset; breakpoints dropped, memory not touched")
            return
        pc = self._finish_jr(self._pc())
        if self.trap is not None and pc == self.trap[1] and self._mapped(self.trap[0]):
            _, pc0, sp0, retries = self.trap
            self.trap = None
            self.log("ISR returned to 0x%04X; stepping off again" % pc0)
            self._unapply()
            self._start_run(retries)
            return
        site = self._patched_at(pc)
        if site is not None:
            self._stop(*self._hit_report(site))
            return
        self.dbg.cpu_resume()

    # ------------------------------------------------------------------ commands

    def handle(self, cmd, payload):
        fn = self.COMMANDS.get(cmd)
        if fn is None:
            return self.cmd_unsupported(payload, cmd)
        return fn(self, payload)

    def cmd_init(self, payload):
        if self.attached:
            self.detach()
        name = PROGRAM_NAME.encode() + b"\0"
        ver, _ = self.dbg.version()
        if ver in (0x00, 0xFF):
            return bytes((1,) + DZRP_VERSION + (MACHINE_ZXNEXT,)) + \
                b"no Next on the SPI link (the app must set NR 0xA0 bit 1)\0"
        self.reset_base = self.dbg.status().had_reset
        self._pause()
        self.attached = True
        peer = payload[3:].split(b"\0")[0].decode("ascii", "replace")
        self.log("attached: %s, DZRP %d.%d.%d; CPU paused" % ((peer,) + tuple(payload[:3])))
        return bytes((0,) + DZRP_VERSION + (MACHINE_ZXNEXT,)) + name

    def cmd_close(self, payload):
        self.detach()
        return b""

    def detach(self):
        """Session over: all patches out, CPU running."""
        if not self.attached:
            return
        try:
            self._pause()
            if self.patched:
                self._finish_jr(self._pc())
                self._unapply()
            self.dbg.cpu_resume()
            self.log("detached; patches restored, CPU resumed")
        except PiDbgError as e:
            self.log("detach: %s" % e)
        self._reset_state()

    def cmd_get_registers(self, payload):
        with self.paused():
            r = self.dbg.regs_read(GET_REGS)
        slots = self._slots()
        words = [r[i] << 8 | r[i + 1] for i in range(0, 24, 2)]
        im = r[26] >> IM_SHIFT & 3
        return struct.pack("<12H", *words) + bytes((r[24], r[25], im if im <= 2 else 0, 0, 8)) + bytes(slots)

    def cmd_set_register(self, payload):
        idx, value = payload[0], payload[1] | payload[2] << 8
        regs = SET_REG.get(idx)
        if regs is None:
            self.log("set register %d: not writable over SPI; ignored" % idx)
            return b""
        with self.paused():
            if len(regs) == 2:
                self.dbg.reg_write(regs[0], value >> 8 & 0xFF)
                self.dbg.reg_write(regs[1], value & 0xFF)
            else:
                self.dbg.reg_write(regs[0], value & 0xFF)
        return b""

    def cmd_continue(self, payload):
        if self.running:
            return b""
        bps = []
        for en, lo, hi in ((payload[0], payload[1], payload[2]), (payload[3], payload[4], payload[5])):
            if en:
                bps.append(lo | hi << 8)
        self.temp = []
        for a in bps:
            try:
                self.temp.append(self._site(a, 0))
            except DzrpError as e:
                self.log("temporary breakpoint 0x%04X: %s; skipped" % (a, e))
        if len(payload) > 6 and payload[6]:
            self.log("alternate command %d ignored; temporary breakpoints used" % payload[6])
        self._start_run()
        return b""

    def cmd_pause(self, payload):
        if not self.running:
            return b""
        self._pause()
        pc = self._finish_jr(self._pc())
        site = self._patched_at(pc)
        if site is not None and (self.trap is None or site.addr != self.trap[1]):
            self._stop(*self._hit_report(site))
        else:
            self._stop(BREAK_MANUAL, pc, 0)
        return b""

    def cmd_read_mem(self, payload):            # DZRP < 2.2
        addr, n = payload[1] | payload[2] << 8, payload[3] | payload[4] << 8
        return self.cpu_read(addr, n)

    def cmd_read_mem_blocks(self, payload):
        out = bytearray()
        for i in range(4, len(payload) - 3, 4):
            addr, n = struct.unpack_from("<HH", payload, i)
            out += self.cpu_read(addr, n)
        return bytes(out)

    def cmd_write_mem(self, payload):
        addr = payload[1] | payload[2] << 8
        try:
            self.cpu_write(addr, bytes(payload[3:]))
        except DzrpError as e:
            self.log("write 0x%04X+%d refused: %s" % (addr, len(payload) - 3, e))
        return b""

    def cmd_read_bank_mem(self, payload):
        bank, off, n = payload[0], payload[1] | payload[2] << 8, payload[3] | payload[4] << 8
        return self.bank_read(bank, off, n)

    def cmd_write_bank_mem(self, payload):
        bank, off = payload[0], payload[1] | payload[2] << 8
        try:
            self.bank_write(bank, off, bytes(payload[3:]))
        except DzrpError as e:
            self.log("write bank %d +0x%04X refused: %s" % (bank, off, e))
        return b""

    def cmd_write_bank(self, payload):          # DZRP < 2.2
        try:
            self.bank_write(payload[0], 0, bytes(payload[1:]))
        except DzrpError as e:
            return b"\x01" + str(e).encode("ascii", "replace") + b"\0"
        return b"\x00"

    def cmd_set_slot(self, payload):
        slot, bank = payload[0] & 7, payload[1]
        if bank == 0xFE:
            bank = 0xFF
        self.dbg.nr_write(NR_MMU0 + slot, bank)
        return b"\x00"

    def cmd_get_nextreg(self, payload):
        return bytes((self.dbg.nr_read(payload[0]),))

    def cmd_set_nextregs(self, payload):
        for i in range(0, len(payload) - 1, 2):
            reg, val = payload[i], payload[i + 1]
            if reg in PROTECTED_NR:
                self.log("NextReg 0x%02X (%s) not written" % (reg, PROTECTED_NR[reg]))
                continue
            self.dbg.nr_write(reg, val)
        return b""

    def cmd_set_border(self, payload):          # DZRP < 2.2: no port writes over SPI
        self.log("set border: not possible over SPI; ignored")
        return b""

    def cmd_loopback(self, payload):
        return bytes(payload)

    def cmd_get_supported_commands(self, payload):
        bits = bytearray(max(SUPPORTED) // 8 + 1)
        for c in SUPPORTED:
            bits[c // 8] |= 1 << (c % 8)
        return bytes(bits)

    def cmd_add_breakpoint(self, payload):
        addr, bank1 = payload[0] | payload[1] << 8, payload[2]
        try:
            site = self._site(addr, bank1)
            others = [s for s, _ in self.user.values() if s.key != site.key]
            if self._overlaps(site, others):
                raise DzrpError("its jr $ would overlap another breakpoint")
        except DzrpError as e:
            self.log("breakpoint 0x%04X refused: %s" % (addr, e))
            return b"\x00\x00"
        bp_id = self.next_id
        self.next_id = self.next_id % 0xFFFF + 1
        self.user[bp_id] = (site, bank1)
        if self.running:
            with self.paused():
                self._guard([site])
                self._apply([site])
        return struct.pack("<H", bp_id)

    def cmd_remove_breakpoint(self, payload):
        bp_id = payload[0] | payload[1] << 8
        entry = self.user.pop(bp_id, None)
        if entry is not None and self.running:
            site = entry[0]
            still = any(s.key == site.key for s, _ in self.user.values()) or \
                any(s.key == site.key for s in self.temp) or site.key in self.simple
            if not still and site.key in self.patched:
                with self.paused():
                    self._finish_jr(self._pc())
                    self._unapply([site.key])
        return b""

    def cmd_set_breakpoints(self, payload):
        out = bytearray()
        sites = []
        for i in range(0, len(payload) - 2, 3):
            addr, bank1 = payload[i] | payload[i + 1] << 8, payload[i + 2]
            try:
                site = self._site(addr, bank1)
            except DzrpError as e:
                self.log("breakpoint 0x%04X refused: %s" % (addr, e))
                out.append(self.cpu_read(addr, 1)[0])
                continue
            entry = self.patched.get(site.key)
            out.append(entry[1][0] if entry else self.dbg.mem_read(site.page, site.off, 1)[0])
            self.simple[site.key] = (site, bank1)
            sites.append(site)
        with self.paused():
            if self.running:
                self._guard(sites)
            self._apply(sites)
        return bytes(out)

    def cmd_restore_mem(self, payload):
        with self.paused():
            for i in range(0, len(payload) - 3, 4):
                addr, bank1, value = payload[i] | payload[i + 1] << 8, payload[i + 2], payload[i + 3]
                try:
                    site = self._site(addr, bank1)
                except DzrpError:
                    continue
                self.simple.pop(site.key, None)
                entry = self.patched.get(site.key)
                if entry is None:
                    continue
                if self.running:
                    self._finish_jr(self._pc())
                entry[1] = bytes((value,)) + entry[1][1:]
                self._unapply([site.key])
        return b""

    # Well-formed answers for commands the bridge cannot do, so a DeZog that sends them anyway
    # (3.7 does not ask CMD_GET_SUPPORTED_COMMANDS) gets a parseable reply.
    def cmd_unsupported(self, payload, cmd):
        self.log("command %d not supported" % cmd)
        if cmd == CMD_GET_SPRITES_PALETTE:
            return bytes(512)
        if cmd == CMD_GET_SPRITES_CLIP_WINDOW_AND_CONTROL:
            return bytes(5)
        if cmd == CMD_GET_SPRITES and len(payload) >= 2:
            return bytes(5 * payload[1])
        if cmd == CMD_GET_SPRITE_PATTERNS and len(payload) >= 2:
            return bytes(256 * payload[1])
        if cmd == CMD_READ_PORT:
            return b"\xFF"
        if cmd == CMD_EXEC_ASM:
            return b"\x01" + bytes(8)
        if cmd == CMD_ADD_WATCHPOINT:
            return b"\x01"
        return b""

    COMMANDS = {
        CMD_INIT: cmd_init, CMD_CLOSE: cmd_close, CMD_GET_REGISTERS: cmd_get_registers,
        CMD_SET_REGISTER: cmd_set_register, CMD_WRITE_BANK: cmd_write_bank, CMD_CONTINUE: cmd_continue,
        CMD_PAUSE: cmd_pause, CMD_READ_MEM: cmd_read_mem, CMD_WRITE_MEM: cmd_write_mem,
        CMD_SET_SLOT: cmd_set_slot, CMD_GET_NEXTREG: cmd_get_nextreg, CMD_SET_BORDER: cmd_set_border,
        CMD_SET_BREAKPOINTS: cmd_set_breakpoints, CMD_RESTORE_MEM: cmd_restore_mem,
        CMD_LOOPBACK: cmd_loopback, CMD_GET_SUPPORTED_COMMANDS: cmd_get_supported_commands,
        CMD_READ_BANK_MEM: cmd_read_bank_mem, CMD_WRITE_BANK_MEM: cmd_write_bank_mem,
        CMD_SET_NEXTREGS: cmd_set_nextregs, CMD_READ_MEM_BLOCKS: cmd_read_mem_blocks,
        CMD_ADD_BREAKPOINT: cmd_add_breakpoint, CMD_REMOVE_BREAKPOINT: cmd_remove_breakpoint,
    }


def frame_response(seq, payload):
    return struct.pack("<I", 1 + len(payload)) + bytes((seq,)) + payload


def frame_notification(payload):
    return struct.pack("<I", 1 + len(payload)) + b"\x00" + payload


class Server:
    """One DeZog client at a time over TCP; polls the bridge between requests."""

    def __init__(self, dbg, host="127.0.0.1", port=11000, poll_ms=5, log=None, lock_path=None):
        self.log = log or (lambda *a: None)
        self._lock_fd = take_lock(lock_path) if lock_path else None
        self.bridge = Bridge(dbg, poll_s=poll_ms / 1000.0, log=self.log)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            self.sock.bind((host, port))
            self.sock.listen(1)
        except OSError:
            self.sock.close()
            if self._lock_fd is not None:
                os.close(self._lock_fd)
            raise
        self.port = self.sock.getsockname()[1]
        self.client = None
        self.buf = b""
        self._stop = False

    def shutdown(self):
        self._stop = True

    def close(self):
        self._drop_client()
        self.sock.close()
        if self._lock_fd is not None:
            os.close(self._lock_fd)
            self._lock_fd = None

    def _drop_client(self):
        if self.client is not None:
            self.bridge.detach()
            try:
                self.client.close()
            except OSError:
                pass
            self.client = None
            self.buf = b""

    def _send(self, data):
        self.client.sendall(data)

    def _flush(self):
        while self.bridge.out:
            self._send(frame_notification(self.bridge.out.pop(0)))

    def _process(self):
        """Handle every complete request in the buffer. Returns True after CMD_CLOSE."""
        while len(self.buf) >= 6:
            (n,) = struct.unpack_from("<I", self.buf)
            if len(self.buf) < 6 + n:
                return False
            seq, cmd = self.buf[4], self.buf[5]
            payload = self.buf[6:6 + n]
            self.buf = self.buf[6 + n:]
            resp = self.bridge.handle(cmd, payload)
            self._send(frame_response(seq, resp))
            self._flush()                       # notifications always follow the response
            if cmd == CMD_CLOSE:
                return True
        return False

    def serve_forever(self):
        sel = selectors.DefaultSelector()
        sel.register(self.sock, selectors.EVENT_READ)

        def drop(why):
            self.log(why)
            if self.client is not None:
                sel.unregister(self.client)
            self._drop_client()

        try:
            while not self._stop:
                due = self.bridge.poll_due()
                for key, _ in sel.select(0.1 if due is None else min(due, 0.1)):
                    if key.fileobj is self.sock:
                        conn, peer = self.sock.accept()
                        if self.client is not None:
                            self.log("refused %s:%d: a debugger is already attached" % peer[:2])
                            conn.close()
                            continue
                        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                        self.client = conn
                        sel.register(conn, selectors.EVENT_READ)
                        self.log("connection from %s:%d" % peer[:2])
                        continue
                    try:
                        data = self.client.recv(65536)
                    except OSError:
                        data = b""
                    if not data:
                        drop("connection closed by DeZog")
                        continue
                    self.buf += data
                    try:
                        if self._process():
                            drop("session closed (CMD_CLOSE)")
                    except Exception as e:      # keep serving: drop this session, restore memory
                        drop("error: %r; dropping the connection" % e)
                due = self.bridge.poll_due()
                if self.client is not None and due is not None and due <= 0:
                    try:
                        self.bridge.poll()
                        self._flush()
                    except Exception as e:
                        drop("poll error: %r; dropping the connection" % e)
        finally:
            sel.close()
