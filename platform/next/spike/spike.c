/* SPDX-License-Identifier: MIT */
/* spike: milestone 1 spikes 1c (latency) and 1d (rollover) on the Next (Task 13).
 *
 * Allocates the SLNX mailbox from NextZXOS (common/mailbox.c), scans the keyboard at 1 kHz on CTC channel 0
 * (common/kbd.asm) and pushes the piano keys into the event ring (common/evring.c) for nextboxd, track 0, on every
 * screen. Two screens, EDIT switches:
 *   PLAY:     the attach state (PI_HB moving), the ring, drops, the octave (1 down, 0 up), the notes held.
 *   ROLLOVER: the 40 matrix keys and the 16 extended keys, lit while held; how many are held, the largest set
 *             seen (DELETE clears), the last key-downs, and the key-downs that complete a rectangle with three
 *             held keys in the 8x5 matrix (where a diode-less matrix ghosts: check them against what you pressed).
 * BREAK (the extended key; on PLAY also Caps Shift + Space) runs mb_close and soft-resets.
 *
 * The ISR shares the NextReg port pair, so this file uses nr_read/nr_write, never ZXN_READ_REG/ZXN_WRITE_REG
 * or common/frame.h (see common/kbd.h). The stack is below 0xC000: NextZXOS (in mb_open) pages RAM 7 there.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../common/nextreg.h"
#include "../common/kbd.h"
#include "../common/mailbox.h"
#include "../common/evring.h"
#include "../../proto/slnx.h"

#pragma output REGISTER_SP = 0xBFE0

#define SCREEN ((volatile uint8_t *)0x4000)
#define ATTR   ((volatile uint8_t *)0x5800)
#define A_NORM 0x38                 /* white paper, black ink */
#define A_LIT  0x60                 /* bright green paper */
#define A_HEAD 0x0F                 /* blue paper, white ink */

#define NR_LINE_MSB 0x1E
#define NR_LINE_LSB 0x1F

#define SCR_PLAY 0
#define SCR_ROLL 1

/* NR 0xB1 bits */
#define B1_DELETE 0x80
#define B1_EDIT   0x40
#define B1_BREAK  0x20

typedef struct { char l[3]; uint8_t row, bit; } kdef_t;

/* the matrix keys in keyboard order; row = half-row 0 (0xFEFE) .. 7 (0x7FFE), bit 0..4 */
static const kdef_t KEYS[40] = {
    {"1", 3, 0}, {"2", 3, 1}, {"3", 3, 2}, {"4", 3, 3}, {"5", 3, 4},
    {"6", 4, 4}, {"7", 4, 3}, {"8", 4, 2}, {"9", 4, 1}, {"0", 4, 0},
    {"Q", 2, 0}, {"W", 2, 1}, {"E", 2, 2}, {"R", 2, 3}, {"T", 2, 4},
    {"Y", 5, 4}, {"U", 5, 3}, {"I", 5, 2}, {"O", 5, 1}, {"P", 5, 0},
    {"A", 1, 0}, {"S", 1, 1}, {"D", 1, 2}, {"F", 1, 3}, {"G", 1, 4},
    {"H", 6, 4}, {"J", 6, 3}, {"K", 6, 2}, {"L", 6, 1}, {"EN", 6, 0},
    {"CS", 0, 0}, {"Z", 0, 1}, {"X", 0, 2}, {"C", 0, 3}, {"V", 0, 4},
    {"B", 7, 4}, {"N", 7, 3}, {"M", 7, 2}, {"SS", 7, 1}, {"SP", 7, 0},
};
/* the extended keys: NR 0xB0 bits 7..0, then NR 0xB1 bits 7..0 */
static const char *const EXT[16] = {
    ";", "\"", ",", ".", "UP", "DN", "LF", "RT",
    "DEL", "EDT", "BRK", "INV", "TRU", "GRA", "CAP", "EXT",
};
#define NKEYS 56

static const char NOTE[] = "C C#D D#E F F#G G#A A#B ";

static uint8_t page, screen, octave_ix = 3;      /* octave_ix 0..6, 3 = base 48 */
static uint8_t held[KBD_ROWS], prev[KBD_ROWS];
static uint8_t nheld, maxheld, maxset[NKEYS], nmaxset;
static uint8_t downs[8], ndowns, ghosts[8], nghosts;
static uint16_t pi_hb_last;
static uint8_t pi_hb_age = 255;                  /* frames since PI_HB last moved */

static void at(uint8_t x, uint8_t y)
{
    printf("\x16%c%c", x + 1, y + 1);
}

static unsigned int raster_line(void)
{
    uint8_t lsb, msb;

    lsb = nr_read(NR_LINE_LSB);                  /* LSB first: see common/frame.h */
    msb = nr_read(NR_LINE_MSB) & 1;
    return (unsigned int)msb << 8 | lsb;
}

