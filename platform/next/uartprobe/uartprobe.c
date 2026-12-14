/* SPDX-License-Identifier: MIT */
/* uartprobe: spike for the single-file installer (Plan 2): can the Next start a program on the Pi by
 * typing a command on the Pi's serial console (ttyAMA0, autologin root shell, 115200 8N1)?
 *
 * Sequence (docs/spikes/uart-launch.md):
 *   NR 0xA0 |= 0x02 (SPI slave, like every app) | 0x30 (UART on GPIO14/15, Rx=GPIO14 Tx=GPIO15: the Pi)
 *   port 0x153B <- 0x40            select the Pi UART
 *   port 0x143B <- 0x73, 0x81      115200 baud at the 28.0 MHz clock (NR 0x11 = 0): 243 = 0x73 | (1 << 7)
 *   drain Rx, then send "\r", wait, then "echo NBNX-$((6*7))\r"
 *   show everything received for 2 s (100 frames); PASS if "NBNX-42" appears.
 * BREAK (Caps Shift + Space) soft-resets the Next. Sends nothing else to the Pi. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdio.h>
#include <string.h>
#include "../common/nextreg.h"
#include "../common/frame.h"

#define P_TX        0x133B  /* write: Tx byte; read: status (bit 0 Rx avail, bit 1 Tx busy, bit 2 Rx full) */
#define P_RX        0x143B  /* read: Rx byte; write: baud prescaler, 7 bits per write, bit 7 = high half */
#define P_SELECT    0x153B  /* write: bit 6 = 1 selects the Pi UART (0 = ESP) */
#define PERIPH_UART_ENABLE 0x20  /* NR 0xA0 bit 5: UART on GPIO 14,15 */
#define PERIPH_UART_PI     0x10  /* NR 0xA0 bit 4: Rx = GPIO 14, Tx = GPIO 15 (comm with a Pi) */

#define RXMAX 400
static unsigned char rx[RXMAX];
static unsigned int nrx;

static void drain(void)
{
    while (z80_inp(P_TX) & 0x01) {
        unsigned char b = z80_inp(P_RX);
        if (nrx < RXMAX)
            rx[nrx++] = b;
    }
}

static void tx(unsigned char b)
{
    while (z80_inp(P_TX) & 0x02)  /* Tx busy: no Tx buffer, one byte at a time */
        drain();
    z80_outp(P_TX, b);
}

static void wait_frames(unsigned char n)
{
    while (n--) {
        wait_frame();
        drain();
    }
}

static void send(const char *s)
{
    while (*s)
        tx((unsigned char)*s++);
}

int main(void)
{
    unsigned char a0_before, a0_after, nr11, sel, st0, i, found;
    unsigned int k;

    a0_before = ZXN_READ_REG(NR_PI_PERIPH);
    nr11 = ZXN_READ_REG(0x11);
    ZXN_WRITE_REG(NR_PI_PERIPH, a0_before | PI_PERIPH_SPI_SLAVE | PERIPH_UART_ENABLE | PERIPH_UART_PI);
    a0_after = ZXN_READ_REG(NR_PI_PERIPH);

    z80_outp(P_SELECT, 0x40);
    sel = z80_inp(P_SELECT);
    z80_outp(P_RX, 0x73);   /* low 7 bits of 243 */
    z80_outp(P_RX, 0x81);   /* high 7 bits (1), bit 7 set */

    putchar(12);
    printf("\x16\x01\x01uartprobe v1 %s\n", __DATE__);
    printf("NR A0 %02X>%02X NR11 %02X 153B %02X\n", a0_before, a0_after, nr11, sel);

    st0 = z80_inp(P_TX);
    nrx = 0;
    drain();
    printf("stale rx %u (st %02X)\n", nrx, st0);
    nrx = 0;

    send("\r");
    wait_frames(10);
    send("echo NBNX-$((6*7))\r");
    wait_frames(100);  /* 2 s */

    found = 0;
    for (k = 0; k + 7 <= nrx; k++)
        if (memcmp(rx + k, "NBNX-42", 7) == 0)
            found = 1;

    printf("\x16\x01\x04" "rx %u bytes: %s\n", nrx, found ? "PASS NBNX-42" : "FAIL");
    printf("\x16\x01\x05");
    for (k = 0; k < nrx && k < 600; k++) {
        i = rx[k];
        if (i == 13)
            putchar('<');
        else if (i == 10)
            putchar('>');
        else if (i >= 32 && i < 127)
            putchar(i);
        else
            putchar('.');
    }
    printf("\x16\x16\x01" "BREAK = reset");

    for (;;) {
        wait_frame();
        if ((z80_inp(0xFEFE) & 0x01) == 0 && (z80_inp(0x7FFE) & 0x01) == 0)
            ZXN_WRITE_REG(NR_RESET, 0x01);
    }
}
