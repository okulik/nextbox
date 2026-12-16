/* SPDX-License-Identifier: GPL-3.0-only */
/* savel: see savel.h; the cells are those of layout.h (LV_*). The tiles, their colours and the sub line are ported
 * from SLOOP ui_layers.c:995 layer_screen_draw (LY_SONG) and its keys from ui_layers.c:369, on the cells of the
 * mockup m4-files.html (screen 1). It also keeps what both screens of the bank share (savel.h, bank 30 only): the
 * key-help line, the header, the title, the text and tile helpers. No apostrophes in this file (z88dk pragma
 * pre-pass).
 *
 * zsdcc and the banked addresses (as erase.c): a table of this bank indexed in line, or kept in a local, can make
 * zsdcc take the high byte of its banked address (sym / 256), which z80asm refuses; so the tables are read through
 * at() and pick(), which get them as arguments. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "savel.h"
#include "song.h"
#include "cards.h"
#include "files.h"
#include "shared.h"
#include "screens.h"
#include "../proto/sloop_cmd.h"

/* The screen bank SB_SONG (screens.h), with song.c: code and rodata; the variables in song_ram.asm (below) */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

#define CH_DASH 45

/* The variables of the bank. On the Next they are song_ram (song_ram.asm), SONG_RAM bytes in bank 30: only the code
 * of savel.c and song.c reads them, and only with the bank mapped (main maps it before every call here). Zero when
 * the app starts. */
typedef struct {
    const char *help_msg;         /* the message on the help line, while help_t runs */
    const char *status_msg;       /* NO PI, or 0 */
    uint8_t help_t, help_dirty;
    uint8_t shown;                /* the screen of the bank on the screen (SCREEN_SAVE, SCREEN_SONG), 0 none */
    uint8_t from;                 /* the screen the layer was opened from: closing goes back there */
    uint8_t again_t;              /* frames left for the second F of AGAIN: NEW SONG, 0 none */
} sv_t;
#ifdef __SDCC
#define SONG_RAM 16               /* the bytes of song_ram.asm: at least sizeof (sv_t), checked here */
typedef char sv_fits[sizeof(sv_t) <= SONG_RAM ? 1 : -1];
extern sv_t song_ram;
#else
static sv_t song_ram;
#endif
#define S song_ram

static const char KEYS[] = "1234QWERASDFZXCV";
/* The labels of the tiles, then that of Z in song mode */
#define LABEL_SONG 16
static const char *const LABEL[17] = {
    "A", "B", "C", "D", "SAVE A", "SAVE B", "SAVE C", "SAVE D", "OPEN", "SAVE", "SAVE AS", "NEW SONG", "LOOP MODE",
    "SONG REC", "", "SONG", "SONG MODE",
};
/* The jobs of the file row A S D F (files.h) */
static const uint8_t JOB[4] = { FJ_OPEN_SCREEN, FJ_SAVE, FJ_SAVEAS_SCREEN, FJ_NEW };
/* The band tiles from SVT_BAND_W_FULL: the colour of the top 2 pixel rows, then of the rest */
static const uint8_t BANDS[14] = {
    ART_WHITE, ART_FULL, ART_WHITE, ART_MID, ART_WHITE, ART_G1, ART_MID, ART_G1, ART_FULL, ART_G1, ART_RED, ART_G1,
    ART_WHITE, ART_G2,
};
/* The panel (rows LV_PANEL_Y(0..12)); the headings in G4 */
static const char *const PANEL[13] = {
    "SECTIONS", "1-4 PLAY A-D", "Q-R SAVE INTO A-D", "", "FILES", "A OPEN  S SAVE", "D SAVE AS", "F NEW SONG", "",
    "SONG", "Z LOOP / SONG", "X SONG REC", "V SONG",
};
static const char HELP_SAVE[] = "1-4 PLAY  Q-R SAVE A-D  A OPEN  S SAVE  D SAVE AS  F NEW  V SONG  S+O CLOSE";
static const char HELP_SONG[] = "ENTER STORE LOOP  1 LOOP/SONG  0 0 LOAD SECTION  SPACE PLAY  BREAK TRACKS";

