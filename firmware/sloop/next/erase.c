/* SPDX-License-Identifier: GPL-3.0-only */
/* erase: see erase.h; the cells are those of layout.h (LE_*, with LS_* for the header and the dials). The marks, the
 * sub line and the dials are ported from SLOOP ui_layers.c:757 layer_screen_draw (LY_ERASE), on the cells of the
 * mockup m3-edit.html. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * As in steps.c, nothing of what is on the screen is copied here but a few bytes (the c_* of er_t): each part is
 * drawn from the state into a row of tiles, and scr_tiles_diff writes the cells of it that differ from the screen.
 *
 * zsdcc and the banked addresses (as notes.c, drums.c): a table of this bank indexed in line, or a string or table
 * of it kept in a local, can make zsdcc take the high byte of its banked address (sym / 256), out of the byte range
 * of z80asm, which warns (and the build fails). So the tables are read through at() and pick(), which get them as
 * arguments, and the sets of keys through bit() and setb(). */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "erase.h"
#include "cards.h"
#include "shared.h"
#include "screens.h"
#include "kbd.h"
#include "steps.h"                    /* steps_from: the origin of both layers */
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_pattern.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#define SL_IDS_LANE_SHORT             /* sl_lane_short: a copy in this bank */
#include "sloop_ids.h"

/* The screen bank SB_LAYERS (screens.h), with steps.c: code and rodata; the variables too (er_t, below) */
#ifdef __SDCC
#pragma codeseg BANK_26
#pragma constseg BANK_26
#endif

#define NONE     ((uint8_t)0xFF)
#define CH_0     48
#define CH_PLUS  43
#define CH_DOT   46

/* The variables. On the Next they are erase_ram (erase_ram.asm), ERASE_RAM bytes in bank 26: only the code of this
 * file reads them, and only with the bank mapped (main maps it before every call here). Zero when the app starts.
 * A set of keys is bit i of byte i / 8: piano key i (it plays kbd_base + i) or pad i (lane i). */
typedef struct {
    uint8_t down[3];              /* the keys whose down went (SLX_NOTE, SLX_LANE), for the track ktrk */
    uint8_t c_down[3];            /* the held keys drawn */
    uint8_t pres[3];              /* the keys whose note or sound is in the pattern (the last pass) */
    uint16_t c_dmute;             /* the mutes drawn (MUTE mode; 0 else) */
    const char *help_msg;
    const char *status_msg;
    uint8_t ktrk;                 /* the track of down */
    uint8_t c_trk, c_drum, c_base, c_ok, c_len, c_mute, c_fsel, c_n, c_sub, c_hk;   /* (draw_full: 10 bytes) */
    uint8_t help_t, help_dirty, shown;
} er_t;
#ifdef __SDCC
#define ERASE_RAM 40              /* the bytes of erase_ram.asm: at least sizeof (er_t), checked here */
typedef char er_fits[sizeof(er_t) <= ERASE_RAM ? 1 : -1];
extern er_t erase_ram;
#define WORK(f)
#define OVER()
#else
static er_t erase_ram;
erase_work_t erase_work;
#define WORK(f) (erase_work.f++)
#define OVER() (erase_work.over = 1)
#endif
#define E erase_ram

static const char NN[] = "C C#D D#E F F#G G#A A#B ";
/* The piano key i (0..23: kbd_map, key i plays kbd_base + i): its letter and UI code (keys.h KC_*, for kbd_held) */
static const char PLET[] = "ZSXDCVGBHNJMQ2W3ER5T6Y7U";
static const uint8_t PCODE[ERASE_NKEYS] = {
    KC_Z, KC_S, KC_X, KC_D, KC_C, KC_V, KC_G, KC_B, KC_H, KC_N, KC_J, KC_M,
    KC_Q, KC_2, KC_W, KC_3, KC_E, KC_R, KC_5, KC_T, KC_6, KC_Y, KC_7, KC_U,
};
/* Semitone s of a row: its white key (0..6), or 0x80 and the white key after it for a black key */
static const uint8_t KPOS[12] = { 0, 0x81, 1, 0x82, 2, 3, 0x84, 4, 0x85, 5, 0x86, 6 };
/* Pad i (lane i): its letter and UI code */
static const char DLET[] = "1234QWERASDFZXCV";
static const uint8_t DCODE[16] = {
    KC_1, KC_2, KC_3, KC_4, KC_Q, KC_W, KC_E, KC_R, KC_A, KC_S, KC_D, KC_F, KC_Z, KC_X, KC_C, KC_V,
};
/* The dials (vals.h): SHIFT, LENGTH, TRANSP, sent by the layer itself (SLE_E_SHIFT + k, one step a key); the drum
 * track has the first two. Their labels and values as SLOOP shows them (ui_layers.c:797-800; 3: none) */
