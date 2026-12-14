/* SPDX-License-Identifier: MIT */
/* filespike: esxDOS file calls from a running app on the KS3 (common/esx.h), with the memory map of the
 * tilemap apps: the mailbox in MMU slot 1 (-DMB_SLOT=1), a page of its own in slot 0 (the first bulk page), the
 * IM2 table at 0x5800 (-DKBD_IM2_I=0x58), the stack at 0x5400-0x5FFF, the tilemap on in bank 5 with a test pattern
 * (the map at 0x4000, the definitions at 0x6000), the ULA off.
 *
 * After mb_open(0) and kbd_start it waits for nextboxd (PI_HB moving, at most 5 s), checks its timing clock
 * against kbd_ticks for 25 frames, then makes one esxDOS call per frame, the frame loop (APP_HB) moving between
 * calls:
 *   (a) F_MKDIR C:/NEXTBOX and C:/NEXTBOX/SPIKE (already there is fine);
 *   (b) F_OPEN a new file with a long name, 40 F_WRITE calls of 512 bytes of a known pattern (20,480 bytes),
 *       F_CLOSE;
 *   (c) F_OPEN it again, 40 F_READ calls of 512 bytes compared with the pattern, one more F_READ that must
 *       return 0 bytes (the size is exact), F_CLOSE;
 *   (d) F_RENAME it, F_OPENDIR the folder with long names, F_READDIR until the end: the new name must be there
 *       and the old one gone; F_CLOSE the folder;
 *   (e) F_UNLINK it (also after a failed step, to leave the card clean);
 *   (f) M_GETDATE: a clock when it returns no carry.
 * A step after a failed one that needs it is skipped.
 *
 * Timing: interrupts and the CTC interrupt are off during a call, so kbd_ticks stops. The calls are timed with
 * CTC channels 1-3 as a 24-bit counter of the 1,003.4 Hz ticks of channel 0 (each ZC/TO output drives the
 * next channel: ports.txt of the Next core), read at any time, interrupts or not. 25 frames of it are compared
 * with kbd_ticks at the start (FS_CLK_*). The longest call is kept per kind.
 * Screen: after setup, a Fletcher sum of the tilemap and the tile definitions (0x4000-0x53FF, 0x6000-0x7FFF)
 * and NR 0x68, 0x6B, 0x50-0x57 and 0x8E (esx_call selects ROM 3 and puts the selection back) are kept; after
 * every call they are taken again (nothing draws between calls, so this is also the state before the next call)
 * and any difference counted.
 *
 * Test builds (platform/next/Makefile, each its own .nex):
 *   filespike-rom0 (FS_ROM0): ROM 0 selected before the calls, so they work only if esx_call selects ROM 3;
 *   filespike-sysvars (FS_SYSVARS): 0x5B00-0x5CFF (the NextZXOS paging stubs, TSTACK and the system variables,
 *   which the app area overwrites in the real app) filled with a pattern before the calls; after each call any
 *   change is recorded (FS_SV_*) and the pattern put back. The free stack from 0x5D00 to 24 bytes below the SP
 *   of main is painted too, and the lowest byte written there kept (FS_STK_LOW: the app and esxDOS together).
 *
 * The result block at offset FS_OFF of the mailbox page (NR 0x7F names it), read by tools/filecheck.py: see the
 * FS_* offsets below; the bytes F S P K, F written last once every step has run. FS_NOW moves every frame
 * after that. Caps Shift + Space runs mb_close and soft-resets.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdint.h>
#include <string.h>
#include "../common/nextreg.h"
#include "../common/kbd.h"
#include "../common/mailbox.h"
#include "../common/esx.h"
#include "../../proto/nbnx.h"

/* The stack in bank 5 between the tilemap and the definitions, as the tilemap apps have it */
#pragma output REGISTER_SP = 0x6000
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0

#define FRAME_TICKS 20                /* kbd_ticks per frame */
#define ATTACH_FRAMES 250             /* 5 s for nextboxd to attach */
#define CLK_FRAMES 25                 /* the timing clock against kbd_ticks */

