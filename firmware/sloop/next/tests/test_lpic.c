/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of lpic.c (bank 36: the 48K line order, the stripes and the copper list of the install screen, and the
 * hardware part through the host doubles of scr_host.c: the registers, the Layer 2 palette, the copper, the banks of
 * the picture and of the install buffer). Built with LPIC_PICTURE (app.mk T_FLAGS_lpic). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "nbboot.h"
#include "../launch.h"
#include "../lpic.h"
#include "scr_host.h"
#include "nextbox_pic.h"

/* What lpic_frame reads (launch.c and main.c own them on the Next); test_launch.c tests lpic_frame and lpic_end */
lv_t launch_lv;
uint8_t app_page, app_list_page;
uint8_t mb_bulk[2], mb_file[3];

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
    RUN(test_dark);
    RUN(test_clear_copy);
    RUN(test_copper);
    T_DONE();
}
