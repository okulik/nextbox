/* SPDX-License-Identifier: MIT */
/* Host test of next/common/nbboot.c, the launch of a release, through fakes of its hardware calls:
 *   - a console that answers like the AlpineNext shell: silent until it is up (boot noise before, if asked), then
 *     the echo of each byte, SUP>  and ESC[6n after each CR, the stage-1 line run as the loader;
 *   - a Pi loader that follows the boot page as tools/nxdev/nbboot.py does: NBBT and the loader checked, STATE 1,
 *     then 3 (installed and current) or 2 and the chunks taken from the ring as FILLED passes them, TAKEN after
 *     each, then 4, 7, 5, 6, ERR, and NB-E<code> on the console; then nextboxd moves the heartbeat;
 *   - a card holding packed NEX files (the banks, the payload header with its APPCRC, the loader, the compressed
 *     binary), with every call logged, counted per frame, and failures to order;
 *   - the SRAM pages, the boot page writes logged.
 * Each frame: the shell output goes on the wire (230 bytes, 115200 baud for 20 ms), the Pi steps, then nbb_frame. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../common/uart.c"
#include "../common/nbboot.c"
#include "../../proto/nbver.c"
#include "../../proto/crc32.c"

#define OWN      "C:/DEV/NEXTBOX.NEX"
#define INST     "C:/NEXTBOX/NEXTBOX.NEX"
#define INST_TMP "C:/NEXTBOX/NEXTBOX.TMP"
#define FWID     "fwtest"
#define MBPAGE   99
#define S2LEN    2000
#define ZLEN     (5 * 8192 + 300)   /* 6 chunks: the ring of 4 wraps */
#define WIRE     230                /* bytes a frame on the wire */
#define TXFIFO   64                 /* the Tx FIFO of a newer core, empty again each frame */

/* ---- the SRAM pages ---- */

static uint8_t sram[256][8192];
typedef struct { uint16_t off, n; uint8_t zero, magic; } wlog_t;
static wlog_t wlog[256];   /* writes to the boot page: pokes and reads into it */
static int nwlog;
static uint8_t boot_page = 0xFF;
static int pokes_total;

static void wlog_add(uint8_t page, uint16_t off, uint16_t n, uint8_t zero)
{
    pokes_total++;
    if (page != boot_page || nwlog == 256)
        return;
    wlog[nwlog].off = off;
    wlog[nwlog].n = n;
    wlog[nwlog].zero = zero;
    wlog[nwlog].magic = off == 0 && n == 4 && !zero && !memcmp(sram[page], NBB_MAGIC, 4);
    nwlog++;
}

/* ---- mb_alloc_page ---- */

static uint8_t alloc_list[8];
static int nalloc, ialloc;

uint8_t mb_alloc_page(void)
{
    return ialloc < nalloc ? alloc_list[ialloc++] : 0xFF;
}

/* ---- the card ---- */

#define NFILES 8
#define FCAP   (128 * 1024)
typedef struct { char name[64]; uint8_t *d; uint32_t len; uint8_t used; } ffile_t;
typedef struct { int f; uint32_t pos; uint8_t mode, used; } fhand_t;
static ffile_t files[NFILES];
static fhand_t hand[8];
static char dirs[4][64];
static int ndirs;
static char calls[2048][80];
static int ncalls;
static int esx_frame, esx_busy, esx_max;   /* calls this frame, in busy frames, the most in one frame */
static int nreads, nwrites;
static int fail_read_at = -1, fail_write_at = -1, corrupt_write = -1, fail_rename, fail_open;
static uint32_t corrupt_at;
static int in_busy;

static void logc(const char *fmt, const char *a, const char *b2)
{
    if (ncalls < 2048)
        snprintf(calls[ncalls++], 80, fmt, a, b2);
    esx_frame++;
    if (in_busy)
        esx_busy++;
    if (esx_frame > esx_max)
        esx_max = esx_frame;
}

static int ffind(const char *name)
{
    int i;

    for (i = 0; i < NFILES; i++)
        if (files[i].used && !strcmp(files[i].name, name))
            return i;
    return -1;
}

static int fnew(const char *name)
{
    int i;

    for (i = 0; i < NFILES; i++)
        if (!files[i].used) {
            files[i].used = 1;
            snprintf(files[i].name, sizeof files[i].name, "%s", name);
            if (!files[i].d)
                files[i].d = malloc(FCAP);
            files[i].len = 0;
            return i;
        }
    return -1;
}

static void fput(const char *name, const uint8_t *d, uint32_t n)
{
    int f = ffind(name);

    if (f < 0)
        f = fnew(name);
    memcpy(files[f].d, d, n);
    files[f].len = n;
}

/* the card calls that change it: they count as writes */
static int card_writes(void)
{
    int i, n = 0;

    for (i = 0; i < ncalls; i++)
        if (!strncmp(calls[i], "mkdir", 5) || !strncmp(calls[i], "create", 6) || !strncmp(calls[i], "write", 5) ||
            !strncmp(calls[i], "unlink", 6) || !strncmp(calls[i], "rename", 6))
            n++;
    return n;
}

static int find_call(const char *prefix, int from)
{
    int i;

    for (i = from; i < ncalls; i++)
        if (!strncmp(calls[i], prefix, strlen(prefix)))
            return i;
    return -1;
}

uint8_t nbb_hw_open(const char *path, uint8_t mode, uint8_t *fd)
{
    int f = ffind(path), h;

    logc((mode & ESX_MODE_WRITE) ? "create %s%s" : "open %s%s", path, "");
    if (fail_open)
        return (uint8_t)fail_open;
    if (mode & ESX_MODE_WRITE) {
        if (strncmp(path, "C:/NEXTBOX/", 11) == 0 && (ndirs == 0 || strcmp(dirs[0], "C:/NEXTBOX")))
            return ESX_ENOENT;
        if (f < 0)
            f = fnew(path);
        files[f].len = 0;
    } else if (f < 0) {
        return ESX_ENOENT;
    }
    for (h = 3; h < 8; h++)
        if (!hand[h].used) {
            hand[h].used = 1;
            hand[h].f = f;
            hand[h].pos = 0;
            hand[h].mode = mode;
            *fd = (uint8_t)h;
            return 0;
        }
    return 4;
}

uint8_t nbb_hw_close(uint8_t fd)
{
    logc("close%s%s", "", "");
    if (fd >= 8 || !hand[fd].used)
        return 11;
    hand[fd].used = 0;
    return 0;
}

uint8_t nbb_hw_seek(uint8_t fd, uint32_t pos)
{
    logc("seek%s%s", "", "");
    if (fd >= 8 || !hand[fd].used)
        return 11;
    hand[fd].pos = pos;
    return 0;
}

static uint8_t do_read(uint8_t fd, uint8_t *dst, uint16_t n, uint16_t *got)
{
    ffile_t *f;
    uint32_t k;

    *got = 0;
    if (fd >= 8 || !hand[fd].used)
        return 11;
    if (nreads++ == fail_read_at)
        return 7;
    f = &files[hand[fd].f];
    k = hand[fd].pos < f->len ? f->len - hand[fd].pos : 0;
    if (k > n)
        k = n;
    memcpy(dst, f->d + hand[fd].pos, k);
    hand[fd].pos += k;
    *got = (uint16_t)k;
    return 0;
}

uint16_t nbb_hw_read(uint8_t fd, void *dst, uint16_t n)
{
    uint16_t got;

    logc("read%s%s", "", "");
    return do_read(fd, dst, n, &got) ? NBB_HW_ERR : got;
}

/* the own file: which chunk of the compressed binary a read into a ring page is (-1 none) */
static uint32_t z0;            /* the file offset of the compressed binary in the own file */
static uint8_t own_fd = 2;
static int ahead, early;      /* ring pages written ahead of TAKEN, or before STATE 2 */
static uint8_t ring_pages[NBB_RING_MAX], nring_pages;
static int pi_k;
static uint8_t pi_running;

