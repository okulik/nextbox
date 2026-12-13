/* SPDX-License-Identifier: MIT */
/* The Pi console: see uart.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include "uart.h"

/* the UART clock of each video timing / 115200, rounded (docs/spikes/uart-launch.md step 3) */
static const uint16_t UART_PRE[8] = { 243, 248, 256, 260, 269, 278, 286, 234 };

void uart_prescaler(uint8_t nr11, uint8_t *lo, uint8_t *hi)
{
    uint16_t p = UART_PRE[nr11 & 7];

    *lo = (uint8_t)(p & 0x7F);
    *hi = (uint8_t)(0x80 | p >> 7);
}

static const char UART_NBE[4] = { 0x4E, 0x42, 0x2D, 0x45 };   /* N B - E */

uint8_t uart_feed(uart_rx_t *r, uint8_t c)
{
    uint8_t ev;

    if (r->esc == 1) {                       /* ESC [ starts a sequence; ESC and another byte is all of it */
        r->esc = c == 0x5B ? 2 : 0;
        r->csi = 0;
        return UART_EV_NONE;
    }
    if (r->esc == 2) {
        if (c >= 0x40 && c <= 0x7E) {        /* the final byte */
            r->esc = 0;
            return c == 0x6E && r->csi == 1 ? UART_EV_PROMPT : UART_EV_NONE;
        }
        r->csi = r->csi == 0 && c == 0x36 ? 1 : 2;
        return UART_EV_NONE;
    }
    if (c == 0x1B) {
        r->esc = 1;
        return UART_EV_NONE;
    }
    if (c == 13 || c == 10) {
        ev = UART_EV_TEXT;
        if (r->m > 4) {
            r->code = r->val > 255 ? 255 : (uint8_t)r->val;
            ev = UART_EV_CODE;
        }
        r->m = 0;
        r->prev = 0;
        return ev;
    }
    if (c < 32 || c > 126)
        return UART_EV_NONE;
    if (r->m >= 4 && r->m < 7 && c >= 0x30 && c <= 0x39) {
        r->val = r->val * 10 + (uint8_t)(c - 0x30);
        r->m++;
    } else if (r->m < 4 && c == (uint8_t)UART_NBE[r->m]) {
        r->m++;
        r->val = 0;
    } else {
        r->m = c == 0x4E;
    }
    ev = c == 32 && (r->prev == 0x3E || r->prev == 0x23) ? UART_EV_PROMPT : UART_EV_TEXT;
    r->prev = c;
    return ev;
}
