/* SPDX-License-Identifier: MIT */
/* Host test of next/common/uart.c: the baud prescaler and the reader of the Pi console (prompts, codes, escape
 * sequences, the echo of the typed line, a booting Pi). */
#include <stdint.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../common/uart.c"

/* every byte of s; the last event that was not UART_EV_NONE (UART_EV_NONE when none) */
static uint8_t feed(uart_rx_t *r, const char *s)
{
    uint8_t ev, last = UART_EV_NONE;

    while (*s) {
        ev = uart_feed(r, (uint8_t)*s++);
        if (ev != UART_EV_NONE)
            last = ev;
    }
    return last;
}

/* the number of events of kind ev in s */
static int count(uart_rx_t *r, const char *s, uint8_t ev)
{
    int n = 0;

    while (*s)
        n += uart_feed(r, (uint8_t)*s++) == ev;
    return n;
}

static void test_prescaler_table(void)
{
    static const uint32_t clk[8] = { 28000000, 28571429, 29464286, 30000000, 31000000, 32000000, 33000000,
                                     27000000 };
    uint8_t lo, hi, i;
    uint32_t want;

    uart_prescaler(0, &lo, &hi);
    CHECK(lo == 0x73 && hi == 0x81);
    for (i = 0; i < 8; i++) {
        want = (clk[i] + 57600) / 115200;
        uart_prescaler(i, &lo, &hi);
        CHECK(lo < 0x80 && (hi & 0x80));
        CHECK(((uint32_t)(hi & 0x7F) << 7 | lo) == want);
    }
    uart_prescaler(0xF8, &lo, &hi);   /* only bits 2-0 */
    CHECK(lo == 0x73 && hi == 0x81);
}

static void test_prompt_variants(void)
{
    uart_rx_t r;

    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\r\nSUP> ") == UART_EV_PROMPT);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "# ") == UART_EV_PROMPT);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\r\n~ # ") == UART_EV_PROMPT);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\x1b[6n") == UART_EV_PROMPT);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\r\nSUP> \x1b[6n") == UART_EV_PROMPT);
    /* not prompts: text after the "> ", other escape sequences, a line end */
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "a > b") == UART_EV_TEXT);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\x1b[16n") == UART_EV_NONE);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\x1b[6m") == UART_EV_NONE);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "SUP> \r\n") == UART_EV_TEXT);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "login: ") == UART_EV_TEXT);
}

static void test_csi_stripped(void)
{
    uart_rx_t r;

    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "\x1b[1;32mNB-E\x1b[0m0\x1b[K\r") == UART_EV_CODE);
    CHECK(r.code == 0);
    /* a CSI sequence ends at its final byte only: the bytes after it are text again */
    memset(&r, 0, sizeof r);
    CHECK(count(&r, "\x1b[12;40H", UART_EV_TEXT) == 0);
    CHECK(feed(&r, "x") == UART_EV_TEXT);
    /* ESC and another byte: both dropped */
    memset(&r, 0, sizeof r);
    CHECK(count(&r, "\x1b" "7", UART_EV_TEXT) == 0);
    CHECK(feed(&r, "NB-E5\n") == UART_EV_CODE && r.code == 5);
    /* the "> " of a prompt split by an escape sequence still counts */
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "SUP>\x1b[0m ") == UART_EV_PROMPT);
}

static void test_code_after_echo(void)
{
    uart_rx_t r;

    memset(&r, 0, sizeof r);
    /* the echo of the line ends with NB-E$? and the CR: no code */
    CHECK(count(&r, "(test -x /opt/nextpi/bin/nextspi||exit 3;exec python3 -c \"x\");echo NB-E$?\r\n",
                UART_EV_CODE) == 0);
    CHECK(count(&r, "NB-E0\r\n", UART_EV_CODE) == 1);
    CHECK(r.code == 0);
    CHECK(feed(&r, "SUP> \x1b[6n") == UART_EV_PROMPT);
    /* not codes: no digit, four digits, a letter after the digits */
    memset(&r, 0, sizeof r);
    CHECK(count(&r, "NB-E\r\nNB-E1234\r\nNB-E1x\r\nNB-\r\n", UART_EV_CODE) == 0);
    /* NB-E after other text of the line, and NNB-E */
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "xNNB-E7\n") == UART_EV_CODE && r.code == 7);
}

static void test_code_split_across_feeds(void)
{
    uart_rx_t r;
    const char *s = "\r\nNB-E42\r\nSUP> ";
    int i, codes = 0;

    memset(&r, 0, sizeof r);
    for (i = 0; s[i]; i++)                     /* one byte a call, as the frames bring them */
        if (uart_feed(&r, (uint8_t)s[i]) == UART_EV_CODE)
            codes++;
    CHECK(codes == 1);
    CHECK(r.code == 42);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "NB") == UART_EV_TEXT);
    CHECK(feed(&r, "-E") == UART_EV_TEXT);
    CHECK(feed(&r, "1") == UART_EV_TEXT);
    CHECK(feed(&r, "0") == UART_EV_TEXT);
    CHECK(feed(&r, "\r") == UART_EV_CODE);
    CHECK(r.code == 10);
    CHECK(feed(&r, "\n") == UART_EV_TEXT);   /* the LF of CR LF ends an empty line */
}

static void test_code_127(void)
{
    uart_rx_t r;

    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "sh: python3: not found\r\nNB-E127\r\n") == UART_EV_TEXT);   /* the LF after the code */
    CHECK(r.code == 127);
    memset(&r, 0, sizeof r);
    CHECK(feed(&r, "NB-E999\n") == UART_EV_CODE);
    CHECK(r.code == 255);
}

static void test_boot_noise_then_prompt(void)
{
    uart_rx_t r;

    memset(&r, 0, sizeof r);
    /* kernel and OpenRC lines, one holding "# " inside: never the last thing */
    CHECK(feed(&r, "[    0.000000] Booting Linux on physical CPU 0x0\r\n"
                   "[    2.512345] mmc0: new high speed SDHC card at address aaaa\r\n"
                   "\x1b[32m*\x1b[0m Starting networking ... [ ok ]\r\n"
                   "# a comment > here\r\n"
                   "Welcome to Alpine Linux 3.23\r\n") == UART_EV_TEXT);
    CHECK(count(&r, "\r\nSUP> ", UART_EV_PROMPT) == 1);
    CHECK(feed(&r, "\x1b[6n") == UART_EV_PROMPT);
    /* a prompt, then more text on the line: no longer a prompt */
    CHECK(feed(&r, "x") == UART_EV_TEXT);
}

int main(void)
{
    RUN(test_prescaler_table);
    RUN(test_prompt_variants);
    RUN(test_csi_stripped);
    RUN(test_code_after_echo);
    RUN(test_code_split_across_feeds);
    RUN(test_code_127);
    RUN(test_boot_noise_then_prompt);
    T_DONE();
}
