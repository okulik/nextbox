/* SPDX-License-Identifier: GPL-3.0-only */
/* lkey: see lkey.h; the cells are those of layout.h (LK_*, the keys of ERASE LE_* through keybed.c, the header and
 * the dials of PUNCH LP_*), on the mockup m5-performance.html (screen 3). The tiles, the sub line and the dials are
 * ported from SLOOP ui_layers.c:918 layer_screen_draw (LY_SCALE), the names from params.c N_CHORD, N_SCALE, N_QUANT
 * (gen_ids, SL_IDS_KEY). No apostrophes in this file (z88dk pragma pre-pass).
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
#include "lkey.h"
#include "../proto/sloop_cmd.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#define SL_IDS_KEY                    /* sl_chord_name, sl_scale_name, sl_quant_name: only this file */
#include "sloop_ids.h"

/* The screen bank SB_SONG (screens.h), with savel.c, song.c and the other layers */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

#define K kb_ram

/* The dials (vals.h), as SLOOP ui_layers.c:946: CHORD, SCALE, KEYS, TRANSP, SLC_PARAM of the selected track (SCALE:
 * the Pi sets it on every synth track); the drum track has SCALE only (SLOOP blanks the others) */
static const val_t V_KEY[4] = {
    { VK_PARAM, SL_P_CHORD, 0, 0 },
    { VK_PARAM, SL_P_SCALE, 1, 0 },
    { VK_PARAM, SL_P_QUANT, 2, 0 },
    { VK_PARAM, SL_P_TRANS, 3, 0 },
};
static const val_t V_KEYD[1] = { { VK_PARAM, SL_P_SCALE, 1, 0 } };
static const char *const DLABEL[5] = { "CHORD", "SCALE", "KEYS", "TRANSP", "" };   /* 4: a blank dial */
/* The names of the values of CHORD, SCALE and KEYS (gen_ids from params.c), and their last */
static const char *const *const NAMES[3] = { sl_chord_name, sl_scale_name, sl_quant_name };
static const uint8_t LAST[3] = { SL_P_CHORD_MAX, SL_P_SCALE_MAX, SL_P_QUANT_MAX };
static const char HELP[] = "PRESS A KEY: SET THE KEY  1 0 OCTAVE  ARROWS DIAL  S+K CLOSE";

/* The table of the kind of track (the rule of vals.h) */
static void use(uint8_t drum)
{
    if (drum)
        lp_use(V_KEYD, 1);
    else
        lp_use(V_KEY, 4);
}

/* The name of the value of dial k (0..2) in v, as SLOOP shows it */
static const char *name(const sl_view_t *v, uint8_t k)
{
    uint8_t x = (uint8_t)v->vals[k];

    return lp_pick((const char *const *)lp_pick((const char *const *)NAMES, k), x > lp_at(LAST, k) ? 0 : x);
}

/* Tile i from its code (SLS_KEYC): the root green, in the scale white, out of it G3 (SLOOP G2, too dim on the KS3:
 * spec row 127); its note, or the chord it plays with M (a minor third: SLOOP m, in capitals as the app writes
 * everything) or 5 (POWER); a silent key - (ported from ui_layers.c:925-941) */
static void tile(uint8_t i, uint8_t *style, char *label)
{
    uint8_t c;

    if (!K.v)
        return;                           /* no state: G3, no label */
    c = (uint8_t)K.v->txt[i >= SLS_TXT_LEN][i >= SLS_TXT_LEN ? i - SLS_TXT_LEN : i];
    *style = (c & SLS_KC_ROOT) ? KB_ROOT : (c & SLS_KC_SCALE) ? KB_LIT : KB_GREY;
    if (c == SLS_KC_SILENT) {
        label[0] = 45;                    /* - */
        label[1] = 0;
        return;
    }
    label = kb_note(label, c & SLS_KC_NOTE);
    c &= SLS_KC_KIND;
    if (c) {
        label[0] = c == SLS_KC_M ? 77 : 53;    /* M, 5 */
        label[1] = 0;
    }
}

void lkey_open(void)
{
    lp_open(SCREEN_KEY);
}

void lkey_help(const char *msg)
{
    lp_msg(msg, HELP);
}

void lkey_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t drum = kb_track(v) >> 7, k, j, f, fk;
    const sl_view_t *kv = v && v->view == SLV_KEY ? v : 0;   /* 0: not the state of KEY yet, nothing to show */
    char b[24], t[7], *e;

    use(drum);
    if (full)
        lp_full("KEY", PAL_INV_T(1));
    if (full || drum != K.drum)
        diff = SLD_ALL;
    K.drum = drum;
    /* the keys, the sub line (ui_layers.c:921): KEY: the root and the scale of the song, and the chord of a synth
     * track in chord mode */
    if (diff & SLD_VALS) {
        K.v = kv;
        kb_piano(LK_UPPER_Y, LK_LOWER_Y, tile);
        strcpy(b, "KEY: ");
        if (kv) {
            e = kb_note(b + 5, (uint8_t)kv->vals[4] % 12);
            *e++ = CH_SPACE;
            strcpy(e, name(kv, 1));
            if (kv->vals[0] && !drum) {
                strcpy(b + strlen(b), "  ");
                strcpy(b + strlen(b), name(kv, 0));
            }
        }
        sv_put(LP_SUB_X, LP_SUB_Y, LP_SUB_W, 0, b, PAL_G4);
    }
    /* the dials, the frame on SCALE on the drum track, the others blank there */
    fk = drum ? 1 : app_vals.sel;
    f = lp_frame(fk);
    if (f || (diff & SLD_VALS))
        for (k = 0; k < 4; k++) {
            j = k == 1 || !drum ? k : 4;
            t[0] = 0;
            e = t;
            if (kv && j < 4)
                e = k == 3 ? sh_int(t, kv->vals[3]) : (char *)name(kv, k);
            lp_dial(k, lp_pick(DLABEL, j), e, fk, f);
        }
    if (diff & (SLD_HEAD | SLD_POS))
        lp_head(v);
    lp_tick(HELP);
}

uint8_t lkey_tab_key(act_t a, uint8_t rep)
{
    (void)rep;
    use(kbd_track == SLC_DRUMS);
    return lp_key(a, LET_K);              /* the dials, S+K or BREAK; 1 and 0 main (the octave: the Pi sends the codes
                                           * again) */
}

void lkey_leave(void)
{
    lpunch_leave();
}
