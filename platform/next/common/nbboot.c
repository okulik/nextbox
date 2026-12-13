/* SPDX-License-Identifier: MIT */
/* The launch of a release on the Next: see nbboot.h. Portable C; the hardware through nbb_hw_ (nbboot_next.c, or
 * the fakes of next/tests/test_nbboot.c). Written for the size of the launch bank: one global state, 16-bit counters,
 * no 32-bit multiply, divide or modulo (zsdcc would link library code into the resident memory for them). An app
 * includes it with uart.c, nbboot_next.c and nbver.c in one file, so its static names start nbs_ and its macros
 * NBS_. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stddef.h>
#include <string.h>
#include "nbboot.h"
#include "mailbox.h"
#include "pages.h"
#include "../../proto/nbver.h"

#ifdef __SDCC
typedef char nbs_fits[sizeof(nbb_t) <= NBB_RAM ? 1 : -1];
#else
nbb_t nbb;
#endif
#define B nbb

#define NBS_CRC_INIT 0xFFFFFFFFUL     /* crc32.h CRC32_INIT */
#define NBS_NEXHDR   512              /* the NEX header: the banks follow, 16 KB each */

/* the parts of NBB_S_CHECK */
#define NBS_C_STAGE  0
#define NBS_C_SEEK   1
#define NBS_C_LOAD   2
#define NBS_C_LINE   3
#define NBS_C_RUN    4
/* the parts of NBB_S_COPY */
#define NBS_K_MKDIR  0
#define NBS_K_CREATE 1
#define NBS_K_SEEK   2
#define NBS_K_READ   3
#define NBS_K_WRITE  4
#define NBS_K_CLOSE  5
#define NBS_K_OPEN   6
#define NBS_K_RREAD  7
#define NBS_K_CRC    8
#define NBS_K_RCLOSE 9
#define NBS_K_UNLINK 10
#define NBS_K_RENAME 11
#define NBS_K_FCLOSE 12               /* a failure: the .TMP closed, */
#define NBS_K_FUNLINK 13              /* and removed */

static uint32_t nbs_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

#define NBS_S2LEN() ((uint16_t)(B.hdr[NBPL_H_S2LEN] | B.hdr[NBPL_H_S2LEN + 1] << 8))
#define NBS_RK() ((uint16_t)B.nb << 1)   /* the chunk of the own file the payload starts in, NBS_NEXHDR into it */

/* ---- CRC-32 ---- */

/* The byte table T[x] = LO[x & 15] ^ HI[x >> 4] (the CRC is linear), each 32-bit entry as its 4 bytes, low first.
 * nbb_crc is this C on the host and a Z80 loop on the Next (nbboot_next.c, 301 T-states a byte; zsdcc made 748 of
 * this C, 930 of a 32-bit form), both on these tables. */
const uint8_t nbb_crc_lo[64] = {
    0x00, 0x00, 0x00, 0x00, 0x96, 0x30, 0x07, 0x77, 0x2C, 0x61, 0x0E, 0xEE, 0xBA, 0x51, 0x09, 0x99,
    0x19, 0xC4, 0x6D, 0x07, 0x8F, 0xF4, 0x6A, 0x70, 0x35, 0xA5, 0x63, 0xE9, 0xA3, 0x95, 0x64, 0x9E,
    0x32, 0x88, 0xDB, 0x0E, 0xA4, 0xB8, 0xDC, 0x79, 0x1E, 0xE9, 0xD5, 0xE0, 0x88, 0xD9, 0xD2, 0x97,
    0x2B, 0x4C, 0xB6, 0x09, 0xBD, 0x7C, 0xB1, 0x7E, 0x07, 0x2D, 0xB8, 0xE7, 0x91, 0x1D, 0xBF, 0x90
};
const uint8_t nbb_crc_hi[64] = {
    0x00, 0x00, 0x00, 0x00, 0x64, 0x10, 0xB7, 0x1D, 0xC8, 0x20, 0x6E, 0x3B, 0xAC, 0x30, 0xD9, 0x26,
    0x90, 0x41, 0xDC, 0x76, 0xF4, 0x51, 0x6B, 0x6B, 0x58, 0x61, 0xB2, 0x4D, 0x3C, 0x71, 0x05, 0x50,
    0x20, 0x83, 0xB8, 0xED, 0x44, 0x93, 0x0F, 0xF0, 0xE8, 0xA3, 0xD6, 0xD6, 0x8C, 0xB3, 0x61, 0xCB,
    0xB0, 0xC2, 0x64, 0x9B, 0xD4, 0xD2, 0xD3, 0x86, 0x78, 0xE2, 0x0A, 0xA0, 0x1C, 0xF2, 0xBD, 0xBD
};

