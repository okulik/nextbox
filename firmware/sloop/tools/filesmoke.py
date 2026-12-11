#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make filesmoke: a song saved to the Next's card, a new song, the song opened again from the card, saved again; run on
the Pi (plan 4 task 16, spec 13 row 110).

Needs nextbox-sloop running on the Next, attached, stopped and on TRACKS (or a screen BREAK leaves), nobody at the
keys, and nextboxd started with --dump-dir DIR (NEXTBOXD_ARGS="--dump-dir /tmp/nbdump"): nextboxd then writes every
song image it makes as DIR/made-N.nxb and every one it takes as DIR/took-N.nxb (engine_sloop.c). filesmoke types keys
into the app as a person would: with the Z80 paused (pidbg), it appends UI key codes to the app's key ring at
kbd_ui_head (platform/next/common/kbd.asm: kbd_ui_head, kbd_ui_tail, kbd_ui_drop, and the ring of --ui-size codes at
--ui-buf, after them: since plan 5a the hold keys and kbd_ticks sit between) and moves the head, then lets the Z80
run; a chord (S+O: SYMBOL SHIFT down, O down, O up, SYMBOL SHIFT up) goes in one pause. It reads the app (the screen,
the song name, the file job, OPEN's list) at the addresses of the build's map
(--args-from-map, on the Mac) and the Pi's state block in the mailbox. The steps:

  1. a pattern on track 1 and the sections: S+1; a note through the event ring (smoke.py); the SEQ layer (S+S) and
     steps 1 5 9 13 set where they are off; S+S. The SAVE layer (S+O): Q stores the loop into A (Q again when A is
     used: the Pi asks AGAIN), W E R store it into B C D where they are empty, so the song order has what it plays;
     S+O;
  2. SAVE (S+O, S): the file job ends with the song saved (SLS_CHG_SAVED = SLS_CHG); one new made-N.nxb;
  3. NEW SONG (S+O, F, and F again when it asks): another name;
  4. OPEN (S+O, A): once listed, DOWN to the saved song, ENTER (again when it asks): TAKEN OK, the name back; a new
     took-N.nxb;
  5. SAVE again: one new made-N.nxb.
Expected: the image taken equals the first one made, byte for byte (the card gave back what was written), and the
second one made equals the first (load and save change nothing). The image taken, the card's bytes as the app read
them, is copied to --out for the acceptance test on the Mac (make filesmoke: test_sloop_files --accept).

It also prints what it measured: each job's time (from the key to the end of the file job, and SAVING to SAVED as the
corner shows it), the longest frame while it ran (the app's heartbeat, polled: a frame is 20 ms of kbd_ticks, which
stop during an esxDOS call, plus the calls), what files.c timed itself (files_tm in bank 31: each job from its start
to its end, and the longest esxDOS call since the app started, in ticks of CTC channel 0, which CTC channels 1 and 2
count while interrupts are off), render CPU (nextboxd's period_ns_avg / 1,451,247 ns, sampled every
100 ms) stopped and idle, and while saving and loading, and nextboxd's xruns before and after.
Prints "filesmoke OK" or what failed (exit 1).
"""
import argparse
import os
import re
import shutil
import sys
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
for _p in (_HERE, os.path.join(_HERE, "nxdev"),                    # on the Pi: /opt/nextbox
           os.path.join(_HERE, "..", "..", "..", "platform", "tools"),
           os.path.join(_HERE, "..", "..", "..", "platform", "tools", "nxdev")):
    if os.path.isdir(_p) and _p not in sys.path:
        sys.path.insert(0, _p)
import pidbg  # noqa: E402
import smoke  # noqa: E402

DUMP_DIR = "/tmp/nbdump"
OUT = "/tmp/filesmoke-card.nxb"
PERIOD_NS = 1451247          # 64 frames at 44,100 Hz: render CPU = period_ns_avg / PERIOD_NS
POLL_S = 0.002
STATS_S = 0.1

# The mailbox (platform/proto/slnx.h)
OFF_APP_HB = 0x06
OFF_STATE_SEQ, OFF_STATE = 0x700, 0x710
# The state block (firmware/sloop/proto/sloop_state.h)
SLS_FLAGS, SLS_F_PLAYING = 0, 0x01
SLS_BPM = 4
SLS_TRK_OCC0 = 16 + 16       # SLS_TRK(0) + SLS_T_OCC: 8 bytes, bit j of byte j / 8 is step j
SLS_REC = 112
SLS_MSG_SEQ, SLS_MSG, SLS_MSG_LEN = 127, 132, 24
SLS_SEC_USED = 229
SLS_SONG_N, SLS_SONG_E = 241, 245
SLS_CHG, SLS_CHG_SAVED = 277, 279
SLS_JOB, SLS_JOB_KIND, SLS_JOB_RES = 285, 286, 287
SLS_LEN = 292
J_TAKEN, K_SONG, R_OK = 4, 1, 0
# The app (firmware/sloop/next): cards.h screens; the variables of files.c (fs_t, files_ram) and open.c (op_t,
# open_ram) after their esx_regs_t (9 bytes); the list page (open.h)
SCREEN_TRACKS, SCREEN_STEPS, SCREEN_SAVE, SCREEN_OPEN = 0, 3, 7, 9
FS_JOB = 9                   # job, ph, st: the job, its phase, the step (files.c)
STEPS = ("", "MAKE", "MADE", "MKDIR 1", "MKDIR 2", "CREATE", "WRITE", "CLOSE", "UNLINK", "RENAME", "OPEN", "FSTAT",
         "READ", "CLOSE", "TAKE", "TAKEN", "OPENDIR", "READDIR", "CLOSEDIR", "DELETE", "NEW", "SAID")   # S_*, L_*...
OP_ST, OP_N, OP_CUR = 15, 17, 21
OL_REC0, OLR_LEN, OLR_CUT, OLR_NAME = 510, 0, 1, 9
# UI key codes (keys.h): row << 3 | bit, 0x80 on release
KC_REL = 0x80
KC_1, KC_Q, KC_W, KC_E, KC_R, KC_A, KC_S, KC_F, KC_Z = 0x18, 0x10, 0x11, 0x12, 0x13, 0x08, 0x09, 0x0B, 0x01
KC_O, KC_ENTER, KC_SS, KC_DOWN, KC_BREAK = 0x29, 0x30, 0x39, 0x42, 0x4D
STEP_KEYS = ((0, KC_1), (4, KC_Q), (8, KC_A), (12, KC_Z))     # steps 1 5 9 13: tiles 0 4 8 12 of the SEQ layer
NOTE = 48                                                     # C3, through the event ring as the keyboard sends it
FLAGS = 0x60         # its d2, the flags byte of the key events (proto/sloop_cmd.h SLK_*): layer PLAY, octave 0 (+ 3)
# files_tm (files.h files_tm_t, in bank 31): the timing files.c keeps, in ticks of CTC channel 0 (kbd.asm)
TM_LEN, TM_JOB = 34, 4       # call_max u16, call_fn, call_st, then job[15] u16 by job number
CTC_HZ = 1003.4
JOBS = {1: "SAVE", 2: "SAVE AS", 3: "OPEN", 4: "NEW SONG", 5: "SETTINGS", 6: "DELETE", 7: "AUTOSAVE", 8: "TEMP CHECK",
        10: "SAVE AS", 11: "COME-BACK", 12: "KEEP", 13: "START", 14: "SETTINGS (by itself)"}   # FJ_*, files.c J_*
FJ_SAVE, FJ_OPEN, FJ_NEW = 1, 3, 4
ESX = {0x8E: "M_GETDATE", 0x9A: "F_OPEN", 0x9B: "F_CLOSE", 0x9D: "F_READ", 0x9E: "F_WRITE", 0xA1: "F_FSTAT",
       0xA3: "F_OPENDIR", 0xA4: "F_READDIR", 0xAA: "F_MKDIR", 0xAD: "F_UNLINK", 0xB0: "F_RENAME"}   # esx.h
SYMS = ("app_screen", "app_list_page", "files_title", "files_cnr", "files_ram", "open_ram", "files_tm")
FULL_TRIES = 50


class FileSmokeError(Exception):
    pass


def tap(code):
    return [code, code | KC_REL]


def sym_shift(code):
    return [KC_SS, code, code | KC_REL, KC_SS | KC_REL]


def where(addr):
    """(page, offset) of an address of the map: resident 0x8000-0xBFFF is bank 2 (pages 4, 5, slots 4 and 5); a bank
    symbol carries its first page in the bits above 16 and is seen from 0xC000 (slot 6, and slot 7 for the next
    page)."""
    if addr > 0xFFFF:
        off = (addr & 0xFFFF) - 0xC000
        if off < 0:
            raise FileSmokeError("bank address 0x%X below 0xC000" % addr)
        return (addr >> 16) + (off >> 13), off & 0x1FFF
    if not 0x8000 <= addr <= 0xBFFF:
        raise FileSmokeError("address 0x%04X is not resident (0x8000-0xBFFF)" % addr)
    return addr >> 13, addr & 0x1FFF


def tm_job(tm, job):
    """The ticks of the last job number job, from files_tm's bytes."""
    return tm[TM_JOB + 2 * job] | tm[TM_JOB + 2 * job + 1] << 8