/* The result block (tools/filecheck.py keeps the same offsets) */
#define FS_OFF       0x1F00
#define FS_VER       4                /* u8: FS_VERSION */
#define FS_PASS      5                /* u8: bit 0..4 = steps a..e passed */
#define FS_CLOCK     6                /* u8: bit 0 = M_GETDATE returned no carry */
#define FS_STATE     7                /* u8: FS_ST_* */
#define FS_LONG      8                /* u16 x FS_KINDS: the longest call per kind, in ticks (K_* order) */
#define FS_TWRITE    26               /* u16: (b) from the F_OPEN to the end of the F_CLOSE, ticks */
#define FS_TREAD     28               /* u16: (c) the same */
#define FS_SCR_BAD   30               /* u16: calls after which the screen sum or a register differed */
#define FS_SCR_N     32               /* u16: calls checked */
#define FS_FAIL_STEP 34               /* u8: the first failed step (0..5 = a..f), 0xFF = none */
#define FS_FAIL_ERR  35               /* u8: its esxDOS error, or ERR_DATA */
#define FS_DATE      36               /* u16: M_GETDATE BC (MS-DOS date) */
#define FS_TIME      38               /* u16: M_GETDATE DE (MS-DOS time) */
#define FS_CLK_CTC   40               /* u16: CTC ticks over CLK_FRAMES frames */
#define FS_CLK_KBD   42               /* u16: kbd_ticks over the same frames */
#define FS_NOW       44               /* u32: CTC ticks since the start, every frame */
#define FS_WORK      48               /* u32: CTC ticks since the start, when the file calls began */
#define FS_MKDIR_RC  52               /* u8 x 2: the two F_MKDIR results */
#define FS_NR8E      54               /* u8: NR 0x8E at the start (the ROM selected: bits 1-0) */
#define FS_NRB8      55               /* u8: NR 0xB8 (DivMMC entry points) */
#define FS_NRB9      56               /* u8: NR 0xB9 (entry points valid only with ROM 3) */
#define FS_NDIR      57               /* u8: entries F_READDIR returned (255 at most) */
#define FS_CALLS     58               /* u16: esxDOS calls made */
#define FS_SCR_WHAT  60               /* u8: bit 0 = screen memory, bit 1 = a register (NRS), at the first one */
#define FS_SCR_FIRST 62               /* u16: the call number of the first difference (1 = the first call) */
#define FS_SV_BAD    64               /* u16: FS_SYSVARS: calls after which 0x5B00-0x5CFF differed from the pattern */
#define FS_SV_FIRST  66               /* u16: the call number of the first one */
#define FS_SV_LO     68               /* u16: the lowest address that differed (0 = none) */
#define FS_SV_HI     70               /* u16: the highest */
#define FS_STK_LOW   72               /* u16: FS_SYSVARS: the lowest painted stack byte written (0 = none) */
#define FS_PAINT     74               /* u16: the paint ran from PAINT_LO up to here */
#define FS_LEN       80

#define FS_VERSION   2
#define FS_ST_DONE     0x01           /* every step has run */
#define FS_ST_ATTACHED 0x02           /* PI_HB moved before the first call */
#define FS_ST_SYSVARS  0x04           /* the filespike-sysvars build */
#define FS_ST_ROM0     0x08           /* the filespike-rom0 build */

#define ERR_DATA     0xFE             /* the call worked but the bytes, the length or the name were wrong */

/* kinds of call, in the order of FS_LONG */
#define K_MKDIR   0
#define K_CREATE  1                   /* F_OPEN, also the open for reading */
#define K_WRITE   2
#define K_CLOSE   3
#define K_READ    4
#define K_RENAME  5
#define K_OPENDIR 6
#define K_READDIR 7
#define K_UNLINK  8
#define FS_KINDS  9
#define K_NONE    0xFF

#define S_A 0
#define S_B 1
#define S_C 2
#define S_D 3
#define S_E 4
#define S_F 5

#define CHUNK   512
#define CHUNKS  40                    /* 20,480 bytes */

#define CTC1 0x193B
#define CTC2 0x1A3B
#define CTC3 0x1B3B

/* Every name and buffer esxDOS sees lies at 0x8000 or above (the app area) */
static const char D1[] = "C:/NEXTBOX";
static const char D2[] = "C:/NEXTBOX/SPIKE";
static const char F1[] = "C:/NEXTBOX/SPIKE/SPIKE LONG NAME 0123456789.nxb";
static const char F2[] = "C:/NEXTBOX/SPIKE/SPIKE RENAMED.nxb";
#define N1 (F1 + sizeof(D2))          /* the name in the folder, after the slash */
#define N2 (F2 + sizeof(D2))