/* ---- tables, text ---- */

static uint8_t at(const uint8_t *t, uint8_t i)
{
    return t[i];
}

static const char *pick(const char *const *t, uint8_t i)
{
    return t[i];
}

void sv_put(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal)
{
    uint8_t b[SCR_W];

    memset(b, 0, w);
    for (; *s && dx < w; s++, dx++)
        b[dx] = (uint8_t)(*s - CH_SPACE);
    scr_tiles_diff(x, y, b, w, pal);
}

void sv_centred(uint8_t cx, uint8_t y, const char *s, uint8_t pal)
{
    sv_put(cx - 6, y, 12, (uint8_t)(6 - (strlen(s) >> 1)), s, pal);
}

/* ---- tiles ---- */

void sv_span(uint8_t t, uint8_t y0, uint8_t y1, uint8_t x0, uint8_t x1, uint8_t c)
{
    uint8_t *row, *d, x;

    for (; y0 <= y1; y0++) {
        row = scr_tiledef(t) + (y0 << 2);
        for (x = x0; x <= x1; x++) {
            d = row + (x >> 1);
            *d = (x & 1) ? (uint8_t)((*d & 0xF0) | c) : (uint8_t)((*d & 0x0F) | (c << 4));
        }
    }
}

void sv_box(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h, uint8_t on)
{
    uint8_t r[16], y, e;

    r[0] = on ? TL_FRAME_TL : 0;
    memset(r + 1, on ? TL_FRAME_T : 0, w - 2);
    r[w - 1] = on ? TL_FRAME_TR : 0;
    scr_tiles_diff(x0, y0, r, w, PAL_WHITE);
    for (y = y0 + 1; y < y0 + h - 1; y++) {
        e = on ? TL_FRAME_L : 0;
        scr_tiles_diff(x0, y, &e, 1, PAL_WHITE);
        e = on ? TL_FRAME_R : 0;
        scr_tiles_diff(x0 + w - 1, y, &e, 1, PAL_WHITE);
    }
    r[0] = on ? TL_FRAME_BL : 0;
    memset(r + 1, on ? TL_FRAME_B : 0, w - 2);
    r[w - 1] = on ? TL_FRAME_BR : 0;
    scr_tiles_diff(x0, y0 + h - 1, r, w, PAL_WHITE);
}

/* ---- the key-help line, the header ---- */

static void line(void)
{
    S.help_dirty = 0;
    if (!S.shown)                     /* not drawn yet, or gone: nothing over another screen (it waits) */
        return;
    if (S.help_t)
        sv_put(0, LV_HELP_Y, SCR_W, 1, S.help_msg, PAL_MSG);
    else if (S.status_msg)
        sv_put(0, LV_HELP_Y, SCR_W, 1, S.status_msg, PAL_MSG);
    else
        sv_put(0, LV_HELP_Y, SCR_W, 1, S.shown == SCREEN_SAVE ? HELP_SAVE : HELP_SONG, PAL_HELP);
}

void savel_help(const char *msg)
{
    S.help_msg = msg;
    S.help_t = msg ? SAVEL_HELP_FRAMES : 0;
    line();
}

void savel_status(const char *msg)
{
    S.status_msg = msg;
    line();
}

void sv_tick(void)
{
    if (S.help_t && !--S.help_t)
        S.help_dirty = 1;
    if (S.help_dirty)
        line();
}