uint8_t nbb_hw_pread(uint8_t fd, uint8_t page, uint16_t off, uint16_t n)
{
    int i, chunk;
    uint8_t e;
    uint16_t got;

    logc("pread%s%s", "", "");
    CHECK((uint32_t)off + n <= 8192);
    for (i = 0; i < nring_pages; i++)
        if (page == ring_pages[i] && fd == own_fd && hand[fd].pos >= z0 && pi_running) {
            chunk = (int)((hand[fd].pos - z0) / 8192);
            if (chunk - pi_k >= nring_pages)
                ahead++;
            if (sram[boot_page][NBB_STATE] != NBB_ST_NEED)
                early++;
        }
    e = do_read(fd, sram[page] + off, n, &got);
    wlog_add(page, off, got, 0);
    return e || got != n;
}

uint8_t nbb_hw_pwrite(uint8_t fd, uint8_t page, uint16_t n)
{
    ffile_t *f;
    uint32_t p;

    logc("write%s%s", "", "");
    if (fd >= 8 || !hand[fd].used || !(hand[fd].mode & ESX_MODE_WRITE))
        return 11;
    if (nwrites++ == fail_write_at)
        return 0xFF;
    f = &files[hand[fd].f];
    p = hand[fd].pos;
    memcpy(f->d + p, sram[page], n);
    if (corrupt_write >= 0 && corrupt_at >= p && corrupt_at < p + n)
        f->d[corrupt_at] ^= 0x55;
    hand[fd].pos += n;
    if (hand[fd].pos > f->len)
        f->len = hand[fd].pos;
    return 0;
}

uint8_t nbb_hw_mkdir(const char *path)
{
    logc("mkdir %s%s", path, "");
    if (ndirs && !strcmp(dirs[0], path))
        return ESX_EEXIST;
    snprintf(dirs[ndirs++], 64, "%s", path);
    return 0;
}

uint8_t nbb_hw_unlink(const char *path)
{
    int f = ffind(path);

    logc("unlink %s%s", path, "");
    if (f < 0)
        return ESX_ENOENT;
    files[f].used = 0;
    return 0;
}

uint8_t nbb_hw_rename(const char *from, const char *to)
{
    int f = ffind(from);

    logc("rename %s %s", from, to);
    if (fail_rename)
        return 8;
    if (f < 0)
        return ESX_ENOENT;
    if (ffind(to) >= 0)
        return ESX_EEXIST;
    snprintf(files[f].name, sizeof files[f].name, "%s", to);
    return 0;
}

/* ---- the pages, the link, NR 0x7F ---- */

static uint8_t spi_on = 1;
static uint16_t pihb;
static int nr7f_page = -1, nr7f_frame = -1, frame_no, uart_ons;

void nbb_hw_peek(uint8_t page, uint16_t off, void *dst, uint16_t n)
{
    CHECK((uint32_t)off + n <= 8192);
    memcpy(dst, sram[page] + off, n);
}

void nbb_hw_poke(uint8_t page, uint16_t off, const void *src, uint16_t n)
{
    CHECK((uint32_t)off + n <= 8192);
    if (src)
        memcpy(sram[page] + off, src, n);
    else
        memset(sram[page] + off, 0, n);
    wlog_add(page, off, n, src == 0);
}

uint32_t nbb_hw_crc(uint32_t c, uint8_t page, uint16_t off, uint16_t n)
{
    CHECK((uint32_t)off + n <= 8192);
    return nbb_crc(c, sram[page] + off, n);
}

uint8_t nbb_hw_spi_on(void)
{
    return spi_on;
}

uint16_t nbb_hw_pihb(void)
{
    return pihb;
}

void nbb_hw_nr7f(uint8_t page)
{
    nr7f_page = page;
    nr7f_frame = frame_no;
}

/* ---- the console: the AlpineNext shell ---- */

static uint8_t rxq[1 << 16];           /* on the wire, not read yet */
static int rq_h, rq_t;
static char sh_out[1 << 15];           /* the shell output not on the wire yet */
static int sh_n;
static int sh_up_at;                   /* the frame the shell starts answering, -1 never */
static const char *noise;              /* printed while it boots */
static char typed[2048];
static int ntyped;
static char sent[1 << 15];             /* every byte the Next sent */
static int nsent, tx_frame, tx_max, crs, line_start_frame = -1, line_end_frame = -1, prompt_frame = -1;
/* The Tx: TX_FIFO takes TXFIFO bytes a frame; TX_NOFIFO one byte a byte time (nbb_hw_tx waits up to a byte time
 * for busy to clear, so each call sends: the cost is the byte times, WIRE a frame); tx_stop_after: from that many
 * bytes on the UART takes nothing (stuck) */
#define TX_FIFO   0
#define TX_NOFIFO 1
static int tx_mode, tx_stop_after = -1, tx_bytetimes, tx_bytetimes_max;
/* ash: sh_cont after a CR that ended part of the line (an open parenthesis or quote): its continuation prompt PS2
 * "> " (a prompt to uart_feed), and what comes next joins the part (a syntax error here); sh_errors those */
static int sh_cont, sh_errors;
static char full[600];

static void sh_say(const char *s)
{
    size_t n = strlen(s);

    memcpy(sh_out + sh_n, s, n);
    sh_n += (int)n;
}

static void pi_start(uint32_t addr);

uint8_t nbb_hw_tx(uint8_t c)
{
    if (tx_stop_after >= 0 && nsent >= tx_stop_after)
        return 0;
    if (tx_frame >= (tx_mode == TX_FIFO ? TXFIFO : WIRE))
        return 0;
    tx_frame++;
    if (tx_mode == TX_NOFIFO && ++tx_bytetimes > tx_bytetimes_max)
        tx_bytetimes_max = tx_bytetimes;
    if (nsent < (int)sizeof sent)
        sent[nsent++] = (char)c;
    if (sh_up_at < 0 || frame_no < sh_up_at || pi_running)
        return 1;                       /* lost: the shell is not up, or python has the console */
    if (c != 13) {
        if (ntyped == 0)
            line_start_frame = frame_no;
        if (ntyped < (int)sizeof typed - 1)
            typed[ntyped++] = (char)c;
        sh_out[sh_n++] = (char)c;       /* the echo */
        return 1;
    }
    typed[ntyped] = 0;
    crs++;
    if (ntyped)
        line_end_frame = frame_no;
    full[0] = 0;
    if (!strncmp(typed, NBB_LINE_A, strlen(NBB_LINE_A)))
        nbb_line(full, sizeof full, strtoul(typed + strlen(NBB_LINE_A), 0, 10));
    if (ntyped == 0) {
        sh_say(sh_cont ? "\r\n> \x1b[6n" : "\r\nSUP> \x1b[6n");
        if (!sh_cont)
            prompt_frame = frame_no;
    } else if (!sh_cont && full[0] && !strcmp(typed, full)) {
        sh_say("\r\n");
        pi_start(strtoul(typed + strlen(NBB_LINE_A), 0, 10));
    } else if (!sh_cont && !strncmp(typed, "(test", ntyped < 5 ? ntyped : 5)) {
        sh_say("\r\n> \x1b[6n");         /* part of the line: an open parenthesis or quote, ash continues it */
        sh_cont = 1;
    } else {
        sh_say("\r\nsh: syntax error\r\nSUP> \x1b[6n");
        sh_cont = 0;
        sh_errors++;
    }
    ntyped = 0;
    return 1;
}

uint8_t nbb_hw_rx(uint8_t *c)
{
    if (rq_h == rq_t)
        return 0;
    *c = rxq[rq_t++ & 0xFFFF];
    return 1;
}

void nbb_hw_uart_on(void)
{
    uart_ons++;
    rq_t = rq_h;                        /* Rx drained */
}

static void wire_frame(void)
{
    int k = sh_n < WIRE ? sh_n : WIRE;

    if (noise && sh_up_at >= 0 && frame_no < sh_up_at && frame_no % 25 == 0)
        sh_say(noise);
    for (int i = 0; i < k; i++)
        rxq[rq_h++ & 0xFFFF] = (uint8_t)sh_out[i];
    memmove(sh_out, sh_out + k, (size_t)(sh_n - k));
    sh_n -= k;
}

/* ---- the Pi loader ---- */