static const uint8_t PAL[16] = {      /* RRRGGGBB; 15 is transparent */
    0x00, 0xE0, 0xFC, 0x1C, 0x1F, 0x03, 0xE3, 0xFF, 0x92, 0xF0, 0x9C, 0x13, 0x8F, 0x6D, 0xB6, 0x00,
};
static const uint8_t NRS[11] = { 0x68, 0x6B, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x8E };

/* Public: the map names them, for a look through pidbg */
uint16_t fs_frames;
uint16_t fs_longest[FS_KINDS];
uint16_t fs_calls, fs_scr_bad;
uint8_t fs_fail_step = 0xFF, fs_fail_err;

static esx_regs_t r;
static uint8_t buf[CHUNK];
static uint8_t dirent[ESX_DIRENT_MAX + 10];
static uint8_t ref_nr[sizeof NRS];
static uint16_t ref_sum;
static uint32_t clk0, call_t0;
static uint8_t t0;

static void put16(uint16_t o, uint16_t v)
{
    MB[FS_OFF + o] = (uint8_t)v;
    MB[FS_OFF + o + 1] = (uint8_t)(v >> 8);
}

static void put32(uint16_t o, uint32_t v)
{
    put16(o, (uint16_t)v);
    put16(o + 2, (uint16_t)(v >> 16));
}

/* ---- the timing clock: CTC 1-3 count the ticks of CTC 0 (kbd_start runs it at 1,003.4 Hz) ---- */

static void clk_start(void)
{
    static const uint16_t ports[3] = { CTC3, CTC2, CTC1 };
    uint8_t i;

    for (i = 0; i < 3; i++) {
        z80_outp(ports[i], 0x03);     /* reset, twice (a channel waiting for a time constant ignores the first) */
        z80_outp(ports[i], 0x03);
        z80_outp(ports[i], 0x55);     /* no interrupt, counter mode, rising edge, time constant follows */
        z80_outp(ports[i], 0x00);     /* 256 */
    }
}

/* The ticks counted since clk_start, 24 bits. The channels count down from 256 (0); the higher ones are read
 * on both sides of the lowest so a carry between the reads is never mixed in. */
static uint32_t clk(void)
{
    uint8_t a3, a2, c1, b2, b3;

    do {
        a3 = z80_inp(CTC3);
        a2 = z80_inp(CTC2);
        c1 = z80_inp(CTC1);
        b2 = z80_inp(CTC2);
        b3 = z80_inp(CTC3);
    } while (a2 != b2 || a3 != b3);
    return (uint32_t)(uint8_t)(0 - b3) << 16 | (uint16_t)(uint8_t)(0 - b2) << 8 | (uint8_t)(0 - c1);
}

/* kbd_ticks whole: the ISR may move it between the two bytes of one read */
static uint16_t ticks(void)
{
    uint16_t t;

    do
        t = kbd_ticks;
    while (t != kbd_ticks);
    return t;
}

static uint32_t elapsed(void)
{
    return (clk() - clk0) & 0xFFFFFFUL;
}

static uint16_t since(uint32_t t)
{
    uint32_t d = (clk() - t) & 0xFFFFFFUL;

    return d > 0xFFFF ? 0xFFFF : (uint16_t)d;
}

/* ---- the screen ---- */

