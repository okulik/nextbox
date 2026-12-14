/* SPDX-License-Identifier: MIT */
/* nbdev: resident dev launcher for `make run-next` (milestone 0, task 8).
 *
 * Start it once from the Browser (or autoexec). It allocates one 8 KB "dev page"
 * from NextZXOS, publishes the page number in NR 0x7F and waits. The Pi's
 * `nxdev push` (tools/nxdev/push.py) then loads a .nex over the debug link:
 *
 *   1. the Pi copies the NEX header (and palette) into the dev page, sets state 1;
 *   2. this loop sees state 1, applies the border and palette, sets state 3
 *      ("parked") and spins in di + jr $ (not HALT: setting PC through the debug
 *      link may not clear the Z80 halt flip-flop);
 *   3. the Pi pauses the CPU, writes the banks (this program's own code may be
 *      overwritten: it never runs again), sets NR 0x50-0x57, SP and PC, puts a
 *      NOP at the spin address and steps once (the Z80 still executes one
 *      instruction fetched at the old PC from the new memory), restores the
 *      byte, sets state 2 and resumes the CPU at the program's entry point.
 *
 * Dev page layout (must match tools/nxdev/push.py):
 *   +0x000 "NBDV"
 *   +0x004 state: 0 ready, 1 load requested, 2 jumped, 3 parked
 *   +0x005 number of reserved pages (1)
 *   +0x006 reserved page numbers (the dev page)
 *   +0x016 palette flag (push writes 1 if +0x400 holds a palette)
 *   +0x018 address of the spin instruction (jr $), little-endian: push
 *          single-steps the paused CPU until PC is there before replacing PC
 *   +0x200 the 512-byte NEX header being loaded
 *   +0x400 the 512-byte NEX palette
 *
 * The dev page is mapped at MMU slot 3 (0x6000-0x7FFF) while waiting: z88dk puts
 * code at 0x8000 and BSS ends near 0x9B30, so slot 3 is free. The stack is at
 * 0xBFE0, not z88dk's 0xFF58: +3DOS calls (M_P3DOS, used for IDE_BANK) page RAM 7
 * into 0xC000-0xFFFF and need SP below 0xBFE0. The launcher executes DI itself
 * (z88dk's crt DI at start, again after IDE_BANK, and in park()); it does not
 * rely on interrupts. Note that pushed apps were seen running with interrupts
 * ENABLED although their crt only executes DI (cause unknown, see
 * docs/spikes/launcher.md), which is one more reason park() leaves IY = 0x5C3A
 * for the ROM IM1 handler.
 *
 * Not supported compared with the NEX loader: loading screens, the file handle,
 * the core version check and NextReg reset. BREAK (Caps Shift + Space) releases
 * the page and soft-resets.
 */
#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include <intrinsic.h>
#include <z80.h>
#include <stdio.h>
#include "../common/nextreg.h"
#include "../common/frame.h"
#include "../common/pages.h"

/* The stack: the pragma output line of launcher/zpragma.inc (the link) */

#define DEV          ((volatile unsigned char *)0x6000)   /* MMU slot 3 */
#define OFF_STATE    0x004
#define OFF_NRES     0x005
#define OFF_RES      0x006
#define OFF_PALFLAG  0x016
#define OFF_SPIN     0x018
#define OFF_HEADER   0x200
#define OFF_PALETTE  0x400

#define ST_READY  0
#define ST_LOAD   1
#define ST_JUMPED 2
#define ST_PARKED 3

/* NEX header fields */
#define NEXH_FLAGS   10
#define NEXH_BORDER  11

#define NR_PAL_INDEX   0x40
#define NR_PAL_CTRL    0x43
#define NR_PAL_VALUE9  0x44

static unsigned char page;

extern void nbdev_spin(void);   /* the jr $ in park() */

/* IY = 0x5C3A is what BASIC leaves for the ROM's IM1 handler; set it before
 * NextZXOS calls in case one runs with interrupts on. The compiler keeps off IY
 * (sdcc_iy: --reserve-regs-iy). */
static void iy_sysvars(void) __naked
{
    __asm
    ld iy, 0x5C3A
    ret
    __endasm;
}

