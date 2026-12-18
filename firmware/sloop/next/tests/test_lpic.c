/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of lpic.c (bank 36: the 48K line order, the stripes and the copper list of the install screen, and the
 * hardware part through the host doubles of scr_host.c: the registers, the Layer 2 palette, the copper, the banks of
 * the picture and of the install buffer). Built with LPIC_PICTURE (app.mk T_FLAGS_lpic). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "kbd.h"
#include "nbboot.h"
#include "../launch.h"
#include "../lpic.h"
#include "scr_host.h"
#include "nextbox_pic.h"

/* What lpic_frame reads (launch.c and main.c own them on the Next); test_launch.c tests lpic_frame and lpic_end */
lv_t launch_lv;
uint8_t app_page, app_list_page;
uint8_t mb_bulk[2], mb_file[3];

/* What the splash reads (kbd.asm owns them on the Next): the flags, the debounced rows, the UI key ring */
uint8_t kbd_flags;
volatile uint8_t kbd_st[2 * KBD_ROWS];
static uint8_t ring[64];
static unsigned ring_in, ring_out;

uint8_t kbd_ui_pop(void)
{
    return ring_out == ring_in ? 0xFF : ring[ring_out++ % sizeof ring];
}

static void push(uint8_t code)            /* a key change as the interrupt makes it: its code, then its row bit */
{
    ring[ring_in++ % sizeof ring] = code;
    if (code & 0x80)
        kbd_st[2 * ((code & 0x7F) >> 3) + 1] &= (uint8_t)~(1 << (code & 7));
    else
        kbd_st[2 * (code >> 3) + 1] |= (uint8_t)(1 << (code & 7));
}

static void test_line_is_permutation(void)
{
    uint8_t seen[LPIC_LINES];
    int i;

    memset(seen, 0, sizeof seen);
    for (i = 0; i < LPIC_LINES; i++) {
        CHECK(lpic_line((uint8_t)i) < LPIC_LINES);
        if (lpic_line((uint8_t)i) < LPIC_LINES)
            seen[lpic_line((uint8_t)i)]++;
    }
    for (i = 0; i < LPIC_LINES; i++)
        CHECK(seen[i] == 1);
    CHECK(lpic_line(0) == 0);
    CHECK(lpic_line(1) == 8);
    CHECK(lpic_line(8) == 1);
    CHECK(lpic_line(64) == 64);
    CHECK(lpic_line(191) == 191);
}

static void test_due(void)
{
    int p;

    CHECK(lpic_due(0) == 0);
    CHECK(lpic_due(50) == 96);
    CHECK(lpic_due(100) == 192);
    CHECK(lpic_due(255) == 192);
    for (p = 1; p <= 100; p++)
        CHECK(lpic_due((uint8_t)p) >= lpic_due((uint8_t)(p - 1)));
}

static void test_phase(void)
{
    CHECK(lpic_phase(LV_INSTALL, NBB_S_IDLE) == LPIC_LEADIN);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_WAIT) == LPIC_LEADIN);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_CHECK) == LPIC_LEADIN);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_SEND) == LPIC_DATA);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_SAVE) == LPIC_DATA);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_START) == LPIC_DATA);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_ATTACH) == LPIC_DATA);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_COPY) == LPIC_DATA);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_DONE) == LPIC_STILL);
    CHECK(lpic_phase(LV_INSTALL, NBB_S_FAIL) == LPIC_STILL);
    CHECK(lpic_phase(LV_INSTALL, 200) == LPIC_STILL);
    CHECK(lpic_phase(LV_ASK, NBB_S_IDLE) == LPIC_STILL);
    CHECK(lpic_phase(LV_KEPT, NBB_S_SEND) == LPIC_STILL);
    CHECK(lpic_phase(LV_OFF, NBB_S_SEND) == LPIC_OFF);
    CHECK(lpic_phase(LV_START, NBB_S_SEND) == LPIC_OFF);
    CHECK(lpic_phase(LV_LINKED, NBB_S_DONE) == LPIC_OFF);
    CHECK(lpic_phase(LV_BREAK, NBB_S_FAIL) == LPIC_OFF);
    CHECK(lpic_phase(250, NBB_S_SEND) == LPIC_OFF);
}

