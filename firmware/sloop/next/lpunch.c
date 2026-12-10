/* SPDX-License-Identifier: GPL-3.0-only */
/* lpunch: see lpunch.h; the cells are those of layout.h (LP_*, with LS_* for the transport, the tempo, the track and
 * the dial rows). The tiles, their colours, the sub line and the dials are ported from SLOOP ui_layers.c:725
 * layer_screen_draw (LY_FX), on the cells of the mockup m5-performance.html (screen 1). No apostrophes in this file
 * (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as savel.c): a table of this bank indexed in line, or kept in a local, can make
 * zsdcc take the high byte of its banked address (sym / 256), which z80asm refuses; so the tables are read through
 * lp_at() and lp_pick(), which get them as arguments. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "cards.h"
#include "steps.h"                    /* steps_from: the origin of the layers */
#include "screens.h"                  /* app_link, app_vals */
#include "shared.h"
#include "savel.h"                    /* sv_put, sv_box, sv_span, sv_centred: the same bank */
#include "vals.h"
#include "kbd.h"
#include "lpunch.h"
#include "../proto/sloop_cmd.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"                /* SL_G_FXFADE, SL_G_FILT, SL_G_DUST, SL_G_DUCK, SL_P_TFLT */

/* The screen bank SB_SONG (screens.h), with savel.c and song.c */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

#define CH_PLUS 43
#define CH_DOT  46

/* The variables the layers share. On the Next they are lay_ram (song_ram.asm), LAY_RAM bytes in bank 30: only bank
 * 30 code reads them, and only with the bank mapped. Zero when the app starts. */
typedef struct {
    const char *msg;              /* the message on the help line, while t runs */
    uint8_t t;                    /* its frames left */
    uint8_t fsel;                 /* the dial framed as drawn, 0xFF after a full draw */
    uint8_t dirty;                /* the help line to draw again */
} lay_t;
#ifdef __SDCC
#define LAY_RAM 5                 /* the bytes of lay_ram in song_ram.asm: at least sizeof (lay_t), checked here */
typedef char lay_fits[sizeof(lay_t) <= LAY_RAM ? 1 : -1];
extern lay_t lay_ram;
#define WORK(f)
#else
static lay_t lay_ram;
lp_work_t lp_work;
#define WORK(f) (lp_work.f++)
#endif
#define L lay_ram

/* ported from ui_layers.c:731 PSHORT: the names of the 27 effects, the 16 white keys then the 11 black keys */
static const char *const NAME[27] = {
    "LOOP 4", "LOOP 8", "LOOP16", "LOOP32", "STUTT", "REV", "STOP", "HALF", "LOW", "HIGH", "PHONE", "CRUSH", "ALIAS",
    "GATE", "ECHO", "WOBBLE", "K LOW", "K MID", "K HIGH", "REWIND", "OCT UP", "FLANGE", "PAN", "FREEZE", "LOOP8T",
    "MONO", "FADE",
};
static const char WKEYS[] = "1234QWERASDFZXCV";
static const char BKEYS[] = "567TYUGHJBN";
/* ported from ui_layers.c:727: the sub line from the throws (value 6: bit 0 REV, bit 1 ECHO) */
static const char *const SUB[4] = { "HOLD + KEY", "REV THROW", "ECHO THROW", "REV + ECHO THROW" };
/* The dials (vals.h), as SLOOP ui_layers.c:740: FILTER, DUST, DUCK, TRK FLT; fmt 0 the filter, 1 a percentage */
static const val_t V_PUNCH[4] = {
    { VK_GLOBAL, SL_G_FILT, 0, 0 },
    { VK_GLOBAL, SL_G_DUST, 1, 1 },
    { VK_GLOBAL, SL_G_DUCK, 2, 1 },
    { VK_PARAM, SL_P_TFLT, 3, 0 },
};
static const char *const DLABEL[4] = { "FILTER", "DUST", "DUCK", "TRK FLT" };
static const char HELP[] = "HOLD KEY: PUNCH  TV REV THROW  IV ECHO THROW  ; \" FADE  ARROWS DIAL  S+F CLOSE";

/* ---- tables, text ---- */

uint8_t lp_at(const uint8_t *t, uint8_t i)
{
    return t[i];
}

