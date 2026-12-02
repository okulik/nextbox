# SPDX-License-Identifier: MIT
"""DZRP bridge tests: a socket client speaks DZRP to dzrp.Server(PiDbg(FakeNext()))."""
import socket
import struct
import threading
import time
import unittest

import dzrp
import pidbg
from fakenext import FakeNext
from pidbg import PiDbg, page_phys

MMU = [0xFF, 0xFF, 0x0A, 0x0B, 0x04, 0x05, 0x00, 0x01]   # as the NEX loader / push leave it
BP = 0x9729          # hello's "frames++" (slot 4 = page 4, offset 0x1729)
TIMEOUT = 2.0


def cpu_phys(addr):
    """Physical SRAM address of a CPU address in the SRAM-backed slots of MMU."""
    page = MMU[addr >> 13]
    assert page not in (0xFF, 10, 11, 14)
    return page_phys(page) + (addr & 0x1FFF)


class Client:
    def __init__(self, port):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=TIMEOUT)
        self.seq = 0
        self.buf = b""

    def close(self):
        self.sock.close()

    def send(self, cmd, payload=b""):
        self.seq = self.seq % 15 + 1
        payload = bytes(payload)
        self.sock.sendall(struct.pack("<I", len(payload)) + bytes((self.seq, cmd)) + payload)
        return self.seq

    def _read_exact(self, n):
        while len(self.buf) < n:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("server closed the connection")
            self.buf += chunk
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def read_msg(self):
        (n,) = struct.unpack("<I", self._read_exact(4))
        body = self._read_exact(n)
        return body[0], body[1:]

    def cmd(self, cmd, payload=b""):
        seq = self.send(cmd, payload)
        rseq, data = self.read_msg()
        assert rseq == seq, "response seq %d, expected %d" % (rseq, seq)
        return data

    def ntf(self):
        seq, data = self.read_msg()
        assert seq == 0, "expected a notification, got seq %d" % seq
        assert data[0] == dzrp.NTF_PAUSE
        reason = data[1]
        addr = data[2] | data[3] << 8
        bank = data[4]
        text = data[5:data.index(0, 5)].decode()
        return reason, addr, bank, text

    def no_message(self, wait=0.1):
        self.sock.settimeout(wait)
        try:
            return not self.sock.recv(1, socket.MSG_PEEK)
        except TimeoutError:
            return True
        finally:
            self.sock.settimeout(TIMEOUT)


def wait_until(cond, timeout=TIMEOUT):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if cond():
            return True
        time.sleep(0.001)
    return False


class DzrpTestBase(unittest.TestCase):
    def setUp(self):
        self.fake = FakeNext()
        self.fake.frames = None
        self.fake.nr[0x50:0x58] = bytes(MMU)
        self.dbg = PiDbg(self.fake)
        self.logs = []
        self.server = dzrp.Server(self.dbg, host="127.0.0.1", port=0, poll_ms=1, log=self.logs.append)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.c = Client(self.server.port)

    def tearDown(self):
        self.c.close()
        self.server.shutdown()
        self.thread.join(TIMEOUT)
        self.server.close()

    def init(self):
        return self.c.cmd(dzrp.CMD_INIT, bytes((2, 2, 0)) + b"test\0")

    def code(self, addr, data):
        p = cpu_phys(addr)
        self.fake.sram[p:p + len(data)] = data

    def mem(self, addr, n):
        p = cpu_phys(addr)
        return bytes(self.fake.sram[p:p + n])

    def add_bp(self, addr, bank1=0):
        data = self.c.cmd(dzrp.CMD_ADD_BREAKPOINT, struct.pack("<HB", addr, bank1) + b"\0")
        return data[0] | data[1] << 8

    def cont(self, bp1=None, bp2=None):
        payload = struct.pack("<BHBHBHH", bp1 is not None, bp1 or 0, bp2 is not None, bp2 or 0, 0, 0, 0)
        self.assertEqual(self.c.cmd(dzrp.CMD_CONTINUE, payload), b"")


class HandshakeTest(DzrpTestBase):
    def test_init_handshake(self):
        resp = self.init()
        self.assertEqual(resp[0], 0)                       # no error
        self.assertEqual(tuple(resp[1:4]), dzrp.DZRP_VERSION)
        self.assertEqual(resp[4], dzrp.MACHINE_ZXNEXT)
        self.assertTrue(resp[5:].endswith(b"\0"))
        self.assertIn(b"nxdev", resp[5:])
        self.assertTrue(self.fake.paused)                  # DeZog treats the CPU as stopped after INIT

    def test_supported_commands(self):
        self.init()
        bits = self.c.cmd(dzrp.CMD_GET_SUPPORTED_COMMANDS)

        def has(cmd):
            return cmd // 8 < len(bits) and bits[cmd // 8] >> (cmd % 8) & 1

        for cmd in (dzrp.CMD_INIT, dzrp.CMD_CLOSE, dzrp.CMD_GET_REGISTERS, dzrp.CMD_CONTINUE, dzrp.CMD_PAUSE,
                    dzrp.CMD_READ_MEM_BLOCKS, dzrp.CMD_ADD_BREAKPOINT, dzrp.CMD_REMOVE_BREAKPOINT,
                    dzrp.CMD_SET_BREAKPOINTS, dzrp.CMD_RESTORE_MEM, dzrp.CMD_GET_SUPPORTED_COMMANDS):
            self.assertTrue(has(cmd), cmd)
        for cmd in (dzrp.CMD_GET_SPRITES_PALETTE, dzrp.CMD_READ_PORT, dzrp.CMD_EXEC_ASM,
                    dzrp.CMD_INTERRUPT_ON_OFF, dzrp.CMD_ADD_WATCHPOINT, dzrp.CMD_READ_STATE):
            self.assertFalse(has(cmd), cmd)

    def test_loopback(self):
        self.init()
        self.assertEqual(self.c.cmd(dzrp.CMD_LOOPBACK, b"\x01\x02\x03"), b"\x01\x02\x03")


