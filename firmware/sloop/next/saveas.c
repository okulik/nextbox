/* SPDX-License-Identifier: GPL-3.0-only */
/* saveas: see saveas.h; the cells are those of layout.h (LA_*, the header LV_*), from the mockup m4-files.html
 * screen 4. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as open.c): no table of this bank is indexed in line or kept in a local; the
 * strings go straight to the calls. */
/* The screen bank SB_OPEN (screens.h), with open.c: code and rodata; the variables in open_ram.asm (saveas_ram).
 * Before the includes: the static functions of fname.h go to the bank too (fname.h); only fn_up and fn_ok. */
#ifdef __SDCC
#pragma codeseg BANK_32
#pragma constseg BANK_32
#endif
#include <stdint.h>
#include <string.h>
#include "saveas.h"
#define FN_OK_ONLY                /* fn_up and fn_ok only (fname.h) */
#include "fname.h"
#include "open.h"
#include "files.h"
#include "scr.h"
#include "layout.h"
#include "cards.h"
#include "launch.h"

#define SD_NAME 1                 /* the parts to draw again */
#define SD_LIST 2
#define CH_Q    63                /* the character ? */

/* The variables of the screen. On the Next they are saveas_ram (open_ram.asm), SAVEAS_RAM bytes in bank 32: only
 * the code of saveas.c reads them, with the bank mapped. Zero when the app starts. The name itself is app_fname
 * (files.h, resident), the field as it is typed: ENTER hands it to the job as it is. */
typedef struct {
    const char *help_msg;         /* the message on the help line, while help_t runs */
    uint8_t help_t, help_dirty;
    uint8_t shown;                /* drawn in full since saveas_open: the help line may draw */
    uint8_t from;                 /* the screen it was opened from: a save that started goes back there */
    uint8_t cur;                  /* the cursor: the characters before it */
    uint8_t ask, ask_t;           /* ENTER AGAIN asked; the frames it waits */
    uint8_t listed;               /* the list read since saveas_open (open_list_step answered 1) */
    uint8_t dirty;                /* SD_* */
    uint8_t typed;                /* a character typed or rubbed out since the field was filled */
    uint8_t sum;                  /* the sum of the 41 bytes of files_title at the fill */
} sa_t;
#ifdef __SDCC
#define SAVEAS_RAM 13             /* the bytes of saveas_ram in open_ram.asm: at least sizeof (sa_t), checked here */
typedef char sa_fits[sizeof(sa_t) <= SAVEAS_RAM ? 1 : -1];
extern sa_t saveas_ram;
#else
static sa_t saveas_ram;
#endif
#define S saveas_ram
#define N app_fname

/* ---- drawing ---- */

/* The key-help line: a message, or the keys */
static void line(void)
{
    S.help_dirty = 0;
    if (!S.shown)
        return;
    if (S.help_t)
        open_field(0, LV_HELP_Y, SCR_W, 1, S.help_msg, PAL_MSG);
    else
        open_field(0, LV_HELP_Y, SCR_W, 1, "TYPE A NAME  DELETE RUB OUT  LEFT RIGHT MOVE  ENTER SAVE  BREAK CANCEL",
                   PAL_HELP);
}

void saveas_help(const char *msg)
{
    S.help_msg = msg;
    S.help_t = msg ? OPEN_HELP_FRAMES : 0;
    line();
}

/* The header (open_top), NAME and the white frame of the field, what ENTER does, the heading of the list */
static void full(void)
{
    open_top("SAVE AS", 7);
    scr_text(1, LA_LABEL_Y, "NAME", PAL_G3);
    scr_tile(1, LA_BOX_Y, TL_FRAME_TL, PAL_WHITE);
    scr_tfill(2, LA_BOX_Y, LA_BOX_X1 - 2, 1, TL_FRAME_T, PAL_WHITE);
    scr_tile(LA_BOX_X1, LA_BOX_Y, TL_FRAME_TR, PAL_WHITE);
    scr_tile(1, LA_NAME_Y, TL_FRAME_L, PAL_WHITE);
    scr_tile(LA_BOX_X1, LA_NAME_Y, TL_FRAME_R, PAL_WHITE);
    scr_tile(1, LA_BOX_Y + 2, TL_FRAME_BL, PAL_WHITE);
    scr_tfill(2, LA_BOX_Y + 2, LA_BOX_X1 - 2, 1, TL_FRAME_B, PAL_WHITE);
    scr_tile(LA_BOX_X1, LA_BOX_Y + 2, TL_FRAME_BR, PAL_WHITE);
    scr_text(1, LA_NOTE_Y, "ENTER SAVES  A NAME ALREADY USED ASKS AGAIN", PAL_G3);
    scr_text(1, LA_HEAD_Y, "SONGS IN THE FOLDER", PAL_G3);
    S.shown = 1;
    S.dirty = SD_NAME | SD_LIST;
    line();
}

/* The name in the field, the cursor a cell in black on white (the character after it, or a blank), the length */
static void field(void)
{
    char b[8];
    uint8_t t = (uint8_t)fn_up(N[S.cur]);

    open_field(2, LA_NAME_Y, LA_BOX_X1 - 2, LA_NAME_X - 2, N, PAL_WHITE);
    t = !t ? 0 : t >= CH_SPACE && t < 127 ? (uint8_t)(t - CH_SPACE) : (uint8_t)(CH_Q - CH_SPACE);
    scr_tiles_diff((uint8_t)(LA_NAME_X + S.cur), LA_NAME_Y, &t, 1, PAL_INV_WHITE);
    open_field(LA_LEN_X, LA_NAME_Y, 6, 0, open_num(b, (int16_t)strlen(N), "/32"), PAL_G3);
}