def tm_call_text(tm):
    t, fn, st = tm[0] | tm[1] << 8, tm[2], tm[3]
    return "the longest esxDOS call %d ticks (%.1f ms), %s %s" % (
        t, 1000.0 * t / CTC_HZ, ESX.get(fn, "0x%02X" % fn),
        "in step %s" % (STEPS[st] if st < len(STEPS) else st) if st else "outside a job")


def tm_jobs_text(tm):
    return ", ".join("%s %d ticks (%.2f s)" % (JOBS.get(j, j), tm_job(tm, j), tm_job(tm, j) / CTC_HZ)
                     for j in range(15) if tm_job(tm, j))


def args_from_map(lines):
    """filesmoke's address arguments from the lines of nextbox-sloop.map. Refuses a map without one of them, or whose
    key ring is not laid out as kbd.asm has it (head, tail, the drop count, then the ring after them)."""
    sym = {}
    for ln in lines:
        m = re.match(r"^(\S+)\s*=\s*\$([0-9A-Fa-f]+)\s*;", ln)
        if m:
            sym[m.group(1)] = int(m.group(2), 16)
    need = ["UI_N", "kbd_ui_head", "kbd_ui_tail", "kbd_ui_buf"] + ["_" + s for s in SYMS]
    missing = [n for n in need if n not in sym]
    if missing:
        raise FileSmokeError("the map has no %s" % ", ".join(missing))
    head = sym["kbd_ui_head"]
    buf = sym["kbd_ui_buf"]
    if sym["kbd_ui_tail"] != head + 1 or not head + 3 <= buf < head + 256:
        raise FileSmokeError("the key ring is not head, tail, drop, ring (kbd.asm): head 0x%X tail 0x%X ring 0x%X"
                             % (head, sym["kbd_ui_tail"], buf))
    args = ["--ui-ring", "0x%04X" % head, "--ui-size", str(sym["UI_N"]), "--ui-buf", "0x%04X" % buf]
    for s in SYMS:
        args += ["--sym", "%s=0x%X" % (s, sym["_" + s])]
    return args