class LinkDownTest(unittest.TestCase):
    def test_init_reports_link_down(self):
        dbg = PiDbg(lambda tx: bytes(len(tx)))              # SPI slave off: every reply is 00
        server = dzrp.Server(dbg, host="127.0.0.1", port=0, poll_ms=1, log=lambda *a: None)
        t = threading.Thread(target=server.serve_forever, daemon=True)
        t.start()
        c = Client(server.port)
        try:
            resp = c.cmd(dzrp.CMD_INIT, bytes((2, 2, 0)) + b"test\0")
            self.assertNotEqual(resp[0], 0)
            self.assertIn(b"SPI", resp[5:])
        finally:
            c.close()
            server.shutdown()
            t.join(TIMEOUT)
            server.close()


class RegistersTest(DzrpTestBase):
    def test_get_registers_layout(self):
        r = self.fake.regs
        r[pidbg.REG_PCH], r[pidbg.REG_PCL] = 0x96, 0x9F
        r[pidbg.REG_SPH], r[pidbg.REG_SPL] = 0xFF, 0x50
        r[pidbg.REG_A], r[pidbg.REG_F] = 0x12, 0x34
        r[pidbg.REG_B], r[pidbg.REG_C] = 0x56, 0x78
        r[pidbg.REG_H], r[pidbg.REG_L] = 0x9A, 0xBC
        r[pidbg.REG_IXH], r[pidbg.REG_IXL] = 0xDE, 0xF0
        r[pidbg.REG_IYH], r[pidbg.REG_IYL] = 0x5C, 0x3A
        r[pidbg.REG_AP], r[pidbg.REG_FP] = 0x11, 0x22
        r[pidbg.REG_HP], r[pidbg.REG_LP] = 0x33, 0x44
        r[pidbg.REG_R], r[pidbg.REG_I] = 0x7F, 0x09
        r[pidbg.REG_FLAGS] = 0b00001011                    # IM field 1, IFF2, IFF1
        self.init()
        d = self.c.cmd(dzrp.CMD_GET_REGISTERS)
        w = struct.unpack("<12H", d[0:24])
        self.assertEqual(w[0], 0x969F)                     # PC
        self.assertEqual(w[1], 0xFF50)                     # SP
        self.assertEqual(w[2], 0x1234)                     # AF
        self.assertEqual(w[3], 0x5678)                     # BC
        self.assertEqual(w[5], 0x9ABC)                     # HL
        self.assertEqual(w[6], 0xDEF0)                     # IX
        self.assertEqual(w[7], 0x5C3A)                     # IY
        self.assertEqual(w[8], 0x1122)                     # AF'
        self.assertEqual(w[11], 0x3344)                    # HL'
        self.assertEqual((d[24], d[25]), (0x7F, 0x09))     # R, I
        self.assertEqual(d[26], 1)                         # IM
        self.assertEqual(d[28], 8)                         # 8 slots follow
        self.assertEqual(list(d[29:37]), MMU)

    def test_set_register(self):
        self.init()
        self.c.cmd(dzrp.CMD_SET_REGISTER, struct.pack("<BH", 0, 0x8123))      # PC
        self.c.cmd(dzrp.CMD_SET_REGISTER, struct.pack("<BH", 5, 0xBEEF))      # HL
        self.c.cmd(dzrp.CMD_SET_REGISTER, struct.pack("<BH", 15, 0x0042))     # A
        self.c.cmd(dzrp.CMD_SET_REGISTER, struct.pack("<BH", 12, 0x3F01))     # IR
        self.c.cmd(dzrp.CMD_SET_REGISTER, struct.pack("<BH", 33, 0x0077))     # H'
        r = self.fake.regs
        self.assertEqual(self.fake.pc, 0x8123)
        self.assertEqual((r[pidbg.REG_H], r[pidbg.REG_L]), (0xBE, 0xEF))
        self.assertEqual(r[pidbg.REG_A], 0x42)
        self.assertEqual((r[pidbg.REG_I], r[pidbg.REG_R]), (0x3F, 0x01))
        self.assertEqual(r[pidbg.REG_HP], 0x77)