#ifndef __SDCC
uint32_t nbb_crc(uint32_t c, const uint8_t *p, uint16_t n)
{
    uint8_t c0 = (uint8_t)c, c1 = (uint8_t)(c >> 8), c2 = (uint8_t)(c >> 16), c3 = (uint8_t)(c >> 24), x;
    const uint8_t *l, *h;

    while (n--) {
        x = c0 ^ *p++;
        l = nbb_crc_lo + ((x & 15) << 2);
        h = nbb_crc_hi + ((x >> 2) & 0x3C);
        c0 = c1 ^ l[0] ^ h[0];
        c1 = c2 ^ l[1] ^ h[1];
        c2 = c3 ^ l[2] ^ h[2];
        c3 = l[3] ^ h[3];
    }
    return (uint32_t)c0 | (uint32_t)c1 << 8 | (uint32_t)c2 << 16 | (uint32_t)c3 << 24;
}
#endif

/* ---- the NEX header and the payload header ---- */

/* fd: bytes 10-129 of its NEX header (the loading screen flags at 10, the bank table at 18) into h, the bank table
 * on into banks when not 0, the banks present into *nb; then its payload header into h. 0; 1 the NEX header read
 * failed; 3 the payload header read failed; 2 not a NEX, loading screens before the banks, or no NBPL of format 1
 * after them */
static uint8_t nbs_payload(uint8_t fd, uint8_t *h, uint8_t *banks, uint8_t *nb)
{
    uint8_t i;
    uint16_t got;

    if (nbb_hw_seek(fd, 10) || (got = nbb_hw_read(fd, h, 8 + PG_NEX_BANKS)) == NBB_HW_ERR)
        return 1;
    if (banks)
        memcpy(banks, h + 8, PG_NEX_BANKS);
    for (*nb = 0, i = 8; i < 8 + PG_NEX_BANKS; i++)
        if (h[i])
            ++*nb;
    if (got != 8 + PG_NEX_BANKS || h[0])
        return 2;
    if (nbb_hw_seek(fd, ((uint32_t)*nb << 14) + NBS_NEXHDR) || (got = nbb_hw_read(fd, h, NBPL_HDR)) == NBB_HW_ERR)
        return 3;
    return got != NBPL_HDR || memcmp(h, NBPL_MAGIC, 4) || h[NBPL_H_FMT] != NBPL_FMT ? 2 : 0;
}

uint8_t nbb_probe(uint8_t fd, const char *fwid, uint8_t *banks)
{
    uint8_t e, i, c;

    B.fd = fd;
    B.tfd = 0xFF;                       /* no .TMP open (nbb_begin closes one that is) */
    e = nbs_payload(fd, B.hdr, banks, &B.nb);
    B.pay = ((uint32_t)B.nb << 14) + NBS_NEXHDR;
    if (e)
        return e == 1 ? NBB_NOBANKS : e == 3 ? NBB_E_FILE : NBB_DEV;
    for (i = 0; i < 8; i++) {           /* the firmware id: fwid, NUL padded */
        c = *fwid ? (uint8_t)*fwid++ : 0;
        if (B.hdr[NBPL_H_FWID + i] != c)
            return NBB_DEV;
    }
    if (*fwid)
        return NBB_DEV;
    if (NBS_S2LEN() == 0 || NBS_S2LEN() > NBPL_S2_MAX || !nbs_le32(B.hdr + NBPL_H_ZLEN))
        return NBB_E_FILE;
    return NBB_REL;
}