static struct {
    uint8_t page;          /* the boot page it reads */
    int ph;                /* its phase */
    int wait;              /* frames left in the phase */
    uint8_t have;          /* installed and current: no transfer */
    uint8_t code;          /* the exit code */
    uint8_t never;         /* never exits (the reply timeout) */
    uint8_t ro;            /* RO overlay mode */
    int rate;              /* frames between two chunks */
    int stall_at;          /* takes no chunk from this one on (-1 never) */
    int attach;            /* frames from the exit to the heartbeat (-1 never) */
    int hb_from;           /* the frame the heartbeat moves from (-1 not yet) */
    int bad;               /* a chunk or the loader differed */
    int runs;
    int max_ahead;         /* the most FILLED - TAKEN seen */
    uint8_t state_seen[16];
} pi;
static uint8_t own[FCAP];             /* the own file */
static uint32_t own_len, own_pay;

static uint8_t pi_get(uint16_t off) { return sram[pi.page][off]; }
static void pi_put(uint16_t off, uint8_t v) { sram[pi.page][off] = v; }

static void pi_exit(uint8_t code)
{
    char s[40];

    pi_put(NBB_ERR, code);
    snprintf(s, sizeof s, "NB-E%u\r\nSUP> \x1b[6n", code);
    sh_say(s);
    pi_running = 0;
    pi.ph = 0;
    if ((code == 0 || code == NBB_E_PERSIST) && pi.attach >= 0)
        pi.hb_from = frame_no + pi.attach;
}

static void pi_start(uint32_t addr)
{
    uint32_t p = (addr - NBB_PAGE0) / 8192;

    pi.runs++;
    pi_running = 1;
    CHECK(addr >= NBB_PAGE0 && (addr - NBB_PAGE0) % 8192 == 0 && p < 256);
    pi.page = (uint8_t)p;
    pi.ph = 1;
    pi.wait = 3;                        /* the Python start */
    pi_k = 0;
}

static void pi_set(uint8_t st, int wait)
{
    pi_put(NBB_STATE, st);
    pi.state_seen[st] = 1;
    pi.wait = wait;
}

static void pi_frame(void)
{
    uint8_t n, f;
    uint16_t s2;
    uint32_t a, m;
    int i;

    if (pi.hb_from >= 0 && frame_no >= pi.hb_from)
        pihb++;
    if (!pi.ph)
        return;
    if (pi.wait > 0) {
        pi.wait--;
        return;
    }
    switch (pi.ph) {
    case 1:                             /* stage 1: NBBT, the loader */
        if (memcmp(sram[pi.page], NBB_MAGIC, 4)) {
            pi_exit(NBB_E_SPI);
            return;
        }
        s2 = (uint16_t)(own[own_pay + NBPL_H_S2LEN] | own[own_pay + NBPL_H_S2LEN + 1] << 8);
        if (memcmp(sram[pi.page] + NBB_S2, own + own_pay + NBPL_HDR, s2))
            pi.bad++;
        for (i = NBB_S2 + s2; i < NBB_S1_READ; i++)
            if (sram[pi.page][i])
                pi.bad++;
        if (memcmp(sram[pi.page] + NBB_HDR, own + own_pay, NBPL_HDR))
            pi.bad++;
        n = pi_get(NBB_RING_N);
        CHECK(n >= 1 && n <= NBB_RING_MAX);
        CHECK((pi_get(NBB_CHUNKS) | pi_get(NBB_CHUNKS + 1) << 8) == (ZLEN + 8191) / 8192);
        pi_set(NBB_ST_RUN, 2);
        pi.ph = 2;
        return;
    case 2:
        if (pi.have) {
            pi_set(NBB_ST_HAVE, 2);
            pi.ph = 4;
        } else {
            pi_set(NBB_ST_NEED, 0);
            pi.ph = 3;
        }
        return;
    case 3:                             /* the ring, as nbboot.py pull */
        f = pi_get(NBB_FILLED);
        n = (uint8_t)(f - (uint8_t)pi_k);
        if (n > pi.max_ahead)
            pi.max_ahead = n;
        if ((uint32_t)pi_k * 8192 >= ZLEN) {
            pi_set(NBB_ST_UNPACK, 2);
            pi.ph = 4;
            return;
        }
        if (pi.stall_at >= 0 && pi_k >= pi.stall_at)
            return;
        if (f == (uint8_t)pi_k)
            return;
        n = pi_get(NBB_RING_N);
        a = (uint32_t)pi_get((uint16_t)(NBB_RING + pi_k % n));
        m = ZLEN - (uint32_t)pi_k * 8192;
        if (m > 8192)
            m = 8192;
        if (memcmp(sram[a], own + z0 + (uint32_t)pi_k * 8192, m))
            pi.bad++;
        pi_k++;
        pi_put(NBB_TAKEN, (uint8_t)pi_k);
        pi.wait = pi.rate;
        return;
    case 4:
        if (!pi.have) {
            pi_put(NBB_RO, pi.ro);
            pi_set(NBB_ST_SAVE, 3);
        }
        pi.ph = 5;
        return;
    case 5:
        pi_set(NBB_ST_START, 3);
        pi.ph = 6;
        return;
    case 6:
        pi_set(NBB_ST_DONE, 1);
        pi.ph = 7;
        return;
    case 7:
        if (!pi.never)
            pi_exit(pi.code);
        return;
    }
}

/* ---- the NEX files ---- */

/* A packed NEX: banks 2 and 30 (a pattern of salt), then (with payload) the payload header (fwid, version, the
 * lengths, APPCRC), the loader, the compressed binary. Its length. */
static uint32_t make_nex(uint8_t *d, const char *fwid, const char *ver, uint8_t flags, int payload, uint8_t salt)
{
    uint32_t i, pay = 512 + 2 * 16384, crc;
    uint8_t *h;

    memset(d, 0, 512);
    memcpy(d, "NextV1.2", 8);
    d[10] = flags;
    d[18 + 2] = 1;
    d[18 + 30] = 1;
    d[128] = 0;                         /* banks 110 and 111 */
    for (i = 512; i < pay; i++)
        d[i] = (uint8_t)(i * 7 + salt + (i >> 9));
    if (!payload)
        return pay;
    h = d + pay;
    memset(h, 0, NBPL_HDR);
    memcpy(h, NBPL_MAGIC, 4);
    h[NBPL_H_FMT] = NBPL_FMT;
    h[NBPL_H_COMP] = NBPL_COMP_XZ;
    memcpy(h + NBPL_H_FWID, fwid, strlen(fwid));
    memcpy(h + NBPL_H_VER, ver, strlen(ver));
    h[NBPL_H_S2LEN] = S2LEN & 255;
    h[NBPL_H_S2LEN + 1] = S2LEN >> 8;
    for (i = 0; i < 4; i++) {
        h[NBPL_H_ZLEN + i] = (uint8_t)((uint32_t)ZLEN >> (8 * i));
        h[NBPL_H_BINLEN + i] = (uint8_t)((uint32_t)(3 * ZLEN) >> (8 * i));
    }
    crc = crc32_final(crc32_update(CRC32_INIT, d, (uint16_t)pay));
    for (i = 0; i < 4; i++)
        h[NBPL_H_APPCRC + i] = (uint8_t)(crc >> (8 * i));
    for (i = 0; i < 32; i++)
        h[NBPL_H_SHA + i] = (uint8_t)(i + salt);
    for (i = 0; i < S2LEN; i++)
        d[pay + NBPL_HDR + i] = (uint8_t)(i * 13 + 1);
    for (i = 0; i < ZLEN; i++)
        d[pay + NBPL_HDR + S2LEN + i] = (uint8_t)(i * 31 + (i >> 13) * 17 + salt);
    return pay + NBPL_HDR + S2LEN + ZLEN;
}

/* ---- the set-ups ---- */

#define B nbb

static void reset_fakes(void)
{
    int i;

    for (i = 0; i < NFILES; i++)
        files[i].used = 0;
    memset(hand, 0, sizeof hand);
    ndirs = 0;
    ncalls = esx_frame = esx_busy = esx_max = nreads = nwrites = 0;
    fail_read_at = fail_write_at = corrupt_write = -1;
    fail_rename = 0;
    nwlog = pokes_total = 0;
    boot_page = 0xFF;
    memset(sram, 0xA5, sizeof sram);
    nalloc = ialloc = 0;
    spi_on = 1;
    pihb = 0;
    nr7f_page = nr7f_frame = -1;
    frame_no = uart_ons = 0;
    rq_h = rq_t = sh_n = ntyped = nsent = tx_frame = tx_max = crs = 0;
    sh_cont = sh_errors = 0;
    line_start_frame = line_end_frame = prompt_frame = -1;
    tx_mode = TX_FIFO;
    tx_stop_after = -1;
    tx_bytetimes = tx_bytetimes_max = 0;
    fail_open = 0;
    sh_up_at = 0;
    noise = 0;
    pi_running = 0;
    memset(&pi, 0, sizeof pi);
    pi.stall_at = -1;
    pi.hb_from = -1;
    pi.attach = 5;
    ahead = early = 0;
    pi_k = 0;
    memset(&B, 0, sizeof B);
}