class MemoryTest(DzrpTestBase):
    def read_blocks(self, *blocks):
        total = sum(n for _, n in blocks)
        payload = struct.pack("<I", total + 1) + b"".join(struct.pack("<HH", a, n) for a, n in blocks)
        return self.c.cmd(dzrp.CMD_READ_MEM_BLOCKS, payload)

    def test_read_mem_uses_mmu(self):
        # NR 0x52 = 10: CPU 0x4000 is page 10, which the CPU sees in the ULA BRAM (bank 5).
        self.fake.bram5[0:3] = b"\x01\x02\x03"
        self.fake.sram[page_phys(10):page_phys(10) + 3] = b"\xEE\xEE\xEE"   # stale SRAM copy: never shown
        self.code(0x8000, b"\xC3\x00\x81")
        self.fake.bram5[0x3FFF] = 0x66                       # 0x7FFF: slot 3 = page 11 = BRAM bank 5 +0x2000
        self.init()
        self.assertEqual(self.read_blocks((0x4000, 3)), b"\x01\x02\x03")
        self.assertEqual(self.read_blocks((0x7FFF, 4)), b"\x66\xC3\x00\x81")   # crosses slot 3 -> slot 4
        self.assertEqual(self.read_blocks((0x4000, 1), (0x8000, 1)), b"\x01\xC3")
        legacy = self.c.cmd(dzrp.CMD_READ_MEM, struct.pack("<BHH", 0, 0x8000, 3))    # DeZog 3.7 / CSpect
        self.assertEqual(legacy, b"\xC3\x00\x81")

    def test_read_mem_rom_slot(self):
        # Slots 0 and 1 hold 0xFF: the ROM selected by NR 0x8E (port 0x1FFD bit 2, port 0x7FFD bit 4).
        self.fake.nr[0x8E] = 0b0000_1011                  # ROM 3 (48K BASIC)
        self.fake.sram[3 * 0x4000:3 * 0x4000 + 4] = b"\xF3\xAF\x11\xFF"
        self.fake.sram[3 * 0x4000 + 0x2000] = 0x77
        self.init()
        self.assertEqual(self.read_blocks((0x0000, 4)), b"\xF3\xAF\x11\xFF")
        self.assertEqual(self.read_blocks((0x2000, 1)), b"\x77")

    def test_write_mem_crossing_slots(self):
        self.init()
        self.c.cmd(dzrp.CMD_WRITE_MEM, struct.pack("<BH", 0, 0x9FFE) + b"\xA1\xA2\xA3\xA4")
        self.assertEqual(self.mem(0x9FFE, 2), b"\xA1\xA2")
        self.assertEqual(self.mem(0xA000, 2), b"\xA3\xA4")   # slot 5 = page 5

    def test_write_mem_refused_writes_nothing(self):
        self.init()
        self.fake.frames = []
        self.c.cmd(dzrp.CMD_WRITE_MEM, struct.pack("<BH", 0, 0x3FFF) + b"\x11\x22")   # ROM, then page 10
        self.c.cmd(dzrp.CMD_SET_SLOT, bytes((7, 32)))                                # map the doorbell page
        self.c.cmd(dzrp.CMD_WRITE_MEM, struct.pack("<BH", 0, 0xDFFF) + b"\x33\x44")   # page 0 then page 32
        writes = [f for f in self.fake.frames if f[0] in (pidbg.CMD_SRAM_W, pidbg.CMD_BRAM_W)]
        self.assertEqual(writes, [])
        self.assertEqual(self.fake.bram5[0], 0)
        self.assertEqual(self.fake.sram[page_phys(0) + 0x1FFF], 0)

    def test_bank_mem(self):
        self.init()
        self.c.cmd(dzrp.CMD_WRITE_BANK_MEM, struct.pack("<BH", 100, 0x10) + b"\x5A\xA5")
        self.assertEqual(bytes(self.fake.sram[page_phys(100) + 0x10:page_phys(100) + 0x12]), b"\x5A\xA5")
        self.assertEqual(self.c.cmd(dzrp.CMD_READ_BANK_MEM, struct.pack("<BHH", 100, 0x10, 2)), b"\x5A\xA5")
        self.fake.bram7[5] = 0x99                                                    # page 14 is BRAM bank 7
        self.assertEqual(self.c.cmd(dzrp.CMD_READ_BANK_MEM, struct.pack("<BHH", 14, 5, 1)), b"\x99")
        err = self.c.cmd(dzrp.CMD_WRITE_BANK, bytes((101,)) + b"\x42" * 0x2000)       # DeZog 3.7
        self.assertEqual(err[0], 0)
        self.assertEqual(bytes(self.fake.sram[page_phys(101):page_phys(102)]), b"\x42" * 0x2000)
        err = self.c.cmd(dzrp.CMD_WRITE_BANK, bytes((40,)) + b"\x42" * 0x2000)        # .xspi staging
        self.assertNotEqual(err[0], 0)
        self.assertEqual(self.fake.sram[page_phys(39) + 0x1FFF + 1], 0)

    def test_slots_and_nextregs(self):
        self.init()
        self.assertEqual(self.c.cmd(dzrp.CMD_SET_SLOT, bytes((6, 20))), b"\x00")
        self.assertEqual(self.fake.nr[0x56], 20)
        self.c.cmd(dzrp.CMD_SET_SLOT, bytes((0, 0xFE)))                 # old DeZog ROM marker
        self.assertEqual(self.fake.nr[0x50], 0xFF)
        self.fake.nr[0x15] = 0x81
        self.assertEqual(self.c.cmd(dzrp.CMD_GET_NEXTREG, bytes((0x15,))), b"\x81")
        self.c.cmd(dzrp.CMD_SET_NEXTREGS, bytes((0x14, 0xE3, 0xA0, 0x00, 0x7F, 0x00)))
        self.assertEqual(self.fake.nr[0x14], 0xE3)
        self.assertEqual(self.fake.nr[0xA0], 0x02)                      # refused: would cut the SPI link
        self.assertEqual(self.fake.nr[0x7F], 0x00)


class SimpleModeTest(DzrpTestBase):
    def test_set_breakpoint_patches_and_restore(self):
        self.code(BP, b"\xDD\x34\xFC")
        self.init()
        orig = self.c.cmd(dzrp.CMD_SET_BREAKPOINTS, struct.pack("<HB", BP, 4 + 1))
        self.assertEqual(orig, b"\xDD")
        self.assertEqual(self.mem(BP, 3), b"\x18\xFE\xFC")              # jr $
        self.c.cmd(dzrp.CMD_RESTORE_MEM, struct.pack("<HBB", BP, 4 + 1, 0xDD))
        self.assertEqual(self.mem(BP, 3), b"\xDD\x34\xFC")              # both bytes back

    def test_restore_leaves_self_modified_code(self):
        self.code(BP, b"\xDD\x34\xFC")
        self.init()
        self.c.cmd(dzrp.CMD_SET_BREAKPOINTS, struct.pack("<HB", BP, 0))
        self.code(BP, b"\x00\x00")                                       # the program rewrote it
        self.c.cmd(dzrp.CMD_RESTORE_MEM, struct.pack("<HBB", BP, 0, 0xDD))
        self.assertEqual(self.mem(BP, 3), b"\x00\x00\xFC")

    def test_simple_mode_hit(self):
        self.code(BP, b"\xDD\x34\xFC")
        self.fake.set_pc(0x969F)
        self.init()
        self.c.cmd(dzrp.CMD_SET_BREAKPOINTS, struct.pack("<HB", BP, 5))
        self.cont()
        self.fake.set_pc(BP)
        self.assertEqual(self.c.ntf()[:3], (dzrp.BREAK_HIT, BP, 5))
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")                  # DeZog restores it in simple mode
        self.c.cmd(dzrp.CMD_RESTORE_MEM, struct.pack("<HBB", BP, 5, 0xDD))
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")