#ifndef NBB_NO_PAGES
uint8_t nbb_pages(void)
{
    uint8_t p;

    B.nring = 0;
    B.boot = mb_alloc_page();
    if (B.boot == 0xFF)
        return NBB_E_NOMEM;
    while (B.nring < NBB_RING_WANT && (p = mb_alloc_page()) != 0xFF)
        B.ring[B.nring++] = p;
    return B.nring ? 0 : NBB_E_NOMEM;
}
#endif

uint8_t nbb_choose(const char *installed)
{
    uint8_t fd, e, nb;

    B.installed = installed;
    e = nbb_hw_open(installed, ESX_MODE_READ | ESX_MODE_OPEN_EXIST, &fd);
    if (e == ESX_ENOENT) {
        B.mode = NBB_M_INSTALL;         /* no file: the only plain install */
        return B.mode;
    }
    if (!e) {
        e = nbs_payload(fd, B.inst, 0, &nb);
        nbb_hw_close(fd);
    }
    if (e)
        memset(B.inst, 0, NBPL_HDR);    /* not a release: no version to show */
    if (!e && !memcmp(B.inst, B.hdr, NBPL_HDR)) {
        B.mode = NBB_M_START;
        return B.mode;
    }
    /* another firmware, or no release at all: the order is unknown */
    B.ask = e || memcmp(B.inst + NBPL_H_FWID, B.hdr + NBPL_H_FWID, 8) ? NBV_UNKNOWN :
            nbv_cmp((const char *)B.hdr + NBPL_H_VER, (const char *)B.inst + NBPL_H_VER);
    B.mode = B.ask == NBV_LOWER || B.ask == NBV_UNKNOWN ? NBB_M_ASK : NBB_M_INSTALL;
    return B.mode;
}

void nbb_answer(uint8_t install)
{
    if (B.mode != NBB_M_ASK)
        return;
    B.mode = install ? NBB_M_INSTALL : NBB_M_KEEP;
    nbb_begin();
}

void nbb_begin(void)
{
    if (B.mode != NBB_M_START && B.mode != NBB_M_INSTALL)
        return;
    if (B.tfd != 0xFF)
        nbb_hw_close(B.tfd);            /* a copy cut short: its .TMP handle */
    memset((uint8_t *)&B + offsetof(nbb_t, sub), 0, sizeof B - offsetof(nbb_t, sub));   /* the counters, sub on */
    B.err = 0;
    B.warn = 0;
    B.pct = 0;
    B.secs = 0;
    B.ro = 0;
    B.tfd = 0xFF;
    B.step = NBB_S_WAIT;
    nbb_hw_uart_on();
}

/* ---- the line ---- */

static const char nbs_la[] = NBB_LINE_A;
static const char nbs_lb[] = NBB_LINE_B;

/* v in decimal into d (11 bytes), by doubling in decimal: no 32-bit division */
static void nbs_dec32(char *d, uint32_t v)
{
    uint8_t dig[10], i, j, c, x;

    memset(dig, 0, sizeof dig);
    for (i = 0; i < 32; i++) {
        c = (uint8_t)(v >> 24) >> 7;
        v += v;
        for (j = 0; j < 10; j++) {
            x = (uint8_t)(dig[j] + dig[j] + c);
            c = x >= 10;
            dig[j] = c ? (uint8_t)(x - 10) : x;
        }
    }
    for (j = 9; j && !dig[j]; j--)
        ;
    do
        *d++ = (char)(0x30 + dig[j]);
    while (j--);
    *d = 0;
}