/* The structure of a list: MOVE first, then WAIT and MOVE in pairs, HALT last, the lines rising below 312. Fills
 * start[] and col[] of the bands; returns their number, or 0 when the list is not well formed. */
static int check_list(const uint16_t *cop, uint16_t n, uint16_t max, uint8_t c1, uint8_t c2, uint16_t *start,
                      uint8_t *col)
{
    uint16_t i;
    int b = 0;

    if (n < 2 || n > max || cop[n - 1] != LPIC_HALT || (n & 1))
        return 0;
    for (i = 0; i + 1 < n; i++) {
        uint16_t l = 0;

        if (i & 1) {
            if (!(cop[i] & 0x8000) || (cop[i] & 0x7FFF) <= start[b - 1] || (cop[i] & 0x7FFF) >= LPIC_FRAME_LINES)
                return 0;
            l = cop[i] & 0x7FFF;
            i++;
        }
        if ((cop[i] >> 8) != 0x4A || ((cop[i] & 0xFF) != c1 && (cop[i] & 0xFF) != c2))
            return 0;
        start[b] = l;
        col[b++] = (uint8_t)(cop[i] & 0xFF);
    }
    return b;
}

static void test_bands_leadin(void)
{
    uint16_t cop[LPIC_COP_MAX], start[LPIC_COP_MAX], seed = 1;
    uint8_t col[LPIC_COP_MAX];
    int off;

    for (off = 0; off < 28; off++) {
        uint16_t n = lpic_bands(LPIC_LEADIN, (uint8_t)off, &seed, cop);
        int b = check_list(cop, n, LPIC_COP_MAX, LPIC_C_RED, LPIC_C_CYAN, start, col), k, l;

        CHECK(b > 2);
        if (b < 3)
            continue;
        for (k = 1; k + 1 < b; k++)
            CHECK(start[k + 1] - start[k] == 14);
        CHECK(start[1] >= 1 && start[1] <= 14);
        CHECK(LPIC_FRAME_LINES - start[b - 1] >= 1 && LPIC_FRAME_LINES - start[b - 1] <= 14);
        /* every line has the colour of the pattern moved down by off: red for 14 lines, cyan for 14 */
        for (k = 0, l = 0; l < LPIC_FRAME_LINES; l++) {
            while (k + 1 < b && start[k + 1] <= l)
                k++;
            CHECK(col[k] == ((((l + 28 - off) % 28) < 14) ? LPIC_C_RED : LPIC_C_CYAN));
        }
    }
    lpic_bands(LPIC_LEADIN, 0, &seed, cop);
    CHECK((cop[0] & 0xFF) == LPIC_C_RED && (cop[1] & 0x7FFF) == 14);
    lpic_bands(LPIC_LEADIN, 5, &seed, cop);
    CHECK((cop[0] & 0xFF) == LPIC_C_CYAN && (cop[1] & 0x7FFF) == 5);
    lpic_bands(LPIC_LEADIN, 27, &seed, cop);
    CHECK((cop[0] & 0xFF) == LPIC_C_RED && (cop[1] & 0x7FFF) == 13);
}

