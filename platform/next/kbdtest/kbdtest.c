/* SPDX-License-Identifier: MIT */
/* kbdtest: the keyboard library (common/kbd.asm) under test on the Next.
 *
 * The CTC is never started: each case writes synthetic debounced rows into kbd_st, sets kbd_track, kbd_flags,
 * kbd_base and kbd_keymap, and calls kbd_decode, step by step. Then it checks the events that reached the SLNX
 * event ring (status, note, velocity; not the tick) and the codes in the UI key ring, and kbd_ui_drop.
 * Between cases all keys go up with the flags cleared (any note a key started still gets its note off), the UI
 * ring is drained and kbd_ui_drop is zeroed.
 *
 * The result goes to offset KT_OFF of the mailbox page (mb_open(0), so NR 0x7F names it): the pass count, the
 * fail count and the first failing case (0xFF = none), then the bytes K B D T last. tools/kbdcheck.py reads it
 * from the Pi and knows the cases by these indices: keep its table in step with CASES below.
 * Caps Shift + Space runs mb_close and soft-resets.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdint.h>
#include <stdio.h>
#include "../common/nextreg.h"
#include "../common/kbd.h"
#include "../common/mailbox.h"
#include "../../proto/slnx.h"

#pragma output REGISTER_SP = 0xBFE0

#define KT_OFF 0x1F00               /* past the state block (SLNX_OFF_STATE + SLNX_STATE_MAX = 0xF10) */

typedef struct {
    uint8_t rows[KBD_ROWS];         /* the new debounced rows */
    uint8_t track, flags, base;
    const uint8_t *keymap;
} step_t;

typedef struct {
    const char *name;
    const step_t *steps;
    uint8_t nsteps;
    const uint8_t *ev;              /* 3 bytes per event: status, note, velocity */
    uint8_t nev;
    const uint8_t *ui;              /* the UI codes, in order */
    uint8_t nui;
    uint8_t drop;                   /* kbd_ui_drop at the end */
} case_t;