void sv_full(uint8_t s, const void *t, uint8_t title)
{
    uint8_t r[2][8], i;

    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles((const scr_style_t *)t);
    S.shown = s;
    for (i = 0; i < 4; i++)
        scr_glyph_big((uint8_t)(title + 4 * i), (uint8_t)"SONG"[i], ART_INK, ART_BG);
    for (i = 0; i < 16; i++)
        r[(i >> 1) & 1][2 * (i >> 2) + (i & 1)] = (uint8_t)(title + i);
    scr_tiles(LV_TITLE_X, 0, r[0], 8, PAL_WHITE);
    scr_tiles(LV_TITLE_X, 1, r[1], 8, PAL_WHITE);
    scr_tfill(0, LV_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_tfill(0, LV_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    S.help_dirty = 1;
}

void sv_head(const sl_view_t *v, uint8_t pal)
{
    char b[12], t[7];
    int16_t bpm = v->bpm < 0 ? 0 : v->bpm > 999 ? 999 : v->bpm;
    uint8_t play = (v->flags & SLS_F_PLAYING) != 0;

    strcpy(b, sh_int(t, bpm));
    strcpy(b + strlen(b), " BPM");
    sv_put(LV_BPM_X, 0, SCR_W - LV_BPM_X, 0, b, PAL_G4);
    sv_put(LV_BPM_X, LV_PLAY_Y, SCR_W - LV_BPM_X, 0, play ? "PLAYING" : "STOPPED", play ? pal : PAL_G3);
}

void sv_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
    S.shown = 0;
}

/* ---- the layer ---- */

static void style(scr_style_t *s, uint16_t bg, uint16_t ink, const scr_style_t *r)
{
    s->bg = bg;
    s->ink = ink;
    s->full = r->full;
    s->mid = r->mid;
    s->dim = r->dim;
}

/* The tiles of the layer (SVT_*), defined by each full draw */
static void art(const uint8_t *bands, const uint8_t *keys)
{
    uint8_t i, ink, bg;

    memset(scr_tiledef(SVT_KEY(0)), 0, (SVT_TITLE - SVT_KEY(0)) * 32);
    for (i = 4; i < 16; i++) {
        ink = ART_G2;
        bg = ART_G1;
        if (i == 12) {
            ink = ART_G3;
            bg = ART_G2;
        } else if (i == 14) {
            bg = ART_BLACK;
        }
        scr_glyph_art(SVT_KEY(i), at(keys, i), ink, bg);
    }
    for (i = 0; i < 7; i++, bands += 2) {
        sv_span((uint8_t)(SVT_BAND_W_FULL + i), 0, 1, 0, 7, bands[0]);
        sv_span((uint8_t)(SVT_BAND_W_FULL + i), 2, 7, 0, 7, bands[1]);
    }
    sv_span(SVT_VRULE, 0, 7, 3, 4, ART_G2);
    sv_span(SVT_DOT, 3, 4, 2, 5, ART_INK);
    sv_span(SVT_DOT, 2, 5, 3, 4, ART_INK);
}

/* The full draw: the clear, the styles of the layer, then what never changes */
static void draw_full(const char *const *panel)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    const scr_style_t *r;
    uint8_t k;

    memcpy(t, scr_styles_m2, sizeof t);
    for (k = 0; k < 4; k++) {
        r = &scr_styles_m2[PAL_T(k)];
        style(&t[PV_USED(k)], r->mid, C_BLACK, r);
    }
    r = &scr_styles_m2[PAL_WHITE];
    style(&t[PV_LOOP], C_G2, C_WHITE, r);
    style(&t[PV_LBL], C_G1, C_G4, r);
    style(&t[PV_REC], C_G1, C_RED, r);
    t[PV_FILE].full = SCR_RGB(4, 3, 7);   /* the purple of the file row (154, 108, 255) */
    sv_full(SCREEN_SAVE, t, SVT_TITLE);
    art(BANDS, (const uint8_t *)KEYS);
    scr_tfill(LV_PRULE_X, LV_TILE_Y(0), 1, LV_DRULE_Y - LV_TILE_Y(0), SVT_VRULE, PAL_WHITE);
    for (k = 0; k < 13; k++)
        scr_text(LV_PANEL_X, LV_PANEL_Y(k), pick(panel, k), (k == 0 || k == 4 || k == 9) ? PAL_G4 : PAL_G3);
    sv_centred(LV_DIAL_CX, LS_DLABEL_Y, "SECTION", PAL_G3);
}

