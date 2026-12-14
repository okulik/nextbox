/* SPDX-License-Identifier: MIT */
/* nbspike: the packaging spike (plan 6 task 1, docs/spikes/packaging.md). It answers on the KS3 what the launch of
 * a release depends on. tools/spikes/nbspike_pack.py turns build/next/nbspike.nex into nbspike-sd.nex (the same NEX
 * with NBSPIKE-PAYLOAD- and 65,536 bytes of a pattern after its last bank); that goes on the card as
 * C:/NEXTBOX/nbspike.nex and is started from the Browser. One line per check, PASS or FAIL and the values:
 *   A   the handle: the NEX loader wrote its open file handle into __z_fd_nex (0xFF in the build);
 *   B   the file, through esx_call: F_FGETPOS before anything else, against the payload offset from the header
 *       (512 + 16,384 per bank, no palette or screens); F_SEEK 0 and the header read back (its bank table);
 *       F_SEEK to the payload offset and its 16 bytes; 8 reads of 8 KB of the pattern, each timed and checked;
 *       F_CLOSE;
 *   C   the banks: IDE_BANK pages until 0xFF; RESERVED if none of pages 4, 5, 60, 61 (banks 2 and 30: the NEX has
 *       bank 30 through nb_bank30 below) came back, NOT RESERVED otherwise; the count of free pages and the lowest;
 *       which of the control pages 58, 59, 62, 63 (not in the NEX) came back, so RESERVED is not just pages
 *       IDE_BANK never hands out; every page freed again (PASS when the frees all worked);
 *   D   the console, as docs/spikes/uart-launch.md: the Pi UART at 115200 (the prescaler from NR 0x11), CR and a
 *       prompt within 2 s, again every 2 s for 60 s (D0); then LINE1 to LINE7, each answered within 5 s, the
 *       Python one within 15 s. Only the reply lines are kept: the echo (up to the line ending with the end of
 *       the typed text) and the escape sequences are dropped, a backspace takes back a character;
 *   E   stage 1 for real: a boot page (NBBT last, the test loader LOADER at 4, the ring at 0x1080) and 4 ring pages
 *       of a pattern; the stage-1 line STAGE1_A, the address of the boot page in decimal, STAGE1_B typed. The test
 *       loader reads the 4 ring pages (32 KB) under /run/nextspi.lock in transfers of at most 4,096 bytes at
 *       2 MHz, writes their byte sum (u16) and its time in ms (u16) at 0x10A4 with one SRAM write, prints
 *       NB-S2-<ms> and exits 0. PASS on NB-E0 and the sum equal to the sum of the Next.
 * The border turns green when every check passes, red otherwise. BREAK (Caps Shift + Space) soft-resets.
 *
 * Memory: code and data from 0x8000 (bank 2), the stack at 0xBFE0 (IDE_BANK pages RAM 7 into 0xC000-0xFFFF, as in
 * launcher/nbdev.c); MMU slot 3 (0x6000, page 11) is the read buffer of B, then holds the buffers of C, D and E
 * (0x7000 up) and is the window onto the pages of E.
 * Times: CTC 0 at 28 MHz / 256 / 109 (1,003.4 Hz, no interrupt) drives CTC 1-3 as a 24-bit counter of ticks, as in
 * filespike; 1 tick = 0.997 ms, shown as ms. The CPU runs at 28 MHz, as the app. Interrupts stay off: the crt
 * turns them off, IDE_BANK turns them on again, so DI after each call.
 * Sends nothing to the Pi but CR (D0) and the lines below: no Ctrl-C or other control key. Busybox ash may keep
 * the typed lines in its history (/root/.ash_history). No apostrophes in this file (z88dk pragma pre-pass). */
#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include <intrinsic.h>
#include <z80.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
/* esxdos.h (for IDE_BANK) names some constants as esx.h does, with other values: esx.h wins here */
#undef ESX_MODE_READ
#undef ESX_MODE_WRITE
#undef ESX_MODE_OPEN_EXIST
#undef ESX_MODE_OPEN_CREAT
#undef ESX_SEEK_SET
#undef ESX_ENOENT
#undef ESX_ENOTDIR
#undef ESX_EEXIST
#include "../common/nextreg.h"
#include "../common/esx.h"
#include "../common/pages.h"

#pragma output REGISTER_SP = 0xBFE0
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0

/* The NEX loader writes the handle of the open .nex here (appmake puts the address of __z_fd_nex in the header) */
uint8_t _z_fd_nex = 0xFF;