static void screen_init(void)
{
    uint8_t *p;
    uint8_t t, x, y;

    ZXN_NEXTREG(0x6B, 0x00);                      /* the tilemap off while it is set up */
    nr_write(0x68, nr_read(0x68) | 0x80);         /* the ULA off */
    ZXN_NEXTREG(0x43, 0x30);                      /* the first tilemap palette, auto-increment */
    ZXN_NEXTREG(0x40, 0);
    for (t = 0; t < 16; t++)
        ZXN_NEXTREGA(0x41, PAL[t]);
    memset((void *)0x6000, 0, 0x2000);
    for (t = 1; t < 15; t++) {                    /* tile t: a 6 x 6 square of colour t on black */
        p = (uint8_t *)(0x6000 + (uint16_t)t * 32);
        for (y = 0; y < 6; y++, p += 4) {
            p[0] = p[1] = p[2] = (uint8_t)(t << 4 | t);
        }
    }
    p = (uint8_t *)0x4000;                        /* 80 x 32 cells: diagonal colour bars */
    for (y = 0; y < 32; y++)
        for (x = 0; x < 80; x++) {
            *p++ = (uint8_t)(1 + (uint8_t)(x + y) % 14);
            *p++ = 0;
        }
    ZXN_NEXTREG(0x6E, 0x00);                      /* the map at bank 5 + 0 */
    ZXN_NEXTREG(0x6F, 0x20);                      /* the definitions at bank 5 + 0x2000 */
    ZXN_NEXTREG(0x6C, 0x00);
    ZXN_NEXTREG(0x4C, 0x0F);
    ZXN_NEXTREG(0x4A, 0x00);
    ZXN_NEXTREG(0x2F, 0);
    ZXN_NEXTREG(0x30, 0);
    ZXN_NEXTREG(0x31, 0);
    ZXN_NEXTREG(0x1C, 0x08);                      /* the tilemap clip window: the whole screen */
    ZXN_NEXTREG(0x1B, 0);
    ZXN_NEXTREG(0x1B, 159);
    ZXN_NEXTREG(0x1B, 0);
    ZXN_NEXTREG(0x1B, 255);
    ZXN_NEXTREG(0x6B, 0xC0);                      /* on, 80 x 32, attributes, 4-bit tiles */
}

/* Fletcher sum (two 8-bit sums) of 0x4000-0x53FF and 0x6000-0x7FFF: about 19 ms */
static uint16_t screen_sum(void) __naked
{
    __asm
    ld bc, 0
    ld e, 0
    ld hl, 0x4000
    ld d, 0x14
    call fs_sum_blocks
    ld hl, 0x6000
    ld d, 0x20
    call fs_sum_blocks
    ld h, e
    ld l, c
    ret
fs_sum_blocks:
    ld b, 0
fs_sum_loop:
    ld a, (hl)
    add a, c
    ld c, a
    add a, e
    ld e, a
    inc hl
    djnz fs_sum_loop
    dec d
    jr nz, fs_sum_blocks
    ret
    __endasm;
}

static void screen_ref(void)
{
    uint8_t i;

    ref_sum = screen_sum();
    for (i = 0; i < sizeof NRS; i++)
        ref_nr[i] = nr_read(NRS[i]);
}

static void screen_check(void)
{
    uint8_t i, what = 0;

    if (screen_sum() != ref_sum)
        what |= 1;
    for (i = 0; i < sizeof NRS; i++)
        if (nr_read(NRS[i]) != ref_nr[i])
            what |= 2;
    if (what) {
        if (fs_scr_bad == 0) {
            MB[FS_OFF + FS_SCR_WHAT] = what;
            put16(FS_SCR_FIRST, fs_calls);
        }
        fs_scr_bad++;
    }
    put16(FS_SCR_BAD, fs_scr_bad);
    put16(FS_SCR_N, fs_calls);
}

/* ---- FS_SYSVARS: 0x5B00-0x5CFF overwritten, and the free stack painted ---- */

#ifdef FS_SYSVARS
#define SV_LO    0x5B00               /* the NextZXOS paging stubs, TSTACK and the system variables */
#define SV_END   0x5D00
#define PAINT_LO 0x5D00               /* the free stack under the app, up to 24 bytes below SP in main */
static uint16_t sv_bad, sv_lo, sv_hi, stk_low, paint_hi;

static uint8_t sv_pat(uint16_t a)
{
    return (uint8_t)((uint8_t)a * 37 + (uint8_t)(a >> 8) + 0x5A);
}

static void sv_fill(uint16_t lo, uint16_t hi)
{
    uint16_t a;

    for (a = lo; a < hi; a++)
        *(volatile uint8_t *)a = sv_pat(a);
}

static uint16_t sp_now(void) __naked
{
    __asm
    ld hl, 0
    add hl, sp
    ret
    __endasm;
}

static void sv_start(void)
{
    paint_hi = sp_now() - 24;            /* below sv_fill and its arguments */
    sv_fill(SV_LO, SV_END);
    sv_fill(PAINT_LO, paint_hi);
    put16(FS_PAINT, paint_hi);
}