static void test_bands_data(void)
{
    uint16_t cop[LPIC_COP_MAX], seed = 0x1234, s2 = 0x1234, s3 = 0x1234, again[LPIC_COP_MAX];
    uint16_t start[LPIC_COP_MAX];
    uint8_t col[LPIC_COP_MAX];
    int f;

    for (f = 0; f < 200; f++) {          /* successive frames share one seed */
        uint16_t n = lpic_bands(LPIC_DATA, 0, &seed, cop);
        int b = check_list(cop, n, LPIC_COP_MAX, LPIC_C_BLUE, LPIC_C_YELLOW, start, col), i;

        CHECK(b > 0);
        if (b < 1)
            continue;
        for (i = 0; i + 1 < b; i++)
            CHECK(start[i + 1] - start[i] >= 1 && start[i + 1] - start[i] <= 4);
        CHECK(LPIC_FRAME_LINES - start[b - 1] >= 1 && LPIC_FRAME_LINES - start[b - 1] <= 4);
    }
    /* the same seed, the same list; the seed moves on */
    {
        uint16_t n1 = lpic_bands(LPIC_DATA, 0, &s2, cop), n2 = lpic_bands(LPIC_DATA, 0, &s3, again);

        CHECK(n1 == n2 && memcmp(cop, again, n1 * sizeof cop[0]) == 0);
        CHECK(s2 != 0x1234 && s2 == s3);
    }
    /* a seed of 0 is not stuck */
    {
        uint16_t z = 0, n = lpic_bands(LPIC_DATA, 0, &z, cop);

        CHECK(z != 0 && n > 2);
        CHECK(lpic_bands(LPIC_DATA, 0, &z, again) > 2 && memcmp(cop, again, n * sizeof cop[0]) != 0);
    }
    /* both colours appear */
    {
        int blue = 0, yel = 0;
        uint16_t n = lpic_bands(LPIC_DATA, 0, &seed, cop), i;

        for (i = 0; i < n; i++)
            if ((cop[i] >> 8) == 0x4A) {
                blue += (cop[i] & 0xFF) == LPIC_C_BLUE;
                yel += (cop[i] & 0xFF) == LPIC_C_YELLOW;
            }
        CHECK(blue > 0 && yel > 0);
    }
}

static void test_bands_black(void)
{
    uint16_t cop[LPIC_COP_MAX], seed = 7;

    CHECK(lpic_bands(LPIC_STILL, 0, &seed, cop) == 2);
    CHECK(cop[0] == LPIC_MOVE(LPIC_C_BLACK) && cop[1] == LPIC_HALT);
    CHECK(lpic_bands(LPIC_OFF, 3, &seed, cop) == 2);
    CHECK(cop[0] == LPIC_MOVE(LPIC_C_BLACK) && cop[1] == LPIC_HALT);
    CHECK(seed == 7);
}

static void test_bands_cap(void)
{
    uint16_t cop[LPIC_COP_MAX], seed;
    uint16_t max;

    /* a list that must stop early: at most max entries, the HALT last, the WAIT lines still rising below 312 */
    for (max = 5; max < 60; max++) {
        uint16_t n, i, prev = 0;

        seed = 99;
        n = lpic_bands_max(LPIC_DATA, 0, &seed, cop, max);
        CHECK(n <= max && n >= 2 && cop[n - 1] == LPIC_HALT);
        for (i = 1; i + 1 < n; i += 2) {
            CHECK((cop[i] & 0x8000) && (cop[i] & 0x7FFF) > prev && (cop[i] & 0x7FFF) < LPIC_FRAME_LINES);
            CHECK((cop[i + 1] >> 8) == 0x4A);
            prev = cop[i] & 0x7FFF;
        }
        CHECK(n % 2 == 0);                         /* MOVE, pairs of WAIT MOVE, HALT */
        n = lpic_bands_max(LPIC_LEADIN, 0, &seed, cop, max);
        CHECK(n <= max && cop[n - 1] == LPIC_HALT);
    }
    /* the real cap with the worst case: no list passes it, whatever the seed */
    for (seed = 1; seed < 3000; seed++) {
        uint16_t s = seed, n = lpic_bands(LPIC_DATA, 0, &s, cop);

        CHECK(n <= LPIC_COP_MAX && cop[n - 1] == LPIC_HALT);
    }
}

static void test_pages_ok(void)
{
    uint8_t a[] = {17, 24}, b[] = {18}, c[] = {23}, d[] = {0xFF}, e[] = {1, 2, 20};

    CHECK(lpic_pages_ok(a, 2) == 1);
    CHECK(lpic_pages_ok(b, 1) == 0);
    CHECK(lpic_pages_ok(c, 1) == 0);
    CHECK(lpic_pages_ok(d, 1) == 1);
    CHECK(lpic_pages_ok(e, 3) == 0);
    CHECK(lpic_pages_ok(e, 2) == 1);
    CHECK(lpic_pages_ok(a, 0) == 1);
}

static uint8_t dark_of(void)       /* the first index of the smallest r + g + b, worked out here on its own */
{
    int i, best = 0, low = 99;

    for (i = 0; i < NB_PIC_NCOL; i++) {
        int c = NB_PIC_RGB[i], sum = (c >> 6 & 7) + (c >> 3 & 7) + (c & 7);

        if (sum < low) {
            low = sum;
            best = i;
        }
    }
    return (uint8_t)best;
}