/* The NEX gets bank 30 (pages 60 and 61) from this constant: C asks whether the loader reserved them. Never
 * called: its code is empty, the bytes are in BANK_30. */
void nb_bank30(void) __naked
{
    __asm
    SECTION BANK_30
    PUBLIC _nb_bank30_text
_nb_bank30_text:
    defm "NBSPIKE BANK 30"
    defb 0
    SECTION code_compiler
    __endasm;
}

/* ---- the lines typed on the Pi console (the plan, task 1 D and E) ---- */

#define LINE1 "echo NB-$((6*7))"
#define LINE2 "test -x /opt/nextpi/bin/nextspi && echo NB-NS-1 || echo NB-NS-0"
#define LINE3 "python3 -c \"import spidev,lzma,hashlib,fcntl\" && echo NB-PY-1 || echo NB-PY-0"
#define LINE4 "echo NB-AL-$(cat /etc/alpine-release)"
#define LINE5 "echo NB-T; df -k /tmp | tail -n 1; grep \" /tmp \" /proc/mounts"
#define LINE6 "printf \"#!/bin/sh\\necho NB-X-1\\n\" >/tmp/nbx && chmod 755 /tmp/nbx && /tmp/nbx; rm -f /tmp/nbx"
#define LINE7_A "echo NB-L-$(echo "      /* then LINE7_X times x */
#define LINE7_X 440
#define LINE7_B " | wc -c)"              /* NB-L-441: 440 x and the newline */

/* The stage-1 line of the plan (Global Constraints), as the shell receives it: STAGE1_A, the physical address of
 * the boot page in decimal, STAGE1_B. One SRAM read of 4,005 bytes from the boot page (4,012 a transfer). */
#define STAGE1_A "(test -x /opt/nextpi/bin/nextspi||exit 3;exec python3 -c \"import spidev,fcntl;s=spidev.SpiDev();" \
    "s.open(0,0);s.mode=0;B="
#define STAGE1_B ";l=open(\\\"/run/nextspi.lock\\\",\\\"w\\\");fcntl.flock(l,2);" \
    "d=bytes(s.xfer2([167,B>>16,B>>8&255,B&255,15,165]+[0]*4006,2000000))[7:];fcntl.flock(l,8);" \
    "d[:4]==b\\\"NBBT\\\" or exit(4);exec(d[4:d.index(0,4)],dict(B=B,s=s,__name__=\\\"__main__\\\"))\");echo NB-E$?"

/* The test loader, run by stage 1 with B (the boot page address) and s (the open spidev): reads the ring list at
 * B + 0x1080 (N, then the pages), then the N ring pages in reads of at most 4,089 bytes (4,096 a transfer, the
 * SRAM read 0xA7: 3 address bytes, 2 length bytes, a junk byte), sums their bytes, writes the sum and the time
 * at B + 0x10A4 with one SRAM write (0xA8), prints NB-S2-<ms>. Each transfer under /run/nextspi.lock, at 2 MHz. */
static const char LOADER[] =
    "import fcntl,time\n"
    "def rd(a,n):\n"
    " l=open(\"/run/nextspi.lock\",\"w\")\n"
    " fcntl.flock(l,2)\n"
    " try:\n"
    "  return bytes(s.xfer2([167,a>>16,a>>8&255,a&255,n>>8,n&255]+[0]*(n+1),2000000))[7:]\n"
    " finally:\n"
    "  l.close()\n"
    "r=rd(B+4224,9)\n"
    "t=time.monotonic()\n"
    "c=0\n"
    "for p in r[1:1+r[0]]:\n"
    " a=262144+p*8192\n"
    " o=0\n"
    " while o<8192:\n"
    "  k=min(4089,8192-o)\n"
    "  c+=sum(rd(a+o,k))\n"
    "  o+=k\n"
    "c&=65535\n"
    "m=int((time.monotonic()-t)*1000)&65535\n"
    "w=B+4260\n"
    "l=open(\"/run/nextspi.lock\",\"w\")\n"
    "fcntl.flock(l,2)\n"
    "s.xfer2([168,w>>16,w>>8&255,w&255,0,4,c&255,c>>8,m&255,m>>8],2000000)\n"
    "l.close()\n"
    "print(\"NB-S2-%d\"%m)\n";

/* The boot page (the plan, Global Constraints) */
#define NBB_S2      4
#define NBB_RING_N  0x1080
#define NBB_RING    0x1081
#define NBB_TEST    0x10A4             /* the test loader: the sum (u16), the ms (u16) */
#define RING_PAGES  4
#define PAGE_PHYS0  0x040000UL         /* the physical address of page 0 (pidbg.page_phys) */