def type_keys(dbg, ring, size, codes, sleep, buf=None):
    """Appends codes to the app's key ring at ring (kbd_ui_head; its entries at buf, kbd_ui_buf, by default ring + 3),
    all in one pause of the Z80: the codes first, then the head, as kbd.asm's ui_push does. Waits while the ring has
    no room for all of them."""
    page, off = where(ring)
    at = 3 if buf is None else buf - ring
    n = len(codes)
    for _ in range(FULL_TRIES):
        dbg.cpu_pause()
        try:
            dbg.wait_paused()
            head, tail = dbg.mem_read(page, off, 2)
            if size - ((head - tail) & 0xFF) >= n:
                for i, c in enumerate(codes):
                    dbg.mem_write(page, off + at + ((head + i) & (size - 1)), bytes((c,)))
                dbg.mem_write(page, off, bytes(((head + n) & 0xFF,)))     # last: publishes the codes
                return
        finally:
            dbg.cpu_resume()
        sleep(0.02)
    raise FileSmokeError("the key ring stays full (head %d, tail %d): is the app running?" % (head, tail))


def compare(a, b):
    """None when files a and b hold the same bytes, else what differs."""
    with open(a, "rb") as f:
        x = f.read()
    with open(b, "rb") as f:
        y = f.read()
    if x == y:
        return None
    if len(x) != len(y):
        return "%s is %d bytes, %s %d" % (os.path.basename(a), len(x), os.path.basename(b), len(y))
    i = next(i for i in range(len(x)) if x[i] != y[i])
    return "%s and %s differ from byte %d" % (os.path.basename(a), os.path.basename(b), i)