static void test_show_hide(void)
{
    memset(host_l2pal, 0, sizeof host_l2pal);
    memset(host_palx_on, 0, sizeof host_palx_on);
    host_reg[0x70] = 0xFF;
    lpic_show(LPIC_BANK);
    CHECK(host_reg[0x12] == LPIC_BANK);
    CHECK(host_reg[0x69] == 0x80);
    CHECK(host_reg[0x70] == 0);
    CHECK(memcmp(host_l2pal, NB_PIC_RGB, NB_PIC_NCOL * sizeof NB_PIC_RGB[0]) == 0);
    CHECK(host_reg[0x43] == 0x30);       /* the first tilemap palette again, as scr.c leaves it */
    {
        int i, on = 0;

        for (i = 0; i < 256; i++)
            on += host_palx_on[i];
        CHECK(on == 0);                  /* the tilemap palette is not touched */
    }
    lpic_show(LPIC_L2BANK);
    CHECK(host_reg[0x12] == LPIC_L2BANK);
    host_reg[0x4A] = 0x55;
    lpic_hide();
    CHECK(host_reg[0x69] == 0);
    CHECK(host_reg[0x62] == 0);
    CHECK(host_reg[0x4A] == 0);
    CHECK(lpic_present() == 1);
}

/* Layer 2 from its first pixel: no scroll (NR 0x16, NR 0x17, NR 0x71 all 0) and the clip window the whole 256 x 192
 * (NR 0x18 x1 0, x2 255, y1 0, y2 191, from its first value: the index reset through NR 0x1C bit 0) */
static void test_show_scroll_clip(void)
{
    static const uint8_t whole[4] = { 0, 255, 0, 191 };
    uint8_t b;

    for (b = 0; b < 2; b++) {
        host_reg[0x16] = host_reg[0x17] = host_reg[0x71] = 0x55;
        host_nr(0x18, 0x11);                 /* the clip index at 1, as something before may leave it */
        memset(host_l2clip, 0x77, sizeof host_l2clip);
        lpic_show(b ? LPIC_L2BANK : LPIC_BANK);
        CHECK(host_reg[0x16] == 0 && host_reg[0x17] == 0 && host_reg[0x71] == 0);
        CHECK(memcmp(host_l2clip, whole, sizeof whole) == 0);
    }
}

static void test_dark(void)
{
    uint8_t d = lpic_dark();

    CHECK(d == dark_of());
}

static void test_clear_copy(void)
{
    uint8_t done[LPIC_LINES], d = lpic_dark();
    int i, y, x;

    for (y = 0; y < LPIC_LINES; y++)
        for (x = 0; x < 256; x++)
            host_pic[y][x] = (uint8_t)(x + 3 * y + 1);
    memset(host_l2, (uint8_t)(d + 1), sizeof host_l2);
    host_reg[0x57] = 0;
    lpic_clear();
    CHECK(host_reg[0x57] == 73);
    memset(done, 0, sizeof done);
    for (i = 0; i < 96; i++) {
        host_reg[0x57] = 0;
        lpic_copy(lpic_line((uint8_t)i));
        CHECK(host_reg[0x57] == 73);
        done[lpic_line((uint8_t)i)] = 1;
    }
    for (y = 0; y < LPIC_LINES; y++) {
        if (done[y]) {
            CHECK(memcmp(host_l2[y], host_pic[y], 256) == 0);
        } else {
            int bad = 0;

            for (x = 0; x < 256; x++)
                bad += host_l2[y][x] != d;
            CHECK(bad == 0);
        }
    }
    /* the first third whole, then the top four lines of each character row of the second */
    CHECK(done[0] && done[63] && done[64] && done[67] && done[123] && !done[68] && !done[127] && !done[128]);
    for (i = 96; i < LPIC_LINES; i++)
        lpic_copy(lpic_line((uint8_t)i));
    CHECK(memcmp(host_l2, host_pic, sizeof host_l2) == 0);
}

