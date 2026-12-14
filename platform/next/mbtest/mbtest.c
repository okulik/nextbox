/* SPDX-License-Identifier: MIT */
/* mbtest: Task 12 hardware check for nextboxd attach/detach. Publishes an NBNX mailbox v5 header
 * (proto/nbnx.h, which this build also proves z88dk can compile) and keeps APP_HB moving; it writes no
 * events. Shows its heartbeat and the Pi heartbeat (PI_HB, bumped by nextboxd every 10 ms while attached).
 *
 * SPIKE ONLY: the mailbox is FIXED at page MB_PAGE instead of being allocated from NextZXOS (that is Task 13 /
 * Plan 2). Page 120 (physical 0x130000) because it is: not reserved (32 is the AlpineNext doorbell, 40-43 its
 * .xspi staging); not in the ULA BRAM (10, 11, 14); not one of this NEX banks (only bank 2: pages 4, 5);
 * not Layer 2 default banks 8-13 (pages 16-27); and far from the top of RAM, where NextZXOS
 * IDE_BANK hands out pages (the launcher dev page was 222). Nothing in NextZXOS runs while this app does.
 *
 * The page is mapped at MMU slot 3 (0x6000-0x7FFF), free in z88dk apps (see launcher/nbdev.c).
 * BREAK (Caps Shift + Space) clears the magic and NR 0x7F, then soft-resets: nextboxd detaches ("magic"). */
#include <arch/zxn.h>
#include <z80.h>
#include <stdio.h>
#include "../common/nextreg.h"
#include "../common/frame.h"
#include "../../proto/nbnx.h"

#define MB_PAGE 120
#define MB ((volatile unsigned char *)0x6000)

static unsigned int rd16(unsigned int off) { return MB[off] | (unsigned int)MB[off + 1] << 8; }

int main(void)
{
    unsigned int i, hb = 0;

    ZXN_WRITE_REG(NR_PI_PERIPH, ZXN_READ_REG(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE);
    ZXN_WRITE_REG(NR_PI_I2S, PI_I2S_ROUTE);

    ZXN_WRITE_MMU3(MB_PAGE);
    for (i = 0; i < NBNX_OFF_EVRING; i++)
        MB[i] = 0;
    MB[NBNX_OFF_VERSION] = NBNX_VERSION;
    MB[NBNX_OFF_FILE0] = 0xFF;            /* no file pages: the clear above would advertise pages 0, 1, 2 */
    MB[NBNX_OFF_FILE1] = 0xFF;
    MB[NBNX_OFF_FILE2] = 0xFF;
    MB[NBNX_OFF_FLAGS] = NBNX_FLAG_DEV;   /* the FWID bytes stay zero from the clear above: a generic app */
    MB[1] = NBNX_MAGIC1;
    MB[2] = NBNX_MAGIC2;
    MB[3] = NBNX_MAGIC3;
    MB[0] = NBNX_MAGIC0;              /* magic last: the header is complete */
    ZXN_WRITE_REG(NR_USER_7F, MB_PAGE);

    printf("\x16\x01\x01mbtest %s %s\n", __DATE__, __TIME__);
    printf("NBNX v%u page %u (fixed)\n", NBNX_VERSION, MB_PAGE);
    printf("BREAK = quit + reset\n");

    for (;;) {
        wait_frame();
        hb++;
        MB[NBNX_OFF_APP_HB] = hb & 0xFF;
        MB[NBNX_OFF_APP_HB + 1] = hb >> 8;
        if ((hb & 7) == 0)
            printf("\x16\x01\x06" "app hb %u   \n" "pi hb  %u   ", hb, rd16(NBNX_OFF_PI_HB));
        if ((z80_inp(0xFEFE) & 0x01) == 0 && (z80_inp(0x7FFE) & 0x01) == 0) {
            MB[0] = 0;
            ZXN_WRITE_REG(NR_USER_7F, 0xFF);
            ZXN_WRITE_REG(NR_RESET, 0x01);
        }
    }
}
