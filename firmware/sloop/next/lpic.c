/* SPDX-License-Identifier: GPL-3.0-only */
/* lpic: see lpic.h. Bank 36 (SB_LSCREEN), with the colours of the picture (nextbox_pic.h), the line buffer of the
 * copy (lpic_buf, lpic_ram.asm: 256 bytes in the section of the bank, so in its first page, slot 6) and lpic_run (1
 * while the copper runs a list of lpic_copper; lpic_hide clears it, the bank image starts it at 0). The hardware
 * part writes the registers with the NEXTREG instruction, as scr.c does (ZXN_NEXTREG with a constant, ZXN_NEXTREGA
 * with a value in a register): nr_write holds interrupts off around each write, and a CTC tick that comes then is
 * lost (kbd.h), where the palette and copper loops write hundreds. The copy maps the pages of the picture and of the
 * install buffer into MMU slot 7 in turn, which the IM2 handler leaves alone, so interrupts stay on, and puts page 73,
 * the second half of the bank, back after it. On the host the same code writes host_nr and reads host_page
 * (tests/scr_host.c).
 *
 * The install screen (lpic_frame, lpic_end) keeps its state in lpic_ram.asm too: the lines shown (lpic_n), the phase
 * of the last frame (lpic_last), the place of the lead-in pattern (lpic_off, 0 to 27), the xorshift of the data bands
 * (lpic_seed) and whether the picture may use the install buffer (lpic_ok); the copper list of a frame is built in
 * lpic_cop, 1 KB at a fixed address in page 73 (lpic_ram.asm), not on the small stack. The splash (lpic_splash_begin,
 * lpic_splash_frame) keeps its own there: the frames counted (lpic_sp_n), whether the picture ended (lpic_sp_end),
 * kbd_flags as it was (lpic_sp_flags) and whether a key press may skip it yet (lpic_sp_arm). It reads the mouse
 * buttons port itself (host_mouse_b on the host).
 *
 * zsdcc: the table of the colours is walked by a pointer (a banked address split into bytes is refused by z80asm,
 * docs/next-memory.md); no division or modulo (library code would go resident). No apostrophes in this file (z88dk
 * pragma pre-pass). */
#ifdef __SDCC
#pragma codeseg BANK_36
#pragma constseg BANK_36
#endif
#include <stdint.h>
#include <string.h>
#include "launch.h"
#include "nbboot.h"               /* NBB_S_* */
#include "lpic.h"
#include "mailbox.h"              /* mb_bulk, mb_file */
#include "nextbox_pic.h"          /* after the pragmas: NB_PIC_RGB in this bank */
#include "kbd.h"                  /* the splash: kbd_flags, kbd_st, kbd_ui_pop */
#include "scr.h"                  /* TM_ON_80X32 */

#define LP_HOME   73              /* the page of slot 7 while bank 36 runs: its second half */
#define LP_PAGE_N 6               /* the 8 KB pages of a picture: 3 banks, 32 lines a page */
#define LP_OFF_STEP 5             /* the lead-in moves 5 lines a frame, its pattern 28 lines long */
#define LP_OFF_LEN  28
#define LP_COPY_MAX 8             /* the lines copied in a frame at most */

extern uint8_t app_page, app_list_page;   /* main.c (resident): the mailbox page, the OPEN list page */
#ifdef __SDCC
#include <arch/zxn.h>
#define LP_NR(r, v)  ZXN_NEXTREG(r, v)
#define LP_NRA(r, v) ZXN_NEXTREGA(r, v)
__sfr __banked __at 0xFADF LP_MOUSE_B;    /* the mouse buttons (mouse.h), active low */
__sfr __banked __at 0xFFFD LP_AY_REG;     /* the AY: the register, or with 0xFF AY 1 (Turbosound), both sides on */
__sfr __banked __at 0xBFFD LP_AY_DAT;
#define LP_AY(r, v) do { LP_AY_REG = (r); LP_AY_DAT = (v); } while (0)
#define LP_AY1()    (LP_AY_REG = 0xFF)
extern uint8_t lpic_buf[256], lpic_run;
extern uint8_t lpic_n, lpic_last, lpic_off, lpic_ok;
extern uint8_t lpic_sp_n, lpic_sp_end, lpic_sp_flags, lpic_sp_arm;
extern uint16_t lpic_seed;
extern uint16_t lpic_cop[LPIC_COP_MAX];