/* ---- hardware ---- */

#define WIN        ((uint8_t *)0x6000)            /* MMU slot 3 */
#define WIN_PAGE   11                              /* bank 5, its upper half: slot 3 as the NEX loader leaves it */
#define CHUNK      8192
/* The buffers of C, D and E, in the window too (code, data and BSS in bank 2 must end well below the stack at
 * 0xBFE0): free once B has read its last 8 KB there; E maps its own pages into slot 3 only between its uses */
#define LMAX       600
#define NREPLY     6
#define RW         63
#define NGOT       224
#define CMD_MAX    640
#define LINE_BUF   ((char *)0x7000)                       /* LMAX + 1 */
#define REPLY      ((char (*)[RW + 1])0x7280)             /* NREPLY x (RW + 1) */
#define CMD        ((char *)0x7400)                       /* CMD_MAX */
#define GOT        ((uint8_t *)0x7700)                    /* NGOT */
typedef char nb_bufs_fit[(0x7000 + LMAX + 1 <= 0x7280 && 0x7280 + NREPLY * (RW + 1) <= 0x7400 &&
                          0x7400 + CMD_MAX <= 0x7700 && 0x7700 + NGOT <= 0x8000) ? 1 : -1];

#define CTC0 0x183B
#define CTC1 0x193B
#define CTC2 0x1A3B
#define CTC3 0x1B3B

#define P_UART_TX  0x133B  /* write: a byte to send; read: status (bit 0 Rx available, bit 1 Tx busy) */
#define P_UART_RX  0x143B  /* read: a received byte; write: the prescaler, 7 bits a write, bit 7 the high half */
#define P_UART_SEL 0x153B  /* bit 6: the Pi UART */
#define UART_RX_AVAIL 0x01
#define UART_TX_BUSY  0x02
#define PERIPH_UART_ENABLE 0x20  /* NR 0xA0 bit 5: the UART on GPIO 14 and 15 */
#define PERIPH_UART_PI     0x10  /* NR 0xA0 bit 4: Rx GPIO 14, Tx GPIO 15 (a Pi) */

/* 115200 baud: the UART clock (NR 0x11 bits 2-0: 28.0, 28.571429, 29.464286, 30, 31, 32, 33, 27 MHz) / 115200 */
static const uint16_t PRESCALE[8] = { 243, 248, 256, 260, 269, 278, 286, 234 };

#define T_PROMPT   2000      /* ticks (about ms) */
#define T_CONSOLE  30        /* tries of T_PROMPT: 60 s */
#define T_LINE     5000
#define T_PYTHON   15000
#define T_STAGE1   30000
#define T_TX       20        /* Tx busy for longer: the UART is stuck */

static const char PAYLOAD_MAGIC[] = "NBSPIKE-PAYLOAD-";
static const uint8_t CHECK_PAGES[4] = { 4, 5, 60, 61 };   /* the pages of the NEX: banks 2 and 30 */
static const uint8_t CTL_PAGES[4] = { 58, 59, 62, 63 };     /* their neighbours, not in the NEX: the control */

static esx_regs_t r;
static uint8_t fails;
static char failed[40];
static uint8_t banks[PG_NEX_BANKS];
static uint8_t have_banks;
static uint8_t console;
static uint8_t tx_stuck;
static char num[12];

/* ---- results ---- */

static void result(const char *name, uint8_t ok)
{
    printf("%s %s ", name, ok ? "PASS" : "FAIL");
    if (!ok) {
        fails++;
        if (strlen(failed) + strlen(name) + 1 < sizeof failed) {
            strcat(failed, " ");
            strcat(failed, name);
        }
    }
}

static char *u32s(uint32_t v)
{
    char *p = num + sizeof num - 1;

    *p = 0;
    do {
        *--p = (char)(48 + (uint8_t)(v % 10));
        v /= 10;
    } while (v);
    return p;
}

/* s, at most n characters of it */
static void put_n(const char *s, uint8_t n)
{
    while (*s && n--)
        putchar(*s++);
}

/* IY = 0x5C3A, as BASIC leaves it for the ROM: before NextZXOS calls (the compiler keeps off IY: sdcc_iy) */
static void iy_sysvars(void) __naked
{
    __asm
    ld iy, 0x5C3A
    ret
    __endasm;
}

/* ---- the clock: CTC 1-3 count the ticks of CTC 0 ---- */

