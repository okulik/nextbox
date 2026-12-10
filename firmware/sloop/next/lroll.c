/* SPDX-License-Identifier: GPL-3.0-only */
/* lroll: see lroll.h; the cells are those of layout.h (LK_*, the keys of ERASE LE_* through keybed.c, the header and
 * the dials of PUNCH LP_*), on the mockup m5-performance.html (screen 2). The marks are those of SLOOP
 * ui_layers.c LY_ERASE as erase.c draws them (a note or sound in the pattern), in the track colour, and the held
 * keys white (SLOOP: the keys held light up). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as lpunch.c): the tables of this bank are read through lp_at() and lp_pick(). */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "cards.h"
#include "steps.h"                    /* steps_from: the origin of the layers */
#include "screens.h"                  /* app_link, app_vals */
#include "shared.h"
#include "savel.h"                    /* sv_put: the same bank */
#include "vals.h"
#include "kbd.h"
#include "lpunch.h"                   /* lp_*: the same bank */
#include "keybed.h"
#include "lroll.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_pattern.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#define SL_IDS_LANE_SHORT             /* sl_lane_short: a copy in this bank (the pads) */
#define SL_IDS_ROLL                   /* sl_roll_name: only this file */
#include "sloop_ids.h"

/* The screen bank SB_SONG (screens.h), with savel.c, song.c and the other layers */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

#define NONE ((uint8_t)0xFF)
#define CH_0 48
#define K    kb_ram

/* The UI codes (keys.h KC_*, for kbd_held) of the piano keys (kbd_map order, key i plays kbd_base + i), of the pads
 * (lane i) and of their doubles 5 6 7 8 / T Y U I / G H J K / B N M (lanes 0..14) */
#define C_PAD 24
#define C_DBL 40
#define C_N   55
static const uint8_t CODE[C_N] = {
    KC_Z, KC_S, KC_X, KC_D, KC_C, KC_V, KC_G, KC_B, KC_H, KC_N, KC_J, KC_M,
    KC_Q, KC_2, KC_W, KC_3, KC_E, KC_R, KC_5, KC_T, KC_6, KC_Y, KC_7, KC_U,
    KC_1, KC_2, KC_3, KC_4, KC_Q, KC_W, KC_E, KC_R, KC_A, KC_S, KC_D, KC_F, KC_Z, KC_X, KC_C, KC_V,
    KC_5, KC_6, KC_7, KC_8, KC_T, KC_Y, KC_U, KC_I, KC_G, KC_H, KC_J, KC_K, KC_B, KC_N, KC_M,
};
/* The dial (vals.h), as SLOOP ui_layers.c LY_ARP: RATE, G_ROLL */
static const val_t V_ROLL[1] = { { VK_GLOBAL, SL_G_ROLL, 0, 0 } };
static const char HELP_PAD[] = "HOLD A PAD: ROLL  TV GHOST  IV HARD  ARROWS RATE  S+A CLOSE";
static const char HELP_KEY[] = "HOLD A KEY: ROLL  1 0 OCTAVE  ARROWS RATE  S+A CLOSE";

static void setb(uint8_t *a, uint8_t i)
{
    a[i >> 3] |= (uint8_t)(1 << (i & 7));
}

/* The keys held now (kbd_held) into a: the pads (by their key or its double) or the piano keys */
static void held(uint8_t *a)
{
    uint8_t i, c;

    memset(a, 0, 3);
    for (i = K.drum ? C_PAD : 0; i < (K.drum ? C_N : C_PAD); i++) {
        c = lp_at(CODE, i);
        if ((kbd_held(c >> 3) >> (c & 7)) & 1)
            setb(a, (uint8_t)(i < C_PAD ? i : i < C_DBL ? i - C_PAD : i - C_DBL));
    }
}

/* The keys whose note (synth) or sound (drums) is in the first len steps of the copy of track k (erase.c presence) */
static void presence(uint8_t k, uint8_t len)
{
    const uint8_t *s = PAT(k) + SLP_STEPS;
    uint8_t j, i;

    memset(K.pres, 0, sizeof K.pres);
    for (; len; len--, s += SLP_STEP_LEN) {
        if (K.drum) {
            K.pres[0] |= s[SLP_D_ON];
            K.pres[1] |= s[SLP_D_ON + 1];
        } else if (s[SLP_S_TIME] == SLP_ST_NOTE) {
            for (j = 0; j < s[SLP_S_N] && j < 4; j++) {
                i = (uint8_t)(s[SLP_S_NOTE + j] - K.base);
                if (i < KB_NKEYS)
                    setb(K.pres, i);
            }
        }
    }
}