class BreakpointTest(DzrpTestBase):
    def setUp(self):
        super().setUp()
        self.code(BP, b"\xDD\x34\xFC\x20\x0D")
        self.code(0x969F, b"\xCD\x88\x96")
        self.fake.set_pc(0x969F)
        self.init()

    def test_breakpoint_hit_sends_ntf_pause(self):
        bp_id = self.add_bp(BP, 4 + 1)
        self.assertNotEqual(bp_id, 0)
        self.assertEqual(self.mem(BP, 3), b"\xDD\x34\xFC")              # only patched while running
        self.cont()
        self.assertEqual(self.mem(BP, 3), b"\x18\xFE\xFC")
        self.assertFalse(self.fake.paused)
        self.fake.set_pc(BP)                                             # the CPU reaches the jr $ and spins
        reason, addr, bank, _ = self.c.ntf()
        self.assertEqual((reason, addr, bank), (dzrp.BREAK_HIT, BP, 4 + 1))
        self.assertTrue(self.fake.paused)
        self.assertEqual(self.mem(BP, 3), b"\xDD\x34\xFC")              # restored at the stop
        regs = self.c.cmd(dzrp.CMD_GET_REGISTERS)
        self.assertEqual(regs[0] | regs[1] << 8, BP)

    def test_hit_needs_the_page_mapped(self):
        self.add_bp(BP, 4 + 1)
        self.cont()
        self.fake.nr[0x54] = 30                                          # slot 4 now shows another page
        self.fake.set_pc(BP)
        self.assertTrue(self.c.no_message(0.05))
        self.fake.nr[0x54] = 4
        self.assertEqual(self.c.ntf()[0], dzrp.BREAK_HIT)

    def test_second_byte_entry_stops_before_it_runs(self):
        # Code jumped to BP+1 (possible when BP holds a 1-byte instruction): FE xx is next.
        # The bridge must stop there (reason 255), not step it, and put the real bytes back.
        self.add_bp(BP, 5)
        self.cont()
        steps = self.fake.steps
        self.fake.set_pc(BP + 1)
        reason, addr, _, text = self.c.ntf()
        self.assertEqual((reason, addr), (dzrp.BREAK_OTHER, BP + 1))
        self.assertIn("second byte of breakpoint at 0x9729", text)
        self.assertEqual(self.fake.steps, steps)                         # nothing executed
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")                   # original code under PC again

    def test_add_while_running_with_pc_on_second_byte_is_deferred(self):
        self.add_bp(0x9000, 5)                                           # something to poll for
        self.cont()
        self.fake.set_pc(BP + 1)
        self.assertTrue(wait_until(lambda: not self.fake.paused))
        bp_id = self.add_bp(BP, 5)
        self.assertNotEqual(bp_id, 0)
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")                   # not under the CPU's next fetch
        self.fake.set_pc(BP + 3)                                         # the CPU moved on
        self.assertTrue(wait_until(lambda: self.mem(BP, 2) == b"\x18\xFE"))
        self.fake.set_pc(BP)
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_HIT, BP))

    def test_banked_hit_matches_page_and_offset(self):
        # Page 4 patched through slot 4 (0x9729); the program then runs it from slot 5 (0xB729).
        self.add_bp(BP, 4 + 1)
        self.cont()
        self.fake.nr[0x55] = 4
        self.fake.set_pc(BP + 0x2000)
        self.assertEqual(self.c.ntf()[:3], (dzrp.BREAK_HIT, BP, 5))     # DeZog's own long address

    def test_refused_temp_breakpoint_steps_once(self):
        # Step into a call to ROM: the ROM target can't be patched. Instead of running free,
        # the bridge single-steps and reports where that took it.
        self.fake.on_step = lambda: self.fake.set_pc(0x1601)
        resumes = self.fake.resumes
        self.cont(bp1=0x96A2, bp2=0x1601)
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_NONE, 0x1601))
        self.assertEqual(self.fake.steps, 1)
        self.assertEqual(self.fake.resumes, resumes)
        self.assertEqual(self.mem(0x96A2, 2), bytes(2))

    def test_step_over_rst8_never_patches_the_esxdos_function_byte(self):
        # DeZog 3.7 steps over rst 8 with temporary breakpoints at pc+1 (the esxDOS function byte)
        # and pc+2. Patching pc+1 would turn the esxDOS call into another; only pc+2 may be patched.
        self.code(0x969F, b"\xCF\x9A\x00\x00")                          # rst 8 ; db 0x9A ; nop
        self.cont(bp1=0x96A0, bp2=0x96A1)
        self.assertEqual(self.mem(0x96A0, 3), b"\x9A\x18\xFE")           # function byte untouched
        self.fake.set_pc(0x96A1)                                         # esxDOS returned past the byte
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_NONE, 0x96A1))
        self.assertEqual(self.mem(0x96A0, 3), b"\x9A\x00\x00")

    def test_step_over_other_rst_keeps_pc_plus_1(self):
        # Only rst 8 has an inline byte (esxDOS). rst 10h returns to pc+1: that breakpoint stays,
        # and DeZog's extra pc+2 is the one dropped as an overlap.
        self.code(0x969F, b"\xD7\x00\x00")
        self.cont(bp1=0x96A0, bp2=0x96A1)
        self.assertEqual(self.mem(0x96A0, 3), b"\x18\xFE\x00")
        self.fake.set_pc(0x96A0)
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_NONE, 0x96A0))

    def test_command_counts_reset_at_attach(self):
        self.c.cmd(dzrp.CMD_LOOPBACK, b"x")
        self.init()                                                      # a second INIT: new session
        self.c.cmd(dzrp.CMD_CLOSE)
        used = [m for m in self.logs if "commands used" in m]
        self.assertEqual(used[-1], "commands used (id:count): 1:1 2:1")

    def test_step_over_call_keeps_the_return_address(self):
        # DeZog 3.7 adds ret+1 to a call step-over; the overlap rule keeps ret (bp1), drops ret+1.
        self.cont(bp1=0x96A2, bp2=0x96A3)
        self.assertEqual(self.mem(0x96A2, 3), b"\x18\xFE\x00")
        self.fake.set_pc(0x96A2)
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_NONE, 0x96A2))

    def test_one_byte_instruction_breakpoint_warns(self):
        self.code(0x969C, b"\xD1")                                      # pop de: code may jump to 0x969D
        self.assertNotEqual(self.add_bp(0x969C, 5), 0)                   # accepted ...
        self.assertTrue(any("1-byte" in m for m in self.logs))           # ... with a warning
        self.logs.clear()
        self.assertNotEqual(self.add_bp(BP, 5), 0)                       # DD 34 FC: no warning
        self.assertFalse(any("1-byte" in m for m in self.logs))

    def test_temp_breakpoint_reason_0(self):
        self.cont(bp1=0x968A)                                            # step over the call
        self.assertEqual(self.mem(0x968A, 2), b"\x18\xFE")
        self.fake.set_pc(0x968A)
        reason, addr, bank, _ = self.c.ntf()
        self.assertEqual((reason, addr, bank), (dzrp.BREAK_NONE, 0x968A, 0))
        self.assertEqual(self.mem(0x968A, 2), bytes(2))
        # temporary breakpoints are forgotten after the stop
        self.fake.set_pc(0x969F)
        self.cont()
        self.assertEqual(self.mem(0x968A, 2), bytes(2))
        self.c.cmd(dzrp.CMD_PAUSE)
        self.c.ntf()

    def test_user_bp_reported_over_temp_at_same_address(self):
        self.add_bp(BP, 5)
        self.cont(bp1=BP)
        self.fake.set_pc(BP)
        self.assertEqual(self.c.ntf()[:3], (dzrp.BREAK_HIT, BP, 5))

    def test_remove_breakpoint(self):
        bp_id = self.add_bp(BP, 5)
        self.c.cmd(dzrp.CMD_REMOVE_BREAKPOINT, struct.pack("<H", bp_id))
        self.cont()
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")
        self.c.cmd(dzrp.CMD_PAUSE)
        self.assertEqual(self.c.ntf()[0], dzrp.BREAK_MANUAL)

    def test_add_breakpoint_refusals(self):
        self.assertEqual(self.add_bp(0x0038, 0), 0)                      # ROM (slot 0 = 0xFF)
        self.assertEqual(self.add_bp(0x0038, 0xFF), 0)                   # ROM bank given (0xFE + 1)
        self.assertEqual(self.add_bp(0x9FFF, 0), 0)                      # jr $ would straddle two slots
        self.assertNotEqual(self.add_bp(BP, 0), 0)
        self.assertEqual(self.add_bp(BP + 1, 0), 0)                      # overlaps BP's second byte
        self.assertEqual(self.add_bp(BP - 1, 0), 0)                      # its second byte is BP
        self.assertNotEqual(self.add_bp(BP + 2, 0), 0)

    def test_add_breakpoint_while_running_pauses_cpu(self):
        self.cont()
        seen = []
        self.fake.on_sram_write = lambda addr, data: seen.append(self.fake.paused)
        bp_id = self.add_bp(BP, 5)
        self.assertNotEqual(bp_id, 0)
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")
        self.assertTrue(seen and all(seen))                              # patched only while paused
        self.assertTrue(wait_until(lambda: not self.fake.paused))        # and running again
        self.c.cmd(dzrp.CMD_REMOVE_BREAKPOINT, struct.pack("<H", bp_id))
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")
        self.c.cmd(dzrp.CMD_PAUSE)
        self.assertEqual(self.c.ntf()[0], dzrp.BREAK_MANUAL)

    def test_pause_sends_response_then_ntf(self):
        self.cont()
        seq = self.c.send(dzrp.CMD_PAUSE)
        rseq, data = self.c.read_msg()
        self.assertEqual((rseq, data), (seq, b""))                       # the response comes first
        reason, addr, _, _ = self.c.ntf()
        self.assertEqual((reason, addr), (dzrp.BREAK_MANUAL, 0x969F))
        self.assertTrue(self.fake.paused)

    def test_pause_when_stopped_sends_no_ntf(self):
        self.assertEqual(self.c.cmd(dzrp.CMD_PAUSE), b"")
        self.assertTrue(self.c.no_message())

    def test_no_polling_without_breakpoints(self):
        pauses = self.fake.pauses
        self.cont()
        time.sleep(0.05)
        self.assertEqual(self.fake.pauses, pauses)                       # nothing to watch: the CPU runs free
        self.c.cmd(dzrp.CMD_PAUSE)
        self.c.ntf()

    def test_polling_while_breakpoints_set(self):
        self.add_bp(BP, 5)
        pauses = self.fake.pauses
        self.cont()
        self.assertTrue(wait_until(lambda: self.fake.pauses >= pauses + 5))
        self.c.cmd(dzrp.CMD_PAUSE)
        self.c.ntf()

    def test_read_mem_hides_patches_while_running(self):
        self.add_bp(BP, 5)
        self.cont()
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")
        payload = struct.pack("<I", 5) + struct.pack("<HH", BP - 1, 4)
        self.assertEqual(self.c.cmd(dzrp.CMD_READ_MEM_BLOCKS, payload), b"\x00\xDD\x34\xFC")
        self.c.cmd(dzrp.CMD_PAUSE)
        self.c.ntf()

    def test_write_mem_over_patch_while_running(self):
        self.add_bp(BP, 5)
        self.cont()
        seen = []
        self.fake.on_sram_write = lambda addr, data: seen.append(self.fake.paused)
        self.c.cmd(dzrp.CMD_WRITE_MEM, struct.pack("<BH", 0, BP) + b"\x00\x01\x02")
        self.fake.on_sram_write = None
        self.assertTrue(seen and all(seen))                              # written only while paused
        self.assertEqual(self.mem(BP, 3), b"\x18\xFE\x02")               # still trapped
        self.c.cmd(dzrp.CMD_PAUSE)
        self.c.ntf()
        self.assertEqual(self.mem(BP, 3), b"\x00\x01\x02")               # the new bytes come back

    def test_next_reset_drops_patches_without_writing(self):
        # After a reset NextZXOS may reuse the page: "restoring" old bytes would corrupt it.
        self.add_bp(BP, 5)
        self.cont()
        self.fake.had_reset = True
        reason, _, _, text = self.c.ntf()
        self.assertEqual(reason, dzrp.BREAK_OTHER)
        self.assertIn("reset", text)
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")                   # left alone
        self.c.cmd(dzrp.CMD_CLOSE)
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")

    def test_close_restores_and_resumes(self):
        self.add_bp(BP, 5)
        self.cont()
        self.assertEqual(self.c.cmd(dzrp.CMD_CLOSE), b"")
        used = [m for m in self.logs if "commands used" in m]
        self.assertEqual(used, ["commands used (id:count): 1:1 2:1 6:1 40:1"])   # INIT, CLOSE, CONTINUE, ADD
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")
        self.assertTrue(wait_until(lambda: not self.fake.paused))

    def test_disconnect_restores_and_resumes(self):
        self.add_bp(BP, 5)
        self.cont()
        self.c.close()
        self.assertTrue(wait_until(lambda: self.mem(BP, 2) == b"\xDD\x34"))
        self.assertTrue(wait_until(lambda: not self.fake.paused))
        self.c = Client(self.server.port)                                # a new session can attach
        self.assertEqual(self.init()[0], 0)


