/* SPDX-License-Identifier: MIT */
/* NBNX mailbox v5, Next side: see mailbox.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include "mailbox.h"
#include "pages.h"
#include "cmdring.h"
#include "stread.h"
#include "evring.h"
#include "kbd.h"
#include "nextreg.h"
#include "../../proto/nbnx.h"
#if MB_SLOT < 2
#include <intrinsic.h>
#endif

/* IY = 0x5C3A is what BASIC leaves for the ROM IM1 handler, which may run during the NextZXOS calls. The
 * compiler keeps off IY (sdcc_iy). */
static void mb_iy_sysvars(void) __naked
{
    __asm
    ld iy, 0x5C3A
    ret
    __endasm;
}

/* ZXN_WRITE_MMUn for the slot MB_SLOT (a NEXTREG instruction, safe with the ISR running) */
#define MB_MAP2(s, p) ZXN_WRITE_MMU##s(p)
#define MB_MAP1(s, p) MB_MAP2(s, p)

uint8_t mb_bulk[2] = {0xFF, 0xFF};
uint8_t mb_file[3] = {0xFF, 0xFF, 0xFF};
uint16_t mb_session;
static uint8_t mb_dev = 0xFF;
static const uint8_t *mb_banks;
const uint8_t *mb_nex_banks;

/* the Z80 R register: it moves with every instruction, so it differs from run to run */
static uint8_t mb_rreg(void) __naked
{
    __asm
    ld a, r
    ld l, a
    ret
    __endasm;
}

/* a refused page stays allocated while we ask again, so NextZXOS cannot hand it back; then it is freed. In the
 * emulator mode of a dev build (NB_EMU, NR 0x00 = NB_MACHINE_EMU: CSpect, where the IDE_BANK call of the app was
 * seen not to return, with a DZRP client attached; the cause is not established) the pages are fixed, from
 * PG_EMU_FIRST upward (pages.h), never freed: the app restarts with the emulator. */
static uint8_t mb_alloc(void)
{
    uint8_t rej[8];
    uint8_t n = 0, p = 0xFF, i;
#ifdef NB_EMU
    static uint8_t emu_next = PG_EMU_FIRST;

    if (nr_read(NR_MACHINE_ID) == NB_MACHINE_EMU) {
        p = pg_emu_next(emu_next, mb_dev, mb_banks);
        if (p != 0xFF)
            emu_next = p + 1;
        return p;
    }
#endif

    while (n < sizeof(rej)) {
        p = esx_ide_bank_alloc(ESX_BANKTYPE_RAM);
        if (p == 0xFF || pg_ok(p, mb_dev, mb_banks))
            break;
        rej[n++] = p;
        p = 0xFF;
    }
    for (i = 0; i < n; i++)
        esx_ide_bank_free(ESX_BANKTYPE_RAM, rej[i]);
    return p;
}

uint8_t mb_alloc_page(void)
{
    uint8_t p;

#if MB_SLOT < 2
    MB_MAP1(MB_SLOT, 0xFF);           /* the ROM back under the mailbox page for the NextZXOS call: with the page */
#endif                                /* there the call ran into it (the KS3, plan 4 task 16) */
    mb_iy_sysvars();
    p = mb_alloc();
#if MB_SLOT < 2
    intrinsic_di();                   /* as mb_open leaves them: off until kbd_start */
    MB_MAP1(MB_SLOT, nr_read(NR_USER_7F));   /* mb_open put the page there */
#endif
    return p;
}

uint8_t mb_open(const char *fwid)
{
    uint8_t n, p, i, j;
    unsigned int k;
    uint16_t s;

    mb_banks = mb_nex_banks;          /* a release: the table of its own file, no dev page (mb_dev stays 0xFF) */
    if (!mb_banks) {
        mb_dev = nr_read(NR_USER_7F);
        mb_banks = pg_dev_banks(mb_dev);
    }
    mb_iy_sysvars();
    p = mb_alloc();
    if (p == 0xFF)
        return 0xFF;
    mb_bulk[0] = mb_alloc();
    mb_bulk[1] = mb_alloc();
    for (i = 0; i < NBNX_FILE_PAGES; i++)
        mb_file[i] = mb_alloc();

#if MB_SLOT < 2
    intrinsic_di();                   /* the page hides the ROM: no IM1 handler from here on (see mailbox.h) */
#endif
    /* the slot headers of the bulk pages: seq 0 until the Pi writes (the page may hold what an app left) */
    for (n = 0; n < 2; n++) {
        if (mb_bulk[n] == 0xFF)
            continue;
        MB_MAP1(MB_SLOT, mb_bulk[n]);
        for (j = 0; j < NBNX_BULK_SLOTS / 2; j++)
            for (i = 0; i < NBNX_BULK_HDR; i++)
                MB[(unsigned int)j * NBNX_BULK_SLOT + i] = 0;
    }
    MB_MAP1(MB_SLOT, p);
    for (k = 0; k < NBNX_OFF_EVRING; k++)
        MB[k] = 0;
    MB[NBNX_OFF_VERSION] = NBNX_VERSION;
    MB[NBNX_OFF_FLAGS] = NBNX_FLAG_DEV;
    do {
        s = (uint16_t)nr_read(0x1E) << 8 | nr_read(0x1F);
        s ^= (uint16_t)mb_rreg() << 8 | p;
    } while (s == 0);
    mb_session = s;
    MB[NBNX_OFF_SESSION] = (uint8_t)s;
    MB[NBNX_OFF_SESSION + 1] = (uint8_t)(s >> 8);
    MB[NBNX_OFF_BULK0] = mb_bulk[0];
    MB[NBNX_OFF_BULK1] = mb_bulk[1];
    for (i = 0; i < NBNX_FILE_PAGES; i++)
        MB[NBNX_OFF_FILE0 + i] = mb_file[i];
    MB[NBNX_OFF_F_SEQ] = 0;           /* the whole header was cleared above; the file block starts with no image */
    MB[NBNX_OFF_F_WHO] = NBNX_FW_NONE;
    kbd_tick_out = MB + NBNX_OFF_TICK;
    if (fwid != 0)
        for (i = 0; i < NBNX_FWID_LEN && fwid[i] != 0; i++)
            MB[NBNX_OFF_FWID + i] = (uint8_t)fwid[i];   /* the rest stays NUL from the clear above */
    evr_init((uint8_t *)MB);
    cr_init((uint8_t *)MB);
    st_init((uint8_t *)MB);
    MB[1] = NBNX_MAGIC1;
    MB[2] = NBNX_MAGIC2;
    MB[3] = NBNX_MAGIC3;
    MB[0] = NBNX_MAGIC0;              /* magic last: the header is complete */
    nr_write(NR_PI_PERIPH, nr_read(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE);
    nr_write(NR_PI_I2S, PI_I2S_ROUTE);
    nr_write(NR_USER_7F, p);          /* last: nextboxd can find the page */
    return p;
}

void mb_close(void)
{
    MB[0] = 0;
    nr_write(NR_USER_7F, 0xFF);
}