/* the drum map of the tests: absolute notes (KBD_F_FIXED); Z = 36, Q = 38 */
static const uint8_t DRUM[8 * 5] = {
    0xFF, 36, 0xFF, 0xFF, 0xFF,     /* CAPS Z X C V */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,   /* A S D F G */
    38, 0xFF, 0xFF, 0xFF, 0xFF,     /* Q W E R T */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

#define PIANO kbd_map
#define N     KBD_F_NOTES
#define NF    (KBD_F_NOTES | KBD_F_FIXED)
#define V     KBD_VEL

/* rows 0..9: CS = row 0 bit 0, Z = row 0 bit 1, Q = row 2 bit 0, Enter = row 6 bit 0, Space = row 7 bit 0,
 * SS = row 7 bit 1; row 8 is NR 0xB0 */
#define UP    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define K_Z   {0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define K_Q   {0, 0, 0x01, 0, 0, 0, 0, 0, 0, 0}
#define K_CS  {0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define K_CSZ {0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define K_SS  {0, 0, 0, 0, 0, 0, 0, 0x02, 0, 0}
#define K_SSZ {0x02, 0, 0, 0, 0, 0, 0, 0x02, 0, 0}
#define K_SP  {0, 0, 0, 0, 0, 0, 0, 0x01, 0, 0}
#define K_EN  {0, 0, 0, 0, 0, 0, 0x01, 0, 0, 0}
#define K_B0  {0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0}
#define K_30  {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0, 0, 0, 0}
#define K_33  {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x07, 0, 0, 0}

#define C_Z   0x01                  /* UI codes: row << 3 | bit, 0x80 on release */
#define C_Q   0x10
#define C_CS  0x00
#define C_SS  0x39
#define C_SP  0x38
#define C_EN  0x30
#define C_B0  0x43
#define REL   0x80

static const step_t S_ON_OFF[] = { {K_Z, 0, N, 48, PIANO}, {UP, 0, N, 48, PIANO} };
static const uint8_t E_ON_OFF[] = { 0x90, 48, V, 0x80, 48, V };
static const uint8_t U_Z[] = { C_Z, C_Z | REL };

static const step_t S_OCTAVE[] = { {K_Q, 0, N, 60, PIANO}, {UP, 0, N, 60, PIANO} };
static const uint8_t E_OCTAVE[] = { 0x90, 72, V, 0x80, 72, V };
static const uint8_t U_Q[] = { C_Q, C_Q | REL };

static const step_t S_OFF_OCT[] = { {K_Z, 0, N, 48, PIANO}, {K_Z, 0, N, 60, PIANO}, {UP, 0, N, 60, PIANO} };

static const step_t S_OFF_TRK[] = { {K_Z, 1, N, 48, PIANO}, {K_Z, 2, N, 48, PIANO}, {UP, 2, N, 48, PIANO} };
static const uint8_t E_OFF_TRK[] = { 0x91, 48, V, 0x81, 48, V };

static const step_t S_OFF_MAP[] = { {K_Z, 0, N, 48, PIANO}, {K_Z, 0, NF, 48, DRUM}, {UP, 0, NF, 48, DRUM} };

static const step_t S_CS[] = { {K_CS, 0, N, 48, PIANO}, {K_CSZ, 0, N, 48, PIANO}, {K_CS, 0, N, 48, PIANO},
                               {UP, 0, N, 48, PIANO} };
static const uint8_t U_CS[] = { C_CS, C_Z, C_Z | REL, C_CS | REL };

static const step_t S_SS[] = { {K_SS, 0, N, 48, PIANO}, {K_SSZ, 0, N, 48, PIANO}, {K_SS, 0, N, 48, PIANO},
                               {UP, 0, N, 48, PIANO} };
static const uint8_t U_SS[] = { C_SS, C_Z, C_Z | REL, C_SS | REL };

static const step_t S_NOTES_OFF[] = { {K_Z, 0, 0, 48, PIANO}, {UP, 0, 0, 48, PIANO} };

static const step_t S_FIXED[] = { {K_Q, 0, NF, 60, DRUM}, {UP, 0, NF, 60, DRUM} };
static const uint8_t E_FIXED[] = { 0x90, 38, V, 0x80, 38, V };

static const step_t S_UI[] = { {K_SP, 0, N, 48, PIANO}, {UP, 0, N, 48, PIANO}, {K_EN, 0, N, 48, PIANO},
                               {UP, 0, N, 48, PIANO} };
static const uint8_t U_UI[] = { C_SP, C_SP | REL, C_EN, C_EN | REL };

/* 30 keys down, then 3 more: 33 changes, the last one dropped */
static const step_t S_FULL[] = { {K_30, 0, 0, 48, PIANO}, {K_33, 0, 0, 48, PIANO} };
static const uint8_t U_FULL[] = {
    0, 1, 2, 3, 4, 8, 9, 10, 11, 12, 16, 17, 18, 19, 20, 24, 25, 26, 27, 28,
    32, 33, 34, 35, 36, 40, 41, 42, 43, 44, 48, 49,
};

static const step_t S_EXT[] = { {K_B0, 0, N, 48, PIANO}, {UP, 0, N, 48, PIANO} };
static const uint8_t U_EXT[] = { C_B0, C_B0 | REL };

#define CASE(nm, s, e, u, d) { nm, s, sizeof(s) / sizeof(step_t), e, sizeof(e) / 3, u, sizeof(u), d }
#define CASE_NOEV(nm, s, u, d) { nm, s, sizeof(s) / sizeof(step_t), 0, 0, u, sizeof(u), d }

static const case_t CASES[] = {
    CASE("on_off", S_ON_OFF, E_ON_OFF, U_Z, 0),
    CASE("octave", S_OCTAVE, E_OCTAVE, U_Q, 0),
    CASE("off_after_octave", S_OFF_OCT, E_ON_OFF, U_Z, 0),
    CASE("off_after_track", S_OFF_TRK, E_OFF_TRK, U_Z, 0),
    CASE("off_after_map", S_OFF_MAP, E_ON_OFF, U_Z, 0),
    CASE_NOEV("cs_blocks_on", S_CS, U_CS, 0),
    CASE_NOEV("ss_blocks_on", S_SS, U_SS, 0),
    CASE_NOEV("notes_off_flag", S_NOTES_OFF, U_Z, 0),
    CASE("fixed_map", S_FIXED, E_FIXED, U_Q, 0),
    CASE_NOEV("ui_ring", S_UI, U_UI, 0),
    CASE_NOEV("ui_full", S_FULL, U_FULL, 1),
    CASE_NOEV("extended_rows", S_EXT, U_EXT, 0),
};
#define NCASES (sizeof(CASES) / sizeof(case_t))

static void set_rows(const uint8_t *rows)
{
    uint8_t r;

    for (r = 0; r < KBD_ROWS; r++) {
        kbd_st[2 * r] = rows[r];
        kbd_st[2 * r + 1] = rows[r];
    }
}

/* all keys up with no notes on, the UI ring empty, kbd_ui_drop 0 */
static void reset_keys(void)
{
    static const uint8_t none[KBD_ROWS] = UP;

    set_rows(none);
    kbd_flags = 0;
    kbd_decode();
    while (kbd_ui_pop() != 0xFF)
        ;
    kbd_ui_drop = 0;
}

static uint8_t run_case(const case_t *c)
{
    uint8_t h0 = MB[SLNX_OFF_EV_HEAD], i, j, ok = 1;
    const step_t *s;
    volatile uint8_t *e;

    for (i = 0; i < c->nsteps; i++) {
        s = &c->steps[i];
        set_rows(s->rows);
        kbd_track = s->track;
        kbd_flags = s->flags;
        kbd_base = s->base;
        kbd_keymap = s->keymap;
        kbd_decode();
    }
    if ((uint8_t)(MB[SLNX_OFF_EV_HEAD] - h0) != c->nev)
        ok = 0;
    for (i = 0; ok && i < c->nev; i++) {
        e = MB + SLNX_OFF_EVRING + 4 * (unsigned int)(uint8_t)(h0 + i);
        for (j = 0; j < 3; j++)
            if (e[j] != c->ev[3 * i + j])
                ok = 0;
    }
    for (i = 0; i < c->nui; i++)
        if (kbd_ui_pop() != c->ui[i])
            ok = 0;
    if (kbd_ui_pop() != 0xFF || kbd_ui_drop != c->drop)
        ok = 0;
    reset_keys();
    return ok;
}

int main(void)
{
    uint8_t page, i, ok, pass = 0, fail = 0, first = 0xFF;

    page = mb_open(0);
    if (page == 0xFF) {
        printf("\x16\x01\x01no free 8K page from NextZXOS\n");
        for (;;)
            ;
    }
    MB[KT_OFF] = 0;                 /* no result yet */
    printf("\x16\x01\x01kbdtest  mailbox page %u\n\n", page);
    reset_keys();
    for (i = 0; i < NCASES; i++) {
        ok = run_case(&CASES[i]);
        if (ok) {
            pass++;
        } else {
            fail++;
            if (first == 0xFF)
                first = i;
        }
        printf("%2u %-18s %s\n", i, CASES[i].name, ok ? "ok" : "FAIL");
    }
    MB[KT_OFF + 4] = pass;
    MB[KT_OFF + 5] = fail;
    MB[KT_OFF + 6] = first;
    MB[KT_OFF + 1] = 0x42;          /* B */
    MB[KT_OFF + 2] = 0x44;          /* D */
    MB[KT_OFF + 3] = 0x54;          /* T */
    MB[KT_OFF] = 0x4B;              /* K, last: the result is complete */
    printf("\nKBDT pass %u fail %u first %u\n", pass, fail, first);
    printf("CAPS SHIFT + SPACE = quit\n");

    for (;;) {
        if ((z80_inp(0xFEFE) & 0x01) == 0 && (z80_inp(0x7FFE) & 0x01) == 0) {
            mb_close();
            nr_write(NR_RESET, 0x01);
        }
    }
}