/* An 8 KB page from NextZXOS, never one pg_ok refuses (AlpineNext pages, ULA BRAM): rejected pages
 * stay allocated while retrying so the allocator can't hand them back, then are
 * freed. Returns 0xFF on failure. */
static unsigned char alloc_dev_page(void)
{
    unsigned char rej[6];
    unsigned char n = 0, p = 0xFF, i;

    iy_sysvars();
    while (n < sizeof(rej)) {
        p = esx_ide_bank_alloc(ESX_BANKTYPE_RAM);
        if (p == 0xFF)
            break;
        if (pg_ok(p, 0xFF, NULL))
            break;
        rej[n++] = p;
        p = 0xFF;
    }
    for (i = 0; i < n; i++)
        esx_ide_bank_free(ESX_BANKTYPE_RAM, rej[i]);
    return p;
}

/* Never returns. IY = 0x5C3A is what BASIC (and so the NEX loader) leaves for
 * the ROM's IM1 handler. */
static void park(void) __naked
{
    __asm
    di
    ld iy, 0x5C3A
    PUBLIC _nbdev_spin
_nbdev_spin:
    jr _nbdev_spin
    __endasm;
}

/* State 1: do the header's work that needs the Z80, then park for the Pi. */
static void launch(void)
{
    volatile unsigned char *h = DEV + OFF_HEADER;
    unsigned int i;

    z80_outp(0xFE, h[NEXH_BORDER] & 7);
    if (DEV[OFF_PALFLAG]) {
        /* LoRes (flag 0x04) uses the ULA palette, the Layer 2 screens Layer 2's. */
        ZXN_WRITE_REG(NR_PAL_CTRL, (h[NEXH_FLAGS] & 0x04) ? 0x00 : 0x10);
        ZXN_WRITE_REG(NR_PAL_INDEX, 0);
        for (i = 0; i < 512; i++)
            ZXN_WRITE_REG(NR_PAL_VALUE9, DEV[OFF_PALETTE + i]);
    }
    DEV[OFF_STATE] = ST_PARKED;
    park();
}

static void leave(void)
{
    DEV[0] = 0;
    ZXN_WRITE_REG(NR_USER_7F, 0xFF);
    ZXN_WRITE_MMU3(11);               /* bank 5's upper half, as before */
    iy_sysvars();
    esx_ide_bank_free(ESX_BANKTYPE_RAM, page);
    ZXN_WRITE_REG(NR_RESET, 0x01);
    for (;;)
        ;
}

int main(void)
{
    unsigned int i, frames = 0;

    ZXN_WRITE_REG(NR_PI_PERIPH, ZXN_READ_REG(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE);

    printf("\x16\x01\x01nextbox dev launcher\n");
    page = alloc_dev_page();
    intrinsic_di();                   /* in case the NextZXOS call left them on */
    if (page == 0xFF) {
        printf("no free 8K page\n");
        for (;;)
            ;
    }
    ZXN_WRITE_MMU3(page);
    for (i = 0; i < 0x2000; i++)
        DEV[i] = 0;
    DEV[OFF_STATE] = ST_READY;
    DEV[OFF_NRES] = 1;
    DEV[OFF_RES] = page;
    DEV[OFF_SPIN] = (unsigned int)nbdev_spin & 0xFF;
    DEV[OFF_SPIN + 1] = (unsigned int)nbdev_spin >> 8;
    DEV[1] = 'B';
    DEV[2] = 'D';
    DEV[3] = 'V';
    DEV[0] = 'N';                     /* magic last: the page is complete */
    ZXN_WRITE_REG(NR_USER_7F, page);

    printf("dev page %u\n", page);
    printf("waiting for nxdev push\n");
    printf("BREAK = release + reset\n");

    for (;;) {
        wait_frame();
        if (DEV[OFF_STATE] == ST_LOAD)
            launch();
        if ((z80_inp(0xFEFE) & 0x01) == 0 && (z80_inp(0x7FFE) & 0x01) == 0)
            leave();
        if ((++frames & 31) == 0)
            printf("\x16\x01\x07" "alive %u   ", frames >> 5);
    }
}