/* byte i of the line with the address a (decimal, na characters), then CR */
static uint8_t nbs_line_ch(const char *a, uint8_t na, uint16_t i)
{
    if (i < sizeof nbs_la - 1)
        return (uint8_t)nbs_la[i];
    i -= sizeof nbs_la - 1;
    if (i < na)
        return (uint8_t)a[i];
    i -= na;
    return i < sizeof nbs_lb - 1 ? (uint8_t)nbs_lb[i] : 13;
}

#ifndef __SDCC
uint16_t nbb_line(char *dst, uint16_t max, uint32_t addr)
{
    char a[11];
    uint8_t na;
    uint16_t n, i;

    nbs_dec32(a, addr);
    na = (uint8_t)strlen(a);
    n = (uint16_t)(sizeof nbs_la + sizeof nbs_lb - 2 + na);
    if (n >= max)
        return 0;
    for (i = 0; i < n; i++)
        dst[i] = (char)nbs_line_ch(a, na, i);
    dst[n] = 0;
    return n;
}
#endif

/* ---- the steps ---- */

static void nbs_fail(uint8_t code)
{
    B.err = code;
    B.step = NBB_S_FAIL;
}

/* z bytes in 8 KB chunks: their number, and the bytes of the last into *last */
static uint16_t nbs_chunks(uint32_t z, uint16_t *last)
{
    *last = (uint16_t)z & (NBB_CHUNK - 1);
    if (*last)
        return (uint16_t)(z >> 13) + 1;
    *last = NBB_CHUNK;
    return (uint16_t)(z >> 13);
}

/* the boot page: cleared up to NBB_RO (FILLED, TAKEN, STATE, ERR among it), the payload header, the ring, CHUNKS;
 * the loader and NBBT come after */
static void nbs_stage(void)
{
    uint8_t r[1 + NBB_RING_WANT], i;

    B.chunks = nbs_chunks(nbs_le32(B.hdr + NBPL_H_ZLEN), &B.zlast);
    nbb_hw_poke(B.boot, 0, 0, NBB_RO + 1);
    nbb_hw_poke(B.boot, NBB_HDR, B.hdr, NBPL_HDR);
    r[0] = B.nring;
    for (i = 0; i < B.nring; i++)
        r[1 + i] = B.ring[i];
    nbb_hw_poke(B.boot, NBB_RING_N, r, (uint16_t)(1 + B.nring));
    r[0] = (uint8_t)B.chunks;
    r[1] = (uint8_t)(B.chunks >> 8);
    nbb_hw_poke(B.boot, NBB_CHUNKS, r, 2);
}

/* STATE to the step shown */
static const uint8_t nbs_st_step[8] = {
    NBB_S_CHECK, NBB_S_CHECK, NBB_S_SEND, NBB_S_CHECK, NBB_S_SEND, NBB_S_START, NBB_S_START, NBB_S_SAVE
};