static uint8_t tmpnex[FCAP];

/* The own file (OWN, version ver, salt), opened as own_fd at the end of its banks; the installed one (INST) when
 * iver is not 0. */
static void card(const char *ver, uint8_t salt, const char *iver, uint8_t isalt)
{
    uint32_t n;

    reset_fakes();
    own_len = make_nex(own, FWID, ver, 0, 1, salt);
    own_pay = 512 + 2 * 16384;
    z0 = own_pay + NBPL_HDR + S2LEN;
    fput(OWN, own, own_len);
    hand[own_fd].used = 1;
    hand[own_fd].f = ffind(OWN);
    hand[own_fd].pos = own_pay;
    hand[own_fd].mode = ESX_MODE_READ;
    if (iver) {
        snprintf(dirs[ndirs++], 64, "%s", "C:/NEXTBOX");
        n = make_nex(tmpnex, FWID, iver, 0, 1, isalt);
        fput(INST, tmpnex, n);
    }
}

static void pages5(void)
{
    static const uint8_t p[5] = { 100, 101, 102, 103, 104 };
    int i;

    memcpy(alloc_list, p, 5);
    nalloc = 5;
    CHECK(nbb_pages() == 0);
    boot_page = B.boot;
    nring_pages = B.nring;
    for (i = 0; i < B.nring; i++)
        ring_pages[i] = B.ring[i];
}

/* probe, pages, choose; the mode */
static uint8_t launch(void)
{
    uint8_t banks[PG_NEX_BANKS];

    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_REL);
    pages5();
    B.mb = MBPAGE;
    return nbb_choose(INST);
}

/* frames until nbb_frame says other than NBB_BUSY, or max; busy from busy0 to busy1 (frames) */
static int frames_run;
static uint8_t run_busy(int max, int busy0, int busy1)
{
    uint8_t r = NBB_BUSY;
    int i;

    for (i = 0; i < max && r == NBB_BUSY; i++) {
        wire_frame();
        pi_frame();
        esx_frame = 0;
        tx_frame = 0;
        tx_bytetimes = 0;
        in_busy = i >= busy0 && i < busy1;
        r = nbb_frame((uint8_t)in_busy);
        in_busy = 0;
        if (tx_frame > tx_max)
            tx_max = tx_frame;
        frame_no++;
    }
    frames_run = i;
    return r;
}

static uint8_t run(int max)
{
    return run_busy(max, -1, -1);
}

/* the whole launch from nbb_begin */
static uint8_t go(int max)
{
    nbb_begin();
    return run(max);
}

static int own_equals(const char *name)
{
    int f = ffind(name);

    return f >= 0 && files[f].len == own_len && !memcmp(files[f].d, own, own_len);
}

/* ---- probe ---- */

static void test_probe_reads_banks_and_payload(void)
{
    uint8_t banks[PG_NEX_BANKS];
    int i;

    card("v0.6.0", 1, 0, 0);
    memset(banks, 0xEE, sizeof banks);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_REL);
    for (i = 0; i < PG_NEX_BANKS; i++)
        CHECK(banks[i] == (i == 2 || i == 30));
    CHECK(B.pay == 512 + 2 * 16384);
    CHECK(!memcmp(B.hdr, own + own_pay, NBPL_HDR));
    CHECK(B.fd == own_fd);
    /* bank 111 (header byte 129) is read too */
    own[18 + 111] = 1;
    memcpy(own + 512 + 3 * 16384, own + own_pay, NBPL_HDR);
    fput(OWN, own, 512 + 3 * 16384 + NBPL_HDR);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_REL);
    CHECK(banks[111] == 1);
    CHECK(B.pay == 512 + 3 * 16384);
}

static void test_probe_no_payload_is_dev(void)
{
    uint8_t banks[PG_NEX_BANKS];
    uint32_t n;

    card("v0.6.0", 1, 0, 0);
    n = make_nex(own, FWID, "v0.6.0", 0, 0, 1);
    fput(OWN, own, n);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_DEV);
    CHECK(banks[2] == 1 && banks[30] == 1);       /* the bank table still read: mb_open needs it */
    /* NBPL there, another format */
    n = make_nex(own, FWID, "v0.6.0", 0, 1, 1);
    own[own_pay + NBPL_H_FMT] = 2;
    fput(OWN, own, n);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_DEV);
    /* something else after the banks */
    own[own_pay] = 'X';
    own[own_pay + NBPL_H_FMT] = NBPL_FMT;
    fput(OWN, own, n);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_DEV);
}

static void test_probe_wrong_fwid_is_dev(void)
{
    uint8_t banks[PG_NEX_BANKS];

    card("v0.6.0", 1, 0, 0);
    CHECK(nbb_probe(own_fd, "other", banks) == NBB_DEV);
    CHECK(nbb_probe(own_fd, "fwtes", banks) == NBB_DEV);
    CHECK(nbb_probe(own_fd, "fwtestx", banks) == NBB_DEV);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_REL);
}

static void test_probe_palette_is_dev(void)
{
    uint8_t banks[PG_NEX_BANKS];

    card("v0.6.0", 1, 0, 0);
    own[10] = 0x80;                      /* a loading screen flag: the banks are elsewhere */
    fput(OWN, own, own_len);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_DEV);
}

static void test_probe_read_error_104(void)
{
    uint8_t banks[PG_NEX_BANKS];

    card("v0.6.0", 1, 0, 0);
    fail_read_at = 0;                    /* the NEX header: no bank table */
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_NOBANKS);
    card("v0.6.0", 1, 0, 0);
    fail_read_at = 1;                    /* the payload header: the bank table read (mb_open needs it) */
    memset(banks, 0xEE, sizeof banks);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_E_FILE);
    CHECK(banks[2] == 1 && banks[30] == 1 && banks[3] == 0);
    /* a loader longer than stage 1 reads */
    card("v0.6.0", 1, 0, 0);
    own[own_pay + NBPL_H_S2LEN] = (NBPL_S2_MAX + 1) & 255;
    own[own_pay + NBPL_H_S2LEN + 1] = (NBPL_S2_MAX + 1) >> 8;
    fput(OWN, own, own_len);
    memset(banks, 0xEE, sizeof banks);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_E_FILE);
    CHECK(banks[2] == 1 && banks[30] == 1 && banks[3] == 0);
}

/* ---- pages ---- */

static void test_pages_boot_and_ring(void)
{
    card("v0.6.0", 1, 0, 0);
    pages5();
    CHECK(B.boot == 100);
    CHECK(B.nring == NBB_RING_WANT);
    CHECK(B.ring[0] == 101 && B.ring[3] == 104);
    CHECK(ialloc == 5);
}

static void test_pages_ring_of_one(void)
{
    uint8_t banks[PG_NEX_BANKS];

    card("v0.6.0", 1, 0, 0);
    CHECK(nbb_probe(own_fd, FWID, banks) == NBB_REL);
    alloc_list[0] = 120;
    alloc_list[1] = 121;
    nalloc = 2;
    CHECK(nbb_pages() == 0);
    CHECK(B.boot == 120 && B.nring == 1 && B.ring[0] == 121);
    /* and it installs through a ring of one */
    boot_page = B.boot;
    nring_pages = 1;
    ring_pages[0] = 121;
    B.mb = MBPAGE;
    CHECK(nbb_choose(INST) == NBB_M_INSTALL);
    CHECK(go(3000) == NBB_OK);
    CHECK(pi.bad == 0 && ahead == 0);
    CHECK(own_equals(INST));
}