static void test_copper(void)
{
    uint16_t cop[LPIC_COP_MAX], seed = 0x4321, n;

    uint32_t starts;

    memset(host_cop, 0, sizeof host_cop);
    host_nr(0x62, 0xC0);                 /* a copper left running: the first upload stops it first */
    lpic_hide();
    starts = host_cop_starts;
    n = lpic_bands(LPIC_DATA, 0, &seed, cop);
    lpic_copper(cop, n);
    CHECK(host_reg[0x62] == 0xC0);
    CHECK(memcmp(host_cop, cop, n * sizeof cop[0]) == 0);
    CHECK(host_cop_starts == starts + 1);
    CHECK(host_cop_start_ok);            /* the whole list was written before the copper started */
    n = lpic_bands(LPIC_LEADIN, 9, &seed, cop);     /* running: the next list from the start, no stop */
    lpic_copper(cop, n);
    CHECK(host_reg[0x62] == 0xC0);
    CHECK(memcmp(host_cop, cop, n * sizeof cop[0]) == 0);
    CHECK(host_cop_starts == starts + 1);
    n = lpic_bands(LPIC_STILL, 0, &seed, cop);
    lpic_copper(cop, n);
    CHECK(host_cop[0] == LPIC_MOVE(LPIC_C_BLACK) && host_cop[1] == LPIC_HALT);
    lpic_hide();
    CHECK(host_reg[0x62] == 0);
    n = lpic_bands(LPIC_LEADIN, 0, &seed, cop);     /* after lpic_hide: written, then started again */
    lpic_copper(cop, n);
    CHECK(host_cop_starts == starts + 2 && host_cop_start_ok);
    CHECK(memcmp(host_cop, cop, n * sizeof cop[0]) == 0);
    lpic_hide();
}


/* The first frame of the install screen counts the lines shown from 0, whatever an earlier screen left */
static void test_frame_first_counts_from_zero(void)
{
    int y, x, i;

    for (y = 0; y < LPIC_LINES; y++)
        for (x = 0; x < 256; x++)
            host_pic[y][x] = (uint8_t)(x ^ y);
    memset(&launch_lv, 0, sizeof launch_lv);
    lpic_frame(LV_INSTALL, NBB_S_IDLE, 0);
    for (i = 0; i < 3; i++)
        lpic_frame(LV_INSTALL, NBB_S_SAVE, 0);         /* 24 lines shown */
    lpic_end();
    memset(host_l2, 0xAB, sizeof host_l2);
    lpic_frame(LV_INSTALL, NBB_S_SAVE, 0);             /* a first frame that is no lead-in */
    CHECK(memcmp(host_l2[lpic_line(0)], host_pic[lpic_line(0)], 256) == 0);
    CHECK(memcmp(host_l2[lpic_line(7)], host_pic[lpic_line(7)], 256) == 0);
    CHECK(host_l2[lpic_line(8)][0] == 0xAB && host_l2[lpic_line(24)][0] == 0xAB);
    lpic_end();
}

/* The question and NOTHING CHANGED show no Layer 2, on any frame */
static void test_frame_question_no_layer2(void)
{
    memset(&launch_lv, 0, sizeof launch_lv);
    lpic_frame(LV_INSTALL, NBB_S_IDLE, 0);
    CHECK(host_reg[0x69] == 0x80);
    lpic_frame(LV_ASK, NBB_S_IDLE, 0);                  /* not a first frame */
    CHECK(host_reg[0x69] == 0);
    host_reg[0x69] = 0x80;
    lpic_frame(LV_KEPT, NBB_S_IDLE, 0);
    CHECK(host_reg[0x69] == 0);
    host_reg[0x69] = 0x80;
    lpic_frame(LV_ASK, NBB_S_IDLE, 0);
    CHECK(host_reg[0x69] == 0);
    lpic_end();
}

static void splash_fresh(void)
{
    ring_in = ring_out = 0;
    memset((void *)kbd_st, 0, sizeof kbd_st);
    host_mouse_b = 0xFF;
    kbd_flags = KBD_F_NOTES | KBD_F_CLICK;
    host_reg[0x6B] = 0xC0;                              /* the display as scr_init and TRACKS have it */
    host_reg[0x69] = 0;
    host_reg[0x12] = 8;
    host_reg[0x4A] = 0x55;
    host_reg[0x62] = 0xC0;
}

