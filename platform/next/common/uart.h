/* SPDX-License-Identifier: MIT */
/* The Pi console on the Next UART (spec 7, docs/spikes/uart-launch.md): the baud prescaler and the reader of what
 * the AlpineNext shell sends back. Portable C, built by z88dk (the launch bank of an app) and by cc for the host test
 * (next/tests/test_uart.c); the ports are nbboot_next.c. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef UART_H
#define UART_H
#include <stdint.h>

/* 115200 baud from the video timing: the UART clock (NR 0x11 bits 2-0: 28.0, 28.571429, 29.464286, 30, 31, 32, 33,
 * 27 MHz) / 115200, rounded. lo is the low 7 bits, hi the next 7 with bit 7 set (port 0x143B takes lo, then hi). */
void uart_prescaler(uint8_t nr11, uint8_t *lo, uint8_t *hi);

/* uart_feed, a byte at a time. Escape sequences are dropped first: ESC [, its parameter bytes, its final byte
 * (0x40-0x7E); ESC and any other byte. Then:
 *   UART_EV_PROMPT  the line now ends in "> " or "# " (SUP> , #, ~ # ), or ESC[6n came (the shell asks where the
 *                   cursor is after each prompt);
 *   UART_EV_CODE    NB-E, 1 to 3 digits, then CR or LF: r->code (the echo of the typed line holds NB-E$?, never a
 *                   digit after NB-E, so it gives none). The digits may come in any number of feeds;
 *   UART_EV_TEXT    any other printable byte, or a line end: an earlier prompt is no longer the end of the line;
 *   UART_EV_NONE    a byte of an escape sequence, or another control byte. */
#define UART_EV_NONE   0
#define UART_EV_TEXT   1
#define UART_EV_PROMPT 2
#define UART_EV_CODE   3

typedef struct {
    uint8_t esc;      /* 0 text, 1 after ESC, 2 in an ESC [ sequence */
    uint8_t csi;      /* in ESC [: 0 no parameter byte yet, 1 just a 6, 2 anything else */
    uint8_t prev;     /* the last character of the line, 0 at its start */
    uint8_t m;        /* NB-E matched: 0-4 its characters, then 4 + the digits (at most 7) */
    uint16_t val;     /* the digits so far */
    uint8_t code;     /* the code of the last UART_EV_CODE (255 for anything over 255) */
} uart_rx_t;

/* r starts zeroed (memset) */
uint8_t uart_feed(uart_rx_t *r, uint8_t c);

#endif