/* Tile i from v (SLOOP LY_SONG): its band row, its key letter, its label (from labels: LABEL), a blank row */
static void tile(const sl_view_t *v, uint8_t i, const char *const *labels)
{
    uint8_t r[LV_TILE_W], x = LV_TILE_X(i), y = LV_TILE_Y(i), pal, bpal, band = 0, key = SVT_KEY(i), k = i & 3;
    uint8_t li = i;
    const char *label;

    if (i < 4) {
        key = (uint8_t)(at((const uint8_t *)KEYS, i) - CH_SPACE);
        if (!((v->sec_used >> i) & 1)) {
            pal = PAL_HELP;
            band = SVT_BAND_W_G1;
        } else if (v->sec_live == (int8_t)i) {
            pal = PAL_INV_T(i);
            band = SVT_BAND_W_FULL;
        } else {
            pal = PV_USED(i);
            band = SVT_BAND_W_MID;
        }
        if (v->sec_next != (int8_t)i)
            band = 0;
        bpal = pal;
    } else if (i < 8) {
        pal = PV_LBL;
        bpal = PAL_INV_T(k);              /* for its ramp: the band in the shade of the section */
        band = SVT_BAND_MID;
    } else if (i < 12) {
        pal = bpal = PV_FILE;
        band = SVT_BAND_FULL;
    } else {
        pal = i == 12 ? PV_LOOP : i == 13 ? PV_REC : i == 14 ? PAL_WHITE : PV_LBL;
        bpal = pal;
        if (i == 12 && (v->song & SLS_G_SONGMODE)) {
            li = LABEL_SONG;
            band = SVT_BAND_W_G2;
        } else if (i == 13 && (v->song & SLS_G_SREC)) {
            band = SVT_BAND_RED;
        }
    }
    label = pick(labels, li);
    memset(r, band, LV_TILE_W);
    scr_tiles_diff(x, y, r, LV_TILE_W, bpal);
    memset(r, 0, LV_TILE_W);
    r[0] = key;
    scr_tiles_diff(x, y + LV_KEY_DY, r, LV_TILE_W, pal);
    sv_put(x, y + LV_LABEL_DY, LV_TILE_W, (uint8_t)((LV_TILE_W - strlen(label)) >> 1), label, pal);
    r[0] = 0;
    scr_tiles_diff(x, y + LV_TILE_H - 1, r, LV_TILE_W, pal);
}

/* The sub line (SLOOP: the quick chain from two taps, else the mode) */
static void sub(const sl_view_t *v)
{
    char b[LV_SUB_W + 1];
    uint8_t i, n = v->chain_n;

    if (n >= 2) {
        strcpy(b, "CHAIN");
        if (n > 8)
            n = 8;
        for (i = 0; i < n; i++) {
            b[5 + 2 * i] = CH_SPACE;
            b[6 + 2 * i] = (char)(CH_A + (v->chain[i] & 3));
        }
        b[5 + 2 * n] = 0;
    } else {
        strcpy(b, (v->song & SLS_G_SONGMODE) ? "SONG MODE" : (v->song & SLS_G_SREC) ? "SONG REC" : "PLAY  STORE");
    }
    sv_put(LV_SUB_X, LV_SUB_Y, LV_SUB_W, 0, b, PAL_G4);
}

/* The song name, after the dot while the song has unsaved changes */
static void name(const sl_view_t *v)
{
    uint8_t d = SL_UNSAVED(v) ? SVT_DOT : 0;

    scr_tiles_diff(LV_NAME_X, LV_NAME_Y, &d, 1, PAL_G4);
    sv_put(LV_NAME_X + 2, LV_NAME_Y, LV_NAME_W - 2, 0, files_title, PAL_G4);
    scr_tiles_diff(LV_CNR_X, 0, (const uint8_t *)files_cnr, sizeof files_cnr, PAL_WHITE);   /* SAVING, SAVED */
}

void savel_draw(const sl_view_t *v, sl_diff_t d, uint8_t full)
{
    uint8_t i;
    char b[2];

    if (full) {
        draw_full(PANEL);
        d = SLD_ALL;
    }
    if (S.again_t)
        S.again_t--;
    if (v) {
        if (d & SLD_SONG) {
            for (i = 0; i < 16; i++)
                tile(v, i, LABEL);
            sub(v);
            b[0] = v->sec_live >= 0 && v->sec_live < 4 ? (char)(CH_A + v->sec_live) : (char)CH_DASH;
            b[1] = 0;
            sv_centred(LV_DIAL_CX, LS_DVALUE_Y, b, PAL_WHITE);
        }
        if (d & SLD_HEAD)
            sv_head(v, PAL_WHITE);
        name(v);                          /* each frame: a new name (SAVE AS, OPEN) shows at once */
    }
    sv_tick();
}