/* No splash but at a release start: nothing changed */
static void test_splash_only_at_a_start(void)
{
    static const uint8_t C[] = { LAUNCH_NONE, LAUNCH_INSTALL, LAUNCH_ASK, 4, 0xFF };
    uint8_t before[256];
    unsigned i;

    for (i = 0; i < sizeof C; i++) {
        splash_fresh();
        memcpy(before, host_reg, sizeof before);
        CHECK(lpic_splash_begin(C[i]) == 0);
        CHECK(memcmp(before, host_reg, sizeof before) == 0);
        CHECK(kbd_flags == (KBD_F_NOTES | KBD_F_CLICK));
    }
}

/* At a start: the picture alone (no tilemap) from its banks, the border black, no notes; 2 s (100 frames), then the
 * tilemap and the notes back, Layer 2 off */
static void test_splash_two_seconds(void)
{
    int f, ok = 1;

    splash_fresh();
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    CHECK(host_reg[0x6B] == 0 && host_reg[0x12] == LPIC_BANK && host_reg[0x69] == 0x80);
    CHECK(host_reg[0x4A] == 0 && host_reg[0x62] == 0);
    CHECK(memcmp(host_l2pal, NB_PIC_RGB, NB_PIC_NCOL * sizeof NB_PIC_RGB[0]) == 0);
    CHECK(kbd_flags == KBD_F_CLICK);
    for (f = 1; f < LPIC_SPLASH_FRAMES; f++)
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0x80 && host_reg[0x6B] == 0;
    CHECK(ok && kbd_flags == KBD_F_CLICK);
    CHECK(lpic_splash_frame() == 0);
    CHECK(host_reg[0x6B] == TM_ON_80X32 && host_reg[0x6B] == 0xC0 && host_reg[0x69] == 0 && host_reg[0x62] == 0);
    CHECK(kbd_flags == (KBD_F_NOTES | KBD_F_CLICK));
    CHECK(LPIC_SPLASH_FRAMES == 100);
}

/* A key ends the picture at once and does nothing else: the screen stays black while it is down, its codes are
 * dropped, the notes come back once it is up */
static void test_splash_key_skips(void)
{
    int f, ok = 1;

    splash_fresh();
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    push(0x83);                                         /* a release (a key held from before): not a skip */
    for (f = 1; f < 10; f++)
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0x80;
    CHECK(ok);
    push(1 << 3 | 0);                                   /* A down (row 1, bit 0) */
    CHECK(lpic_splash_frame() == 1);
    CHECK(host_reg[0x69] == 0 && host_reg[0x6B] == 0 && host_reg[0x4A] == 0 && kbd_flags == KBD_F_CLICK);
    for (f = 0; f < 20; f++)
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0 && kbd_flags == KBD_F_CLICK;
    CHECK(ok && kbd_ui_pop() == 0xFF);
    push(0x80 | 1 << 3 | 0);                            /* A up */
    CHECK(lpic_splash_frame() == 0);
    CHECK(kbd_ui_pop() == 0xFF);
    CHECK(kbd_flags == (KBD_F_NOTES | KBD_F_CLICK) && host_reg[0x6B] == 0xC0 && host_reg[0x69] == 0);
}

/* A key that stays down (or a row that reads held): black for 50 frames at most, then on */
static void test_splash_stuck_key(void)
{
    int f, ok = 1;

    splash_fresh();
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    CHECK(lpic_splash_frame() == 1);
    push(KBD_ROW_B1 << 3 | 4);                         /* a key of NR 0xB1 */
    CHECK(lpic_splash_frame() == 1 && host_reg[0x69] == 0);
    for (f = 1; f < LPIC_SPLASH_WAIT; f++) {
        if (f == 20)
            push(5 << 3 | 2);                          /* another key: dropped */
        ok &= lpic_splash_frame() == 1;
    }
    CHECK(ok && kbd_flags == KBD_F_CLICK);
    CHECK(lpic_splash_frame() == 0);
    CHECK(kbd_ui_pop() == 0xFF);
    CHECK(kbd_flags == (KBD_F_NOTES | KBD_F_CLICK) && host_reg[0x6B] == 0xC0 && host_reg[0x69] == 0);
    CHECK(LPIC_SPLASH_WAIT == 50);
}