class StepOffTest(DzrpTestBase):
    """Continuing from a breakpoint: execute the instruction under it first, with the original code."""

    def setUp(self):
        super().setUp()
        self.code(BP, b"\xDD\x34\xFC\x20\x0D")
        self.fake.set_pc(BP)
        self.fake.regs[pidbg.REG_SPH], self.fake.regs[pidbg.REG_SPL] = 0xFF, 0x50
        self.init()
        self.bp_id = self.add_bp(BP, 5)

    def test_continue_from_breakpoint_steps_off_first(self):
        at_step = []

        def step():
            at_step.append(self.mem(BP, 2))
            self.fake.set_pc(BP + 3)
        self.fake.on_step = step
        self.cont()
        self.assertEqual(at_step, [b"\xDD\x34"])                         # stepped with the original code
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")                   # then patched
        self.assertFalse(self.fake.paused)
        self.fake.set_pc(BP)                                             # next frame: hit again
        self.assertEqual(self.c.ntf()[0], dzrp.BREAK_HIT)

    def test_no_step_off_when_the_page_is_not_mapped(self):
        # PC = BP but slot 4 shows another page: the breakpoint's bytes are not under the CPU.
        self.fake.nr[0x54] = 30
        self.cont()
        self.assertEqual(self.fake.steps, 0)
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")                   # armed in page 4 all the same
        self.fake.nr[0x54] = 4
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_HIT, BP))

    def test_step_off_lands_on_temp_bp_stops_at_once(self):
        self.fake.on_step = lambda: self.fake.set_pc(BP + 3)
        resumes = self.fake.resumes
        self.cont(bp1=BP + 3)
        reason, addr, _, _ = self.c.ntf()
        self.assertEqual((reason, addr), (dzrp.BREAK_NONE, BP + 3))
        self.assertEqual(self.fake.resumes, resumes)                     # never resumed
        self.assertEqual(self.mem(BP, 2), b"\xDD\x34")

    def test_step_off_interrupt_uses_return_trap(self):
        # The step takes an interrupt instead of executing the instruction at BP: PC goes to
        # the ISR and BP is pushed. The bridge must not re-report BP when the ISR returns.
        sp0 = 0xFF50
        state = {"steps": 0}

        def step():
            state["steps"] += 1
            if state["steps"] == 1:                                      # interrupt accepted
                self.fake.set_pc(0x0038)
                self.fake.regs[pidbg.REG_SPH], self.fake.regs[pidbg.REG_SPL] = 0xFF, 0x4E
                p = page_phys(1) + 0x1F4E                                # 0xFF4E: slot 7 = page 1
                self.fake.sram[p:p + 2] = struct.pack("<H", BP)
            else:                                                        # the instruction executes
                self.fake.set_pc(BP + 3)
        self.fake.on_step = step
        self.cont()
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")                   # return trap at BP
        self.assertFalse(self.fake.paused)
        # ISR returns to BP with the stack as before
        self.fake.regs[pidbg.REG_SPH], self.fake.regs[pidbg.REG_SPL] = 0xFF, sp0 & 0xFF
        self.fake.set_pc(BP)
        self.assertTrue(wait_until(lambda: state["steps"] == 2))
        self.assertTrue(wait_until(lambda: self.fake.pc == BP + 3 and not self.fake.paused))
        self.assertTrue(self.c.no_message(0.05))                         # no false hit
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")                   # the real breakpoint is armed
        self.fake.set_pc(BP)
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_HIT, BP))

    def _interrupt_step(self, pc_after, pushes):
        """on_step: the first step takes an interrupt (BP pushed) and runs `pushes` extra pushes."""
        state = {"steps": 0}

        def step():
            state["steps"] += 1
            if state["steps"] == 1:
                sp = 0xFF4E - 2 * pushes
                self.fake.set_pc(pc_after)
                self.fake.regs[pidbg.REG_SPH], self.fake.regs[pidbg.REG_SPL] = sp >> 8, sp & 0xFF
                p = page_phys(1) + 0x1F4E
                self.fake.sram[p:p + 2] = struct.pack("<H", BP)
                if pushes:
                    self.fake.sram[p - 2:p] = b"\x11\x11"
            else:
                self.fake.set_pc(BP + 3)
        self.fake.on_step = step
        return state

    def test_interrupt_detected_after_isr_first_push(self):
        # The step took the interrupt and ran the ISR's first instruction (push af at 0x0038).
        self._interrupt_step(0x0039, pushes=1)
        self.cont()
        self.assertIsNotNone(self.server.bridge.trap)

    def test_interrupt_detected_im2_after_first_push(self):
        # IM2 handler anywhere (here 0x8100): its first push leaves BP at SP+2, SP = sp0 - 4.
        self._interrupt_step(0x8101, pushes=1)
        self.cont()
        self.assertIsNotNone(self.server.bridge.trap)

    def test_interrupt_detected_at_im1_entry(self):
        self._interrupt_step(0x0038, pushes=0)
        self.cont()
        self.assertIsNotNone(self.server.bridge.trap)

    def test_trap_at_slot_edge_reports_instead(self):
        # A return trap at offset 0x1FFF would straddle two slots.
        edge = 0x9FFE                                                    # bp at 0x9FFE: second byte 0x9FFF
        self.c.cmd(dzrp.CMD_REMOVE_BREAKPOINT, struct.pack("<H", self.bp_id))
        self.code(edge, b"\x00\x00")
        self.add_bp(edge, 5)
        self.fake.set_pc(edge + 1)

        def step():
            self.fake.set_pc(0x0038)
            self.fake.regs[pidbg.REG_SPL] = 0x4E
            p = page_phys(1) + 0x1F4E
            self.fake.sram[p:p + 2] = struct.pack("<H", edge + 1)
        self.fake.on_step = step
        self.cont()
        reason, addr, _, text = self.c.ntf()
        self.assertEqual((reason, addr), (dzrp.BREAK_OTHER, edge + 1))
        self.assertIn("slot", text)
        self.assertEqual(self.mem(edge, 2), b"\x00\x00")

    def test_push_at_breakpoint_is_not_an_interrupt(self):
        # PUSH HL with HL == BP leaves the stack looking like an interrupt took BP; the opcode
        # check rules that out, so the bridge carries on stepping instead of setting a trap.
        self.code(BP, b"\xE5\x00\x00")
        self.fake.regs[pidbg.REG_H], self.fake.regs[pidbg.REG_L] = BP >> 8, BP & 0xFF
        steps = []

        def step():
            steps.append(self.fake.pc)
            if len(steps) == 1:                                          # push hl
                self.fake.set_pc(BP + 1)
                self.fake.regs[pidbg.REG_SPL] = 0x4E
                p = page_phys(1) + 0x1F4E
                self.fake.sram[p:p + 2] = struct.pack("<H", BP)
            else:                                                        # nop
                self.fake.set_pc(BP + 2)
        self.fake.on_step = step
        self.cont()
        self.assertEqual(steps, [BP, BP + 1])                            # stepped clear of both patched bytes
        self.assertEqual(self.mem(BP, 2), b"\x18\xFE")
        self.assertFalse(self.fake.paused)
        self.fake.set_pc(BP)
        self.assertEqual(self.c.ntf()[:2], (dzrp.BREAK_HIT, BP))