/* The loader runs: its state, the ring, the reply; code is the NB-E code read this frame, 0xFFFF none */
static void nbs_follow(uint8_t filebusy, uint16_t code)
{
    uint8_t s[4];

    if (code != 0xFFFF) {
        if (code == 0 || code == NBB_E_PERSIST) {
            B.warn = (uint8_t)code;
            nbb_hw_nr7f(B.mb);
            B.hb = nbb_hw_pihb();
            B.t = 0;
            B.step = NBB_S_ATTACH;
        } else {
            nbs_fail(code == NBB_E_SHELL ? NBB_E_NOLZMA : (uint8_t)code);
        }
        return;
    }
    if (++B.tall >= NBB_T_REPLY_S * NBB_FPS) {
        nbs_fail(NBB_E_NOREPLY);
        return;
    }
    nbb_hw_peek(B.boot, NBB_TAKEN, s, 4);         /* TAKEN, STATE, ERR, RO */
    B.ro = s[3];
    B.st = s[1];
    B.step = B.st < 8 ? nbs_st_step[B.st] : NBB_S_CHECK;
    if (s[0] != B.taken8) {
        B.taken += (uint8_t)(s[0] - B.taken8);
        B.taken8 = s[0];
        B.stall = 0;
    }
    if (B.st == NBB_ST_UNPACK)
        B.pct = 100;
    if (B.st != NBB_ST_NEED) {
        B.stall = 0;
        return;
    }
    B.pct = (uint8_t)(B.taken * 100U / B.chunks);   /* chunks: not 0 (nbb_probe); under 655 (5 MB) */
    if (++B.stall >= NBB_T_NSTALL_S * NBB_FPS) {
        nbs_fail(NBB_E_NSTALL);
        return;
    }
    /* the next chunk, in order from the file, into its ring page once the Pi took the chunk N before it */
    if (filebusy || B.filled >= B.chunks || (uint16_t)(B.filled - B.taken) >= B.nring)
        return;
    if (nbb_hw_pread(B.fd, B.ring[B.ri], 0, B.filled + 1 == B.chunks ? B.zlast : NBB_CHUNK)) {
        nbs_fail(NBB_E_FILE);
        return;
    }
    if (++B.ri == B.nring)
        B.ri = 0;
    s[0] = (uint8_t)++B.filled;
    nbb_hw_poke(B.boot, NBB_FILLED, s, 1);
}

/* the link, the staging, the line; then nbs_follow */
static void nbs_check(uint8_t filebusy, uint16_t code)
{
    uint8_t i;

    if (B.sub == NBS_C_STAGE) {
        if (!nbb_hw_spi_on()) {
            nbs_fail(NBB_E_SPIOFF);
            return;
        }
        nbs_stage();
        B.sub = NBS_C_SEEK;
    } else if (B.sub <= NBS_C_LOAD) {   /* the loader into the boot page: a seek, then the read; then NBBT */
        if (filebusy)
            return;
        if (B.sub == NBS_C_SEEK ? nbb_hw_seek(B.fd, B.pay + NBPL_HDR) :
                                  nbb_hw_pread(B.fd, B.boot, NBB_S2, NBS_S2LEN())) {
            nbs_fail(NBB_E_FILE);
            return;
        }
        if (B.sub++ == NBS_C_LOAD) {
            nbb_hw_poke(B.boot, 0, NBB_MAGIC, 4);
            nbs_dec32(B.addr, NBB_PAGE0 + ((uint32_t)B.boot << 13));
            B.na = (uint8_t)strlen(B.addr);
            B.tall = 0;
        }
    } else if (B.sub == NBS_C_LINE) {
        for (i = 0; i < NBB_LINE_STEP && B.lpos < sizeof nbs_la + sizeof nbs_lb - 1 + B.na &&   /* and the CR */
                    nbb_hw_tx(nbs_line_ch(B.addr, B.na, B.lpos)); i++)
            B.lpos++;
        if (B.lpos == sizeof nbs_la + sizeof nbs_lb - 1 + B.na) {
            B.sub = NBS_C_RUN;
            B.tall = 0;
        } else if (++B.tall >= NBB_T_PROMPT_S * NBB_FPS) {
            nbs_fail(NBB_E_NOUART);     /* the UART takes no more bytes */
        }
    } else {
        nbs_follow(filebusy, code);
    }
}

/* the console step: CR every NBB_T_RETRY_S until a prompt and a quiet frame */
static void nbs_wait(uint8_t got)
{
    if (B.prompt && !got) {
        B.step = NBB_S_CHECK;
        B.sub = NBS_C_STAGE;
        return;
    }
    if (B.tall >= NBB_T_SILENT_S * NBB_FPS) {
        nbs_fail(NBB_E_NOUART);
        return;
    }
    if (B.t || nbb_hw_tx(13))           /* a CR refused goes again next frame */
        if (++B.t >= NBB_T_RETRY_S * NBB_FPS)
            B.t = 0;
    B.secs = (uint8_t)(++B.tall / NBB_FPS);   /* every frame: a UART that takes nothing still ends in 101 */
}