/* Spins of the idle loop below: the Z80 time the main loop has left over. Read through pidbg (symbol _idle_spins in
 * the map) to measure what SPI traffic from the Pi costs the Z80 (spec section 10, "SPI traffic slows the Z80"). */
uint32_t idle_spins;

/* One raster look per ISR tick, not a busy loop: nr_read holds interrupts off for a moment, and in pulse mode a
 * CTC interrupt that arrives then is lost (busy polling lost about 5 % of them). */
static void tick_wait(void)
{
    uint8_t t = *(volatile uint8_t *)&kbd_ticks;

    while (*(volatile uint8_t *)&kbd_ticks == t)
        idle_spins++;
}

static void wait_frame(void)
{
    while (raster_line() >= 192)
        tick_wait();
    while (raster_line() < 192)
        tick_wait();
}

static uint16_t mb16(unsigned int off)
{
    return MB[off] | (uint16_t)MB[off + 1] << 8;
}

static const char *label(uint8_t k)
{
    return k < 40 ? KEYS[k].l : EXT[k - 40];
}

static uint8_t is_held(const uint8_t *h, uint8_t k)
{
    if (k < 40)
        return (h[KEYS[k].row] >> KEYS[k].bit) & 1;
    k -= 40;
    return (h[KBD_ROW_B0 + (k >> 3)] >> (7 - (k & 7))) & 1;
}

/* A new key at (r, c) completes a rectangle: another held key in its row (column c2), and some other row with
 * both column c and column c2 held. In a matrix without diodes the fourth corner of such a rectangle ghosts. */
static uint8_t completes_rect(uint8_t r, uint8_t c)
{
    uint8_t mine = held[r] & 0x1F & (uint8_t)~(1 << c), r2;

    if (!mine)
        return 0;
    for (r2 = 0; r2 < 8; r2++)
        if (r2 != r && ((held[r2] >> c) & 1) && (held[r2] & mine))
            return 1;
    return 0;
}

static void log_key(uint8_t *list, uint8_t *n, uint8_t k)
{
    memmove(list + 1, list, 7);
    list[0] = k;
    if (*n < 8)
        (*n)++;
}

static void clear_screen(void)
{
    memset((void *)SCREEN, 0, 6144);
    memset((void *)ATTR, A_NORM, 768);
    memset((void *)ATTR, A_HEAD, 64);
}

static void print_keys(const uint8_t *list, uint8_t n, uint8_t max)
{
    uint8_t i, w = 0;

    for (i = 0; i < n && i < max; i++) {
        printf("%s ", label(list[i]));
        w += strlen(label(list[i])) + 1;
    }
    printf("                                " + (w < 32 ? w : 31));
}

static void draw_static(void)
{
    uint8_t i;

    clear_screen();
    at(0, 0);
    printf("nextbox spike  mailbox page %u", page);
    at(0, 1);
    printf("EDIT = screen      BREAK = quit");
    if (screen == SCR_ROLL) {
        at(0, 2);
        printf("ROLLOVER   DELETE clears max");
        for (i = 0; i < 40; i++) {
            at((i % 10) * 3 + 1, 4 + i / 10);
            printf("%s", KEYS[i].l);
        }
        for (i = 0; i < 16; i++) {   /* (i & 7) and (i > 7), not % and /: sdcc warning 110 on the latter */
            at((i & 7) * 4, 9 + (i > 7));
            printf("%s", EXT[i]);
        }
    } else {
        at(0, 2);
        printf("PLAY   track 0   1/0 = octave");
        at(0, 17);
        printf("Z S X D C V G B H N J M");
        at(0, 18);
        printf("Q 2 W 3 E R 5 T 6 Y 7 U");
        at(0, 20);
        printf("each note on clicks the beeper");
    }
}

static void lit(uint8_t x, uint8_t y, uint8_t w, uint8_t on)
{
    memset((void *)(ATTR + y * 32 + x), on ? A_LIT : A_NORM, w);
}

static void draw_roll(uint8_t text)
{
    uint8_t i;

    for (i = 0; i < 40; i++)
        lit((i % 10) * 3 + 1, 4 + i / 10, 2, is_held(held, i));
    for (i = 0; i < 16; i++)
        lit((i & 7) * 4, 9 + (i > 7), 3, is_held(held, 40 + i));
    if (!text)
        return;
    at(0, 12);
    printf("held %2u   largest set %2u", nheld, maxheld);
    at(0, 13);
    print_keys(maxset, nmaxset, 10);
    at(0, 15);
    printf("key downs, newest first:");
    at(0, 16);
    print_keys(downs, ndowns, 8);
    at(0, 18);
    printf("completes a rectangle (ghost?):");
    at(0, 19);
    print_keys(ghosts, nghosts, 8);
}