/* Tile i: held white, else in the pattern white text with the band of the track, else G3; the lane short name, or
 * the note at the octave (C3 .. B8) */
static void tile(uint8_t i, uint8_t *style, char *label)
{
    uint8_t n = (uint8_t)(K.base + i), o = CH_0 - 1;

    *style = kb_bit(K.held, i) ? KB_HELD : kb_bit(K.pres, i) ? (uint8_t)(KB_LIT | KB_BAND(K.trk)) : KB_GREY;
    if (K.drum) {
        strcpy(label, lp_pick(sl_lane_short, i));
        return;
    }
    for (; n >= 12; n -= 12)
        o++;
    label = kb_note(label, n);
    label[0] = (char)o;
    label[1] = 0;
}

void lroll_open(void)
{
    lp_open(SCREEN_ROLL);
}

void lroll_help(const char *msg)
{
    lp_msg(msg, K.drum ? HELP_PAD : HELP_KEY);
}

void lroll_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t sel = kb_track(v), drum = sel >> 7, ok = 0, len = 0, pass = 0, f;
    uint8_t dn[3];
    int16_t sl;
    char b[12];

    sel &= 3;
    lp_use(V_ROLL, 1);
    if (full || drum != K.drum) {         /* the switch, or the other kind: everything changes, drawn anew */
        K.drum = drum;
        lp_full("ROLL", PAL_T4);
        scr_tfill(LK_PRULE_X, LK_RULE_Y0, 1, LE_AREA_Y1 - LK_RULE_Y0, LPT_VRULE, PAL_WHITE);
        scr_text(LK_PANEL_X, LK_NOTE_Y(0), drum ? "HELD PADS REPEAT" : "HELD KEYS REPEAT", PAL_G3);
        scr_text(LK_PANEL_X, LK_NOTE_Y(1), "WHILE PLAYING", PAL_G3);
        scr_text(LP_SUB_X, LP_SUB_Y, "HOLD + KEY", PAL_G4);
        K.trk = NONE;
        diff = SLD_ALL;
    }
    if (v) {
        ok = (app_link.pat_ok >> sel) & 1;
        sl = v->trk[sel].slen;
        len = sl < 0 ? 0 : sl > SLP_NSTEP ? SLP_NSTEP : (uint8_t)sl;
    }
    /* the keys: all of them (each writes only what changed) for a new copy, length, track or octave (the marks
     * again), and for a key held or let go */
    if (sel != K.trk || kbd_base != K.base || ok != K.ok || len != K.len || (((uint8_t)(diff >> 16) >> sel) & 1)) {
        K.trk = sel;
        K.base = kbd_base;
        K.ok = ok;
        K.len = len;
        presence(sel, ok ? len : 0);
        pass = 1;
    }
    held(dn);
    if (pass || memcmp(dn, K.held, sizeof dn)) {
        memcpy(K.held, dn, sizeof dn);
        if (drum)
            kb_pads(tile);
        else
            kb_piano(LK_UPPER_Y, LK_LOWER_Y, tile);
    }
    f = lp_frame(0);
    if (f || (diff & SLD_VALS)) {
        strcpy(b, "RATE ");
        if (v && v->view == SLV_ROLL)
            strcpy(b + 5, lp_pick(sl_roll_name, (uint8_t)v->vals[0] > SL_G_ROLL_MAX ? 0 : (uint8_t)v->vals[0]));
        sv_put(LK_PANEL_X, LK_RATE_Y, LK_PANEL_W, 0, b, PAL_WHITE);
        lp_dial(0, "RATE", b + 5, 0, f);
    }
    if (diff & (SLD_HEAD | SLD_POS))
        lp_head(v);
    lp_tick(drum ? HELP_PAD : HELP_KEY);
}

uint8_t lroll_tab_key(act_t a, uint8_t rep)
{
    (void)rep;
    lp_use(V_ROLL, 1);
    return lp_key(a, LET_A);              /* RATE (one dial: UP and DOWN keep it), S+A or BREAK; 1 and 0 main (the
                                           * octave, the notes follow) */
}

void lroll_leave(void)
{
    lpunch_leave();
}