/* nbb.path: the folder of the installed file ("" when it has none), or with tmp its .TMP name */
static void nbs_name(uint8_t tmp)
{
    char *p = B.path, *slash = B.path, *dot = 0;
    const char *s = B.installed;

    while (*s && p < B.path + NBB_PATH - 5) {
        if (*s == 0x2F) {
            slash = p;
            dot = 0;
        } else if (*s == 0x2E) {
            dot = p;
        }
        *p++ = *s++;
    }
    *p = 0;
    if (tmp)
        strcpy(dot ? dot : p, ".TMP");
    else
        *slash = 0;
}

/* The loader read back (ring page 0 from NBS_NEXHDR + NBPL_HDR) against the one the boot page holds, read from the
 * own file in NBB_S_CHECK: 1 when they differ. 64 bytes at a time through the two halves of nbb.inst (the read back
 * header, checked already). */
static uint8_t nbs_s2_differs(void)
{
    uint16_t i, n;

    for (i = 0; i < NBS_S2LEN(); i += n) {
        n = NBS_S2LEN() - i;
        if (n > 64)
            n = 64;
        nbb_hw_peek(B.boot, NBB_S2 + i, B.inst, n);
        nbb_hw_peek(B.ring[0], NBS_NEXHDR + NBPL_HDR + i, B.inst + 64, n);
        if (memcmp(B.inst, B.inst + 64, n))
            return 1;
    }
    return 0;
}