static const val_t V_ER[3] = {
    { VK_LOCAL, SLE_E_SHIFT, 0, 0 },
    { VK_LOCAL, SLE_E_LENGTH, 0, 0 },
    { VK_LOCAL, SLE_E_TRANSP, 0, 0 },
};
static const char *const DLABEL[4] = { "SHIFT", "LENGTH", "TRANSP", "" };
static const char *const DVAL[4] = { "<  >", "", "-  +", "" };
/* The panel of the drum track, rows LE_PANEL_Y(0..8): erase mode, then MUTE mode */
static const char *const PANEL[18] = {
    "ERASE MODE", "", "HOLD A PAD:", "ERASE ITS SOUND", "", "", "ANY KEY OF", "5-8 T-I G-K B-M", "TO MUTE MODE",
    "MUTE MODE", "", "KEYS MUTE AND", "UNMUTE THEIR", "SOUND, LIVE", "", "ANY KEY OF", "5-8 T-I G-K B-M",
    "BACK TO ERASE",
};
static const char *const SUB[4] = { "AS IT PLAYS", "EVERY STEP", "MUTE: KEY = SOUND", "EDIT: UNDO  C+EDIT: REDO" };
static const char *const HELP[3] = {
    "HOLD A KEY: ERASE ITS NOTE  1 0 OCTAVE  ARROWS DIAL  EDIT UNDO  S+E CLOSE",
    "HOLD A PAD: ERASE ITS SOUND  5-8 T-I G-K B-M: MUTE MODE  ARROWS DIAL  S+E CLOSE",
    "KEYS: MUTE/UNMUTE A SOUND  5-8 T-I G-K B-M: ERASE MODE  EDIT UNDO  S+E CLOSE",
};
/* The tiles (erase.h ET_*) as spans: tile - ET_BAND, rows y0..y1, pixels x0..x1 (x1 up to 15: on into the next
 * tile), colour. A black key: a 1-pixel G2 outline, the band inside it. The transport triangle is drawn by art. */
#define SP(t, y0, y1, x0, x1, c) (uint8_t)((t) - ET_BAND), (uint8_t)((y0) << 4 | (y1)), (uint8_t)((x0) << 4 | (x1)), c
static const uint8_t SPANS[] = {
    SP(ET_BAND, 0, 1, 0, 7, ART_RED),
    SP(ET_EDGE(1), 0, 1, 0, 5, ART_RED),
    SP(ET_EDGE(0), 0, 7, 6, 7, ART_BLACK),
    SP(ET_EDGE(1), 0, 7, 6, 7, ART_BLACK),
    SP(ET_BOT, 6, 7, 0, 7, ART_BLACK),
    SP(ET_BOT_EDGE, 6, 7, 0, 5, ART_BLACK),
    SP(ET_BOT_EDGE, 0, 7, 6, 7, ART_BLACK),
    SP(ET_BTL(0), 0, 0, 0, 7, ART_G2),
    SP(ET_BT(0), 0, 0, 0, 7, ART_G2),
    SP(ET_BTR(0), 0, 0, 0, 7, ART_G2),
    SP(ET_BTL(1), 0, 1, 1, 7, ART_RED),
    SP(ET_BT(1), 0, 1, 0, 7, ART_RED),
    SP(ET_BTR(1), 0, 1, 0, 6, ART_RED),
    SP(ET_BTL(0), 0, 7, 0, 0, ART_G2),
    SP(ET_BTL(1), 0, 7, 0, 0, ART_G2),
    SP(ET_BL, 0, 7, 0, 0, ART_G2),
    SP(ET_BBL, 0, 7, 0, 0, ART_G2),
    SP(ET_BTR(0), 0, 7, 7, 7, ART_G2),
    SP(ET_BTR(1), 0, 7, 7, 7, ART_G2),
    SP(ET_BR, 0, 7, 7, 7, ART_G2),
    SP(ET_BBR, 0, 7, 7, 7, ART_G2),
    SP(ET_BBL, 7, 7, 0, 7, ART_G2),
    SP(ET_BB, 7, 7, 0, 7, ART_G2),
    SP(ET_BBR, 7, 7, 0, 7, ART_G2),
    SP(ET_VRULE, 0, 7, 3, 4, ART_G2),
    SP(ET_PLAY + 2, 1, 6, 4, 11, ART_G3),
};