class DetachTest(unittest.TestCase):
    def test_detach_resumes_even_if_restore_fails(self):
        fake = FakeNext()
        b = dzrp.Bridge(PiDbg(fake), log=lambda *a: None)
        b.cmd_init(bytes((2, 0, 0)) + b"t\0")
        self.assertTrue(fake.paused)

        def boom(keys=None):
            raise RuntimeError("simulated failure")
        b._unapply = boom
        b.detach()
        self.assertFalse(fake.paused)                                    # resumed in the finally
        self.assertFalse(b.attached)


class StdinTest(unittest.TestCase):
    def test_stdin_eof_shuts_down_and_restores(self):
        # make dzrp's ssh going away closes the bridge's stdin: it must stop and restore memory.
        import os
        fake = FakeNext()
        fake.frames = None
        fake.nr[0x50:0x58] = bytes(MMU)
        p = cpu_phys(BP)
        fake.sram[p:p + 2] = b"\xDD\x34"
        r, w = os.pipe()
        server = dzrp.Server(PiDbg(fake), port=0, poll_ms=1, stdin_fd=r)
        t = threading.Thread(target=server.serve_forever, daemon=True)
        t.start()
        c = Client(server.port)
        try:
            c.cmd(dzrp.CMD_INIT, bytes((2, 0, 0)) + b"test\0")
            c.cmd(dzrp.CMD_ADD_BREAKPOINT, struct.pack("<HB", BP, 5) + b"\0")
            c.cmd(dzrp.CMD_CONTINUE, bytes(11))
            self.assertEqual(bytes(fake.sram[p:p + 2]), b"\x18\xFE")
            os.write(w, b"typed keys are ignored\n")
            time.sleep(0.05)
            self.assertTrue(t.is_alive())
            os.close(w)
            t.join(TIMEOUT)
            self.assertFalse(t.is_alive())                                # loop ended on EOF
            server.close()
            self.assertEqual(bytes(fake.sram[p:p + 2]), b"\xDD\x34")
            self.assertFalse(fake.paused)
        finally:
            c.close()
            os.close(r)