/* the copy, a file call a frame */
static void nbs_copy(uint8_t filebusy)
{
    uint8_t e = 0;
    uint16_t n;

    if (B.sub == NBS_K_CRC) {           /* no file call: the CRC, then the payload header after it */
        n = B.crcn - B.crcoff;
        if (n > NBB_CRC_STEP)
            n = NBB_CRC_STEP;
        B.crc = nbb_hw_crc(B.crc, B.ring[0], B.crcoff, n);
        B.crcoff += n;
        if (B.crcoff < B.crcn)
            return;
        B.sub = NBS_K_RREAD;
        if (++B.k <= NBS_RK())
            return;
        nbb_hw_peek(B.ring[0], NBS_NEXHDR, B.inst, NBPL_HDR);
        e = memcmp(B.inst, B.hdr, NBPL_HDR) || (B.crc ^ NBS_CRC_INIT) != nbs_le32(B.hdr + NBPL_H_APPCRC) ||
            nbs_s2_differs();
        B.sub = NBS_K_CRC;
    } else if (filebusy) {
        return;
    } else {
        switch (B.sub) {
        case NBS_K_MKDIR:
            B.kn = nbs_chunks(B.pay + NBPL_HDR + NBS_S2LEN() + nbs_le32(B.hdr + NBPL_H_ZLEN), &B.klast);   /* own */
            nbs_name(0);
            if (B.path[0]) {
                e = nbb_hw_mkdir(B.path);
                if (e == ESX_EEXIST)
                    e = 0;
            }
            break;
        case NBS_K_CREATE:
            nbs_name(1);
            e = nbb_hw_open(B.path, ESX_MODE_WRITE | ESX_MODE_CREAT_TRUNC, &B.tfd);
            break;
        case NBS_K_SEEK:
            e = nbb_hw_seek(B.fd, 0);
            break;
        case NBS_K_READ:
            B.n = B.k + 1 == B.kn ? B.klast : NBB_CHUNK;
            e = nbb_hw_pread(B.fd, B.ring[0], 0, B.n);
            break;
        case NBS_K_WRITE:
            e = nbb_hw_pwrite(B.tfd, B.ring[0], B.n);
            if (++B.k < B.kn)
                B.sub = NBS_K_READ - 1;
            break;
        case NBS_K_CLOSE:
            B.k = 0;
            B.crc = NBS_CRC_INIT;
            /* fall through */
        case NBS_K_RCLOSE:
            e = nbb_hw_close(B.tfd);
            B.tfd = 0xFF;
            break;
        case NBS_K_OPEN:
            e = nbb_hw_open(B.path, ESX_MODE_READ | ESX_MODE_OPEN_EXIST, &B.tfd);
            break;
        case NBS_K_RREAD:               /* the read back: the CRC of all but the payload, then its header, the loader */
            B.crcoff = 0;
            B.crcn = B.k < NBS_RK() ? NBB_CHUNK : NBS_NEXHDR;
            n = B.crcn == NBB_CHUNK ? NBB_CHUNK : NBS_NEXHDR + NBPL_HDR + NBS_S2LEN();   /* at most 4,640 */
            e = nbb_hw_pread(B.tfd, B.ring[0], 0, n);
            break;
        case NBS_K_UNLINK:
            e = nbb_hw_unlink(B.installed);
            if (e == ESX_ENOENT)
                e = 0;
            break;
        case NBS_K_RENAME:
            if (nbb_hw_rename(B.path, B.installed)) {
                nbs_fail(NBB_E_FILE);   /* the checked .TMP stays: running the download again redoes it */
                return;
            }
            B.pct = 100;
            B.step = NBB_S_DONE;
            return;
        case NBS_K_FCLOSE:
            nbb_hw_close(B.tfd);
            B.tfd = 0xFF;
            B.sub = NBS_K_FUNLINK;
            return;
        default:                        /* NBS_K_FUNLINK */
            nbb_hw_unlink(B.path);
            nbs_fail(NBB_E_FILE);
            return;
        }
    }
    if (e) {
        if (B.sub < NBS_K_CREATE)
            nbs_name(1);                /* the .TMP: a stale one goes too */
        B.sub = B.tfd != 0xFF ? NBS_K_FCLOSE : NBS_K_FUNLINK;
        return;
    }
    /* the chunks written, then the chunks read back after them, of all */
    B.pct = (uint8_t)((B.k + (B.sub > NBS_K_WRITE ? B.kn : 0)) * 100U / (B.kn + NBS_RK() + 1));
    B.sub++;
}

uint8_t nbb_frame(uint8_t filebusy)
{
    uint8_t c, ev, got = 0;
    uint16_t code = 0xFFFF;

    if (B.step != NBB_S_IDLE && B.step < NBB_S_DONE) {
        while (got < NBB_RX_STEP && nbb_hw_rx(&c)) {
            got++;
            ev = uart_feed(&B.rx, c);
            if (ev == UART_EV_CODE)
                code = B.rx.code;
            if (ev != UART_EV_NONE)
                B.prompt = ev == UART_EV_PROMPT;
        }
        if (B.step == NBB_S_WAIT) {
            nbs_wait(got);
        } else if (B.step == NBB_S_ATTACH) {
            if (nbb_hw_pihb() != B.hb) {
                B.pct = 0;
                B.sub = NBS_K_MKDIR;
                B.step = B.mode == NBB_M_INSTALL ? NBB_S_COPY : NBB_S_DONE;
            } else if (++B.t >= NBB_T_ATTACH_S * NBB_FPS) {
                nbs_fail(NBB_E_NOATTACH);
            }
        } else if (B.step == NBB_S_COPY) {
            nbs_copy(filebusy);
        } else {                        /* CHECK, SEND, SAVE, START */
            nbs_check(filebusy, B.sub == NBS_C_RUN ? code : 0xFFFF);
        }
    }
    return B.step == NBB_S_DONE ? NBB_OK : B.step == NBB_S_FAIL ? NBB_FAIL : NBB_BUSY;
}

#undef B