/* ---- tables, sets, text ---- */

static uint8_t at(const uint8_t *t, uint8_t i)
{
    return t[i];
}

static const char *pick(const char *const *t, uint8_t i)
{
    return t[i];
}

static uint8_t bit(const uint8_t *a, uint8_t i)
{
    return (a[i >> 3] >> (i & 7)) & 1;
}

static void setb(uint8_t *a, uint8_t i, uint8_t on)
{
    uint8_t m = (uint8_t)(1 << (i & 7));

    a += i >> 3;
    *a = on ? (uint8_t)(*a | m) : (uint8_t)(*a & ~m);
}

/* s in a field of w cells at (x, y) from cell dx, the rest blank, all in text style pal, in one write: the first
 * cell tile l (0: blank or text), the last tile r (0: blank or text; else the text stops before it), as a row of a
 * key has them (its outline, its edge) */
static void field(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal, uint8_t l, uint8_t r)
{
    uint8_t b[SCR_W];

    memset(b, 0, w);
    b[0] = l;
    for (; *s; s++, dx++) {
        if (dx >= w - (r != 0)) {
            OVER();
            break;
        }
        b[dx] = (uint8_t)(*s - CH_SPACE);
    }
    if (r)
        b[w - 1] = r;
    scr_tiles_diff(x, y, b, w, pal);
}

#define put(x, y, w, dx, s, pal) field(x, y, w, dx, s, pal, 0, 0)

/* s centred in a key of w cells (its edge the last) */
static void key_text(uint8_t x, uint8_t y, uint8_t w, const char *s, uint8_t pal)
{
    field(x, y, w, (uint8_t)((w - 1 - strlen(s)) >> 1), s, pal, 0, ET_EDGE(0));
}

/* s centred on the left edge of column cx, in the 12 cells round it */
static void centred(uint8_t cx, uint8_t y, const char *s, uint8_t pal)
{
    put(cx - 6, y, 12, (uint8_t)(6 - (strlen(s) >> 1)), s, pal);
}

/* v in decimal, with a + when positive and sign is set, into b */
static char *num(char *b, int16_t v, uint8_t sign)
{
    char t[7];

    b[0] = CH_PLUS;
    strcpy(b + (sign && v > 0), sh_int(t, v));
    return b;
}

/* The name of note n (24..119: C1 .. B8) into b, from the names nn (NN): no division (24 of them a full draw) */
static char *note_name(char *b, const uint8_t *nn, uint8_t n)
{
    char *e = b;
    uint8_t o = 0;                    /* the octave + 1 */

    while (n >= 12) {
        n -= 12;
        o++;
    }
    nn += n << 1;
    *e++ = (char)nn[0];
    if (nn[1] != CH_SPACE)
        *e++ = (char)nn[1];
    *e++ = (char)(CH_0 + o - 1);
    *e = 0;
    return b;
}

/* ---- tiles and styles ---- */

/* Pixels x0..x1 of row y of tile t (on into t + 1 from x 8) in colour index c (steps.c hspan) */
static void hspan(uint8_t t, uint8_t y, uint8_t x0, uint8_t x1, uint8_t c)
{
    uint8_t *row = scr_tiledef(t) + (y << 2), *d;

    for (; x0 <= x1; x0++) {
        d = row + ((x0 >> 3) << 5) + ((x0 & 7) >> 1);
        if (!(x0 & 1) && x0 < x1) {
            *d = (uint8_t)(c << 4 | c);
            x0++;
        } else {
            *d = (x0 & 1) ? (uint8_t)((*d & 0xF0) | c) : (uint8_t)((*d & 0x0F) | (c << 4));
        }
    }
}