/* The names underneath (as OPEN lists them, the first LA_LIST_ROWS x LA_LIST_COLS), the open song in G4; READING
 * until the list is read */
static void list(void)
{
    uint8_t i, n = open_list_n(), pal;
    char b[44];

    for (i = 0; i < LA_LIST_ROWS * LA_LIST_COLS; i++) {
        b[0] = 0;
        pal = PAL_G3;
        if (!S.listed) {
            if (!i)
                strcpy(b, "READING");
        } else if (i < n) {
            open_name(b, i);
            if (open_is_open(i))
                pal = PAL_G4;
        } else if (!n && !i) {
            strcpy(b, app_list_page ? "NO SONGS" : "NO MEMORY");   /* no list page: a save needs none */
        }
        open_field((uint8_t)(1 + LA_LIST_W * (i / LA_LIST_ROWS)), (uint8_t)(LA_LIST_Y + i % LA_LIST_ROWS),
                   LA_LIST_W - 1, 0, b, pal);
    }
}

void saveas_draw(const sl_view_t *v, sl_diff_t d, uint8_t full_)
{
    if (full_) {
        full();
        d = SLD_ALL;
    }
    if (!S.listed && !LAUNCH_FILES_RUN && open_list_step()) {   /* not while the files step runs (launch.h) */
        S.listed = 1;
        S.dirty |= SD_LIST;
    }
    if (S.ask_t && !--S.ask_t)
        S.ask = 0;
    if (S.dirty & SD_NAME)
        field();
    if (S.dirty & SD_LIST)
        list();
    S.dirty = 0;
    if (v && (d & SLD_HEAD))
        open_head(v);
    if (S.help_t && !--S.help_t)
        S.help_dirty = 1;
    if (S.help_dirty)
        line();
}

/* ---- the keys ---- */

static uint8_t title_sum(void)
{
    uint8_t i, s = 0;

    for (i = 0; i < sizeof files_title; i++)      /* rotate and add: the order of the characters counts */
        s = (uint8_t)(((s << 1) | (s >> 7)) + (uint8_t)files_title[i]);
    return s;
}

#ifndef __SDCC
void saveas_forget(void)
{
    S.typed = 0;
}
#endif

void saveas_open(void)
{
    uint8_t sum = title_sum();
    uint8_t keep = S.typed && S.sum == sum;

    if (app_screen != SCREEN_SAVEAS)
        S.from = app_screen;
    app_screen = SCREEN_SAVEAS;
    if (!keep) {                                  /* else the name typed before BREAK, for the same song */
        memcpy(N, files_title, FN_MAX);           /* the current name: its first 32 (files_title is zero padded) */
        N[FN_MAX] = 0;
        S.cur = (uint8_t)strlen(N);
        S.sum = sum;
        S.typed = 0;
    }
    S.ask = S.ask_t = S.help_t = S.shown = S.listed = 0;
    open_list_start();
}

/* ENTER: NAME?, or the job (files.c checks the folder: FR_EXISTS when another file has the name, no case); the
 * question again within 3 s replaces it. Nothing maps a bank before app_file (files.h); after it only this screen
 * changes */
static void enter(uint8_t asked)
{
    uint8_t r;

    if (!fn_ok(N)) {
        saveas_help("NAME?");
        return;
    }
    r = app_file(asked ? FJ_SAVEAS_FORCE : FJ_SAVEAS, 0);
    if (r == FR_STARTED) {
        app_screen = S.from;
        S.typed = 0;
    } else if (r == FR_EXISTS) {
        S.ask = 1;
        S.ask_t = OPEN_AGAIN_FRAMES;
        app_again = OPEN_AGAIN_FRAMES;            /* no autosave while it asks */
        saveas_help("ENTER AGAIN: REPLACE");
    }
}

uint8_t saveas_key(act_t a, uint8_t rep)
{
    uint8_t asked = S.ask, i;

    (void)rep;
    S.ask = 0;                                    /* any other key between: the question goes */
    S.ask_t = 0;
    switch (a.k) {
    case ACT_CHAR:                                /* at the cursor, up to 32 (keys.c gives only the characters */
        i = (uint8_t)strlen(N);                   /* of a name) */
        if (i < FN_MAX) {
            for (i++; i > S.cur; i--)             /* the NUL too */
                N[i] = N[i - 1];
            N[S.cur++] = (char)a.arg;
        }
        break;
    case ACT_CLEAR:                               /* DELETE (SR_DELTAP): the character before the cursor */
        if (S.cur)
            for (i = --S.cur; N[i]; i++)
                N[i] = N[i + 1];
        break;
    case ACT_DIAL_CHANGE:                         /* LEFT, RIGHT (C+ too) */
        if (a.arg < 0) {
            if (S.cur)
                S.cur--;
        } else if (N[S.cur]) {
            S.cur++;
        }
        break;
    case ACT_REC:                                 /* ENTER */
        enter(asked);
        break;
    case ACT_HOME:                                /* BREAK: the song keeps its name; one level up, the SAVE layer */
        app_screen = SCREEN_SAVE;
        break;
    case ACT_PLAY:
    case ACT_UNDO:
    case ACT_REDO:
        return 0;
    default:
        break;                                    /* taken: nothing (comma, the tempo keys, UP, DOWN, the rest) */
    }
    if (a.k == ACT_CHAR || a.k == ACT_CLEAR)
        S.typed = 1;
    S.dirty |= SD_NAME;
    return 1;
}