/* After each call: the area as the pattern left it? Then filled again, so every call meets the pattern. */
static void sv_check(void)
{
    uint16_t a;
    uint8_t bad = 0;

    for (a = SV_LO; a < SV_END; a++)
        if (*(volatile uint8_t *)a != sv_pat(a)) {
            bad = 1;
            if (sv_lo == 0 || a < sv_lo)
                sv_lo = a;
            if (a > sv_hi)
                sv_hi = a;
        }
    if (bad) {
        if (sv_bad == 0)
            put16(FS_SV_FIRST, fs_calls);
        sv_bad++;
        put16(FS_SV_BAD, sv_bad);
        put16(FS_SV_LO, sv_lo);
        put16(FS_SV_HI, sv_hi);
        sv_fill(SV_LO, SV_END);
    }
    for (a = PAINT_LO; a < paint_hi; a++)
        if (*(volatile uint8_t *)a != sv_pat(a)) {
            if (stk_low == 0 || a < stk_low) {
                stk_low = a;
                put16(FS_STK_LOW, a);
            }
            break;
        }
}
#endif

/* ---- frames and calls ---- */

static void frame(void)
{
    while ((uint8_t)(*(volatile uint8_t *)&kbd_ticks - t0) < FRAME_TICKS)
        ;
    t0 = *(volatile uint8_t *)&kbd_ticks;
    fs_frames++;
    MB[NBNX_OFF_APP_HB] = (uint8_t)fs_frames;
    MB[NBNX_OFF_APP_HB + 1] = (uint8_t)(fs_frames >> 8);
    put32(FS_NOW, elapsed());
    if ((kbd_held(0) & 0x01) && (kbd_held(7) & 0x01)) {   /* Caps Shift + Space */
        mb_close();
        nr_write(NR_RESET, 0x01);
    }
}

/* One call per frame: r set by the caller. Times it (call_t0 keeps its start), checks the screen after it. */
static uint8_t call(uint8_t kind, uint8_t fn)
{
    uint16_t dt;
    uint8_t rc;

    frame();
    call_t0 = clk();
    rc = esx_call(fn, &r);
    dt = since(call_t0);
    if (kind != K_NONE && dt > fs_longest[kind]) {
        fs_longest[kind] = dt;
        put16(FS_LONG + 2 * kind, dt);
    }
    fs_calls++;
    put16(FS_CALLS, fs_calls);
    screen_check();
#ifdef FS_SYSVARS
    sv_check();
#endif
    return rc;
}

static void fail(uint8_t step, uint8_t err)
{
    if (fs_fail_step == 0xFF) {
        fs_fail_step = step;
        fs_fail_err = err;
        MB[FS_OFF + FS_FAIL_STEP] = step;
        MB[FS_OFF + FS_FAIL_ERR] = err;
    }
}

static uint8_t pat(uint16_t i)
{
    return (uint8_t)((uint8_t)i * 7 + (uint8_t)(i >> 8) * 13 + 1);
}

/* the names compare without case, as esxDOS does */
static uint8_t name_eq(const char *a, const char *b)
{
    char x, y;

    do {
        x = *a++;
        y = *b++;
        if (x >= 0x61 && x <= 0x7A)          /* a..z */
            x -= 32;
        if (y >= 0x61 && y <= 0x7A)
            y -= 32;
        if (x != y)
            return 0;
    } while (x);
    return 1;
}

static uint8_t f_open(const char *name, uint8_t mode)
{
    r.a = ESX_DRIVE_DEFAULT;
    r.ix = (uint16_t)name;
    r.bc = (uint16_t)mode << 8;
    r.de = 0;
    return call(K_CREATE, ESX_F_OPEN);
}

static uint8_t f_close(uint8_t h)
{
    r.a = h;
    return call(K_CLOSE, ESX_F_CLOSE);
}

static uint8_t by_name(uint8_t kind, uint8_t fn, const char *name)
{
    r.a = ESX_DRIVE_DEFAULT;
    r.ix = (uint16_t)name;
    return call(kind, fn);
}

static uint8_t f_rw(uint8_t kind, uint8_t fn, uint8_t h)
{
    r.a = h;
    r.ix = (uint16_t)buf;
    r.bc = CHUNK;
    return call(kind, fn);
}