const char *lp_pick(const char *const *t, uint8_t i)
{
    return t[i];
}

void lp_use(const val_t *t, uint8_t n)
{
    if (app_vals.tab != t || app_vals.n != n)
        vals_set(&app_vals, t, n);
}

/* v as SLOOP shows a filter (ported from params.c:270 param_format F_FILT, without the unit): OFF, LPnn, HPnn */
static char *filt(char *b, int16_t v)
{
    char t[7];

    if (!v) {
        strcpy(b, "OFF");
        return b;
    }
    b[0] = v < 0 ? 76 : 72;               /* L, H */
    b[1] = 80;                            /* P */
    strcpy(b + 2, sh_int(t, v < 0 ? (int16_t)((-v * 100 + 32) / 64) : (int16_t)((v * 100 + 31) / 63)));
    return b;
}

/* ---- the layers: the full draw, the header, a tile, a dial, the help line ---- */

static void style(scr_style_t *s, uint16_t bg, uint16_t ink)
{
    s->bg = bg;
    s->ink = ink;
    s->full = C_WHITE;
    s->mid = C_G4;
    s->dim = C_G2;
}

/* The tiles of the layers (LPT_*, KBT_*) as spans: tile - LPT_BAND, rows y0..y1, pixels x0..x1, colour (as erase.c) */
#define SP(t, y0, y1, x0, x1, c) (uint8_t)((t) - LPT_BAND), (uint8_t)((y0) << 4 | (y1)), (uint8_t)((x0) << 4 | (x1)), c
static const uint8_t SPANS[] = {
    SP(LPT_BAND, 0, 1, 0, 7, ART_DIM),
    SP(LPT_BAND, 2, 7, 0, 7, ART_G1),
    SP(LPT_BAND_W, 0, 1, 0, 7, ART_WHITE),
    SP(LPT_BAND_W, 2, 7, 0, 7, ART_G1),
    SP(LPT_BTL, 0, 0, 0, 7, ART_G2),
    SP(LPT_BTL, 0, 7, 0, 0, ART_G2),
    SP(LPT_BT, 0, 0, 0, 7, ART_G2),
    SP(LPT_BTR, 0, 0, 0, 7, ART_G2),
    SP(LPT_BTR, 0, 7, 7, 7, ART_G2),
    SP(LPT_BL, 0, 7, 0, 0, ART_G2),
    SP(LPT_BR, 0, 7, 7, 7, ART_G2),
    SP(LPT_BBL, 7, 7, 0, 7, ART_G2),
    SP(LPT_BBL, 0, 7, 0, 0, ART_G2),
    SP(LPT_BB, 7, 7, 0, 7, ART_G2),
    SP(LPT_BBR, 7, 7, 0, 7, ART_G2),
    SP(LPT_BBR, 0, 7, 7, 7, ART_G2),
    SP(LPT_PLAY + 2, 1, 6, 4, 7, ART_G3),        /* a G3 square stopped */
    SP(LPT_PLAY + 3, 1, 6, 0, 3, ART_G3),
    SP(LPT_VRULE, 0, 7, 3, 4, ART_G2),
    SP(KBT_BAND, 0, 1, 0, 7, ART_FULL),
    SP(KBT_BAND, 2, 7, 0, 7, ART_G1),
    SP(KBT_BAND_E, 0, 1, 0, 5, ART_FULL),
    SP(KBT_BAND_E, 2, 7, 0, 5, ART_G1),
    SP(KBT_BAND_E, 0, 7, 6, 7, ART_BLACK),
    SP(KBT_EDGE, 0, 7, 6, 7, ART_BLACK),
    SP(KBT_BOT, 6, 7, 0, 7, ART_BLACK),
    SP(KBT_BOT_E, 6, 7, 0, 5, ART_BLACK),
    SP(KBT_BOT_E, 0, 7, 6, 7, ART_BLACK),
    SP(KBT_BTL_B, 0, 1, 1, 7, ART_FULL),
    SP(KBT_BTL_B, 2, 7, 1, 7, ART_BLACK),
    SP(KBT_BTL_B, 0, 7, 0, 0, ART_G2),
    SP(KBT_BT_B, 0, 1, 0, 7, ART_FULL),
    SP(KBT_BT_B, 2, 7, 0, 7, ART_BLACK),
    SP(KBT_BTR_B, 0, 1, 0, 6, ART_FULL),
    SP(KBT_BTR_B, 2, 7, 0, 6, ART_BLACK),
    SP(KBT_BTR_B, 0, 7, 7, 7, ART_G2),
};