/* A key down at the start (the ENTER that started the app in the Browser, its press in the ring from kbd_start): no
 * skip while it stays down, all 100 frames if it is never released; released and pressed again, it skips */
static void test_splash_key_down_at_start(void)
{
    int f, ok = 1;

    splash_fresh();
    push(6 << 3 | 0);                                   /* ENTER down (row 6, bit 0) before the splash */
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    for (f = 1; f < LPIC_SPLASH_FRAMES; f++) {
        if (f == 30)
            push(5 << 3 | 1);                          /* another key pressed while it is down: no skip either */
        if (f == 40)
            push(0x80 | 5 << 3 | 1);
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0x80;
    }
    CHECK(ok);
    CHECK(lpic_splash_frame() == 1 && host_reg[0x69] == 0);   /* 100 frames, then black while ENTER is down */
    push(0x80 | 6 << 3 | 0);
    CHECK(lpic_splash_frame() == 0 && kbd_ui_pop() == 0xFF && kbd_flags == (KBD_F_NOTES | KBD_F_CLICK));

    splash_fresh();
    push(6 << 3 | 0);
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    for (f = 1; f < 10; f++)
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0x80;
    push(0x80 | 6 << 3 | 0);                            /* released */
    for (f = 0; f < 5; f++)
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0x80;
    CHECK(ok);
    push(6 << 3 | 0);                                   /* pressed again: the skip */
    CHECK(lpic_splash_frame() == 1 && host_reg[0x69] == 0);
    push(0x80 | 6 << 3 | 0);
    CHECK(lpic_splash_frame() == 0 && kbd_ui_pop() == 0xFF && kbd_flags == (KBD_F_NOTES | KBD_F_CLICK));

    splash_fresh();                                     /* every key up at the start: the first press skips */
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    push(2 << 3 | 0);
    CHECK(lpic_splash_frame() == 1 && host_reg[0x69] == 0);
}

/* A mouse button ends the picture: bit 0 or 1 of port 0xFADF low; 0xFF (nothing there) and 0x0F (a KS3 without a
 * mouse) are none, nor is the wheel */
static void test_splash_mouse(void)
{
    static const uint8_t NONE[] = { 0xFF, 0x0F, 0x3F, 0xA3 }, BTN[] = { 0xFE, 0xFD, 0x0E, 0x0D, 0xFC };
    unsigned i;
    int ok = 1;

    splash_fresh();
    CHECK(lpic_splash_begin(LAUNCH_START) == 1);
    for (i = 0; i < sizeof NONE; i++) {
        host_mouse_b = NONE[i];
        ok &= lpic_splash_frame() == 1 && host_reg[0x69] == 0x80;
    }
    CHECK(ok);
    for (i = 0; i < sizeof BTN; i++) {
        splash_fresh();
        CHECK(lpic_splash_begin(LAUNCH_START) == 1);
        CHECK(lpic_splash_frame() == 1);
        host_mouse_b = BTN[i];
        CHECK(lpic_splash_frame() == 0);              /* no key down: on at once */
        CHECK(host_reg[0x69] == 0 && host_reg[0x6B] == 0xC0 && kbd_flags == (KBD_F_NOTES | KBD_F_CLICK));
    }
}

int main(void)
{
    RUN(test_line_is_permutation);
    RUN(test_due);
    RUN(test_phase);
    RUN(test_bands_leadin);
    RUN(test_bands_data);
    RUN(test_bands_black);
    RUN(test_bands_cap);
    RUN(test_pages_ok);
    RUN(test_show_hide);
    RUN(test_show_scroll_clip);
    RUN(test_dark);
    RUN(test_clear_copy);
    RUN(test_copper);
    RUN(test_frame_first_counts_from_zero);
    RUN(test_frame_question_no_layer2);
    RUN(test_splash_only_at_a_start);
    RUN(test_splash_two_seconds);
    RUN(test_splash_key_skips);
    RUN(test_splash_stuck_key);
    RUN(test_splash_key_down_at_start);
    RUN(test_splash_mouse);
    T_DONE();
}