/* (b): 0 if the file was not created, 1 if it was (whether or not the rest worked) */
static uint8_t step_write(void)
{
    uint32_t t;
    uint16_t off = 0, j;
    uint8_t h, k, rc;

    if ((rc = f_open(F1, ESX_MODE_WRITE | ESX_MODE_CREAT_TRUNC)) != 0) {
        fail(S_B, rc);
        return 0;
    }
    t = call_t0;
    h = r.a;
    for (k = 0; k < CHUNKS; k++) {
        for (j = 0; j < CHUNK; j++)
            buf[j] = pat(off + j);
        if ((rc = f_rw(K_WRITE, ESX_F_WRITE, h)) != 0 || r.bc != CHUNK) {
            fail(S_B, rc ? rc : ERR_DATA);
            break;
        }
        off += CHUNK;
    }
    if ((rc = f_close(h)) != 0)
        fail(S_B, rc);
    put16(FS_TWRITE, since(t));
    return 1;
}

static void step_read(void)
{
    uint32_t t;
    uint16_t off = 0, j;
    uint8_t h, k, rc;

    if ((rc = f_open(F1, ESX_MODE_READ | ESX_MODE_OPEN_EXIST)) != 0) {
        fail(S_C, rc);
        return;
    }
    t = call_t0;
    h = r.a;
    for (k = 0; k <= CHUNKS; k++) {               /* the last read must return 0 bytes */
        memset(buf, 0, CHUNK);
        if ((rc = f_rw(K_READ, ESX_F_READ, h)) != 0) {
            fail(S_C, rc);
            break;
        }
        if (r.bc != (k < CHUNKS ? CHUNK : 0)) {
            fail(S_C, ERR_DATA);
            break;
        }
        for (j = 0; k < CHUNKS && j < CHUNK; j++)
            if (buf[j] != pat(off + j)) {
                fail(S_C, ERR_DATA);
                k = CHUNKS;
                break;
            }
        off += CHUNK;
    }
    if ((rc = f_close(h)) != 0)
        fail(S_C, rc);
    put16(FS_TREAD, since(t));
}

/* (d): returns the name the file has now */
static const char *step_rename(void)
{
    uint8_t h, rc, n = 0, seen_new = 0, seen_old = 0;

    r.de = (uint16_t)F2;
    if ((rc = by_name(K_RENAME, ESX_F_RENAME, F1)) != 0) {
        fail(S_D, rc);
        return F1;
    }
    r.bc = (uint16_t)ESX_DIR_LFN << 8;
    if ((rc = by_name(K_OPENDIR, ESX_F_OPENDIR, D2)) != 0) {
        fail(S_D, rc);
        return F2;
    }
    h = r.a;
    for (;;) {
        r.a = h;
        r.ix = (uint16_t)dirent;
        if ((rc = call(K_READDIR, ESX_F_READDIR)) != 0) {
            fail(S_D, rc);
            break;
        }
        if (r.a == 0)
            break;
        dirent[sizeof dirent - 1] = 0;
        if (name_eq((const char *)dirent + 1, N2))
            seen_new = 1;
        if (name_eq((const char *)dirent + 1, N1))
            seen_old = 1;
        if (++n == 255)
            break;
    }
    MB[FS_OFF + FS_NDIR] = n;
    if ((rc = f_close(h)) != 0)
        fail(S_D, rc);
    if (!seen_new || seen_old)
        fail(S_D, ERR_DATA);
    return F2;
}

static void run(void)
{
    const char *now;
    uint8_t pass = 0, rc1, rc2, f;

    /* (a) */
    rc1 = by_name(K_MKDIR, ESX_F_MKDIR, D1);
    rc2 = by_name(K_MKDIR, ESX_F_MKDIR, D2);
    MB[FS_OFF + FS_MKDIR_RC] = rc1;
    MB[FS_OFF + FS_MKDIR_RC + 1] = rc2;
    if (rc1 != 0 && rc1 != ESX_EEXIST)
        fail(S_A, rc1);
    else if (rc2 != 0 && rc2 != ESX_EEXIST)
        fail(S_A, rc2);
    else
        pass |= 1 << S_A;
    if (pass & (1 << S_A)) {
        /* (b) */
        f = fs_fail_step;
        if (step_write()) {
            if (fs_fail_step == f) {
                pass |= 1 << S_B;
                /* (c) */
                step_read();
                if (fs_fail_step == f)
                    pass |= 1 << S_C;
                /* (d) */
                f = fs_fail_step;
                now = step_rename();
                if (fs_fail_step == f)
                    pass |= 1 << S_D;
            } else {
                now = F1;
            }
            /* (e), also after a failure */
            f = fs_fail_step;
            if ((rc1 = by_name(K_UNLINK, ESX_F_UNLINK, now)) != 0)
                fail(S_E, rc1);
            if (fs_fail_step == f)
                pass |= 1 << S_E;
        }
    }
    MB[FS_OFF + FS_PASS] = pass;
    /* (f) */
    if (call(K_NONE, ESX_M_GETDATE) == 0) {
        MB[FS_OFF + FS_CLOCK] = 1;
        put16(FS_DATE, r.bc);
        put16(FS_TIME, r.de);
    }
}