/* The tiles of the screen (erase.h ET_*): the n spans of p (SPANS), the transport triangle, the title */
static void art(const uint8_t *p, uint8_t n)
{
    uint8_t y, r;

    memset(scr_tiledef(ET_BAND), 0, (ET_TITLE - ET_BAND) * 32);
    for (; n; n--, p += 4)
        for (y = p[1] >> 4; y <= (p[1] & 15); y++)
            hspan((uint8_t)(ET_BAND + p[0]), y, p[2] >> 4, p[2] & 15, p[3]);
    for (y = 0; y < 8; y++) {
        r = y < 4 ? y : 7 - y;            /* a white triangle playing (a G3 square stopped: SPANS) */
        hspan(ET_PLAY, y, 4, (uint8_t)(5 + (r << 1)), ART_WHITE);
    }
    for (y = 0; y < 5; y++)
        scr_glyph_big((uint8_t)(ET_TITLE + 4 * y), (uint8_t)"ERASE"[y], ART_INK, ART_BG);
}

static void style(scr_style_t *s, uint16_t bg, uint16_t ink)
{
    s->bg = bg;
    s->ink = ink;
    s->full = C_WHITE;
    s->mid = C_G4;
    s->dim = C_G2;
}

/* The text styles of the layer (erase.h PE_*): the same on every track */
static void styles(void)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif

    memcpy(t, scr_styles_m2, sizeof t);
    style(&t[PE_OFF], C_G1, C_G3);
    style(&t[PE_ON], C_G1, C_WHITE);
    style(&t[PE_KEY], C_G1, C_G2);
    style(&t[PE_BKEY], C_BLACK, C_G2);
    style(&t[PE_HELD], C_RED, C_BLACK);
    scr_styles(t);
}

/* ---- the keys ---- */

/* Row y of a key (or a frame) of w cells from x: t0, then t1, the last cell t2 (an outline, a band, an edge) */
static void krow(uint8_t x, uint8_t y, uint8_t w, uint8_t t0, uint8_t t1, uint8_t t2, uint8_t pal)
{
    uint8_t r[16];

    memset(r, t1, w);
    r[0] = t0;
    r[w - 1] = t2;
    scr_tiles_diff(x, y, r, w, pal);
}

/* Key i (SLOOP layer_screen_draw LY_ERASE): a note or sound in the pattern white with the red band, a held key red;
 * MUTE mode a muted sound red with OFF, and an unmuted sound in the pattern white, without the band (as SLOOP
 * ui_layers.c LY_ERASE: present is white whatever the mode).
 *   a pad: the band row, the key letter and OFF, the lane short name, the bottom row;
 *   a white key: the band row, the note at the current octave, the key letter, the bottom row;
 *   a black key: the same inside its outline, over the white keys. */
static void key_tile(uint8_t i)
{
    uint8_t held = bit(E.c_down, i), p = bit(E.pres, i), off = 0, x, y, k, ns, ks, r, b;
    char t[5];

    WORK(tiles);
    t[1] = 0;
    if (E.c_drum) {
        x = LE_PAD_X(i);
        y = LE_PAD_Y(i);
        if (E.c_mute) {
            held = off = (uint8_t)((E.c_dmute >> i) & 1);
            b = 0;
        } else {
            b = p && !held;
        }
        ns = held ? PE_HELD : p ? PE_ON : PE_OFF;
        krow(x, y, LE_PAD_W, b ? ET_BAND : 0, b ? ET_BAND : 0, ET_EDGE(b), ns);
        t[0] = (char)at((const uint8_t *)DLET, i);
        put(x, y + LE_NOTE_DY, 1, 0, t, held ? PE_HELD : PE_KEY);
        key_text(x + 1, y + LE_NOTE_DY, LE_PAD_W - 1, off ? "OFF" : "", off ? PAL_REC : ns);
        key_text(x, y + LE_LET_DY, LE_PAD_W, pick(sl_lane_short, i), ns);
        krow(x, y + LE_KEY_H - 1, LE_PAD_W, ET_BOT, ET_BOT, ET_BOT_EDGE, ns);
        return;
    }
    r = i >= 12;
    k = at(KPOS, r ? (uint8_t)(i - 12) : i);
    b = p && !held;
    ns = held ? PE_HELD : p ? PE_ON : PE_OFF;
    ks = held ? PE_HELD : PE_KEY;
    note_name(t, (const uint8_t *)NN, (uint8_t)(E.c_base + i));
    if (!(k & 0x80)) {                    /* a white key */
        x = LE_WKEY_X(k);
        y = LE_WROW_Y(r);
        krow(x, y, LE_WKEY_W, b ? ET_BAND : 0, b ? ET_BAND : 0, ET_EDGE(b), ns);
        key_text(x, y + LE_NOTE_DY, LE_WKEY_W, t, ns);
        t[0] = (char)at((const uint8_t *)PLET, i);
        t[1] = 0;
        field(x, y + LE_LET_DY, LE_WKEY_W, 0, t, ks, 0, ET_EDGE(0));
        krow(x, y + LE_KEY_H - 1, LE_WKEY_W, ET_BOT, ET_BOT, ET_BOT_EDGE, ns);
        return;
    }
    x = LE_BKEY_X(k & 7);                 /* a black key: the text inside its outline */
    y = LE_BROW_Y(r);
    if (!held) {
        ks = PE_BKEY;
        ns = p ? PAL_WHITE : PAL_G3;
    }
    krow(x, y, LE_BKEY_W, ET_BTL(b), ET_BT(b), ET_BTR(b), held ? PE_HELD : PAL_G3);
    field(x, y + LE_NOTE_DY, LE_BKEY_W, 1, t, ns, ET_BL, ET_BR);
    t[0] = (char)at((const uint8_t *)PLET, i);
    t[1] = 0;
    field(x, y + LE_LET_DY, LE_BKEY_W, 1, t, ks, ET_BL, ET_BR);
    krow(x, y + LE_KEY_H - 1, LE_BKEY_W, ET_BBL, ET_BB, ET_BBR, held ? PE_HELD : PAL_G3);
}