class LockTest(unittest.TestCase):
    """Only one breakpoint controller at a time (nxdev dzrp or bpbench), and no push under it."""

    def setUp(self):
        import tempfile
        self.dir = tempfile.TemporaryDirectory()
        self.path = self.dir.name + "/dzrp.lock"

    def tearDown(self):
        self.dir.cleanup()

    def test_take_lock_is_exclusive(self):
        import os
        self.assertFalse(dzrp.lock_held(self.path))                     # no file yet
        fd = dzrp.take_lock(self.path)
        self.assertTrue(dzrp.lock_held(self.path))
        with self.assertRaises(dzrp.DzrpError):
            dzrp.take_lock(self.path)
        os.close(fd)
        self.assertFalse(dzrp.lock_held(self.path))

    def test_second_server_refused(self):
        s1 = dzrp.Server(PiDbg(FakeNext()), port=0, lock_path=self.path)
        try:
            with self.assertRaises(dzrp.DzrpError):
                dzrp.Server(PiDbg(FakeNext()), port=0, lock_path=self.path)
        finally:
            s1.close()
        dzrp.Server(PiDbg(FakeNext()), port=0, lock_path=self.path).close()   # free again

    def test_push_refused_while_dzrp_runs(self):
        import contextlib
        import io
        import os
        import nxdev
        fd = dzrp.take_lock(self.path)
        fake = FakeNext()
        orig = dzrp.LOCK_PATH
        dzrp.LOCK_PATH = self.path
        try:
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc = nxdev.main(["push", "/nonexistent.nex"], xfer=fake)
        finally:
            dzrp.LOCK_PATH = orig
            os.close(fd)
        self.assertEqual(rc, 1)
        self.assertIn("nxdev dzrp", err.getvalue())
        self.assertEqual(fake.frames, [])                                # nothing sent to the Next

    def test_bpbench_refused_while_dzrp_runs(self):
        import contextlib
        import io
        import os
        import bpbench
        fd = dzrp.take_lock(self.path)
        fake = FakeNext()
        try:
            with contextlib.redirect_stderr(io.StringIO()):
                rc = bpbench.main(["--addr", "0x9729", "--lock", self.path], xfer=fake)
        finally:
            os.close(fd)
        self.assertEqual(rc, 1)
        self.assertEqual(fake.frames, [])