int main(void)
{
    uint8_t page, nr8e, nrb8, nrb9;
    uint16_t i, k0, hb;
    uint32_t c0;

    nr8e = nr_read(0x8E);
    nrb8 = nr_read(0xB8);
    nrb9 = nr_read(0xB9);
    page = mb_open(0);
    if (page == 0xFF || mb_bulk[0] == 0xFF) {
        z80_outp(0xFE, 2);                        /* red border: NextZXOS gave no page */
        for (;;)
            ;
    }
#ifdef FS_ROM0
    /* filespike-rom0: ROM 0 selected before the calls, so they work only if esx_call selects ROM 3.
     * The NR 0x8E write sets mmu0 = mmu1 = 0xFF, so the mailbox goes back at once (interrupts are off here). */
    nr_write(0x8E, 0x00);
    ZXN_WRITE_MMU1(page);
    nr8e = nr_read(0x8E);
#endif
    for (i = 0; i < FS_LEN; i++)
        MB[FS_OFF + i] = 0;                       /* no result yet */
    MB[FS_OFF + FS_VER] = FS_VERSION;
    MB[FS_OFF + FS_FAIL_STEP] = 0xFF;
    MB[FS_OFF + FS_NR8E] = nr8e;
    MB[FS_OFF + FS_NRB8] = nrb8;
    MB[FS_OFF + FS_NRB9] = nrb9;
    nr_write(0x07, 0x03);                         /* 28 MHz */
    kbd_fe = 0;                                   /* border black */
    kbd_flags = 0;                                /* no notes */
    kbd_keymap = kbd_map;
    kbd_start();
    ZXN_WRITE_MMU0(mb_bulk[0]);                   /* a page of its own over the ROM, as the apps have */
    esx_mmu0 = mb_bulk[0];
    esx_mmu1 = page;
    esx_flags = MB + NBNX_OFF_FLAGS;
    clk_start();
    clk0 = clk();
    screen_init();
    screen_ref();
#ifdef FS_SYSVARS
    MB[FS_OFF + FS_STATE] = FS_ST_SYSVARS;
    sv_start();
#endif
#ifdef FS_ROM0
    MB[FS_OFF + FS_STATE] = FS_ST_ROM0;
#endif
    t0 = *(volatile uint8_t *)&kbd_ticks;

    hb = MB[NBNX_OFF_PI_HB] | (uint16_t)MB[NBNX_OFF_PI_HB + 1] << 8;
    for (i = 0; i < ATTACH_FRAMES; i++) {
        frame();
        if ((MB[NBNX_OFF_PI_HB] | (uint16_t)MB[NBNX_OFF_PI_HB + 1] << 8) != hb) {
            MB[FS_OFF + FS_STATE] |= FS_ST_ATTACHED;
            break;
        }
    }
    c0 = clk();
    k0 = ticks();
    for (i = 0; i < CLK_FRAMES; i++)
        frame();
    put16(FS_CLK_CTC, since(c0));
    put16(FS_CLK_KBD, ticks() - k0);
    put32(FS_WORK, elapsed());

    run();

    MB[FS_OFF + FS_STATE] |= FS_ST_DONE;
    MB[FS_OFF + 1] = 0x53;                        /* S */
    MB[FS_OFF + 2] = 0x50;                        /* P */
    MB[FS_OFF + 3] = 0x4B;                        /* K */
    MB[FS_OFF] = 0x46;                            /* F, last: the result is complete */
    for (;;)
        frame();
}