static void test_pages_none_103(void)
{
    card("v0.6.0", 1, 0, 0);
    nalloc = 0;
    CHECK(nbb_pages() == NBB_E_NOMEM);
    alloc_list[0] = 120;
    nalloc = 1;
    ialloc = 0;
    CHECK(nbb_pages() == NBB_E_NOMEM);   /* a boot page and no ring */
}

/* ---- install or start ---- */

static void test_choose_same_header_is_start(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    CHECK(B.mode == NBB_M_START);
    CHECK(!memcmp(B.inst, B.hdr, NBPL_HDR));
    CHECK(card_writes() == 0);
    CHECK(find_call("close", 0) >= 0);     /* the installed file closed again */
}

static void test_choose_different_is_install(void)
{
    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    card("v0.6.0", 1, "v0.6.0", 2);     /* the same version, other app bytes: another APPCRC */
    CHECK(launch() == NBB_M_INSTALL);
    card("v0.6.0-3-gabc1234", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    CHECK(card_writes() == 0);
}

static void test_choose_missing_is_install(void)
{
    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);     /* no file: the only plain install, no question */
    CHECK(card_writes() == 0);
}

/* a file there that is no release of this firmware is never overwritten unasked (spec row 244) */
static void test_choose_not_a_release_asks(void)
{
    static const uint8_t zero[NBPL_HDR];
    uint32_t n;

    card("v0.6.0", 1, 0, 0);              /* a NEX with no payload */
    n = make_nex(tmpnex, FWID, "v0.7.0", 0, 0, 1);
    fput(INST, tmpnex, n);
    CHECK(launch() == NBB_M_ASK);
    CHECK(B.ask == NBV_UNKNOWN);
    CHECK(!memcmp(B.inst, zero, NBPL_HDR));   /* no version to show */
    card("v0.6.0", 1, 0, 0);              /* a release of another firmware */
    n = make_nex(tmpnex, "other", "v0.7.0", 0, 1, 1);
    fput(INST, tmpnex, n);
    CHECK(launch() == NBB_M_ASK);
    CHECK(B.ask == NBV_UNKNOWN);
    card("v0.6.0", 1, 0, 0);              /* not a NEX at all */
    memset(tmpnex, 'x', 300);
    fput(INST, tmpnex, 300);
    CHECK(launch() == NBB_M_ASK);
    CHECK(B.ask == NBV_UNKNOWN);
    card("v0.6.0", 1, "v0.6.0", 1);       /* there, but it cannot be opened */
    CHECK(nbb_probe(own_fd, FWID, tmpnex) == NBB_REL);
    fail_open = 7;
    CHECK(nbb_choose(INST) == NBB_M_ASK);
    CHECK(B.ask == NBV_UNKNOWN);
    CHECK(card_writes() == 0);
}

/* the installed file is a release of another firmware id with the same version and the same app bytes: the order is
 * unknown, so it asks (a renamed firmware id never takes the old file as its own) */
static void test_choose_other_fwid_asks(void)
{
    uint32_t n;

    card("v0.6.0", 1, 0, 0);
    n = make_nex(tmpnex, "other", "v0.6.0", 0, 1, 1);
    fput(INST, tmpnex, n);
    CHECK(launch() == NBB_M_ASK);
    CHECK(B.ask == NBV_UNKNOWN);
    CHECK(!memcmp(B.inst + NBPL_H_VER, "v0.6.0", 7));   /* its version, for the question */
    CHECK(!memcmp(B.inst + NBPL_H_FWID, "other", 6));
    CHECK(card_writes() == 0);
}

static void test_choose_lower_asks(void)
{
    card("v0.5.9", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_ASK);
    CHECK(B.ask == NBV_LOWER);
    CHECK(!memcmp(B.inst + NBPL_H_VER, "v0.6.0", 7));   /* the installed version, for the question */
    card("v0.6.0", 1, "v0.6.0-1-gabc1234", 1);
    CHECK(launch() == NBB_M_ASK);
    CHECK(card_writes() == 0);
}

static void test_choose_unparseable_asks(void)
{
    card("40818b8", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_ASK);
    CHECK(B.ask == NBV_UNKNOWN);
    card("v0.6.0", 1, "40818b8-dirty", 1);
    CHECK(launch() == NBB_M_ASK);
}

static void test_ask_nothing_written_before_answer(void)
{
    int calls0, pokes0;

    card("v0.5.9", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_ASK);
    calls0 = ncalls;
    pokes0 = pokes_total;
    nbb_begin();                        /* nothing in NBB_M_ASK */
    CHECK(run(500) == NBB_BUSY);
    CHECK(ncalls == calls0);              /* no card call at all */
    CHECK(nsent == 0);                    /* no console byte */
    CHECK(pokes_total == pokes0);         /* no boot page write */
    CHECK(uart_ons == 0);
    CHECK(card_writes() == 0);
    CHECK(B.step == NBB_S_IDLE);
}

static void test_answer_install_then_installs(void)
{
    card("v0.5.9", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_ASK);
    nbb_answer(1);
    CHECK(B.mode == NBB_M_INSTALL);
    CHECK(B.step == NBB_S_WAIT);          /* nbb_answer began it */
    CHECK(run(3000) == NBB_OK);
    CHECK(own_equals(INST));
    CHECK(ffind(INST_TMP) < 0);
}

static void test_answer_keep_does_nothing(void)
{
    int calls0;

    card("v0.5.9", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_ASK);
    calls0 = ncalls;
    nbb_answer(0);
    CHECK(B.mode == NBB_M_KEEP);
    nbb_begin();
    CHECK(run(500) == NBB_BUSY);
    CHECK(ncalls == calls0 && nsent == 0 && uart_ons == 0);
    CHECK(card_writes() == 0);
}

/* ---- the console and the line ---- */

static void test_waits_for_prompt_then_types_line(void)
{
    static char longnoise[WIRE + 40];
    char want[600];
    uint16_t n;

    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    sh_up_at = 7 * NBB_FPS;               /* the Pi boots: 7 s of silence and kernel lines */
    /* each kernel line splits on the wire right after a "# ": a frame ends on what looks like a prompt */
    memset(longnoise, 'k', WIRE - 2);
    strcpy(longnoise + WIRE - 2, "# then more of the line\r\n");
    noise = longnoise;
    pi.have = 1;
    CHECK(go(3000) == NBB_OK);
    CHECK(uart_ons == 1);
    /* before the prompt only CRs went out */
    CHECK(prompt_frame >= sh_up_at);
    CHECK(line_start_frame > prompt_frame);
    n = nbb_line(want, sizeof want, NBB_PAGE0 + (uint32_t)B.boot * 8192);
    CHECK(n > 0);
    CHECK(nsent >= (int)n + 1);
    CHECK(!memcmp(sent + nsent - n - 1, want, n));
    CHECK(sent[nsent - 1] == 13);
    for (int i = 0; i < nsent - n - 1; i++)
        CHECK(sent[i] == 13);
    CHECK(pi.runs == 1 && pi.bad == 0);
    CHECK(B.step == NBB_S_DONE && B.err == 0);
    CHECK(card_writes() == 0);            /* a start copies nothing */
}

/* Until the line goes out: frames until part of the line is typed (CHECK, NBS_C_LINE, lpos past the first 64) */
static void run_to_mid_line(void)
{
    while (frame_no < 3000 && !(B.step == NBB_S_CHECK && B.sub == NBS_C_LINE && B.lpos > NBB_LINE_STEP))
        run(1);
    CHECK(B.step == NBB_S_CHECK && B.sub == NBS_C_LINE);
    CHECK(B.lpos > NBB_LINE_STEP && B.lpos < strlen(NBB_LINE_A) + strlen(NBB_LINE_B));
    CHECK(ntyped == B.lpos);              /* in the shell, no CR yet */
}

/* Why an app may not stop calling nbb_frame mid-line (nbboot.h): the part stays in the shell, the CR of the next
 * nbb_begin runs it, ash continues it with PS2 "> " (taken for the prompt), the line typed next joins the part: a
 * syntax error, no loader, no NB-E: NBB_E_NOREPLY after NBB_T_REPLY_S */
