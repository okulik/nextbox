# SPDX-License-Identifier: MIT
"""Pi debug control client for the ZX Spectrum Next FPGA (SPI slave, Pi is master).

Protocol: cores/zxnext/src/device/pi_debug_control/readme.txt. One SPI transfer
is one command; the command byte goes first, then address/length bytes, then one
junk byte before read data. Undefined transmit bytes are 0x00.
"""
import fcntl
import os
import sys
import time
from collections import namedtuple

PAUSE_LOCK = "/tmp/pidbg.lock"   # held from cpu_pause to cpu_resume, by every tool using this module
_lock_fd = None

SYS_SOFT_RESET = 0x01
SYS_HARD_RESET = 0x02
SYS_DIVMMC_NMI = 0x04
SYS_MF_NMI = 0x08
SYS_CTC3_INT = 0x10

CMD_VERSION = 0xA1
CMD_STATUS = 0xA2
CMD_SYSTEM = 0xA3
CMD_CPU_PAUSE = 0xA4
CMD_CPU_RESUME = 0xA5
CMD_CPU_STEP = 0xA6
CMD_SRAM_R = 0xA7
CMD_SRAM_W = 0xA8
CMD_BRAM_R = 0xA9
CMD_BRAM_W = 0xAA
CMD_NR_R = 0xAB
CMD_NR_W = 0xAC
CMD_REG_R = 0xAD
CMD_REG_W = 0xAE

# CPU register ids (from AlpineNext nextspi.py)
REG_A, REG_F, REG_B, REG_C, REG_D, REG_E, REG_H, REG_L = range(0x00, 0x08)
REG_AP, REG_FP, REG_BP, REG_CP, REG_DP, REG_EP, REG_HP, REG_LP = range(0x08, 0x10)
REG_IXH, REG_IXL, REG_IYH, REG_IYL = 0x10, 0x11, 0x12, 0x13
REG_SPH, REG_SPL, REG_PCH, REG_PCL = 0x14, 0x15, 0x16, 0x17
REG_I, REG_R, REG_FLAGS = 0x18, 0x19, 0x1A

BUSRQ_PAUSED = 0b10
SRAM_SIZE = 0x200000
ROM_OFFSET = 0x040000          # physical address of 8 KB page 0
PAGE_SIZE = 0x2000
# spidev's default buffer is 4096 bytes; keep each transfer under it.
MAX_XFER = 4096
SRAM_CHUNK = MAX_XFER - 7
BRAM_CHUNK = MAX_XFER - 6

# The CPU sees bank 5 (pages 10, 11) and the first half of bank 7 (page 14) in the
# FPGA's ULA block RAM, not in SRAM (checked on hardware 2026-11-30: SRAM page 10
# did not hold the screen hello drew; BRAM did). BRAM address: bit 15 selects
# bank 7; it wraps at the bank size (bank 5 16 KB, bank 7 8 KB).
BRAM_BANK7 = 0x8000
BRAM_PAGES = {10: 0x0000, 11: 0x2000, 14: BRAM_BANK7}

CAPS = ("system", "nextreg_r", "nextreg_w", "sram_rw", "cpu_pause_resume_step",
        "bram_rw", "cpu_reg_rw", "hotkeys")  # capability bits 0..7

Status = namedtuple("Status", "had_reset busrq dma_active halted error hotkeys")


class PiDbgError(Exception):
    pass


def page_phys(page):
    """Physical SRAM address of 8 KB page `page`; refuses reserved pages."""
    if not 0 <= page < 224:
        raise ValueError("page %d out of range (0..223)" % page)
    if page == 32:
        raise ValueError("page 32 (0x080000) is the AlpineNext doorbell")
    if 40 <= page <= 43:
        raise ValueError("pages 40-43 (0x090000-0x097FFF) are .xspi staging")
    return ROM_OFFSET + page * PAGE_SIZE


def page_route(page, offset, n):
    """Split (page, offset, n), which may run past the page end, into per-page pieces:
    yields (kind, address, start, length) with kind "bram" or "sram". A generator: callers
    that transfer must take list() of it first, so a refused page refuses the whole range."""
    if offset < 0 or n < 0:
        raise ValueError("negative offset or length")
    done = 0
    while done < n:
        p = page + (offset + done) // PAGE_SIZE
        o = (offset + done) % PAGE_SIZE
        k = min(PAGE_SIZE - o, n - done)
        if p in BRAM_PAGES:
            yield "bram", BRAM_PAGES[p] | o, done, k
        else:
            yield "sram", page_phys(p) + o, done, k
        done += k


