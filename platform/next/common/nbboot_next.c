/* SPDX-License-Identifier: MIT */
/* The hardware calls of nbboot.h on the Next (z88dk only; the host test has fakes). An app includes it with uart.c,
 * nbboot.c, proto/nbver.c in its launch bank, built with the flags of its other files (MB_SLOT, KBD_IM2_I).
 *
 * The pages: a boot or ring page is mapped into MMU slot 7 (0xE000) for a peek, a poke, a CRC, or a file read or
 * write into it, and the page slot 7 held is put back after; the launch code itself (and every buffer it passes,
 * nbb_t included) must lie outside slot 7: in slot 6, or resident. The file calls: one esxDOS call each, through
 * esx_call (esx.h), with the registers in nbb.r, also those before kbd_start (nbb_probe): the caller sets esx_mmu0
 * and esx_mmu1 first.
 * The UART (docs/spikes/uart-launch.md): NR 0xA0 bits 5 and 4 (the UART on GPIO 14 and 15, Rx on 14: a Pi) and bit 1
 * (the SPI slave), port 0x153B = 0x40 (the Pi UART), the prescaler of uart.h on port 0x143B (low half first), Rx
 * drained. Port 0x133B: read, the status (bit 0 a byte waits, bit 1 Tx full or busy); write, a byte to send. A byte
 * is sent only while bit 1 reads 0; nbb_hw_tx waits for it at most about a byte time. The NextRegs through nr_read
 * and nr_write (kbd.h): the keyboard interrupt uses the NextReg port pair.
 * No apostrophes in this file (z88dk pragma pre-pass). */
#include <arch/zxn.h>
#include <stdint.h>
#include <string.h>
#include "nbboot.h"
#include "esx.h"
#include "kbd.h"
#include "mailbox.h"
#include "nextreg.h"
#include "../../proto/slnx.h"

/* The ports as sfr: IN and OUT inline (z80_inp and z80_outp would add library code to the resident memory) */
__sfr __banked __at 0x133B nbb_io_uart;     /* read: the status; write: a byte to send */
__sfr __banked __at 0x143B nbb_io_uart_rx;  /* read: a received byte; write: the prescaler */
__sfr __banked __at 0x153B nbb_io_uart_sel; /* bit 6: the Pi UART */
#define NBB_RX_AVAIL   0x01
#define NBB_TX_FULL    0x02
#define NBB_UART_ON    0x30     /* NR 0xA0 bit 5 the UART on GPIO 14 and 15, bit 4 Rx on 14 and Tx on 15 */
#define NBB_NR_VIDEO   0x11     /* bits 2-0: the video timing, which sets the UART clock */
#define NBB_NR_MMU7    0x57
#define NBB_WIN        0xE000   /* MMU slot 7 */

#define nbb_r nbb.r              /* the registers of a call: in nbb, in the bank (esx_call needs 0x4000 or above) */

static uint8_t nbb_map(uint8_t page)
{
    uint8_t old = nr_read(NBB_NR_MMU7);

    ZXN_WRITE_MMU7(page);
    return old;
}

