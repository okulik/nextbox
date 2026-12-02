# SPDX-License-Identifier: MIT
"""Software model of the Next's Pi debug control SPI slave, for tests.

FakeNext(tx) -> rx implements the FPGA byte state machine for one SPI transfer
(CS high resets, so each call starts in S_IDLE).

Test hooks: pause(), resume(), set_pc(pc), attributes sram (2 MB bytearray),
bram5 (16 KB) and bram7 (8 KB) (the ULA block RAM: what the CPU sees as pages
10-11 and 14),
nr (256), regs (256), halted, dma_active, had_reset, hotkeys, steps,
system_cmds, pause_polls (STATUS reads reporting busrq=01 before 10),
frames (list of every tx received; set to None to disable),
on_sram_write (None, or a callable(addr, data) run after each SRAM write: lets a
test model Next-side code that reacts to what the Pi writes),
on_step (None, or a callable() run after each CPU_STEP while paused: lets a test
move the PC as an executed instruction would),
on_pause (None, or a callable() run when a CPU_PAUSE takes effect: lets a test move
the PC as the code that ran since the last resume would),
pauses / resumes (counts of CPU_PAUSE taking effect and of CPU_RESUME received).
"""
from pidbg import (PiDbgError, SRAM_SIZE, SYS_SOFT_RESET, SYS_HARD_RESET,
                   REG_PCH, REG_PCL)


class FakeNextError(PiDbgError):
    pass


class FakeNext:
    VERSION = 0x10
    CAPS = 0xFF

    def __init__(self):
        self.sram = bytearray(SRAM_SIZE)
        self.bram5 = bytearray(0x4000)
        self.bram7 = bytearray(0x2000)
        self.nr = bytearray(256)
        self.nr[0xA0] = 0x02
        self.regs = bytearray(256)
        self.paused = False
        self.halted = False
        self.dma_active = False
        self.had_reset = False
        self.error = False
        self.hotkeys = 0
        self.steps = 0
        self.system_cmds = []
        self.pause_polls = 0
        self._polls_left = 0
        self._stopping = False
        self.frames = []
        self.on_sram_write = None
        self.on_step = None
        self.on_pause = None
        self.pauses = 0
        self.resumes = 0

    # test hooks
    def pause(self):
        self.paused = True
        self._stopping = False

    def resume(self):
        self.paused = False
        self._stopping = False

    @property
    def pc(self):
        return self.regs[REG_PCH] << 8 | self.regs[REG_PCL]

    def set_pc(self, pc):
        self.regs[REG_PCL] = pc & 0xFF
        self.regs[REG_PCH] = pc >> 8 & 0xFF

    def _busrq(self):
        if self._stopping:
            return 0b01
        return 0b10 if self.paused else 0b00

    def _status_byte(self):
        if self._stopping:
            if self._polls_left > 0:
                self._polls_left -= 1
            else:
                self._stopping, self.paused = False, True
                self.pauses += 1
                if self.on_pause is not None:
                    self.on_pause()
        return (self.had_reset << 7 | self._busrq() << 5
                | (not self.dma_active) << 4 | (not self.halted) << 3
                | self.error)

    def __call__(self, tx):
        tx = bytes(tx)
        if self.frames is not None:
            self.frames.append(tx)
        rx = bytearray(len(tx))
        if not tx or tx[0] >> 4 != 0xA:
            self.error = True
            return bytes(rx)
        cmd = tx[0] & 0xF
        n = len(tx)
        if cmd == 0x1:
            self._put(rx, 2, self.VERSION, self.CAPS)
        elif cmd == 0x2:
            self._put(rx, 2, self._status_byte(), self.hotkeys)
        elif cmd == 0x3 and n > 1:
            self.system_cmds.append(tx[1])
            if tx[1] & (SYS_SOFT_RESET | SYS_HARD_RESET):
                self.had_reset = True
        elif cmd == 0x4:
            if not self.paused and not self._stopping:
                self._stopping, self._polls_left = True, self.pause_polls
        elif cmd == 0x5:
            self.resumes += 1
            self.resume()
        elif cmd == 0x6:
            if self.paused:
                self.steps += 1
                if self.on_step is not None:
                    self.on_step()
            elif not self._stopping:
                self._stopping, self._polls_left = True, self.pause_polls
        elif cmd in (0x7, 0x8) and n >= 6:
            addr = (tx[1] & 0x1F) << 16 | tx[2] << 8 | tx[3]
            length = tx[4] << 8 | tx[5]
            if cmd == 0x7:
                for i in range(n - 7):
                    if i < length:
                        rx[7 + i] = self.sram[(addr + i) % SRAM_SIZE]
            else:
                data = tx[6:6 + length]
                for i, b in enumerate(data):
                    self.sram[(addr + i) % SRAM_SIZE] = b
                if self.on_sram_write is not None:
                    self.on_sram_write(addr, data)
        elif cmd in (0x9, 0xA) and n >= 5:
            addr = tx[1] << 8 | tx[2]
            length = tx[3] << 8 | tx[4]
            mem = self.bram7 if addr & 0x8000 else self.bram5
            base = addr & 0x7FFF
            if cmd == 0x9:
                for i in range(n - 6):
                    if i < length:
                        rx[6 + i] = mem[(base + i) % len(mem)]
            else:
                for i, b in enumerate(tx[5:5 + length]):
                    mem[(base + i) % len(mem)] = b
        elif cmd == 0xB and n > 1:
            self._put(rx, 3, self.nr[tx[1]])
        elif cmd == 0xC and n > 2:
            self.nr[tx[1]] = tx[2]
        elif cmd in (0xD, 0xE):
            if not self.paused:
                raise FakeNextError("CPU register access while CPU is running")
            if cmd == 0xD and n > 1:
                self._put(rx, 3, self.regs[tx[1]])
            elif cmd == 0xE and n > 2:
                self.regs[tx[1]] = tx[2]
        elif cmd != 0x0:
            self.error = True
        return bytes(rx)

    @staticmethod
    def _put(rx, pos, *vals):
        for i, v in enumerate(vals):
            if pos + i < len(rx):
                rx[pos + i] = v