def snapshot(d):
    """The files in d and when each was written (one renamed meanwhile is left out: nextboxd writes NAME.tmp first)"""
    out = {}
    for n in os.listdir(d):
        try:
            out[n] = os.stat(os.path.join(d, n)).st_mtime_ns
        except FileNotFoundError:
            pass
    return out


def new_dumps(d, before, kind):
    """The song images (kind made or took) nextboxd has dumped into d since the snapshot before, in the order of N; a
    name written again counts (nextboxd counts N from 1 again when it starts)."""
    now = snapshot(d)
    names = [n for n, t in now.items() if before.get(n) != t and re.fullmatch(r"%s-(\d+)\.nxb" % kind, n)]
    return sorted(names, key=lambda n: int(re.search(r"(\d+)", n).group(1)))


class Session:
    def __init__(self, dbg, args, out, sleep, clock):
        self.dbg, self.args, self.out, self.sleep, self.clock = dbg, args, out, sleep, clock
        self.sym = {}
        for s in args.sym:
            k, _, v = s.partition("=")
            self.sym[k] = where(int(v, 0))
        missing = [s for s in SYMS if s not in self.sym]
        if missing:
            raise FileSmokeError("no address for %s (--sym NAME=ADDR, from --args-from-map)" % ", ".join(missing))
        self.page = None
        self.step_seen = ""
        self.reset_watch()

    def say(self, s):
        print("filesmoke: " + s, file=self.out, flush=True)

    # ---- reading the app and the Pi ----
    def mem(self, name, off, n):
        page, base = self.sym[name]
        return self.dbg.mem_read(page, base + off, n)

    def u8(self, name, off=0):
        return self.mem(name, off, 1)[0]

    def text(self, name, n):
        return self.mem(name, 0, n).split(b"\0")[0].decode("ascii", "replace")

    def screen(self):
        return self.u8("app_screen")

    def title(self):
        return self.text("files_title", 41)

    def corner(self):
        return "".join(chr(c + 32) for c in self.mem("files_cnr", 0, 6) if c)

    def job(self):
        return self.u8("files_ram", FS_JOB)

    def tm(self):
        return self.mem("files_tm", 0, TM_LEN)

    def tm_text(self, job):
        t = tm_job(self.tm(), job)
        return "files.c: the job %d ticks (%.2f s), %s" % (t, t / CTC_HZ, tm_call_text(self.tm()))

    def state(self):
        for _ in range(100):
            seq = self.dbg.mem_read(self.page, OFF_STATE_SEQ, 1)[0]
            if not seq & 1:
                st = self.dbg.mem_read(self.page, OFF_STATE, SLS_LEN)
                if self.dbg.mem_read(self.page, OFF_STATE_SEQ, 1)[0] == seq:
                    return st
            self.sleep(0.005)
        raise FileSmokeError("the state block stays torn")

    @staticmethod
    def u16(st, off):
        return st[off] | st[off + 1] << 8

    def msg(self, st):
        return st[SLS_MSG:SLS_MSG + SLS_MSG_LEN].split(b"\0")[0].decode("ascii", "replace")

    # ---- the watch: the frames (the app heartbeat) and the render CPU while waiting ----
    def reset_watch(self):
        self.hb = None
        self.frame_max = 0.0
        self.frame_at = ""
        self.cpu = []
        self.t_stats = 0.0

    def watch(self):
        hb = int.from_bytes(self.dbg.mem_read(self.page, OFF_APP_HB, 2), "little")
        now = self.clock()              # after the read: a read kept waiting (nextboxd has the link) delays the time
        if self.hb is None or hb != self.hb[0]:
            if self.hb is not None and (hb - self.hb[0]) & 0xFFFF == 1 and now - self.hb[1] > self.frame_max:
                self.frame_max = now - self.hb[1]
                self.frame_at = self.step_seen
            self.hb = (hb, now)
        job, _, st = self.mem("files_ram", FS_JOB, 3)
        self.step_seen = STEPS[st] if job and st < len(STEPS) else ""
        if not job:
            st = self.u8("open_ram", OP_ST)
            self.step_seen = ("", "OPEN: opendir", "OPEN: readdir", "OPEN: sort")[st] if st < 4 else ""
        if self.args.sock and now - self.t_stats >= STATS_S:
            self.t_stats = now
            p = smoke.read_stats(self.args.sock).get("period_ns_avg")
            if p:
                self.cpu.append(p)

    def at(self):
        return " (step %s)" % self.frame_at if self.frame_at else ""

    def cpu_text(self):
        if not self.cpu:
            return "render CPU not sampled"
        return "render CPU %.1f %% average, %.1f %% at most (%d samples of period_ns_avg / %d ns)" % (
            100.0 * sum(self.cpu) / len(self.cpu) / PERIOD_NS, 100.0 * max(self.cpu) / PERIOD_NS, len(self.cpu),
            PERIOD_NS)

    def wait(self, cond, timeout, what):
        for _ in range(int(timeout / POLL_S) + 1):
            self.watch()
            if cond():
                return
            self.sleep(POLL_S)
        raise FileSmokeError("timed out after %.0f s waiting for %s" % (timeout, what))

    def idle(self, seconds):
        for _ in range(int(seconds / POLL_S)):
            self.watch()
            self.sleep(POLL_S)

    # ---- the keys ----
    def keys(self, codes, settle=0.15):
        type_keys(self.dbg, self.args.ui_ring, self.args.ui_size, codes, self.sleep, getattr(self.args, "ui_buf", None))
        self.idle(settle)

    def to_screen(self, codes, screen, what):
        self.keys(codes)
        self.wait(lambda: self.screen() == screen, 2, what)

    def wait_job_end(self, timeout, what):
        self.wait(lambda: self.job() != 0 or self.corner() == "SAVING", 1, what + " to start")
        self.wait(lambda: self.job() == 0, timeout, what + " to end")

    # ---- the steps ----
    def preconditions(self):
        stats = smoke.read_stats(self.args.sock)
        if stats.get("attached") != 1:
            raise FileSmokeError("nextboxd is not attached (attached=%s)" % stats.get("attached"))
        self.page = smoke.find_mailbox(self.dbg, stats)
        if not os.path.isdir(self.args.dump_dir):
            raise FileSmokeError("no %s: start nextboxd with --dump-dir %s (NEXTBOXD_ARGS)" % (
                self.args.dump_dir, self.args.dump_dir))
        for _ in range(3):
            if self.screen() == SCREEN_TRACKS:
                break
            self.keys(tap(KC_BREAK), 0.3)
        if self.screen() != SCREEN_TRACKS:
            raise FileSmokeError("the app is not on TRACKS (screen %d)" % self.screen())
        st = self.state()
        if st[SLS_FLAGS] & SLS_F_PLAYING or st[SLS_REC] & 0x0F:
            raise FileSmokeError("the app is playing or recording: stop it first")
        self.wait(lambda: self.job() == 0, 15, "the file job running at the start to end")
        return stats

    def pattern(self):
        self.keys(sym_shift(KC_1))                            # track 1
        smoke.push_event(self.dbg, self.page, 0x90, NOTE, FLAGS, self.sleep)
        self.idle(0.1)
        smoke.push_event(self.dbg, self.page, 0x80, NOTE, FLAGS, self.sleep)
        self.to_screen(sym_shift(KC_S), SCREEN_STEPS, "the SEQ layer")
        occ = self.state()[SLS_TRK_OCC0:SLS_TRK_OCC0 + 8]
        taps = [k for s, k in STEP_KEYS if not occ[s // 8] >> (s % 8) & 1]
        for k in taps:
            self.keys(tap(k))
        self.idle(0.2)
        occ = self.state()[SLS_TRK_OCC0:SLS_TRK_OCC0 + 8]
        missing = [s + 1 for s, _ in STEP_KEYS if not occ[s // 8] >> (s % 8) & 1]
        if missing:
            raise FileSmokeError("steps %s of track 1 are not set" % missing)
        self.to_screen(sym_shift(KC_S), SCREEN_TRACKS, "TRACKS after the SEQ layer")
        self.say("track 1: steps 1 5 9 13 on (%d tapped)" % len(taps))

    def store_sections(self):
        self.to_screen(sym_shift(KC_O), SCREEN_SAVE, "the SAVE layer")
        used = self.state()[SLS_SEC_USED]
        for s, k in enumerate((KC_Q, KC_W, KC_E, KC_R)):
            if s and used >> s & 1:
                continue
            seq = self.state()[SLS_MSG_SEQ]
            self.keys(tap(k))
            if used >> s & 1:                                 # a used one: the Pi asks AGAIN first
                self.wait(lambda q=seq: self.state()[SLS_MSG_SEQ] != q, 2, "AGAIN for section %s" % "ABCD"[s])
                seq = self.state()[SLS_MSG_SEQ]
                self.keys(tap(k))
            self.wait(lambda q=seq: self.state()[SLS_MSG_SEQ] != q, 2, "SAVED %s" % "ABCD"[s])
        st = self.state()
        if st[SLS_SEC_USED] & 15 != 15:
            raise FileSmokeError("sections used 0x%X after the stores, expected A-D" % st[SLS_SEC_USED])
        self.to_screen(sym_shift(KC_O), SCREEN_TRACKS, "TRACKS after the SAVE layer")
        n = st[SLS_SONG_N]
        order = " ".join("%s%d" % ("ABCD"[st[SLS_SONG_E + 2 * i] & 3], st[SLS_SONG_E + 2 * i + 1]) for i in range(n))
        self.say("sections A-D stored; song order %s at %d BPM" % (order, self.u16(st, SLS_BPM)))

    def save(self, label):
        before = snapshot(self.args.dump_dir)
        self.to_screen(sym_shift(KC_O), SCREEN_SAVE, "the SAVE layer")
        self.reset_watch()
        t0 = self.clock()
        marks = {}

        def done():
            c = self.corner()
            if c and c not in marks:
                marks[c] = self.clock()
            return self.job() == 0
        self.keys(tap(KC_S), 0)
        self.wait(lambda: self.job() != 0 or self.corner() == "SAVING", 1, label + " to start")
        self.wait(done, 10, label + " to end")
        t = self.clock() - t0
        self.wait(lambda: done() and "SAVED" in marks, 1, label + ": SAVED in the corner")   # (the frame of the end)
        st = self.state()
        if self.u16(st, SLS_CHG_SAVED) != self.u16(st, SLS_CHG):
            raise FileSmokeError("%s: the song is still unsaved (chg %d, saved %d; message %r)" % (
                label, self.u16(st, SLS_CHG), self.u16(st, SLS_CHG_SAVED), self.msg(st)))
        made = self.wait_dump(before, "made", label)
        sv = "%.2f s SAVING to SAVED" % (marks["SAVED"] - marks["SAVING"]) if "SAVED" in marks and \
            "SAVING" in marks else "the corner showed only %s" % sorted(marks)
        self.say("%s: %s, %.2f s from the key to the end of the job (%s), longest frame %.0f ms%s, %s; %s" % (
            label, made, t, sv, 1000 * self.frame_max, self.at(), self.cpu_text(), self.tm_text(FJ_SAVE)))
        return made

    def wait_dump(self, before, kind, label):
        names = []

        def seen():
            names[:] = new_dumps(self.args.dump_dir, before, kind)
            return names
        self.wait(seen, 3, "%s: a new %s-N.nxb in %s" % (label, kind, self.args.dump_dir))
        return names[-1]

    def new_song(self):
        name = self.title()
        unsaved = self.unsaved()
        self.to_screen(sym_shift(KC_O), SCREEN_SAVE, "the SAVE layer")
        self.keys(tap(KC_F))
        if unsaved:
            self.keys(tap(KC_F))
        self.wait_job_end(5, "NEW SONG")
        if self.title() == name:
            raise FileSmokeError("NEW SONG: the name is still %r" % name)
        self.say("NEW SONG: %s; %s" % (self.title(), self.tm_text(FJ_NEW)))

    def unsaved(self):
        st = self.state()
        return self.u16(st, SLS_CHG) != self.u16(st, SLS_CHG_SAVED)

    def list_names(self):
        page = self.u8("app_list_page")
        if not page:
            raise FileSmokeError("OPEN has no list page (NO MEMORY)")
        n = self.u8("open_ram", OP_N)
        idx = self.dbg.mem_read(page, 0, 2 * n)
        names = []
        for i in range(n):
            r = idx[2 * i] | idx[2 * i + 1] << 8
            hdr = self.dbg.mem_read(page, r, OLR_NAME)
            names.append((self.dbg.mem_read(page, r + OLR_NAME, hdr[OLR_LEN]).decode("ascii", "replace"),
                          hdr[OLR_CUT]))
        return names

    def open_song(self, name):
        before = snapshot(self.args.dump_dir)
        self.reset_watch()
        t0 = self.clock()
        self.to_screen(sym_shift(KC_O), SCREEN_SAVE, "the SAVE layer")
        self.keys(tap(KC_A), 0)
        self.wait(lambda: self.screen() == SCREEN_OPEN, 2, "OPEN")
        self.wait(lambda: self.u8("open_ram", OP_ST) == 0, 10, "OPEN to list the folder")
        t_list = self.clock() - t0
        self.idle(0.5)                                        # the headers of the rows on screen, one a frame
        names = self.list_names()
        want = (name + ".nxb").upper()
        rows = [i for i, (nm, cut) in enumerate(names) if not cut and nm.upper() == want]
        if not rows:
            raise FileSmokeError("OPEN does not list %s.nxb: %s" % (name, [nm for nm, _ in names]))
        self.say("OPEN: %d files listed in %.2f s, longest frame %.0f ms (the folder read, the headers); %s is row %d"
                 % (len(names), t_list, 1000 * self.frame_max, name, rows[0] + 1))
        for _ in range(rows[0] - self.u8("open_ram", OP_CUR)):
            cur = self.u8("open_ram", OP_CUR)
            self.keys(tap(KC_DOWN), 0)
            self.wait(lambda c=cur: self.u8("open_ram", OP_CUR) == c + 1, 1, "the OPEN cursor")
        self.reset_watch()
        t0 = self.clock()
        self.keys(tap(KC_ENTER))
        if self.screen() == SCREEN_OPEN:                      # unsaved changes: ENTER AGAIN: LOSE CHANGES
            self.keys(tap(KC_ENTER), 0)
        self.wait(lambda: self.screen() != SCREEN_OPEN, 2, "OPEN to go back after ENTER")
        taken = []

        def end():                                        # TAKEN lasts until the settings write that follows
            st = self.state()
            if st[SLS_JOB] == J_TAKEN and st[SLS_JOB_KIND] == K_SONG:
                taken[:] = [st[SLS_JOB_RES]]
            return self.job() == 0
        self.wait(end, 10, "the load to end")
        t = self.clock() - t0
        st = self.state()
        if taken and taken[0] != R_OK:
            raise FileSmokeError("the load: TAKEN with result %d, expected OK" % taken[0])
        if self.title().upper() != name.upper() or self.u16(st, SLS_CHG) != self.u16(st, SLS_CHG_SAVED):
            raise FileSmokeError("the load: the song is %r, %s; expected %r as saved (message %r)" % (
                self.title(), "unsaved" if self.unsaved() else "saved", name, self.msg(st)))
        took = self.wait_dump(before, "took", "the load")
        self.say("the load: %s, %s, %.2f s from ENTER to the end of the job, longest frame %.0f ms%s, %s; %s" % (
            "TAKEN OK" if taken else "TAKEN not seen (the name and the counter right)", took, t,
            1000 * self.frame_max, self.at(), self.cpu_text(), self.tm_text(FJ_OPEN)))
        return took


def filesmoke(dbg, args, out, sleep=time.sleep, clock=time.monotonic):
    s = Session(dbg, args, out, sleep, clock)
    stats0 = s.preconditions()
    s.reset_watch()
    s.idle(2)
    s.say("start: song %s, xruns=%d, stopped and idle: longest frame %.0f ms, %s" % (
        s.title(), stats0.get("xruns", 0), 1000 * s.frame_max, s.cpu_text()))
    s.pattern()
    s.store_sections()
    name = s.title()
    made1 = s.save("SAVE")
    s.new_song()
    took = s.open_song(name)
    made2 = s.save("SAVE again")
    d = args.dump_dir
    bad = [w for w in (compare(os.path.join(d, made1), os.path.join(d, took)),
                       compare(os.path.join(d, made1), os.path.join(d, made2))) if w]
    s.reset_watch()
    s.idle(2)
    stats1 = smoke.read_stats(args.sock)
    s.say("after: stopped and idle %s; xruns %d -> %d, link_errors %d" % (
        s.cpu_text(), stats0.get("xruns", 0), stats1.get("xruns", 0), stats1.get("link_errors", 0)))
    tm = s.tm()
    s.say("files.c timing (CTC ticks of %.1f Hz): %s; the last job of each kind: %s" % (
        CTC_HZ, tm_call_text(tm), tm_jobs_text(tm)))
    if stats1.get("xruns", 0) != stats0.get("xruns", 0):
        bad.append("xruns %d -> %d" % (stats0.get("xruns", 0), stats1.get("xruns", 0)))
    if bad:
        print("filesmoke FAILED: %s" % "; ".join(bad), file=out)
        return 1
    shutil.copyfile(os.path.join(d, took), args.out)
    print("filesmoke OK (%s = %s = %s, %d bytes; the card file in %s)" % (
        made1, took, made2, os.path.getsize(args.out), args.out), file=out)
    return 0


def main(argv=None, dbg=None, out=None, sleep=time.sleep, clock=time.monotonic):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="filesmoke", description=__doc__.split("\n\n")[0])
    ap.add_argument("--args-from-map", metavar="MAP", help="print the address arguments from the map (on the Mac)")
    ap.add_argument("--ui-ring", type=lambda v: int(v, 0), help="kbd_ui_head (the map)")
    ap.add_argument("--ui-size", type=int, default=32, help="the key ring's entries, UI_N (32)")
    ap.add_argument("--ui-buf", type=lambda v: int(v, 0), help="kbd_ui_buf, its entries (the map; --ui-ring + 3)")
    ap.add_argument("--sym", action="append", default=[], metavar="NAME=ADDR", help="an app variable (the map)")
    ap.add_argument("--dump-dir", default=DUMP_DIR, help="nextboxd's --dump-dir (default %s)" % DUMP_DIR)
    ap.add_argument("--out", default=OUT, help="where the card file goes (default %s)" % OUT)
    ap.add_argument("--sock", default=smoke.STATS_SOCK, help="nextboxd's stats socket (default %s)" % smoke.STATS_SOCK)
    args = ap.parse_args(argv)
    try:
        if args.args_from_map:
            with open(args.args_from_map) as f:
                print(" ".join(args_from_map(f)), file=out)
            return 0
        if args.ui_ring is None:
            ap.error("--ui-ring is needed (from --args-from-map)")
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return filesmoke(dbg, args, out, sleep, clock)
    except (FileSmokeError, smoke.SmokeError, pidbg.PiDbgError, OSError) as e:
        print("filesmoke FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