static void clk_start(void)
{
    static const uint16_t ports[3] = { CTC3, CTC2, CTC1 };
    uint8_t i;

    for (i = 0; i < 3; i++) {
        z80_outp(ports[i], 0x03);   /* reset, twice (a channel waiting for a time constant ignores the first) */
        z80_outp(ports[i], 0x03);
        z80_outp(ports[i], 0x55);   /* no interrupt, counter mode, rising edge, time constant follows */
        z80_outp(ports[i], 0x00);   /* 256 */
    }
    z80_outp(CTC0, 0x03);
    z80_outp(CTC0, 0x03);
    z80_outp(CTC0, 0x25);           /* no interrupt, timer, prescaler 256, auto trigger, time constant follows */
    z80_outp(CTC0, 109);
}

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

static uint16_t since(uint32_t t)
{
    uint32_t d = (clk() - t) & 0xFFFFFFUL;

    return d > 0xFFFF ? 0xFFFF : (uint16_t)d;
}

/* ---- A and B: the file ---- */

static uint8_t f_call(uint8_t fn, uint8_t fh)
{
    r.a = fh;
    return esx_call(fn, &r);
}

static uint8_t f_seek(uint8_t fh, uint32_t pos)
{
    r.bc = (uint16_t)(pos >> 16);
    r.de = (uint16_t)pos;
    r.ix = ESX_SEEK_SET;
    return f_call(ESX_F_SEEK, fh);
}

/* n bytes into the window; the bytes read in r.bc */
static uint8_t f_read(uint8_t fh, uint16_t n)
{
    r.ix = 0x6000;
    r.bc = n;
    return f_call(ESX_F_READ, fh);
}

static uint8_t pattern_bad(uint16_t base)
{
    uint16_t i, v;
    uint8_t bad = 0;

    for (i = 0; i < CHUNK; i++) {
        v = base + i;
        if (WIN[i] != (uint8_t)(v ^ v >> 8) && bad < 255)
            bad++;
    }
    return bad;
}

static void check_file(void)
{
    uint8_t fh = _z_fd_nex, rc, i, nb = 0, flags = 0, ok;
    uint16_t bad = 0;
    uint32_t pos = 0, want = 0, t;
    uint16_t ms[8];

    result("A", fh != 0xFF);
    printf("handle %u\n", fh);
    if (fh == 0xFF) {
        result("B", 0);
        printf("no handle\n\n\n\n\n");
        return;
    }

    /* F_FGETPOS before anything moves it: where the NEX loader stopped */
    rc = f_call(ESX_F_FGETPOS, fh);
    if (rc == 0)
        pos = (uint32_t)r.bc << 16 | r.de;

    /* the header: the bank table gives the payload offset */
    rc = f_seek(fh, 0);
    if (rc == 0)
        rc = f_read(fh, 512);
    ok = rc == 0 && r.bc == 512 && WIN[0] == 0x4E && WIN[1] == 0x65 && WIN[2] == 0x78 && WIN[3] == 0x74;
    if (ok) {
        flags = WIN[10];
        for (i = 0; i < PG_NEX_BANKS; i++) {
            banks[i] = WIN[18 + i];
            if (banks[i])
                nb++;
        }
        have_banks = 1;
        want = 512 + (uint32_t)nb * 16384;
    }
    result("Bpos", ok && flags == 0 && pos == want);
    put_n(u32s(pos), 8);
    if (pos != want) {
        printf(" want ");
        put_n(u32s(want), 8);
    }
    putchar(10);
    result("Bhdr", ok && flags == 0);
    if (ok) {
        put_n((const char *)WIN + 4, 4);
        if (flags)
            printf(" fl %u", flags);
        printf(" bk");
        for (i = 0; i < PG_NEX_BANKS && nb < 6; i++)
            if (banks[i])
                printf(" %u", i);
        putchar(10);
    } else {
        printf("rc %u got %u\n", rc, r.bc);
    }

    /* the payload: the magic, then 8 timed reads of 8 KB of the pattern */
    rc = ok ? f_seek(fh, want) : 0xFE;
    if (rc == 0)
        rc = f_read(fh, 16);
    ok = rc == 0 && r.bc == 16 && memcmp(WIN, PAYLOAD_MAGIC, 16) == 0;
    result("Bpay", ok);
    if (rc == 0)
        for (i = 0; i < 16; i++)
            putchar(WIN[i] >= 32 && WIN[i] < 127 ? WIN[i] : 46);
    else
        printf("rc %u", rc);
    putchar(10);
    for (i = 0; i < 8; i++) {
        ms[i] = 0;
        if (!ok)
            continue;
        t = clk();
        rc = f_read(fh, CHUNK);
        ms[i] = since(t);
        if (rc != 0 || r.bc != CHUNK) {
            ok = 0;
            continue;
        }
        bad += pattern_bad((uint16_t)i * CHUNK);
    }
    result("Brd", ok && bad == 0);
    printf("bad %u ms:\n", bad);
    for (i = 0; i < 8; i++)
        printf("%s%u", i ? " " : "", ms[i]);
    putchar(10);
    f_call(ESX_F_CLOSE, fh);
}