class NxdevCliTest(unittest.TestCase):
    def test_dzrp_subcommand(self):
        import nxdev
        made = {}

        class FakeServer:
            def __init__(self, dbg, host, port, poll_ms, log, lock_path, stdin_fd=None):
                made.update(host=host, port=port, poll_ms=poll_ms, lock_path=lock_path, stdin_fd=stdin_fd)
                self.port = port

            def serve_forever(self):
                made["served"] = True

            def close(self):
                made["closed"] = True

        orig = dzrp.Server
        dzrp.Server = FakeServer
        try:
            import io
            import contextlib
            with contextlib.redirect_stdout(io.StringIO()):
                rc = nxdev.main(["dzrp", "--port", "11001", "--poll-ms", "3"], xfer=FakeNext())
        finally:
            dzrp.Server = orig
        self.assertEqual(rc, 0)
        self.assertEqual((made["host"], made["port"], made["poll_ms"]), ("127.0.0.1", 11001, 3))
        self.assertTrue(made["served"] and made["closed"])
        self.assertIsNotNone(made["stdin_fd"])                           # watched by default

    def test_dzrp_sigint_shuts_down_and_restores(self):
        self._signal_shuts_down("SIGINT")

    def test_dzrp_sighup_shuts_down_and_restores(self):
        self._signal_shuts_down("SIGHUP")

    def _signal_shuts_down(self, name):
        # ssh dropping sends SIGHUP, Ctrl-C SIGINT: the server must leave its loop and close.
        import contextlib
        import io
        import os
        import signal
        import nxdev
        events = []

        class FakeServer:
            def __init__(self, *a, **kw):
                self.port = 11000
                self.stop = False

            def shutdown(self):
                events.append("shutdown")
                self.stop = True

            def serve_forever(self):
                os.kill(os.getpid(), getattr(signal, name))
                end = time.monotonic() + TIMEOUT
                while not self.stop and time.monotonic() < end:
                    time.sleep(0.001)

            def close(self):
                events.append("close")

        before = signal.getsignal(getattr(signal, name))
        orig = dzrp.Server
        dzrp.Server = FakeServer
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                rc = nxdev.main(["dzrp"], xfer=FakeNext())
        finally:
            dzrp.Server = orig
        self.assertEqual(rc, 0)
        self.assertEqual(events, ["shutdown", "close"])
        self.assertIs(signal.getsignal(getattr(signal, name)), before)   # handler put back


if __name__ == "__main__":
    unittest.main()