static void draw_play(uint16_t app_hb)
{
    uint8_t r, b, n = 0, note;
    int oct = (int)octave_ix - 3;

    at(0, 4);
    printf("nextboxd %s", pi_hb_age < 25 ? "ATTACHED  " : "waiting   ");
    at(0, 5);
    printf("pi hb %5u  app hb %5u", mb16(SLNX_OFF_PI_HB), app_hb);
    at(0, 6);
    printf("head %3u tail %3u drops %3u", MB[SLNX_OFF_EV_HEAD], MB[SLNX_OFF_EV_TAIL], MB[SLNX_OFF_EV_DROP]);
    at(0, 8);
    printf("octave %c%u  Z = note %u  ", oct < 0 ? '-' : '+', oct < 0 ? -oct : oct, kbd_base);
    at(0, 10);
    printf("held:");
    at(0, 11);
    for (r = 0; r < 8; r++)
        for (b = 0; b < 5; b++)
            if (((held[r] >> b) & 1) && kbd_map[r * 5 + b] != 0xFF && n < 8) {
                note = kbd_base + kbd_map[r * 5 + b];
                printf("%c%c%u ", NOTE[(note % 12) * 2], NOTE[(note % 12) * 2 + 1], note / 12 - 1);
                n++;
            }
    printf("                                " + n * 4);
    at(0, 13);
    printf("isr ticks %5u", kbd_ticks);
}

static void quit(void)
{
    kbd_stop();
    mb_close();
    nr_write(NR_RESET, 0x01);
    for (;;)
        ;
}

int main(void)
{
    unsigned long frames = 0;        /* first local, at IX-5 (hello: IX-4); make dzrp-bench APP=spike finds
                                      * frames++ and the offset (tools/nxdev/benchaddr.py) */
    uint8_t i, k, b1_down, n;
    uint16_t hb;

    page = mb_open(0);
    if (page == 0xFF) {
        printf("\x16\x01\x01no free 8K page from NextZXOS\n");
        for (;;)
            ;
    }
    evr_init((uint8_t *)MB);
    nr_write(0x07, 0x03);            /* 28 MHz: the ISR is then about 5 % of the CPU (37 % at 3.5 MHz) */
    kbd_fe = 0;                      /* border black */
    kbd_track = 0;                   /* the piano on track 0, each note on clicks */
    kbd_keymap = kbd_map;
    kbd_flags = KBD_F_NOTES | KBD_F_CLICK;
    kbd_start();
    screen = SCR_PLAY;
    draw_static();

    for (;;) {
        wait_frame();
        frames++;
        MB[SLNX_OFF_APP_HB] = (uint8_t)frames;
        MB[SLNX_OFF_APP_HB + 1] = (uint8_t)(frames >> 8);

        hb = mb16(SLNX_OFF_PI_HB);
        if (hb != pi_hb_last) {
            pi_hb_last = hb;
            pi_hb_age = 0;
        } else if (pi_hb_age < 255) {
            pi_hb_age++;
        }

        memcpy(prev, held, KBD_ROWS);
        for (i = 0; i < KBD_ROWS; i++)
            held[i] = kbd_held(i);
        b1_down = held[KBD_ROW_B1] & (uint8_t)~prev[KBD_ROW_B1];

        n = 0;
        for (k = 0; k < NKEYS; k++) {
            if (!is_held(held, k))
                continue;
            n++;
            if (is_held(prev, k))
                continue;
            log_key(downs, &ndowns, k);
            if (k < 40 && completes_rect(KEYS[k].row, KEYS[k].bit))
                log_key(ghosts, &nghosts, k);
        }
        nheld = n;
        if (n > maxheld) {
            maxheld = n;
            nmaxset = 0;
            for (k = 0; k < NKEYS; k++)
                if (is_held(held, k))
                    maxset[nmaxset++] = k;
        }

        if (b1_down & B1_BREAK)
            quit();
        if (b1_down & B1_EDIT) {
            screen ^= 1;
            draw_static();
        }
        if (screen == SCR_ROLL) {
            if (b1_down & B1_DELETE)
                maxheld = nmaxset = ndowns = nghosts = 0;
            draw_roll((frames & 3) == 0);
        } else {
            if ((held[0] & 0x01) && (held[7] & 0x01))
                quit();              /* Caps Shift + Space */
            if ((held[3] & ~prev[3] & 0x01) && octave_ix > 0)
                octave_ix--;         /* 1 */
            if ((held[4] & ~prev[4] & 0x01) && octave_ix < 6)
                octave_ix++;         /* 0 */
            kbd_base = 12 * octave_ix + 12;
            if ((frames & 3) == 0)
                draw_play((uint16_t)frames);
        }
    }
}