/* ---- C: the banks ---- */

static uint8_t page_alloc(void)
{
    uint8_t p;

    iy_sysvars();
    p = esx_ide_bank_alloc(ESX_BANKTYPE_RAM);
    intrinsic_di();
    return p;
}

/* 0 when the page was freed (z88dk: 0, or 0xFF on an error) */
static uint8_t page_free(uint8_t p)
{
    uint8_t rc;

    iy_sysvars();
    rc = esx_ide_bank_free(ESX_BANKTYPE_RAM, p);
    intrinsic_di();
    return rc;
}

static void check_banks(void)
{
    uint8_t n = 0, p, i, j, back = 0, ctl = 0, freed = 0, low = 0xFF;

    while (n < NGOT) {
        p = page_alloc();
        if (p == 0xFF)
            break;
        GOT[n++] = p;
        if (p < low)
            low = p;
        for (j = 0; j < sizeof CHECK_PAGES; j++) {
            if (p == CHECK_PAGES[j])
                back |= (uint8_t)(1 << j);
            if (p == CTL_PAGES[j])
                ctl |= (uint8_t)(1 << j);
        }
    }
    for (i = 0; i < n; i++)
        if (page_free(GOT[i]) == 0)
            freed++;
    result("C", n > 0 && freed == n);
    printf("%s", back ? "NOT RESERVED" : "RESERVED");
    for (j = 0; j < sizeof CHECK_PAGES; j++)
        if (back & (1 << j))
            printf(" %u", CHECK_PAGES[j]);
    printf("\n pages %u freed %u low %u\n ctl back:", n, freed, low);
    for (j = 0; j < sizeof CTL_PAGES; j++)
        if (ctl & (1 << j))
            printf(" %u", CTL_PAGES[j]);
    printf("%s\n", ctl ? "" : " none");
}

/* ---- D: the console ---- */

static uint16_t ln;
static uint8_t esc;          /* 0 text, 1 after ESC, 2 in a CSI sequence */
static uint8_t echo;         /* the echo of the typed line is still coming */
static uint8_t prompt;       /* a prompt came after the echo */
static uint16_t nrx;         /* bytes received since the line was sent */
static const char *tail;     /* the end of the typed line (TAIL characters at most) */
static uint8_t tail_n;
static uint8_t tail_seen;    /* the echo got to the end of the typed line: the next line end ends the echo */
#define TAIL 12
static char roll[TAIL];      /* the last characters of the echo, across line ends, a backspace taking one back */
static uint8_t nroll;
static uint8_t nreply;

static void line_end(void)
{
    LINE_BUF[ln] = 0;
    if (ln == 0)
        return;
    if (echo) {
        if (tail_seen)
            echo = 0;
    } else {
        if (nreply == NREPLY) {
            memmove(REPLY[0], REPLY[1], (NREPLY - 1) * (RW + 1));
            nreply--;
        }
        strncpy(REPLY[nreply], LINE_BUF, RW);
        REPLY[nreply][RW] = 0;
        nreply++;
    }
    ln = 0;
}

static void rx_byte(uint8_t b)
{
    nrx++;
    if (esc == 1) {
        esc = b == 0x5B ? 2 : 0;
        return;
    }
    if (esc == 2) {
        if (b >= 0x40 && b <= 0x7E) {
            esc = 0;
            if (b == 0x6E && !echo)
                prompt = 1;          /* ESC[6n: the shell asks where the cursor is, after its prompt */
        }
        return;
    }
    if (b == 0x1B) {
        esc = 1;
    } else if (b == 13 || b == 10) {
        line_end();
    } else if (b == 8) {
        if (ln)
            ln--;
        if (nroll)
            nroll--;
    } else if (b >= 32 && b < 127) {
        if (ln < LMAX)
            LINE_BUF[ln++] = (char)b;
        if (echo) {
            if (nroll == TAIL)
                memmove(roll, roll + 1, --nroll);
            roll[nroll++] = (char)b;
            if (nroll >= tail_n && memcmp(roll + nroll - tail_n, tail, tail_n) == 0)
                tail_seen = 1;
        }
        if (!echo && ln >= 2 && b == 32 && (LINE_BUF[ln - 2] == 0x3E || LINE_BUF[ln - 2] == 0x23))
            prompt = 1;
    }
}