void nbb_hw_uart_on(void)
{
    uint8_t lo, hi, n = 0;

    nr_write(NR_PI_PERIPH, nr_read(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE | NBB_UART_ON);
    nbb_io_uart_sel = 0x40;
    uart_prescaler(nr_read(NBB_NR_VIDEO), &lo, &hi);
    nbb_io_uart_rx = lo;
    nbb_io_uart_rx = hi;
    while ((nbb_io_uart & NBB_RX_AVAIL) && ++n)   /* stale bytes, 255 at most */
        (void)nbb_io_uart_rx;
}

uint8_t nbb_hw_rx(uint8_t *c)
{
    if (!(nbb_io_uart & NBB_RX_AVAIL))
        return 0;
    *c = nbb_io_uart_rx;
    return 1;
}

/* Tx busy polled NBB_TX_POLLS times at most: 46 T-states a poll (z88dk-ticks), 64 polls about 106 us at 28 MHz, a
 * byte time at 115200 (87 us) and some. So a UART with no Tx FIFO takes the next byte as soon as the last one is out,
 * and one that takes nothing costs the frame about 0.1 ms a call */
#define NBB_TX_POLLS 64
uint8_t nbb_hw_tx(uint8_t c)
{
    uint8_t n = NBB_TX_POLLS;

    while (nbb_io_uart & NBB_TX_FULL)
        if (!--n)
            return 0;
    nbb_io_uart = c;
    return 1;
}

uint8_t nbb_hw_spi_on(void)
{
    return (nr_read(NR_PI_PERIPH) & PI_PERIPH_SPI_SLAVE) != 0;
}

void nbb_hw_peek(uint8_t page, uint16_t off, void *dst, uint16_t n)
{
    uint8_t old = nbb_map(page);

    memcpy(dst, (const void *)(NBB_WIN + off), n);
    ZXN_WRITE_MMU7(old);
}

void nbb_hw_poke(uint8_t page, uint16_t off, const void *src, uint16_t n)
{
    uint8_t old = nbb_map(page);

    if (src)
        memcpy((void *)(NBB_WIN + off), src, n);
    else
        memset((void *)(NBB_WIN + off), 0, n);
    ZXN_WRITE_MMU7(old);
}

uint32_t nbb_hw_crc(uint32_t c, uint8_t page, uint16_t off, uint16_t n)
{
    uint8_t old = nbb_map(page);

    c = nbb_crc(c, (const uint8_t *)(NBB_WIN + off), n);
    ZXN_WRITE_MMU7(old);
    return c;
}

/* nbb_crc (nbboot.h): zsdcc calling convention, the arguments on the stack (c, then p, then n), the result in DEHL.
 * The CRC bytes c0 to c3 in E, D, C, B; p in HL and n in BC of the alternate set (the keyboard interrupt saves AF, BC,
 * DE, HL and runs only zsdcc code, which never uses the alternate set). A byte: x = c0 ^ *p; then c0 = c1, c1 = c2,
 * c2 = c3, c3 = 0, each xor the bytes of nbb_crc_lo at (x & 15) x 4 and of nbb_crc_hi at (x >> 4) x 4. Checked against
 * zlib.crc32 under z88dk-ticks: 301 T-states a byte (the table entries through ADD HL,A, Z80N). */
uint32_t nbb_crc(uint32_t c, const uint8_t *p, uint16_t n) __naked
{
    (void)c;
    (void)p;
    (void)n;
    __asm
    ld hl, 2
    add hl, sp
    ld e, (hl)
    inc hl
    ld d, (hl)
    inc hl
    ld c, (hl)
    inc hl
    ld b, (hl)
    inc hl
    push de                         ; c0, c1
    ld e, (hl)
    inc hl
    ld d, (hl)                      ; p
    inc hl
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a                         ; n
    push hl
    push de
    exx
    pop hl                          ; p
    pop bc                          ; n
    exx
    pop de
nbb_crc_loop:
    exx
    ld a, b
    or c
    jr z, nbb_crc_end
    dec bc
    ld a, (hl)
    inc hl
    exx
    xor e                           ; x
    ld e, a
    and 0xF0
    rrca
    rrca
    ld hl, _nbb_crc_hi              ; whole: z80asm refuses a bank address split into bytes
    add hl, a                       ; (Z80N)
    push hl                         ; the entry of nbb_crc_hi
    ld a, e
    and 0x0F
    add a, a
    add a, a
    ld hl, _nbb_crc_lo
    add hl, a
    ld a, (hl)
    xor d
    ld e, a                         ; c0 = c1 ^ lo
    inc hl
    ld a, (hl)
    xor c
    ld d, a                         ; c1 = c2 ^ lo
    inc hl
    ld a, (hl)
    xor b
    ld c, a                         ; c2 = c3 ^ lo
    inc hl
    ld b, (hl)                      ; c3 = lo
    pop hl
    ld a, (hl)
    xor e
    ld e, a
    inc hl
    ld a, (hl)
    xor d
    ld d, a
    inc hl
    ld a, (hl)
    xor c
    ld c, a
    inc hl
    ld a, (hl)
    xor b
    ld b, a                         ; each ^ hi
    jr nbb_crc_loop
nbb_crc_end:
    exx
    ld l, e
    ld h, d
    ld e, c
    ld d, b
    ret
    __endasm;
}

uint16_t nbb_hw_pihb(void)
{
    return MB[SLNX_OFF_PI_HB] | (uint16_t)MB[SLNX_OFF_PI_HB + 1] << 8;
}

void nbb_hw_nr7f(uint8_t page)
{
    nr_write(NR_USER_7F, page);
}

/* ---- the files: one esxDOS call each ---- */

/* F_READ, F_WRITE, F_CLOSE: the handle in A, the address in IX, the length in BC; 0, or the error. The bytes moved
 * are in nbb_r.bc after */
static uint8_t nbb_fh(uint8_t fn, uint8_t fd, uint16_t ix, uint16_t len)
{
    nbb_r.a = fd;
    nbb_r.ix = ix;
    nbb_r.bc = len;
    return esx_call(fn, &nbb_r);
}

/* F_OPEN, F_MKDIR, F_UNLINK, F_RENAME: the drive in A, the path in IX, the mode in B, the new name in DE */
static uint8_t nbb_path(uint8_t fn, const char *path, uint8_t mode, const char *to)
{
    nbb_r.a = ESX_DRIVE_DEFAULT;
    nbb_r.ix = (uint16_t)path;
    nbb_r.bc = (uint16_t)mode << 8;
    nbb_r.de = (uint16_t)to;
    return esx_call(fn, &nbb_r);
}

uint8_t nbb_hw_seek(uint8_t fd, uint32_t pos)
{
    nbb_r.a = fd;
    nbb_r.bc = (uint16_t)(pos >> 16);
    nbb_r.de = (uint16_t)pos;
    nbb_r.ix = ESX_SEEK_SET;
    return esx_call(ESX_F_SEEK, &nbb_r);
}

uint16_t nbb_hw_read(uint8_t fd, void *dst, uint16_t n)
{
    return nbb_fh(ESX_F_READ, fd, (uint16_t)dst, n) ? NBB_HW_ERR : nbb_r.bc;
}

/* F_READ or F_WRITE of n bytes at off of page: 0 when all of them moved */
static uint8_t nbb_pfh(uint8_t fn, uint8_t fd, uint8_t page, uint16_t off, uint16_t n)
{
    uint8_t old = nbb_map(page), e;

    e = nbb_fh(fn, fd, NBB_WIN + off, n) || nbb_r.bc != n;
    ZXN_WRITE_MMU7(old);
    return e;
}

uint8_t nbb_hw_pread(uint8_t fd, uint8_t page, uint16_t off, uint16_t n)
{
    return nbb_pfh(ESX_F_READ, fd, page, off, n);
}

uint8_t nbb_hw_pwrite(uint8_t fd, uint8_t page, uint16_t n)
{
    return nbb_pfh(ESX_F_WRITE, fd, page, 0, n);
}

uint8_t nbb_hw_open(const char *path, uint8_t mode, uint8_t *fd)
{
    uint8_t e = nbb_path(ESX_F_OPEN, path, mode, 0);

    if (!e)
        *fd = nbb_r.a;
    return e;
}

uint8_t nbb_hw_close(uint8_t fd)
{
    return nbb_fh(ESX_F_CLOSE, fd, 0, 0);
}

uint8_t nbb_hw_mkdir(const char *path)
{
    return nbb_path(ESX_F_MKDIR, path, 0, 0);
}

uint8_t nbb_hw_unlink(const char *path)
{
    return nbb_path(ESX_F_UNLINK, path, 0, 0);
}

uint8_t nbb_hw_rename(const char *from, const char *to)
{
    return nbb_path(ESX_F_RENAME, from, 0, to);
}

#undef nbb_r