/* The tiles of the layers (LPT_*): the n spans of p (SPANS), the transport triangle */
static void art(const uint8_t *p, uint8_t n)
{
    uint8_t y, r, x1;

    memset(scr_tiledef(LPT_BAND), 0, (LPT_TITLE - LPT_BAND) * 32);
    for (; n; n--, p += 4)
        sv_span((uint8_t)(LPT_BAND + p[0]), p[1] >> 4, p[1] & 15, p[2] >> 4, p[2] & 15, p[3]);
    for (y = 0; y < 8; y++) {             /* a white triangle playing (erase.c art) */
        r = y < 4 ? y : (uint8_t)(7 - y);
        x1 = (uint8_t)(5 + (r << 1));
        sv_span(LPT_PLAY, y, y, 4, x1 > 7 ? 7 : x1, ART_WHITE);
        if (x1 > 7)
            sv_span((uint8_t)(LPT_PLAY + 1), y, y, 0, (uint8_t)(x1 - 8), ART_WHITE);
    }
}

void lp_full(const char *title, uint8_t pal)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    uint8_t r[2][10], i, n = (uint8_t)strlen(title);

    WORK(fulls);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    memcpy(t, scr_styles_m2, sizeof t);
    style(&t[PL_BPM], C_G2, C_WHITE);
    style(&t[PL_TILE], C_G1, C_G4);
    style(&t[PL_MUTED], C_G2, C_G3);
    style(&t[PL_BDIM], C_BLACK, C_G2);
    style(&t[PL_DIM], C_G1, C_G2);
    scr_styles(t);
    art(SPANS, sizeof SPANS / 4);
    for (i = 0; i < n; i++)
        scr_glyph_big((uint8_t)(LPT_TITLE + 4 * i), (uint8_t)title[i], ART_FULL, ART_BLACK);
    for (i = 0; i < 4 * n; i++)
        r[(i >> 1) & 1][2 * (i >> 2) + (i & 1)] = (uint8_t)(LPT_TITLE + i);
    scr_tiles(0, 0, r[0], (uint8_t)(2 * n), pal);
    scr_tiles(0, 1, r[1], (uint8_t)(2 * n), pal);
    scr_tfill(0, LP_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_tfill(0, LP_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_text(LS_TRACK_X, LS_TRACK_Y, "TRACK", PAL_G3);
    L.fsel = 0xFF;
    L.dirty = 1;
}

void lp_head(const sl_view_t *v)
{
    uint8_t r[2], play = 0, n, sel = kbd_track & 3;
    int8_t pos = -1;
    char b[12], t[7];

    b[0] = 0;
    if (v) {
        play = (v->flags & SLS_F_PLAYING) != 0;
        sel = v->sel & 3;
        pos = v->trk[sel].pos;
        strcpy(b, sh_int(t, v->bpm < 0 ? 0 : v->bpm > 999 ? 999 : v->bpm));
        strcpy(b + strlen(b), " BPM");
    }
    sv_put(LS_BPM_X, 0, SCR_W - LS_BPM_X, 0, b, PAL_G4);
    r[0] = (uint8_t)(LPT_PLAY + 2 * !play);
    r[1] = (uint8_t)(r[0] + 1);
    scr_tiles_diff(LS_PLAY_X, 0, r, 2, PAL_WHITE);
    b[0] = (char)(CH_1 + sel);
    b[1] = 0;
    sv_put(LS_TTILE_X, LS_TRACK_Y, 3, 1, b, PAL_INV_T(sel));
    if (!play || pos < 0) {
        sv_put(LS_BARBEAT_X, 0, 4, 0, "LOOP", PAL_G3);
        return;
    }
    strcpy(b, sh_int(t, (pos >> 4) + 1));
    n = (uint8_t)strlen(b);
    b[n] = CH_DOT;
    b[n + 1] = (char)(CH_1 + ((pos >> 2) & 3));
    b[n + 2] = 0;
    sv_put(LS_BARBEAT_X, 0, 4, 0, b, PAL_WHITE);
}

void lp_tile(uint8_t x, uint8_t y, uint8_t w, uint8_t band, uint8_t bpal, uint8_t key, uint8_t kpal,
             const char *label, uint8_t pal)
{
    uint8_t r[LP_MTILE_W];

    WORK(tiles);
    memset(r, band, w);
    scr_tiles_diff(x, y, r, w, bpal);
    memset(r, 0, w);
    r[0] = (uint8_t)(key - CH_SPACE);
    scr_tiles_diff(x, y + LP_KEY_DY, r, w, kpal);
    sv_put(x, y + LP_LABEL_DY, w, (uint8_t)((w - strlen(label)) >> 1), label, pal);
    r[0] = 0;
    scr_tiles_diff(x, y + LP_TILE_H - 1, r, w, pal);
}

uint8_t lp_frame(uint8_t sel)
{
    if (sel == L.fsel)
        return 0;
    L.fsel = sel;
    return 1;
}

void lp_dial(uint8_t k, const char *label, const char *value, uint8_t sel, uint8_t frames)
{
    if (frames)
        sv_box(LP_DIAL_CX(k) - 7, LS_DFRAME_Y0, 14, LS_DFRAME_Y1 - LS_DFRAME_Y0 + 1, k == sel);
    sv_centred(LP_DIAL_CX(k), LS_DLABEL_Y, label, PAL_G3);
    sv_centred(LP_DIAL_CX(k), LS_DVALUE_Y, value, k == sel ? PAL_WHITE : PAL_G4);
}

static void line(const char *keys)
{
    L.dirty = 0;
    if (L.t)
        sv_put(0, LP_HELP_Y, SCR_W, 1, L.msg, PAL_MSG);
    else
        sv_put(0, LP_HELP_Y, SCR_W, 1, keys, PAL_HELP);
}

void lp_msg(const char *msg, const char *keys)
{
    L.msg = msg;
    L.t = msg ? LP_HELP_FRAMES : 0;
    line(keys);
}

void lp_tick(const char *keys)
{
    if (L.t && !--L.t)
        L.dirty = 1;
    if (L.dirty)
        line(keys);
}

/* ---- PUNCH ---- */

/* Black tile j (effect 16 + j): its G2 outline, the key letter and the name inside, white while held */
static void btile(uint8_t j, uint8_t held)
{
    uint8_t r[LP_BTILE_W], x = LP_BTILE_X(j), y = LP_TILE_Y(j / 3), pal = held ? PAL_INV_WHITE : PAL_G3, i;
    const char *s = lp_pick(NAME, (uint8_t)(16 + j));

    WORK(tiles);
    memset(r, LPT_BT, LP_BTILE_W);
    r[0] = LPT_BTL;
    r[LP_BTILE_W - 1] = LPT_BTR;
    scr_tiles_diff(x, y, r, LP_BTILE_W, pal);
    memset(r, 0, LP_BTILE_W);
    r[0] = LPT_BL;
    r[LP_BTILE_W - 1] = LPT_BR;
    r[1] = (uint8_t)(lp_at((const uint8_t *)BKEYS, j) - CH_SPACE);
    scr_tiles_diff(x, y + LP_KEY_DY, r, LP_BTILE_W, pal);
    r[1] = 0;
    for (i = (uint8_t)(1 + ((LP_BTILE_W - 2 - strlen(s)) >> 1)); *s; s++, i++)
        r[i] = (uint8_t)(*s - CH_SPACE);
    scr_tiles_diff(x, y + LP_LABEL_DY, r, LP_BTILE_W, pal);
    memset(r, LPT_BB, LP_BTILE_W);
    r[0] = LPT_BBL;
    r[LP_BTILE_W - 1] = LPT_BBR;
    scr_tiles_diff(x, y + LP_TILE_H - 1, r, LP_BTILE_W, pal);
}

/* The 27 tiles, the effect fx held (-1 none) white (SLOOP: no band on it) */
static void tiles(int8_t fx)
{
    uint8_t i, h;

    for (i = 0; i < 16; i++) {
        h = fx == (int8_t)i;
        lp_tile(LP_WTILE_X(i), LP_TILE_Y(i >> 2), LP_WTILE_W, h ? 0 : LPT_BAND, h ? PAL_INV_WHITE : PAL_INV_T(i >> 2),
                lp_at((const uint8_t *)WKEYS, i), h ? PAL_INV_WHITE : PAL_HELP, lp_pick(NAME, i),
                h ? PAL_INV_WHITE : PL_TILE);
    }
    for (i = 0; i < 11; i++)
        btile(i, fx == (int8_t)(16 + i));
}

/* The dials from v (valid: the Pi applied SLV_PUNCH; else the values blank), the frames when frames is set */
static void dials(const sl_view_t *v, uint8_t valid, uint8_t frames)
{
    uint8_t k;
    int16_t x;
    char b[8], t[7];

    for (k = 0; k < 4; k++) {
        b[0] = 0;
        if (valid) {
            x = v->vals[k];
            if (k == 0 || k == 3)
                filt(b, x);
            else
                strcpy(b, sh_int(t, (int16_t)(x * 100 / 127)));
        }
        lp_dial(k, lp_pick(DLABEL, k), b, app_vals.sel, frames);
    }
}

void lp_open(uint8_t scr)
{
    if (!SCREEN_IS_LAYER(app_screen))     /* over another layer: its origin stays (the layers replace each other) */
        steps_from = app_screen;
    app_screen = scr;
}

uint8_t lp_key(act_t a, uint8_t let)
{
    switch (a.k) {
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        vals_walk(&app_vals, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_DIAL_CHANGE:                 /* main sends the sum once a frame (a VK_PARAM: the selected track) */
        vals_step(&app_vals, a.arg, kbd_track, app_link.send);
        return 1;
    case ACT_LAYER:
        if ((uint8_t)a.arg != let)
            return 0;                     /* another layer: main opens it over this one */
        /* fall through: its own S+ key closes the layer, as BREAK */
    case ACT_HOME:
        app_screen = steps_from;
        return 1;
    default:
        return 0;
    }
}

void lpunch_open(void)
{
    lp_open(SCREEN_PUNCH);
}

void lpunch_help(const char *msg)
{
    lp_msg(msg, HELP);
}

void lpunch_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t valid = v && v->view == SLV_PUNCH, f;
    char b[4], t[7];

    lp_use(V_PUNCH, 4);
    if (full) {
        lp_full("PUNCH", PAL_T4);
        scr_tfill(LP_VRULE_X, LP_TILE_Y(0), 1, LP_DRULE_Y - LP_TILE_Y(0), LPT_VRULE, PAL_WHITE);
        scr_text(LP_FADE_X, 0, "FADE", PAL_G3);
        diff = SLD_ALL;
    }
    f = lp_frame(app_vals.sel);
    if (diff & SLD_VALS) {
        tiles(valid ? (int8_t)v->vals[5] : -1);
        sv_put(LP_SUB_X, LP_SUB_Y, LP_SUB_W, 0, lp_pick(SUB, valid ? (uint8_t)(v->vals[6] & 3) : 0), PAL_G4);
        b[0] = 0;
        if (valid)
            strcpy(b, sh_int(t, v->vals[4]));
        sv_put(LP_FADEV_X, 0, 3, 0, b, PAL_WHITE);
    }
    if (f || (diff & SLD_VALS))
        dials(v, valid, f);
    if (diff & (SLD_HEAD | SLD_POS))
        lp_head(v);
    lp_tick(HELP);
}

uint8_t lpunch_tab_key(act_t a, uint8_t rep)
{
    uint8_t b[5] = { SL_G_FXFADE, SLC_MODE_ADD, 0, 0, 0 };

    (void)rep;
    lp_use(V_PUNCH, 4);
    switch (a.k) {
    case ACT_OCT_DN:
    case ACT_OCT_UP:                      /* 1 is a tile here: no octave */
        return 1;
    case ACT_TEMPO:                       /* FADE, in place of the tempo */
        b[2] = (uint8_t)a.arg;
        b[3] = a.arg < 0 ? 0xFF : 0;
        app_link.send(SLC_GLOBAL, b);
        return 1;
    default:                              /* the dials (TRK FLT: the selected track), S+F or BREAK, the rest */
        return lp_key(a, LET_F);
    }
}

void lpunch_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
}