def cap_names(caps):
    return [n for i, n in enumerate(CAPS) if caps >> i & 1]


class SpidevXfer:
    """spidev transport; takes /run/nextspi.lock (LOCK_EX) for each transaction."""

    def __init__(self, bus=0, dev=0, hz=2_000_000, lock="/run/nextspi.lock"):
        import spidev  # lazy: only present on the Pi
        self._spi = spidev.SpiDev()
        self._spi.open(bus, dev)
        self._spi.max_speed_hz = hz
        self._spi.mode = 0
        self._lock_path = lock

    def __call__(self, tx):
        fd = os.open(self._lock_path, os.O_CREAT | os.O_RDWR, 0o644)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            return bytes(self._spi.xfer2(list(tx)))
        finally:
            os.close(fd)  # closing releases the flock

    def close(self):
        self._spi.close()


class PiDbg:
    def __init__(self, xfer):
        self._x = xfer

    def _xfer(self, tx):
        rx = self._x(bytes(tx))
        if len(rx) != len(tx):
            raise PiDbgError("short SPI reply: %d of %d bytes" % (len(rx), len(tx)))
        return rx

    def version(self):
        rx = self._xfer((CMD_VERSION, 0, 0, 0))
        return rx[2], rx[3]

    def status(self):
        rx = self._xfer((CMD_STATUS, 0, 0, 0))
        s = rx[2]
        return Status(had_reset=bool(s & 0x80), busrq=(s >> 5) & 3,
                      dma_active=not s & 0x10, halted=not s & 0x08,
                      error=bool(s & 1), hotkeys=rx[3])

    def system(self, cmd):
        self._xfer((CMD_SYSTEM, cmd))

    def cpu_pause(self):
        """Pauses the Z80 holding PAUSE_LOCK until cpu_resume: two tools on the Pi would otherwise end each other's
        pause window (one's resume restarting the Z80 in the middle of the other's read-modify-write)."""
        global _lock_fd
        if _lock_fd is None:
            # read-only: flock needs no write access, so a lock file first made by another user (0644) still works
            _lock_fd = os.open(PAUSE_LOCK, os.O_CREAT | os.O_RDONLY, 0o666)
        try:
            fcntl.flock(_lock_fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            # another tool holds its pause window, possibly for long (a DeZog session stopped at a breakpoint):
            # say so, then wait without a timeout (the window ends when that tool resumes or exits)
            print("pidbg: waiting for another tool's pause (a DeZog session stopped?) %s" % PAUSE_LOCK,
                  file=sys.stderr, flush=True)
            fcntl.flock(_lock_fd, fcntl.LOCK_EX)
        try:
            self._xfer((CMD_CPU_PAUSE,))
        except BaseException:
            fcntl.flock(_lock_fd, fcntl.LOCK_UN)
            raise

    def cpu_resume(self):
        try:
            self._xfer((CMD_CPU_RESUME,))
        finally:
            if _lock_fd is not None:
                fcntl.flock(_lock_fd, fcntl.LOCK_UN)

    def cpu_step(self):
        self._xfer((CMD_CPU_STEP,))

    def wait_paused(self, timeout_s=0.5):
        """Wait for busrq = 10; returns that STATUS (callers can check had_reset for free)."""
        end = time.monotonic() + timeout_s
        while True:
            st = self.status()
            if st.busrq == BUSRQ_PAUSED:
                return st
            if time.monotonic() >= end:
                raise PiDbgError("CPU did not pause within %.2f s" % timeout_s)
            time.sleep(0.001)

    @staticmethod
    def _sram_hdr(cmd, phys, n):
        if not 0 <= n <= 0xFFFF:
            raise ValueError("length %d out of range" % n)
        if phys < 0 or phys + n > SRAM_SIZE:
            raise ValueError("SRAM range 0x%X+%d outside 2 MB" % (phys, n))
        return bytes((cmd, phys >> 16 & 0x1F, phys >> 8 & 0xFF, phys & 0xFF,
                      n >> 8, n & 0xFF))

    def sram_read(self, phys, n):
        if not 0 <= n <= 0xFFFF:
            raise ValueError("length %d out of range" % n)
        if phys < 0 or phys + n > SRAM_SIZE:
            raise ValueError("SRAM range 0x%X+%d outside 2 MB" % (phys, n))
        out = bytearray()
        while len(out) < n:
            k = min(SRAM_CHUNK, n - len(out))
            hdr = self._sram_hdr(CMD_SRAM_R, phys + len(out), k)
            rx = self._xfer(hdr + bytes(1 + k))
            out += rx[7:]
        return bytes(out)

    def sram_write(self, phys, data):
        data = bytes(data)
        n = len(data)
        if not 0 <= n <= 0xFFFF:
            raise ValueError("length %d out of range" % n)
        if phys < 0 or phys + n > SRAM_SIZE:
            raise ValueError("SRAM range 0x%X+%d outside 2 MB" % (phys, n))
        for off in range(0, n, SRAM_CHUNK):
            chunk = data[off:off + SRAM_CHUNK]
            self._xfer(self._sram_hdr(CMD_SRAM_W, phys + off, len(chunk)) + chunk)

    @staticmethod
    def _bram_check(addr, n):
        if not 0 <= n <= 0xFFFF:
            raise ValueError("length %d out of range" % n)
        size = 0x2000 if addr & BRAM_BANK7 else 0x4000
        if (addr & 0x7FFF) + n > size:
            raise ValueError("BRAM range 0x%04X+%d outside bank %d" % (addr, n, 7 if addr & BRAM_BANK7 else 5))

    def bram_read(self, addr, n):
        """Read ULA BRAM. addr: offset in bank 5 (0..0x3FFF), or 0x8000 | offset in bank 7 (0..0x1FFF)."""
        self._bram_check(addr, n)
        out = bytearray()
        while len(out) < n:
            k = min(BRAM_CHUNK, n - len(out))
            a = addr + len(out)
            rx = self._xfer(bytes((CMD_BRAM_R, a >> 8 & 0xFF, a & 0xFF, k >> 8, k & 0xFF, 0)) + bytes(k))
            out += rx[6:]
        return bytes(out)

    def bram_write(self, addr, data):
        """Write ULA BRAM (addressing as bram_read)."""
        data = bytes(data)
        self._bram_check(addr, len(data))
        for off in range(0, len(data), BRAM_CHUNK):
            chunk = data[off:off + BRAM_CHUNK]
            a = addr + off
            self._xfer(bytes((CMD_BRAM_W, a >> 8 & 0xFF, a & 0xFF, len(chunk) >> 8, len(chunk) & 0xFF)) + chunk)

    def mem_read(self, page, offset, n):
        """Read n bytes as the CPU sees 8 KB page `page` from `offset` (may run into the
        following pages): pages 10, 11 and 14 come from BRAM, the rest from SRAM."""
        out = bytearray(n)
        route = list(page_route(page, offset, n))   # refuse the whole range before any transfer
        for kind, addr, start, k in route:
            out[start:start + k] = (self.bram_read if kind == "bram" else self.sram_read)(addr, k)
        return bytes(out)

    def mem_write(self, page, offset, data):
        """Write as the CPU sees memory (routing as mem_read)."""
        data = bytes(data)
        route = list(page_route(page, offset, len(data)))   # refuse the whole range before any write
        for kind, addr, start, k in route:
            (self.bram_write if kind == "bram" else self.sram_write)(addr, data[start:start + k])

    def rom_read(self, rom, offset, n):
        """Read ROM `rom` (0-3, 16 KB each, at physical 0x000000) from `offset`; the ROM area
        is below page 0, so page_phys does not cover it."""
        if not 0 <= rom <= 3:
            raise ValueError("ROM %d out of range (0..3)" % rom)
        if offset < 0 or n < 0 or offset + n > 0x4000:
            raise ValueError("ROM range 0x%04X+%d outside 16 KB" % (offset, n))
        return self.sram_read(rom * 0x4000 + offset, n)

    def nr_read(self, reg):
        return self._xfer((CMD_NR_R, reg, 0, 0))[3]

    def nr_write(self, reg, val):
        self._xfer((CMD_NR_W, reg, val, 0))

    def _require_paused(self):
        if self.status().busrq != BUSRQ_PAUSED:
            raise PiDbgError("CPU must be paused for CPU register access")

    def reg_read(self, reg):
        self._require_paused()
        return self._xfer((CMD_REG_R, reg, 0, 0))[3]

    def reg_write(self, reg, val):
        self._require_paused()
        self._xfer((CMD_REG_W, reg, val, 0))

    def regs_read(self, regs):
        """Read several CPU register bytes, checking the pause once (CPU must be paused)."""
        self._require_paused()
        return bytes(self._xfer((CMD_REG_R, r, 0, 0))[3] for r in regs)

    def pc_read(self):
        """PC (CPU must be paused)."""
        hi, lo = self.regs_read((REG_PCH, REG_PCL))
        return hi << 8 | lo

    def pc_write(self, addr):
        """Set PC (CPU must be paused)."""
        self.reg_write(REG_PCH, addr >> 8 & 0xFF)
        self.reg_write(REG_PCL, addr & 0xFF)