static void test_half_line_left_fails_the_next_begin(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    nbb_begin();
    run_to_mid_line();
    nbb_begin();                          /* stopped there, then begun again */
    CHECK(run(NBB_T_REPLY_S * NBB_FPS + 500) == NBB_FAIL);
    CHECK(B.err == NBB_E_NOREPLY);
    CHECK(pi.runs == 0 && sh_errors == 1);
}

/* Connected mid-line (a release nextboxd that ran already attaches once APP_HB moves): stepping on to the end, the
 * line goes out whole, the loader answers (installed and current: STATE 3, NB-E0), the heartbeat moves; the shell is
 * at its prompt with nothing typed, and a later nbb_begin (an upgrade, a retry) works */
static void test_linked_mid_line_finishes_then_begin_works(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    pi.hb_from = 0;                       /* nextboxd runs and is attached: its heartbeat moves throughout */
    nbb_begin();
    run_to_mid_line();
    CHECK(run(3000) == NBB_OK);
    CHECK(B.err == 0 && pi.runs == 1 && pi.state_seen[NBB_ST_HAVE]);
    CHECK(ntyped == 0 && !sh_cont && sh_errors == 0);
    run(5);                               /* the rest of the shell output on the wire */
    nbb_begin();
    CHECK(run(3000) == NBB_OK);
    CHECK(B.err == 0 && pi.runs == 2 && sh_errors == 0 && !sh_cont);
}

static void test_line_matches_nbpl_h(void)
{
    char got[600], want[600];
    uint32_t a = NBB_PAGE0 + 222UL * 8192;   /* page 222: 2,080,768, as the spike */
    uint16_t n;

    snprintf(want, sizeof want, "%s%lu%s", NBB_LINE_A, (unsigned long)a, NBB_LINE_B);
    n = nbb_line(got, sizeof got, a);
    CHECK(n == strlen(want));
    CHECK(!strcmp(got, want));
    CHECK(strstr(got, "B=2080768;") != 0);
    CHECK(nbb_line(got, (uint16_t)strlen(want), a) == 0);      /* no room for the NUL */
    CHECK(nbb_line(got, (uint16_t)strlen(want) + 1, a) == n);
    CHECK(strchr(got, 39) == 0);         /* no apostrophe */
}

static void test_line_64_bytes_a_frame(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    CHECK(go(3000) == NBB_OK);
    CHECK(tx_max <= NBB_LINE_STEP);
    CHECK(tx_max == NBB_LINE_STEP);       /* and it uses them */
}

/* the line goes out in about 6 frames, 64 bytes a frame, with a Tx FIFO and without one */
static void test_line_paced_with_and_without_fifo(void)
{
    int mode;

    for (mode = TX_FIFO; mode <= TX_NOFIFO; mode++) {
        card("v0.6.0", 1, "v0.6.0", 1);
        CHECK(launch() == NBB_M_START);
        pi.have = 1;
        tx_mode = mode;
        CHECK(go(3000) == NBB_OK);
        CHECK(line_start_frame >= 0 && line_end_frame >= line_start_frame);
        CHECK(line_end_frame - line_start_frame + 1 <= 7);
        CHECK(tx_max <= NBB_LINE_STEP);
        if (mode == TX_NOFIFO)
            CHECK(tx_bytetimes_max <= NBB_LINE_STEP);   /* 64 byte times (5.6 ms) of waiting a frame at most */
    }
}

/* a UART that takes no byte: the console step still ends in 101 after 120 s */
static void test_tx_stuck_101(void)
{
    uint8_t secs_max = 0, r = NBB_BUSY;
    int i;

    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    tx_stop_after = 0;
    nbb_begin();
    for (i = 0; i < 7000 && r == NBB_BUSY; i++) {
        r = run(1);
        if (B.secs > secs_max)
            secs_max = B.secs;
    }
    CHECK(r == NBB_FAIL && B.err == NBB_E_NOUART);
    CHECK(i >= NBB_T_SILENT_S * NBB_FPS && i <= NBB_T_SILENT_S * NBB_FPS + 2);
    CHECK(secs_max >= NBB_T_SILENT_S - 1);
    CHECK(nsent == 0);
}

/* the UART stops taking bytes half way through the line: 101 within NBB_T_PROMPT_S */
static void test_line_stuck_101(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    tx_stop_after = 1 + 100;              /* the CR of the console step, then 100 bytes of the line */
    nbb_begin();
    CHECK(run(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_NOUART);
    CHECK(line_start_frame >= 0 && line_end_frame < 0);
    CHECK(frame_no - line_start_frame <= NBB_T_PROMPT_S * NBB_FPS + 3);
    CHECK(pi.runs == 0);
}

/* nbb_begin while a copy has its .TMP open closes that handle */
static void test_begin_closes_tmp(void)
{
    uint8_t fd;

    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    CHECK(B.tfd == 0xFF);
    nbb_begin();
    while (frame_no < 3000 && !(B.step == NBB_S_COPY && B.tfd != 0xFF))
        run(1);
    fd = B.tfd;
    CHECK(fd != 0xFF && hand[fd].used);
    nbb_begin();
    CHECK(B.tfd == 0xFF && !hand[fd].used);
    CHECK(B.step == NBB_S_WAIT);
}

static void test_silent_console_retries_120s_then_101(void)
{
    uint8_t secs_max = 0;
    int i, calls0;
    uint8_t r = NBB_BUSY;

    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    calls0 = ncalls;
    sh_up_at = -1;
    nbb_begin();
    for (i = 0; i < 7000 && r == NBB_BUSY; i++) {
        r = run(1);
        if (B.secs > secs_max)
            secs_max = B.secs;
        CHECK(B.step == NBB_S_WAIT || r == NBB_FAIL);
    }
    CHECK(r == NBB_FAIL);
    CHECK(B.err == NBB_E_NOUART);
    CHECK(i >= NBB_T_SILENT_S * NBB_FPS && i <= NBB_T_SILENT_S * NBB_FPS + 2);
    CHECK(nsent == NBB_T_SILENT_S / NBB_T_RETRY_S);   /* a CR every 2 s */
    for (i = 0; i < nsent; i++)
        CHECK(sent[i] == 13);
    CHECK(secs_max >= NBB_T_SILENT_S - 1);
    CHECK(ncalls == calls0);              /* no card call */
}

static void test_spi_off_102(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    spi_on = 0;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_SPIOFF);
    CHECK(pi.runs == 0);
    CHECK(nwlog == 0);                    /* the boot page untouched */
}

/* ---- the boot page ---- */

static int wfind(uint16_t off, int zero)
{
    int i;

    for (i = 0; i < nwlog; i++)
        if (wlog[i].off == off && wlog[i].zero == zero)
            return i;
    return -1;
}

static void test_stages_boot_page_magic_last(void)
{
    int clr, hdr, ring, chunks, s2, magic, i;

    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    memset(sram[B.boot], 0x5A, 8192);     /* what a page holds from before */
    CHECK(go(3000) == NBB_OK);
    clr = wfind(0, 1);
    hdr = wfind(NBB_HDR, 0);
    ring = wfind(NBB_RING_N, 0);
    chunks = wfind(NBB_CHUNKS, 0);
    s2 = wfind(NBB_S2, 0);
    for (magic = -1, i = 0; i < nwlog; i++)
        if (wlog[i].magic)
            magic = i;
    CHECK(clr == 0 && wlog[0].n >= NBB_RO + 1);
    CHECK(hdr > clr && wlog[hdr].n == NBPL_HDR);
    CHECK(ring > hdr && wlog[ring].n == 1 + B.nring);
    CHECK(chunks > ring && wlog[chunks].n == 2);
    CHECK(s2 > chunks && wlog[s2].n == S2LEN);
    CHECK(magic == s2 + 1);
    for (i = magic + 1; i < nwlog; i++)  /* after NBBT only FILLED */
        CHECK(wlog[i].off == NBB_FILLED && wlog[i].n == 1);
    CHECK(pi.bad == 0);
    CHECK(sram[B.boot][NBB_RING_N] == B.nring);
    for (i = 0; i < B.nring; i++)
        CHECK(sram[B.boot][NBB_RING + i] == B.ring[i]);
}

/* ---- the ring ---- */