/* The keys whose note (synth) or sound (drums) is in the first len steps of the copy of track k (SLOOP: a note of a
 * ST_NOTE step, a lane on), into E.pres */
static void presence(uint8_t k, uint8_t len)
{
    const uint8_t *s = PAT(k) + SLP_STEPS;
    uint8_t j, q, i;

    memset(E.pres, 0, sizeof E.pres);
    for (; len; len--, s += SLP_STEP_LEN) {
        if (E.c_drum) {
            E.pres[0] |= s[SLP_D_ON];
            E.pres[1] |= s[SLP_D_ON + 1];
        } else if (s[SLP_S_TIME] == SLP_ST_NOTE) {
            q = s[SLP_S_N] > 4 ? 4 : s[SLP_S_N];
            for (j = 0; j < q; j++) {
                i = (uint8_t)(s[SLP_S_NOTE + j] - E.c_base);
                if (i < ERASE_NKEYS)
                    setb(E.pres, i, 1);
            }
        }
    }
}

/* UPPER ROW and the octave, LOWER ROW (a synth track); the rule and the panel of the mode (drums) */
static void labels(void)
{
    uint8_t i;
    char b[24];

    if (!E.c_drum) {
        strcpy(b, "UPPER ROW  OCT ");
        num(b + 15, (int16_t)(((int16_t)E.c_base - 48) / 12), 1);
        put(LE_ROWLBL_X, LE_BROW_Y(1), SCR_W - LE_ROWLBL_X, 0, b, PAL_G3);
        put(LE_ROWLBL_X, LE_BROW_Y(0), SCR_W - LE_ROWLBL_X, 0, "LOWER ROW", PAL_G3);
        return;
    }
    scr_tfill(LE_PRULE_X, LE_PAD_Y(0), 1, 4 * LE_KEY_H, ET_VRULE, PAL_WHITE);
    for (i = 0; i < 9; i++)
        put(LE_PANEL_X, LE_PANEL_Y(i), LE_PANEL_W, 0, pick(PANEL, (uint8_t)(9 * E.c_mute + i)),
            i == 0 ? (E.c_mute ? PAL_RED : PAL_WHITE) : i == 7 ? PAL_G4 : PAL_G3);
}

/* ---- the dials ---- */

/* The white frame of a dial, columns x0 .. x0 + 13, rows LS_DFRAME_Y0 .. LS_DFRAME_Y1 (on), or blanks there */
static void frame(uint8_t x0, uint8_t on)
{
    uint8_t y;

    krow(x0, LS_DFRAME_Y0, 14, on ? TL_FRAME_TL : 0, on ? TL_FRAME_T : 0, on ? TL_FRAME_TR : 0, PAL_WHITE);
    for (y = LS_DFRAME_Y0 + 1; y < LS_DFRAME_Y1; y++) {        /* the sides only: the label and value inside */
        krow(x0, y, 1, 0, on ? TL_FRAME_L : 0, on ? TL_FRAME_L : 0, PAL_WHITE);
        krow(x0 + 13, y, 1, 0, on ? TL_FRAME_R : 0, on ? TL_FRAME_R : 0, PAL_WHITE);
    }
    krow(x0, LS_DFRAME_Y1, 14, on ? TL_FRAME_BL : 0, on ? TL_FRAME_B : 0, on ? TL_FRAME_BR : 0, PAL_WHITE);
}