static uint8_t *lp_map(uint8_t page)      /* page in MMU slot 7 (0xE000) */
{
    LP_NRA(0x57, page);
    return (uint8_t *)0xE000;
}
#else
void host_nr(uint8_t reg, uint8_t val);
uint8_t *host_page(uint8_t page);
#define LP_NR(r, v)  host_nr(r, v)
#define LP_NRA(r, v) host_nr(r, v)
extern uint8_t host_mouse_b, host_ay[16];
#define LP_MOUSE_B host_mouse_b
#define LP_AY(r, v) host_ay[(r) & 15] = (v)
#define LP_AY1()    ((void)0)
static uint8_t lpic_buf[256], lpic_run;
static uint8_t lpic_n, lpic_last, lpic_off, lpic_ok;
static uint8_t lpic_sp_n, lpic_sp_end, lpic_sp_flags, lpic_sp_arm;
static uint16_t lpic_seed;
static uint16_t lpic_cop[LPIC_COP_MAX];

static uint8_t *lp_map(uint8_t page)
{
    host_nr(0x57, page);
    return host_page(page);
}
#endif

uint8_t lpic_line(uint8_t i)
{
    return (uint8_t)((i & 0xC0) | ((i & 7) << 3) | ((i >> 3) & 7));
}

uint8_t lpic_due(uint8_t pct)
{
    uint16_t n = (uint16_t)((uint16_t)pct * 123 >> 6);

    return n > LPIC_LINES ? LPIC_LINES : (uint8_t)n;
}

uint8_t lpic_phase(uint8_t ui, uint8_t step)
{
    if (ui == LV_ASK || ui == LV_KEPT)
        return LPIC_STILL;
    if (ui != LV_INSTALL)
        return LPIC_OFF;
    if (step == NBB_S_IDLE || step == NBB_S_WAIT || step == NBB_S_CHECK)
        return LPIC_LEADIN;
    if (step >= NBB_S_SEND && step <= NBB_S_COPY)
        return LPIC_DATA;
    return LPIC_STILL;
}

static uint16_t lp_next(uint16_t x)       /* the 16-bit xorshift, shifts 7 9 8 */
{
    x ^= (uint16_t)(x << 7);
    x ^= (uint16_t)(x >> 9);
    x ^= (uint16_t)(x << 8);
    return x;
}

uint16_t lpic_bands_max(uint8_t phase, uint8_t offset, uint16_t *seed, uint16_t *cop, uint16_t max)
{
    uint16_t n = 0, line = 0;
    uint8_t col, len, alt = 0;
    uint16_t x = 0;

    if (phase == LPIC_LEADIN) {
        uint8_t p = offset >= 28 ? 0 : (offset ? (uint8_t)(28 - offset) : 0);    /* the place in the pattern */

        if (p >= 14) {
            col = LPIC_C_CYAN;
            len = (uint8_t)(28 - p);
        } else {
            col = LPIC_C_RED;
            len = (uint8_t)(14 - p);
        }
        alt = 1;
    } else if (phase == LPIC_DATA) {
        x = *seed ? *seed : 1;
        alt = 2;
        col = LPIC_C_BLUE;
        len = 0;
    } else {
        cop[0] = LPIC_MOVE(LPIC_C_BLACK);
        cop[1] = LPIC_HALT;
        return 2;
    }
    for (;;) {
        if (alt == 2) {
            x = lp_next(x);
            len = (uint8_t)((x & 3) + 1);
            x = lp_next(x);
            col = (x & 0x100) ? LPIC_C_YELLOW : LPIC_C_BLUE;
        }
        cop[n++] = LPIC_MOVE(col);
        line += len;
        if (line >= LPIC_FRAME_LINES || n + 3 > max)
            break;
        cop[n++] = LPIC_WAIT(line);
        if (alt == 1) {
            col = col == LPIC_C_RED ? LPIC_C_CYAN : LPIC_C_RED;
            len = 14;
        }
    }
    cop[n++] = LPIC_HALT;
    if (alt == 2)
        *seed = x;
    return n;
}

uint16_t lpic_bands(uint8_t phase, uint8_t offset, uint16_t *seed, uint16_t *cop)
{
    return lpic_bands_max(phase, offset, seed, cop, LPIC_COP_MAX);
}

uint8_t lpic_pages_ok(const uint8_t *pages, uint8_t n)
{
    uint8_t i;

    for (i = 0; i < n; i++)
        if (pages[i] >= 18 && pages[i] <= 23)
            return 0;
    return 1;
}