static void test_ring_never_runs_ahead(void)
{
    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    pi.rate = 6;                          /* a slow Pi: the Next would run ahead */
    CHECK(go(3000) == NBB_OK);
    CHECK(ahead == 0);
    CHECK(early == 0);                    /* nothing in the ring before STATE 2 */
    CHECK(pi.max_ahead <= B.nring);
    CHECK(pi.max_ahead == B.nring);       /* and the ring is kept full */
    CHECK(pi.bad == 0);
    CHECK(B.filled == (ZLEN + 8191) / 8192 && B.taken == B.filled);
}

static void test_progress_percent(void)
{
    uint8_t last = 0, r = NBB_BUSY, seen_send = 0, seen_copy = 0, step = 0;
    int i, ok = 1;

    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    pi.rate = 3;
    nbb_begin();
    for (i = 0; i < 3000 && r == NBB_BUSY; i++) {
        r = run(1);
        if (B.step != step) {
            step = B.step;
            last = 0;
        }
        if (B.step == NBB_S_SEND || B.step == NBB_S_COPY) {
            if (B.pct < last || B.pct > 100)
                ok = 0;
            last = B.pct;
            if (B.step == NBB_S_SEND && B.pct > 0 && B.pct < 100)
                seen_send = 1;
            if (B.step == NBB_S_COPY && B.pct > 0 && B.pct < 100)
                seen_copy = 1;
        }
    }
    CHECK(r == NBB_OK);
    CHECK(ok && seen_send && seen_copy);
    CHECK(B.pct == 100);
    CHECK(pi.state_seen[NBB_ST_SAVE]);
}

static void test_one_esx_call_a_frame(void)
{
    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    esx_max = 0;
    CHECK(go(3000) == NBB_OK);
    CHECK(esx_max == 1);
    CHECK(own_equals(INST));
}

static void test_no_file_step_during_a_file_job(void)
{
    uint32_t done0;

    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    nbb_begin();
    /* busy over the staging, then the ring: nothing moves on while it lasts */
    CHECK(run_busy(40, 5, 30) == NBB_BUSY);
    CHECK(run_busy(150, 0, 150) == NBB_BUSY);
    CHECK(B.step == NBB_S_SEND && B.filled == 0);
    /* then the copy */
    while (frame_no < 3000 && B.step != NBB_S_COPY)
        run(1);
    while (frame_no < 3000 && B.k == 0)
        run(1);
    done0 = B.k;
    CHECK(B.step == NBB_S_COPY && done0 > 0);
    CHECK(run_busy(100, 0, 100) == NBB_BUSY);
    CHECK(B.step == NBB_S_COPY && B.k == done0);
    CHECK(esx_busy == 0);
    CHECK(run(3000) == NBB_OK);
    CHECK(esx_busy == 0);
    CHECK(own_equals(INST));
    CHECK(pi.bad == 0);
}

/* ---- the loader replies ---- */

static void test_code_0_then_attach_ok(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    pi.attach = 30;
    CHECK(go(3000) == NBB_OK);
    CHECK(B.step == NBB_S_DONE && B.err == 0 && B.warn == 0);
    CHECK(pi.state_seen[NBB_ST_HAVE] && !pi.state_seen[NBB_ST_NEED]);
    CHECK(frame_no >= pi.hb_from);
}

static void test_code_10_warns_and_goes_on(void)
{
    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    pi.code = NBB_E_PERSIST;
    pi.ro = 1;
    CHECK(go(3000) == NBB_OK);
    CHECK(B.warn == NBB_E_PERSIST && B.err == 0);
    CHECK(B.ro == 1);
    CHECK(own_equals(INST));
}

static void test_no_attach_106(void)
{
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    pi.attach = -1;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_NOATTACH);
    CHECK(nr7f_page == MBPAGE);
}

static void test_reply_timeout_105(void)
{
    int f0;

    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    pi.never = 1;
    nbb_begin();
    CHECK(run(10000) == NBB_FAIL);
    CHECK(B.err == NBB_E_NOREPLY);
    f0 = line_start_frame;
    CHECK(frame_no - f0 >= NBB_T_REPLY_S * NBB_FPS && frame_no - f0 <= NBB_T_REPLY_S * NBB_FPS + 20);
}

static void test_next_stall_107(void)
{
    int stalled;

    card("v0.6.0", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    pi.stall_at = 2;                      /* the Pi stops taking after two chunks (and never times out) */
    nbb_begin();
    CHECK(run(10000) == NBB_FAIL);
    CHECK(B.err == NBB_E_NSTALL);
    stalled = frames_run;
    CHECK(B.taken == 2);
    CHECK(card_writes() == 0);
    CHECK(stalled > NBB_T_NSTALL_S * NBB_FPS);
}

static void test_loader_codes_kept(void)
{
    static const uint8_t codes[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 42 };
    unsigned i;

    for (i = 0; i < sizeof codes; i++) {
        card("v0.6.0", 1, "v0.6.0", 1);
        CHECK(launch() == NBB_M_START);
        pi.have = 1;
        pi.code = codes[i];
        CHECK(go(3000) == NBB_FAIL);
        CHECK(B.err == codes[i]);
        CHECK(nr7f_page == -1);
    }
    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    pi.code = 127;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_NOLZMA);
}

/* ---- the copy ---- */

static void test_install_pi_first_then_copy(void)
{
    int i, attach_call;

    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    CHECK(go(3000) == NBB_OK);
    CHECK(pi.state_seen[NBB_ST_SAVE] && pi.state_seen[NBB_ST_DONE]);
    /* the first card write comes after the Pi finished and nextboxd attached */
    attach_call = find_call("mkdir", 0);
    CHECK(attach_call > 0);
    for (i = 0; i < attach_call; i++)
        CHECK(strncmp(calls[i], "create", 6) && strncmp(calls[i], "write", 5) && strncmp(calls[i], "unlink", 6) &&
              strncmp(calls[i], "rename", 6));
    CHECK(own_equals(INST));
    CHECK(B.step == NBB_S_DONE && B.pct == 100);
}

static void test_pi_failure_no_copy(void)
{
    uint8_t old[FCAP];
    int f;

    card("v0.6.1", 1, "v0.6.0", 1);
    f = ffind(INST);
    memcpy(old, files[f].d, files[f].len);
    CHECK(launch() == NBB_M_INSTALL);
    pi.code = NBB_E_DAMAGED;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_DAMAGED);
    CHECK(card_writes() == 0);
    CHECK(!memcmp(files[ffind(INST)].d, old, files[f].len));
}

static void test_copy_atomic_tmp_then_rename(void)
{
    int mk, cr, wr, cl, op, un, rn, last_write, i;

    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    CHECK(go(3000) == NBB_OK);
    mk = find_call("mkdir C:/NEXTBOX", 0);
    cr = find_call("create " INST_TMP, 0);
    wr = find_call("write", 0);
    for (last_write = -1, i = 0; i < ncalls; i++)
        if (!strncmp(calls[i], "write", 5))
            last_write = i;
    cl = find_call("close", last_write);
    op = find_call("open " INST_TMP, cl);
    un = find_call("unlink " INST, op);
    rn = find_call("rename " INST_TMP " " INST, un);
    CHECK(mk >= 0 && cr > mk && wr > cr && cl > last_write && op > cl && un > op && rn > un);
    CHECK(rn == ncalls - 1);
    CHECK(find_call("close", op) < un);   /* the read back closed before the remove */
    CHECK(own_equals(INST));
    CHECK(ffind(INST_TMP) < 0);
    /* 8 KB a write */
    CHECK(nwrites == (int)((own_len + 8191) / 8192));
    /* no folder: made first; a folder already there is fine (above) */
    card("v0.6.1", 1, 0, 0);
    ndirs = 0;
    CHECK(launch() == NBB_M_INSTALL);
    CHECK(go(3000) == NBB_OK);
    CHECK(own_equals(INST) && ndirs == 1);
}