/* ---- the keys ---- */

void savel_open(void)
{
    if (app_screen != SCREEN_SAVE)
        S.from = app_screen;
    app_screen = SCREEN_SAVE;
    S.again_t = 0;
}

/* Back to the screen it was opened from: the view leaves SLV_SAVE (main sends it), the Pi plays the chain */
static void shut(void)
{
    app_screen = S.from;
    S.again_t = 0;
}

static void send(uint8_t op, uint8_t a0, uint8_t a1)
{
    uint8_t b[5] = { 0, 0, 0, 0, 0 };

    b[0] = a0;
    b[1] = a1;                            /* SLC_SECTION STORE: a2 0, the SAVE layer keys (sloop_cmd.h) */
    app_link.send(op, b);
}

static void tile_key(uint8_t i)
{
    if (i < 8) {
        send(SLC_SECTION, i < 4 ? SLS_SEC_PLAY : SLS_SEC_STORE, i & 3);
    } else if (i < 12) {
        if (i == 11 && SL_UNSAVED(&app_view) && !S.again_t) {
            savel_help("AGAIN: NEW SONG");
            S.again_t = (uint8_t)(SAVEL_AGAIN_FRAMES + 1);   /* + 1: the draw of this frame counts down once */
            app_again = SAVEL_AGAIN_FRAMES;                  /* no autosave while it asks (files.h) */
            return;
        }
        shut();                          /* then the job, and nothing after it that maps a bank (files.h) */
        app_file(at(JOB, (uint8_t)(i - 8)), 0);
        return;
    } else if (i == 12) {
        send(SLC_SONG, SLG_MODE, 0);
    } else if (i == 13) {
        send(SLC_SONG, SLG_SREC, 0);
    } else if (i == 15) {
        shut();
        song_open();
    }
    S.again_t = 0;                        /* (C does nothing) */
}

/* The screen of the layer of S+ letter let (ACT_LAYER): S, E, F, A, K, G; 0xFF none (O, the layer itself) */
static uint8_t layer_of(uint8_t let)
{
    static const uint8_t LAYER_LET[6] = { LET_S, LET_E, LET_F, LET_A, LET_K, LET_G };
    static const uint8_t LAYER_SCR[6] = {
        SCREEN_STEPS, SCREEN_ERASE, SCREEN_PUNCH, SCREEN_ROLL, SCREEN_KEY, SCREEN_MIX,
    };
    uint8_t i;

    for (i = 0; i < 6; i++)
        if (at(LAYER_LET, i) == let)
            return at(LAYER_SCR, i);
    return 0xFF;
}

uint8_t savel_key(act_t a, uint8_t rep)
{
    (void)rep;
    if (S.again_t && !(a.k == ACT_TILE && ((uint8_t)a.arg & 0x80 || ((uint8_t)a.arg & 15) == 11))) {
        S.again_t = 0;                    /* any other key cancels AGAIN: NEW SONG, and then does its own job */
        app_again = 0;
        savel_help(0);
    }
    switch (a.k) {
    case ACT_TILE:
        if (!((uint8_t)a.arg & 0x80))     /* a release does nothing */
            tile_key((uint8_t)a.arg & 15);
        return 1;
    case ACT_PAGE:
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
    case ACT_DIAL_CHANGE:
        return 1;                         /* the layer owns the knobs and gives them nothing (SLOOP) */
    case ACT_LAYER:                       /* S+O closes it; another layer key closes it, and main opens that layer
                                           * from where it was opened (every S+ layer is built since plan 5a T6) */
        shut();
        /* over that same layer: back to it, as it is (opening it again from itself would make it its own origin,
         * steps_from, and BREAK could never leave it) */
        return a.arg == LET_O || S.from == layer_of(a.arg);
    case ACT_HOME:
        shut();
        return 1;
    default:
        return 0;
    }
}

void savel_leave(void)
{
    sv_leave();
}