void lpic_show(uint8_t bank)
{
    const uint16_t *c = NB_PIC_RGB;
    uint16_t i;

    LP_NR(0x70, 0x00);            /* 256 x 192, palette offset 0 */
    LP_NR(0x16, 0x00);            /* no scroll: x, y, and the high bit of x of the wider modes */
    LP_NR(0x17, 0x00);
    LP_NR(0x71, 0x00);
    LP_NR(0x1C, 0x01);            /* the clip window index to x1, then the whole 256 x 192: x1, x2, y1, y2 */
    LP_NR(0x18, 0);
    LP_NR(0x18, 255);
    LP_NR(0x18, 0);
    LP_NR(0x18, 191);
    LP_NRA(0x12, bank);
    LP_NR(0x43, 0x10);            /* the first Layer 2 palette, auto-increment */
    LP_NR(0x40, 0);
    for (i = 0; i < NB_PIC_NCOL; i++, c++) {
        LP_NRA(0x44, (uint8_t)(*c >> 1));         /* RRRGGGBB, then the low blue bit (priority bit 7 clear) */
        LP_NRA(0x44, (uint8_t)(*c & 1));
    }
    LP_NR(0x43, 0x30);            /* the first tilemap palette again, as scr.c leaves it (PAL_CTRL_TM1) */
    LP_NR(0x69, 0x80);            /* Layer 2 on */
}

void lpic_hide(void)
{
    LP_NR(0x69, 0x00);
    LP_NR(0x62, 0x00);            /* the copper stopped */
    lpic_run = 0;
    LP_NR(0x4A, 0x00);            /* the fallback colour black, as the stripes may have left it */
    LP_AY1();
    LP_AY(8, 0);                  /* the tape sound off: tone A silent, every tone and noise off */
    LP_AY(7, 0x3F);
}

static void lp_sound(uint8_t ph)  /* the tape sound of a frame of phase ph (lpic.h LPIC_AY_*) */
{
    uint8_t p;

    if (ph == LPIC_LEADIN)
        p = LPIC_AY_LEAD;
    else if (ph == LPIC_DATA)
        p = (lpic_seed & 1) ? LPIC_AY_ONE : LPIC_AY_ZERO;
    else {
        LP_AY1();
        LP_AY(8, 0);
        return;
    }
    LP_AY1();
    LP_AY(0, p);
    LP_AY(1, 0);
    LP_AY(7, 0x3E);               /* tone A only */
    LP_AY(8, LPIC_AY_VOL);
}

uint8_t lpic_dark(void)
{
    const uint16_t *c = NB_PIC_RGB;
    uint16_t i;
    uint8_t best = 0, low = 0xFF;

    for (i = 0; i < NB_PIC_NCOL; i++, c++) {
        uint8_t sum = (uint8_t)((uint8_t)(*c >> 6 & 7) + (uint8_t)(*c >> 3 & 7) + (uint8_t)(*c & 7));

        if (sum < low) {
            low = sum;
            best = (uint8_t)i;
        }
    }
    return best;
}

void lpic_clear(void)
{
    uint8_t d = lpic_dark(), p;

    for (p = 2 * LPIC_L2BANK; p < 2 * LPIC_L2BANK + LP_PAGE_N; p++)
        memset(lp_map(p), d, 8192);
    LP_NR(0x57, LP_HOME);
}

void lpic_copy(uint8_t y)
{
    uint8_t page = (uint8_t)(y >> 5);
    uint16_t off = (uint16_t)(y & 31) << 8;

    if (y >= LPIC_LINES)
        return;
    memcpy(lpic_buf, lp_map((uint8_t)(2 * LPIC_BANK + page)) + off, 256);
    memcpy(lp_map((uint8_t)(2 * LPIC_L2BANK + page)) + off, lpic_buf, 256);
    LP_NR(0x57, LP_HOME);
}

void lpic_copper(const uint16_t *cop, uint16_t n)
{
    /* index 0. Running: the same mode 11 sets the index only, it does not restart the copper. Not yet: the copper
     * stopped, whatever ran before, so it never starts on a list half written. */
    LP_NR(0x61, 0x00);
    LP_NRA(0x62, lpic_run ? 0xC0 : 0x00);
    for (; n; n--, cop++) {
        LP_NRA(0x60, (uint8_t)(*cop >> 8));
        LP_NRA(0x60, (uint8_t)*cop);
    }
    if (!lpic_run) {
        LP_NR(0x61, 0x00);
        LP_NR(0x62, 0xC0);        /* mode 11 from index 0: the list from its start at each frame */
        lpic_run = 1;
    }
}

uint8_t lpic_present(void)
{
#ifdef LPIC_PICTURE
    return 1;
#else
    return 0;
#endif
}