static void test_copy_failure_keeps_old(void)
{
    uint8_t old[FCAP];
    uint32_t oldlen;

    card("v0.6.1", 1, "v0.6.0", 1);
    oldlen = files[ffind(INST)].len;
    memcpy(old, files[ffind(INST)].d, oldlen);
    CHECK(launch() == NBB_M_INSTALL);
    fail_write_at = 4;                    /* half way */
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_FILE);
    CHECK(ffind(INST) >= 0 && files[ffind(INST)].len == oldlen && !memcmp(files[ffind(INST)].d, old, oldlen));
    CHECK(ffind(INST_TMP) < 0);
    CHECK(find_call("rename", 0) < 0);
    /* the rename fails after the old file went: the checked .TMP stays, whole */
    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    fail_rename = 1;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_FILE);
    CHECK(ffind(INST) < 0);
    CHECK(own_equals(INST_TMP));
    CHECK(find_call("unlink " INST_TMP, 0) < 0);
    /* a read of the own file fails in the copy */
    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    fail_read_at = nreads + 1 + 6 + 2;    /* after the loader and the 6 chunks: the third read of the copy */
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_FILE);
    CHECK(ffind(INST_TMP) < 0);
    CHECK(files[ffind(INST)].len == oldlen && !memcmp(files[ffind(INST)].d, old, oldlen));
}

static void test_copy_checks_crc_and_header(void)
{
    uint8_t old[FCAP];
    uint32_t oldlen;

    /* a byte of the banks changed on its way to the card: the CRC */
    card("v0.6.1", 1, "v0.6.0", 1);
    oldlen = files[ffind(INST)].len;
    memcpy(old, files[ffind(INST)].d, oldlen);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = 20000;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_FILE);
    CHECK(ffind(INST_TMP) < 0);
    CHECK(files[ffind(INST)].len == oldlen && !memcmp(files[ffind(INST)].d, old, oldlen));
    /* the payload header */
    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = own_pay + NBPL_H_VER + 3;
    CHECK(go(3000) == NBB_FAIL);
    CHECK(B.err == NBB_E_FILE);
    CHECK(ffind(INST_TMP) < 0);
    CHECK(files[ffind(INST)].len == oldlen && !memcmp(files[ffind(INST)].d, old, oldlen));
    /* the first byte and the last byte before the payload */
    card("v0.6.1", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = own_pay - 1;
    CHECK(go(3000) == NBB_FAIL && B.err == NBB_E_FILE);
    card("v0.6.1", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = 0;
    CHECK(go(3000) == NBB_FAIL && B.err == NBB_E_FILE);
    CHECK(ffind(INST) < 0 && ffind(INST_TMP) < 0);
    /* the loader, its first and its last byte, against the one the boot page holds (a bad one: E1 at every start) */
    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = own_pay + NBPL_HDR;
    CHECK(go(3000) == NBB_FAIL && B.err == NBB_E_FILE);
    CHECK(ffind(INST_TMP) < 0);
    CHECK(files[ffind(INST)].len == oldlen && !memcmp(files[ffind(INST)].d, old, oldlen));
    card("v0.6.1", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = own_pay + NBPL_HDR + S2LEN - 1;
    CHECK(go(3000) == NBB_FAIL && B.err == NBB_E_FILE);
    CHECK(ffind(INST) < 0 && ffind(INST_TMP) < 0);
    /* the compressed binary is not read back (about 5 s more on the KS3): a bad byte there installs */
    card("v0.6.1", 1, 0, 0);
    CHECK(launch() == NBB_M_INSTALL);
    corrupt_write = 1;
    corrupt_at = own_pay + NBPL_HDR + S2LEN;
    CHECK(go(3000) == NBB_OK);
}

static void test_crc_matches_crc32(void)
{
    uint8_t d[1000];
    uint32_t a, b;
    int i;

    for (i = 0; i < 1000; i++)
        d[i] = (uint8_t)(i * 37 + (i >> 3));
    a = crc32_update(CRC32_INIT, d, 1000);
    b = nbb_crc(nbb_crc(CRC32_INIT, d, 333), d + 333, 667);
    CHECK(a == b);
    CHECK(crc32_final(nbb_crc(CRC32_INIT, (const uint8_t *)"123456789", 9)) == 0xCBF43926u);
}

/* ---- retry ---- */

static void test_retry_restarts_clean(void)
{
    uint8_t want[NBB_RO + 1];

    card("v0.6.1", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_INSTALL);
    pi.stall_at = 3;
    nbb_begin();
    CHECK(run(10000) == NBB_FAIL);
    CHECK(B.err == NBB_E_NSTALL);
    CHECK(sram[B.boot][NBB_FILLED] != 0);
    /* the console is at its prompt again (the Pi gave up: code 5, which nobody waits for any more) */
    pi.ph = 0;
    pi_running = 0;
    sh_say("NB-E5\r\nSUP> \x1b[6n");
    run(5);
    /* ENTER: again from the console step, the Pi as it should be */
    pi.stall_at = -1;
    nbb_begin();
    CHECK(B.step == NBB_S_WAIT && B.err == 0 && B.pct == 0 && B.filled == 0 && B.taken == 0);
    CHECK(uart_ons == 2);
    nwlog = 0;
    CHECK(run(3000) == NBB_OK);
    CHECK(pi.runs == 2);
    CHECK(pi.bad == 0 && ahead == 0);
    CHECK(own_equals(INST));
    /* the second staging cleared what the first run left: TAKEN, STATE, ERR, RO among it */
    CHECK(wlog[0].zero && wlog[0].off == 0 && wlog[0].n >= sizeof want);
    CHECK(B.filled == (ZLEN + 8191) / 8192);
}

static void test_nr7f_written_after_code_0(void)
{
    int code_frame = -1;

    card("v0.6.0", 1, "v0.6.0", 1);
    CHECK(launch() == NBB_M_START);
    pi.have = 1;
    pi.attach = 20;
    nbb_begin();
    while (frame_no < 3000 && B.step != NBB_S_ATTACH && B.step != NBB_S_FAIL) {
        CHECK(nr7f_page == -1);           /* not before NB-E0 */
        run(1);
    }
    code_frame = frame_no;
    CHECK(B.step == NBB_S_ATTACH);
    CHECK(nr7f_page == MBPAGE);
    CHECK(nr7f_frame == code_frame - 1);
    CHECK(run(3000) == NBB_OK);
}

int main(void)
{
    RUN(test_probe_reads_banks_and_payload);
    RUN(test_probe_no_payload_is_dev);
    RUN(test_probe_wrong_fwid_is_dev);
    RUN(test_probe_palette_is_dev);
    RUN(test_probe_read_error_104);
    RUN(test_pages_boot_and_ring);
    RUN(test_pages_ring_of_one);
    RUN(test_pages_none_103);
    RUN(test_choose_same_header_is_start);
    RUN(test_choose_different_is_install);
    RUN(test_choose_missing_is_install);
    RUN(test_choose_not_a_release_asks);
    RUN(test_choose_other_fwid_asks);
    RUN(test_choose_lower_asks);
    RUN(test_choose_unparseable_asks);
    RUN(test_ask_nothing_written_before_answer);
    RUN(test_answer_install_then_installs);
    RUN(test_answer_keep_does_nothing);
    RUN(test_waits_for_prompt_then_types_line);
    RUN(test_half_line_left_fails_the_next_begin);
    RUN(test_linked_mid_line_finishes_then_begin_works);
    RUN(test_line_matches_nbpl_h);
    RUN(test_line_64_bytes_a_frame);
    RUN(test_line_paced_with_and_without_fifo);
    RUN(test_tx_stuck_101);
    RUN(test_line_stuck_101);
    RUN(test_begin_closes_tmp);
    RUN(test_silent_console_retries_120s_then_101);
    RUN(test_spi_off_102);
    RUN(test_stages_boot_page_magic_last);
    RUN(test_ring_never_runs_ahead);
    RUN(test_progress_percent);
    RUN(test_one_esx_call_a_frame);
    RUN(test_no_file_step_during_a_file_job);
    RUN(test_code_0_then_attach_ok);
    RUN(test_code_10_warns_and_goes_on);
    RUN(test_no_attach_106);
    RUN(test_reply_timeout_105);
    RUN(test_next_stall_107);
    RUN(test_loader_codes_kept);
    RUN(test_install_pi_first_then_copy);
    RUN(test_pi_failure_no_copy);
    RUN(test_copy_atomic_tmp_then_rename);
    RUN(test_copy_failure_keeps_old);
    RUN(test_copy_checks_crc_and_header);
    RUN(test_crc_matches_crc32);
    RUN(test_retry_restarts_clean);
    RUN(test_nr7f_written_after_code_0);
    T_DONE();
}