/* The dials, the frame on sel (their frames too when frames is set); a dial the track has not (TRANSP on drums)
 * blank; LENGTH the steps of the track */
static void dials(const sl_view_t *v, uint8_t sel, uint8_t frames)
{
    uint8_t k, j;
    char b[8];

    for (k = 0; k < 3; k++) {
        j = k < E.c_n ? k : 3;
        if (frames)
            frame(LS_DIAL_CX(k) - 7, k == sel && j < 3);
        centred(LS_DIAL_CX(k), LS_DLABEL_Y, pick(DLABEL, j), PAL_G3);
        b[0] = 0;
        if (k == 1 && v)
            num(b, E.c_len, 0);
        centred(LS_DIAL_CX(k), LS_DVALUE_Y, k == 1 ? b : pick(DVAL, j), k == sel ? PAL_WHITE : PAL_G4);
    }
}

/* ---- the header ---- */

static void head(const sl_view_t *v)
{
    uint8_t r[2], play = 0, n;
    int8_t pos = -1;
    char b[12];

    b[0] = 0;
    if (v) {
        play = (v->flags & SLS_F_PLAYING) != 0;
        pos = v->trk[E.c_trk].pos;
        num(b, v->bpm < 0 ? 0 : v->bpm > 999 ? 999 : v->bpm, 0);
        strcpy(b + strlen(b), " BPM");
    }
    put(LS_BPM_X, 0, SCR_W - LS_BPM_X, 0, b, PAL_G4);
    r[0] = (uint8_t)(ET_PLAY + 2 * !play);
    r[1] = (uint8_t)(r[0] + 1);
    scr_tiles_diff(LS_PLAY_X, 0, r, 2, PAL_WHITE);
    if (!play || pos < 0) {
        put(LS_BARBEAT_X, 0, 4, 0, "LOOP", PAL_G3);
        return;
    }
    num(b, (pos >> 4) + 1, 0);
    n = (uint8_t)strlen(b);
    b[n] = CH_DOT;
    b[n + 1] = (char)(CH_1 + ((pos >> 2) & 3));
    b[n + 2] = 0;
    put(LS_BARBEAT_X, 0, 4, 0, b, PAL_WHITE);
}

/* ---- the key-help line ---- */

static void help(void)
{
    E.help_dirty = 0;
    if (!E.shown || E.c_hk > 2)       /* not drawn yet, or gone: nothing over another screen (it waits) */
        return;
    if (E.help_t)
        put(0, LE_HELP_Y, SCR_W, 1, E.help_msg, PAL_MSG);
    else if (E.status_msg)
        put(0, LE_HELP_Y, SCR_W, 1, E.status_msg, PAL_MSG);
    else
        put(0, LE_HELP_Y, SCR_W, 1, pick(HELP, E.c_hk), PAL_HELP);
}

void erase_help(const char *msg)
{
    E.help_msg = msg;
    E.help_t = msg ? ERASE_HELP_FRAMES : 0;
    help();
}

void erase_status(const char *msg)
{
    E.status_msg = msg;
    help();
}

/* ---- the screen ---- */

/* The table of the layer (the rule of vals.h), passed down, not kept in a local (steps.c use): n dials, the frame
 * kept where it fits (a track change from synth to drums takes TRANSP away) */
static void use(vals_t *vl, const val_t *t, uint8_t n)
{
    uint8_t keep;

    if (vl->tab != t || vl->n != n) {
        keep = vl->tab == t ? vl->sel : 0;
        vals_set(vl, t, n);
        if (keep < n)
            vl->sel = keep;
    }
}