uint8_t lpic_allowed(void)
{
    return (uint8_t)(lpic_present() && lpic_pages_ok(LV.page, LAUNCH_REL) && lpic_pages_ok(&app_page, 1) &&
                     lpic_pages_ok(&app_list_page, 1) && lpic_pages_ok(mb_bulk, 2) && lpic_pages_ok(mb_file, 3));
}

void lpic_frame(uint8_t ui, uint8_t step, uint8_t pct)
{
    uint8_t ph = lpic_phase(ui, step), due, k;

    if (!LV.shown) {              /* the first frame: from a display as the app leaves it */
        lpic_hide();
        LP_NR(0x15, 0x08);        /* the tilemap over Layer 2, the sprites off */
        lpic_ok = lpic_allowed();
        lpic_last = LPIC_OFF;
        lpic_n = 0;
        lpic_off = 0;
        lpic_seed = 1;
        LV.shown = 1;
    }
    if (ui == LV_ASK || ui == LV_KEPT)
        LP_NR(0x69, 0x00);        /* the question and NOTHING CHANGED: no Layer 2, whatever came before */
    if (ph == LPIC_LEADIN && lpic_last != LPIC_LEADIN) {   /* the first frame of a launch, or a retry */
        lpic_n = 0;
        if (lpic_ok) {
            lpic_clear();
            lpic_show(LPIC_L2BANK);
        }
    }
    if (lpic_ok && ui == LV_INSTALL) {
        if (step == NBB_S_SEND)
            due = lpic_due(pct);
        else if (step >= NBB_S_SAVE && step != NBB_S_FAIL)
            due = LPIC_LINES;     /* whole: COPY counts its own percentage from 0 */
        else
            due = lpic_n;         /* the lead-in (0), a failure (as far as it got) */
        for (k = 0; k < LP_COPY_MAX && lpic_n < due; k++)
            lpic_copy(lpic_line(lpic_n++));
    }
    lpic_copper(lpic_cop, lpic_bands(ph, lpic_off, &lpic_seed, lpic_cop));
    lp_sound(ph);
    if (ph == LPIC_LEADIN) {
        lpic_off += LP_OFF_STEP;
        if (lpic_off >= LP_OFF_LEN)
            lpic_off -= LP_OFF_LEN;
    }
    lpic_last = ph;
}

void lpic_end(void)
{
    lpic_hide();
    LP_NR(0x15, 0x03);            /* the layers as the app sets them: sprites on, over the border */
    LV.shown = 0;
}

static uint8_t lp_keys_up(void)          /* 1 when no key is down: rows 0 to 9 of kbd_st all clear */
{
    uint8_t r;

    for (r = 0; r < KBD_ROWS; r++)
        if (kbd_held(r))
            return 0;
    return 1;
}

uint8_t lpic_splash_begin(uint8_t choose)
{
    if (choose != LAUNCH_START || !lpic_present())
        return 0;
    LP_NR(0x6B, 0x00);            /* the tilemap off: the picture alone */
    lpic_hide();                  /* the border black, the copper stopped */
    lpic_show(LPIC_BANK);         /* the picture banks themselves: nothing copied */
    lpic_sp_flags = kbd_flags;
    kbd_flags &= (uint8_t)~KBD_F_NOTES;     /* a key that skips sends no note */
    lpic_sp_n = 0;
    lpic_sp_end = 0;
    lpic_sp_arm = lp_keys_up();             /* a key still down from the Browser (ENTER) does not skip */
    return 1;
}

uint8_t lpic_splash_frame(void)
{
    uint8_t c, r;

    if (!lpic_sp_end) {
        c = 0;
        while ((r = kbd_ui_pop()) != 0xFF)
            if (!(r & 0x80) && lpic_sp_arm)
                c = 1;            /* a press once every key was up; a release, or a press before, is no skip */
        if (lp_keys_up())
            lpic_sp_arm = 1;
        if (!c && (LP_MOUSE_B & 3) == 3 && ++lpic_sp_n < LPIC_SPLASH_FRAMES)
            return 1;
        lpic_hide();              /* the end: black */
        lpic_sp_end = 1;
        lpic_sp_n = 0;
    }
    c = lp_keys_up();             /* the rows first, then the ring: an up row has its release there */
    while (kbd_ui_pop() != 0xFF)
        ;
    if (!c && lpic_sp_n++ < LPIC_SPLASH_WAIT)
        return 1;
    kbd_flags = lpic_sp_flags;
    LP_NR(0x6B, TM_ON_80X32);
    return 0;
}