static void rx_poll(void)
{
    while (z80_inp(P_UART_TX) & UART_RX_AVAIL)
        rx_byte(z80_inp(P_UART_RX));
}

/* One byte; the UART has no Tx buffer, so it waits while Tx is busy (a byte takes 0.09 ms at 115200), at most
 * T_TX ticks: then tx_stuck is set and nothing more is sent */
static void tx(uint8_t b)
{
    uint32_t t = clk();

    if (tx_stuck)
        return;
    while (z80_inp(P_UART_TX) & UART_TX_BUSY) {
        rx_poll();
        if (since(t) > T_TX) {
            tx_stuck = 1;
            return;
        }
    }
    z80_outp(P_UART_TX, b);
}

static void rx_wait(uint16_t ticks)
{
    uint32_t t = clk();

    while (since(t) < ticks)
        rx_poll();
}

static void uart_start(void)
{
    uint16_t p = PRESCALE[ZXN_READ_REG(0x11) & 7];

    ZXN_WRITE_REG(NR_PI_PERIPH, ZXN_READ_REG(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE | PERIPH_UART_ENABLE | PERIPH_UART_PI);
    z80_outp(P_UART_SEL, 0x40);
    z80_outp(P_UART_RX, (uint8_t)(p & 0x7F));
    z80_outp(P_UART_RX, (uint8_t)(0x80 | p >> 7));
    while (z80_inp(P_UART_TX) & UART_RX_AVAIL)  /* stale bytes */
        z80_inp(P_UART_RX);
}

static void rx_reset(const char *typed)
{
    uint16_t n = (uint16_t)strlen(typed);

    tail_n = n < TAIL ? (uint8_t)n : TAIL;
    tail = typed + n - tail_n;
    tail_seen = 0;
    nroll = 0;
    echo = n != 0;
    prompt = 0;
    nreply = 0;
    nrx = 0;
    ln = 0;
    esc = 0;
}

/* D0: CR until a prompt, every T_PROMPT, T_CONSOLE times (nothing else is sent: no Ctrl-C). The ticks it took,
 * 0xFFFF when there was none. */
static uint16_t console_wait(void)
{
    uint32_t t0 = clk(), t;
    uint8_t tries;

    for (tries = 0; tries < T_CONSOLE; tries++) {
        rx_reset("");
        tx(13);
        t = clk();
        while (!prompt && since(t) < T_PROMPT)
            rx_poll();
        if (prompt) {
            rx_wait(50);         /* the ESC[6n after the prompt */
            return since(t0);
        }
        if (tx_stuck)
            break;
    }
    return 0xFFFF;
}

/* Types s and CR; 1 when the prompt came back within the ticks, the reply lines in REPLY[] */
static uint8_t run_line(const char *s, uint16_t ticks, uint16_t *took)
{
    uint32_t t;

    rx_reset(s);
    while (*s)
        tx((uint8_t)*s++);
    tx(13);
    t = clk();
    while (!prompt && since(t) < ticks)
        rx_poll();
    *took = since(t);
    if (!prompt || tx_stuck)
        return 0;
    rx_wait(50);
    return 1;
}

static int8_t find(const char *exact)
{
    uint8_t i;

    for (i = 0; i < nreply; i++)
        if (strcmp(REPLY[i], exact) == 0)
            return (int8_t)i;
    return -1;
}

static int8_t find_prefix(const char *pre)
{
    uint8_t i, n = (uint8_t)strlen(pre);

    for (i = 0; i < nreply; i++)
        if (strncmp(REPLY[i], pre, n) == 0)
            return (int8_t)i;
    return -1;
}

/* the value shown: the reply line found, else the last reply line, else what was missing */
static void show(int8_t i, uint8_t answered)
{
    if (i >= 0)
        put_n(REPLY[i], 23);
    else if (nreply)
        put_n(REPLY[nreply - 1], 23);
    else
        printf("%s", tx_stuck ? "tx stuck" : answered ? "no reply" : "no prompt");
    putchar(10);
}

static uint32_t to_u32(const char *s)
{
    uint32_t v = 0;

    while (*s == 32)
        s++;
    while (*s >= 48 && *s <= 57)
        v = v * 10 + (uint8_t)(*s++ - 48);
    return v;
}

/* D1, D2, D3, D6: one exact reply line */
static void check_exact(const char *name, const char *s, uint16_t ticks, const char *want, const char *other)
{
    uint16_t took;
    uint8_t answered = run_line(s, ticks, &took);
    int8_t i = find(want);

    result(name, answered && i >= 0);
    if (i < 0 && other)
        i = find(other);
    show(i, answered);
}

/* D5: NB-T, the df line (the free KB the third field from the end, the mount point last: /tmp, or the mount it is
 * on), the /proc/mounts line of /tmp (none when /tmp is not a mount of its own) */
static void check_tmp(void)
{
    uint16_t took;
    uint8_t answered = run_line(LINE5, T_LINE, &took), nf = 0, noexec = 0;
    int8_t i = find("NB-T");
    char *f[8], *p, *df = 0, *mnt = 0;
    const char *on = "?";
    char dfl[RW + 1];
    uint32_t avail = 0;
    uint8_t n;

    if (i >= 0 && i + 1 < nreply) {
        df = REPLY[i + 1];
        strcpy(dfl, df);
        for (p = strtok(dfl, " "); p && nf < 8; p = strtok(0, " "))
            f[nf++] = p;
        if (nf >= 4) {              /* /tmp may be its own mount or on another (then df names that one) */
            avail = to_u32(f[nf - 3]);
            on = f[nf - 1];
        }
        if (i + 2 < nreply && strstr(REPLY[i + 2], " /tmp ")) {
            mnt = REPLY[i + 2];
            noexec = strstr(mnt, "noexec") != 0;
        }
    }
    result("D5", answered && avail >= 2048 && !noexec);
    printf("%sK on ", u32s(avail));
    put_n(on, 4);
    printf(" %s\n ", noexec ? "noexec" : "exec");
    if (df) {                       /* its end: the free KB, the use and the mount point */
        n = (uint8_t)strlen(df);
        put_n(df + (n > 30 ? n - 30 : 0), 30);
    } else {
        put_n(nreply ? REPLY[nreply - 1] : answered ? "no reply" : "no prompt", 30);
    }
    printf("\n ");
    put_n(mnt ? mnt : "no /tmp mount line", 30);
    putchar(10);
}

static void check_console(void)
{
    uint16_t took, i;
    uint8_t answered;
    int8_t k;

    uart_start();
    took = console_wait();
    console = took != 0xFFFF;
    result("D0", console);
    if (!console) {
        printf("%s\n", tx_stuck ? "tx stuck" : "no prompt in 60 s");
        result("D1-7", 0);
        printf("skipped\n\n\n\n\n\n\n\n");
        return;
    }
    printf("prompt %u ms\n", took);

    check_exact("D1", LINE1, T_LINE, "NB-42", 0);
    check_exact("D2", LINE2, T_LINE, "NB-NS-1", "NB-NS-0");
    check_exact("D3", LINE3, T_PYTHON, "NB-PY-1", "NB-PY-0");

    answered = run_line(LINE4, T_LINE, &took);
    k = find_prefix("NB-AL-");
    result("D4", answered && k >= 0 && strlen(REPLY[k]) > 6);
    show(k, answered);

    check_tmp();
    check_exact("D6", LINE6, T_LINE, "NB-X-1", 0);

    strcpy(CMD, LINE7_A);
    for (i = 0; i < LINE7_X; i++)
        CMD[sizeof LINE7_A - 1 + i] = 0x78;
    strcpy(CMD + sizeof LINE7_A - 1 + LINE7_X, LINE7_B);
    answered = run_line(CMD, T_LINE, &took);
    k = find_prefix("NB-L-");
    result("D7", answered && k >= 0 && to_u32(REPLY[k] + 5) == LINE7_X + 1);
    show(k, answered);
}

/* ---- E: stage 1 ---- */

/* n pages for E, each one pg_ok allows (refused ones are held until the end, then freed); the count got */
static uint8_t pages_take(uint8_t *out, uint8_t n)
{
    uint8_t rej[8], nrej = 0, k = 0, p, i;

    while (k < n) {
        p = page_alloc();
        if (p == 0xFF)
            break;
        if (pg_ok(p, 0xFF, have_banks ? banks : NULL))
            out[k++] = p;
        else if (nrej < sizeof rej)
            rej[nrej++] = p;
        else {
            page_free(p);
            break;
        }
    }
    for (i = 0; i < nrej; i++)
        page_free(rej[i]);
    return k;
}

static void check_stage1(void)
{
    uint8_t pg[1 + RING_PAGES], n, i, answered, link;
    uint16_t o, sum = 0, pi_sum = 0, pi_ms = 0, took;
    uint8_t v;
    int8_t e0, ne, k;
    uint32_t phys;

    if (!console) {
        result("E", 0);
        printf("no console\n\n");
        return;
    }
    link = (ZXN_READ_REG(NR_PI_PERIPH) & PI_PERIPH_SPI_SLAVE) != 0;
    n = pages_take(pg, sizeof pg);
    if (n < sizeof pg || !link) {
        result("E", 0);
        if (link)
            printf("pages %u of 5\n\n", n);
        else
            printf("SPI link off\n\n");
        for (i = 0; i < n; i++)
            page_free(pg[i]);
        return;
    }

    /* the ring: page k, byte o = o ^ o >> 8 ^ k << 5 ^ 0x5A, except byte 0 = 0x10 << k. Without that marker every
     * page sums to 0xF000 (each run of 256 is a permutation) and the sum could not tell the pages apart; with it
     * the page sums are 0xEFB6, 0xEFA6, 0xF026, 0xF046, and no other choice of 4 of them (a page read twice)
     * gives their total 0xBFC8 (checked for every multiset) */
    for (i = 0; i < RING_PAGES; i++) {
        ZXN_WRITE_MMU3(pg[1 + i]);
        for (o = 0; o < CHUNK; o++) {
            v = o ? (uint8_t)(o ^ o >> 8 ^ (uint8_t)(i << 5) ^ 0x5A) : (uint8_t)(0x10 << i);
            WIN[o] = v;
            sum += v;
        }
    }
    /* the boot page: the loader and its NUL, the ring, the result cleared, NBBT last */
    ZXN_WRITE_MMU3(pg[0]);
    memset((void *)WIN, 0, CHUNK);
    memcpy((void *)(WIN + NBB_S2), LOADER, sizeof LOADER);
    WIN[NBB_RING_N] = RING_PAGES;
    for (i = 0; i < RING_PAGES; i++)
        WIN[NBB_RING + i] = pg[1 + i];
    memcpy(WIN, "NBBT", 4);
    ZXN_WRITE_MMU3(WIN_PAGE);

    phys = PAGE_PHYS0 + (uint32_t)pg[0] * CHUNK;
    strcpy(CMD, STAGE1_A);
    strcat(CMD, u32s(phys));
    strcat(CMD, STAGE1_B);
    answered = run_line(CMD, T_STAGE1, &took);

    ZXN_WRITE_MMU3(pg[0]);
    pi_sum = WIN[NBB_TEST] | (uint16_t)WIN[NBB_TEST + 1] << 8;
    pi_ms = WIN[NBB_TEST + 2] | (uint16_t)WIN[NBB_TEST + 3] << 8;
    WIN[0] = 0;
    ZXN_WRITE_MMU3(WIN_PAGE);
    for (i = 0; i < sizeof pg; i++)
        page_free(pg[i]);

    e0 = find("NB-E0");
    ne = find_prefix("NB-E");
    result("E", answered && e0 >= 0 && pi_sum == sum);
    put_n(ne >= 0 ? REPLY[ne] : "no NB-E", 7);
    printf(" sum %04X %04X\n ", pi_sum, sum);
    if (e0 >= 0) {
        printf("S2 %ums all %ums pg %u\n", pi_ms, took, pg[0]);
    } else {
        /* the last line before NB-E: a Python error, or the shell */
        k = ne > 0 ? ne - 1 : (int8_t)nreply - 1;
        put_n(k >= 0 ? REPLY[k] : (answered ? "no reply" : "no prompt"), 30);
        putchar(10);
    }
}

int main(void)
{
    intrinsic_di();
    ZXN_WRITE_REG(0x07, 0x03);       /* 28 MHz */
    ZXN_WRITE_MMU3(WIN_PAGE);
    clk_start();
    putchar(12);
    printf("nbspike 1 %s\n", __DATE__);

    check_file();
    check_banks();
    check_console();
    check_stage1();

    if (fails) {
        printf("FAIL");
        put_n(failed, 27);
    } else {
        printf("ALL PASS");
    }
    z80_outp(0xFE, fails ? 2 : 4);
    printf("\nBREAK = reset");

    for (;;) {
        if ((z80_inp(0xFEFE) & 0x01) == 0 && (z80_inp(0x7FFE) & 0x01) == 0)
            ZXN_WRITE_REG(NR_RESET, 0x01);
    }
}