/* The switch to the layer (as steps.c draw_full, O1): the clear, the styles, then what never changes */
static void draw_full(void)
{
    uint8_t r[2][10], i;

    WORK(fulls);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    styles();
    E.shown = 1;
    art(SPANS, sizeof SPANS / 4);
    for (i = 0; i < 20; i++)
        r[(i >> 1) & 1][2 * (i >> 2) + (i & 1)] = (uint8_t)(ET_TITLE + i);
    scr_tiles(LS_TITLE_X, 0, r[0], 10, PAL_RED);
    scr_tiles(LS_TITLE_X, 1, r[1], 10, PAL_RED);
    scr_tfill(0, LS_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_tfill(0, LS_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_text(LS_TRACK_X, LS_TRACK_Y, "TRACK", PAL_G3);
    memset(&E.c_trk, NONE, 10);       /* c_trk .. c_hk: nothing drawn */
    E.help_dirty = 1;
}

void erase_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
    E.shown = 0;
}

void erase_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok)
{
    uint8_t sel, drum, mute = 0, len = 0, pass = 0, i;
    uint8_t dn[3] = { 0, 0, 0 };
    uint16_t dmute = 0;
    int16_t sl;
    char b[2];

    sel = v ? v->sel & 3 : kbd_track & 3;
    drum = v ? v->trk[sel].engine == SLS_ENGINE_DRUMS : sel == SLC_DRUMS;
    use(vl, V_ER, drum ? 2 : 3);
    if (full) {
        draw_full();
        diff = SLD_ALL;
    }
    if (E.help_t && !--E.help_t)
        E.help_dirty = 1;
    if (v) {
        ok = (ok >> sel) & 1;
        sl = v->trk[sel].slen;
        len = sl < 0 ? 0 : sl > SLP_NSTEP ? SLP_NSTEP : (uint8_t)sl;
        if (drum && (v->er & SLS_ER_MUTE)) {
            mute = 1;
            dmute = v->dmute;
        }
    } else {
        ok = 0;
    }
    if (E.ktrk == sel)
        memcpy(dn, E.down, sizeof dn);
    if (sel != E.c_trk) {                 /* another track: its pattern, its length, its number */
        E.c_trk = sel;
        diff |= SLD_HEAD | SLD_VALS | SLD_TRK(sel) | SLD_PAT(sel);
        b[0] = (char)(CH_1 + sel);
        b[1] = 0;
        put(LS_TTILE_X, LS_TRACK_Y, 3, 1, b, PAL_INV_T(sel));
    }
    if (drum != E.c_drum) {               /* the kind: the key area once cleared and drawn for it */
        if (!full) {
            scr_fill(0, LE_AREA_Y0, SCR_W, LE_AREA_Y1 - LE_AREA_Y0 + 1, CH_SPACE, PAL_WHITE);
            WORK(areas);
        }
        E.c_drum = drum;
        E.c_base = E.c_mute = NONE;
    }
    if (drum ? mute != E.c_mute : kbd_base != E.c_base) {
        E.c_mute = mute;
        E.c_base = kbd_base;
        labels();
        pass = 2;
    }
    /* the keys: all of them (each writes only what changed) for a new copy, length, track, kind, octave or mode
     * (2: the marks again), and for a key held or let go, or a mute */
    if (ok != E.c_ok || len != E.c_len || (diff & SLD_PAT(sel)))
        pass = 2;
    if (memcmp(dn, E.c_down, sizeof dn) || dmute != E.c_dmute)
        pass |= 1;
    if (pass) {
        if (pass & 2) {
            E.c_ok = ok;
            E.c_len = len;
            presence(sel, ok ? len : 0);
        }
        memcpy(E.c_down, dn, sizeof dn);
        E.c_dmute = dmute;
        for (i = 0; i < (drum ? 16 : ERASE_NKEYS); i++)
            key_tile(i);
    }
    /* the header, the sub line (SLOOP: the mode, or the undo while one is there, ui_layers.c:762-802) */
    if (diff & (SLD_HEAD | SLD_POS))
        head(v);
    i = mute ? 2 : v && (v->undo & 1) ? 3 : v && (v->flags & SLS_F_PLAYING) ? 0 : 1;
    if (i != E.c_sub) {
        E.c_sub = i;
        put(LS_SUB_X, LS_SUB_Y, LS_SUB_W, 0, pick(SUB, i), PAL_G4);
    }
    /* the dials */
    i = vl->sel != E.c_fsel || vl->n != E.c_n;
    E.c_fsel = vl->sel;
    E.c_n = vl->n;
    if (i || (diff & (SLD_TRK(sel) | SLD_VALS)))
        dials(v, vl->sel, i);
    i = drum ? (uint8_t)(1 + mute) : 0;
    if (i != E.c_hk) {
        E.c_hk = i;
        E.help_dirty = 1;
    }
    if (E.help_dirty)
        help();
}

/* ---- the keys ---- */

void erase_open(void)
{
    if (app_screen != SCREEN_STEPS)       /* over STEPS: its origin stays (the layers replace each other) */
        steps_from = app_screen;
    app_screen = SCREEN_ERASE;
    memset(E.down, 0, sizeof E.down);
    E.ktrk = kbd_track;
}

/* The ups of the held keys: all of them (all), or those whose key kbd_held no longer shows (an up code lost).
 * Returns 1 when no key is left down. */
static uint8_t ups(erase_send_t send, uint8_t all)
{
    uint8_t b[5] = { 0, 0, 0, 0, 0 }, i, c, d = E.ktrk == SLC_DRUMS;

    b[0] = d ? SLX_LANE : SLX_NOTE;
    for (i = 0; i < ERASE_NKEYS; i++) {
        if (!bit(E.down, i))
            continue;
        c = d ? at(DCODE, i & 15) : at(PCODE, i);
        if (!all && ((kbd_held(c >> 3) >> (c & 7)) & 1))
            continue;
        b[1] = d ? i : (uint8_t)(kbd_base + i);
        if (send(SLC_ERASE, b))
            setb(E.down, i, 0);
    }
    return !(E.down[0] | E.down[1] | E.down[2]);
}

/* The held keys belong to track: another one forgets them (the Pi let go of them at the track change); then the
 * lost ups */
static void heal(uint8_t track, erase_send_t send)
{
    if (track != E.ktrk) {
        memset(E.down, 0, sizeof E.down);
        E.ktrk = track;
    }
    ups(send, 0);
}

uint8_t erase_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, erase_send_t send)
{
    uint8_t b[5] = { 0, 0, 0, 0, 0 }, drum = track == SLC_DRUMS, i = (uint8_t)a.arg, up = i >> 7;

    heal(track, send);
    i &= 0x7F;
    b[1] = i;
    switch (a.k) {
    case ACT_PIANO:                       /* a synth track: SLX_NOTE of the note the key plays */
        if (drum)
            return 1;
        i = (uint8_t)(i - kbd_base);
        break;
    case ACT_TILE:                        /* the drum track: a pad erases its sound, or mutes it in MUTE mode */
        if (!drum)
            return 1;
        b[0] = SLX_LANE;
        if (!up && (v->er & SLS_ER_MUTE)) {
            b[0] = SLX_MUTE;
            b[2] = 1;
            send(SLC_ERASE, b);
            return 1;
        }
        break;
    case ACT_DOUBLE:                      /* the double block: MUTE mode on or off */
        if (drum && !up) {
            b[0] = SLX_MUTEMODE;
            b[1] = 0;
            b[2] = 1;
            send(SLC_ERASE, b);
        }
        return 1;
    case ACT_OCT_DN:
    case ACT_OCT_UP:                      /* the held notes go up first; if one could not, the octave stays */
        return drum ? 0 : !ups(send, 1);
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        use(vl, V_ER, drum ? 2 : 3);
        vals_walk(vl, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_DIAL_CHANGE:                 /* one step a key, by its sign: the Pi takes -1 or 1 only */
        use(vl, V_ER, drum ? 2 : 3);
        b[0] = (uint8_t)(SLE_E_SHIFT + vl->sel);
        b[1] = SLC_MODE_ADD;
        b[2] = b[3] = a.arg < 0 ? 0xFF : 0;
        b[2] |= 1;
        send(SLC_EDIT, b);
        return 1;
    case ACT_LAYER:
        if (a.arg != LET_E)
            return 0;
        /* fall through: S+E closes the layer, as BREAK */
    case ACT_HOME:
        app_screen = steps_from;
        memset(E.down, 0, sizeof E.down);
        return 1;
    default:
        return 0;
    }
    /* a key: its down once, its up only when its down went */
    if (i < ERASE_NKEYS && bit(E.down, i) == up) {
        b[2] = !up;
        if (send(SLC_ERASE, b))
            setb(E.down, i, !up);
    }
    return 1;
}

/* ---- its row of screen_tab (screens.h) ---- */

void erase_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    heal(kbd_track, app_link.send);
    erase_draw(v, &app_vals, diff, full, app_link.pat_ok);
}

uint8_t erase_tab_key(act_t a, uint8_t rep)
{
    use(&app_vals, V_ER, kbd_track == SLC_DRUMS ? 2 : 3);
    if (rep && a.k == ACT_DIAL_CHANGE && app_vals.sel == 1)
        return 1;                         /* LENGTH: x2 or a half each key, no run of them */
    return erase_key(a, &app_view, &app_vals, kbd_track, app_link.send);
}
