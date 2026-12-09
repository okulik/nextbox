/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of steps.c (the SEQ layer, STEPS) through the host screen (scr_host.c): what it puts where (layout.h
 * LS_*), in which tile and text style, from the state and the pattern copy PAT(sel); the keys of the layer; that a
 * small change writes only the cells that changed (O1); and the work of a full draw. Built with vals.c, names.c,
 * shared.c, and applink.c, hold.c and bulk.c for the DELETE tap. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../steps.h"
#include "../cards.h"
#include "../layout.h"
#include "../shared.h"
#include "../applink.h"
#include "../screens.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_pattern.h"
#include "sloop_ids.h"

#define DRUMS 3                           /* the drum track */

/* What kbd.asm and cards.c own on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track;
uint8_t app_screen;
/* What main.c owns on the Next (screens.h): what the adapters of steps.c read */
sl_view_t app_view;
vals_t app_vals;
al_t app_link;

static uint8_t ops[64], args[64][5];
static int n_ops;

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (n_ops < 64) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

static const char KEYS[] = "1234QWERASDFZXCV";

/* The SEQ layer applied on track trk of length len, stopped, nothing held, an empty pattern copy */
static sl_view_t stepv(uint8_t trk, int16_t len)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].level = 100;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.trk[trk].slen = len;
    v.sel = trk;
    v.view = SLV_STEPS;
    v.held_step = 0xFF;
    v.vals[1] = 2;                    /* DIV 1/16 */
    v.vals[2] = 50;
    v.vals[3] = len;
    memset(PAT(trk), 0, SLP_IMAGE_MAX);
    PAT(trk)[SLP_TRACK] = trk;
    PAT(trk)[SLP_LEN] = (uint8_t)len;
    if (trk == DRUMS)
        PAT(trk)[SLP_FLAGS] = SLP_F_DRUMS;
    for (k = 0; k < SLP_NLOCK; k++)
        PAT(trk)[SLP_LOCKS + 4 * k] = SLP_LOCK_FREE;
    return v;
}

static uint8_t *step(uint8_t trk, uint8_t j)
{
    return PAT(trk) + SLP_STEPS + SLP_STEP_LEN * j;
}

static void note(uint8_t trk, uint8_t j, uint8_t n, uint8_t lv)
{
    uint8_t *s = step(trk, j);

    s[SLP_S_NOTE] = n;
    s[SLP_S_N] = 1;
    s[SLP_S_TIME] = SLP_ST_NOTE;
    s[SLP_S_VEL] = 100;
    s[SLP_S_LVL] = lv;
}

static void hit(uint8_t j, uint8_t lane, uint8_t lv)
{
    uint8_t *s = step(DRUMS, j);

    s[SLP_D_ON + (lane >> 3)] |= (uint8_t)(1 << (lane & 7));
    s[SLP_D_LVL + (lane >> 2)] |= (uint8_t)(lv << (2 * (lane & 3)));
}

static vals_t vl;

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&vl, 0, sizeof vl);
    memset((void *)kbd_st, 0, sizeof kbd_st);
    app_screen = SCREEN_STEPS;
    steps_page = 0;
    steps_down = 0;
    n_ops = 0;
    steps_draw(v, &vl, SLD_ALL, 1, 0x0F);
}

static void again(const sl_view_t *v, sl_diff_t diff)
{
    steps_draw(v, &vl, diff, 0, 0x0F);
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

static act_t act(act_kind_t k, int a)
{
    act_t r;

    r.k = k;
    r.arg = (int8_t)a;
    return r;
}

static uint8_t key(act_kind_t k, int a, const sl_view_t *v)
{
    return steps_key(act(k, a), v, &vl, v->sel, fake_send);
}

/* The label row of tile j (page j / 16) shows s from cell dx, in text style pal */
static int label(uint8_t j, uint8_t dx, const char *s, uint8_t pal)
{
    uint8_t x = LS_TILE_X(j >> 4, j & 15), y = LS_TILE_Y(j & 15) + LS_LABEL_DY;

    return has(y, x + dx, s) && host_pal[y][x + dx] == pal;
}

/* Every cell of tile j is blank (black) */
static int black(uint8_t j)
{
    uint8_t x = LS_TILE_X(j >> 4, j & 15), y = LS_TILE_Y(j & 15), dx, dy;

    for (dy = 0; dy < LS_TILE_H; dy++)
        for (dx = 0; dx < LS_TILE_W; dx++)
            if (host_ch[y + dy][x + dx] != 0 || host_pal[y + dy][x + dx] != PAL_WHITE)
                return 0;
    return 1;
}

/* The band row of tile j: band b (0 none, 1 white, 2 red) on its four cells */
static int band(uint8_t j, uint8_t b)
{
    uint8_t x = LS_TILE_X(j >> 4, j & 15), y = LS_TILE_Y(j & 15);
    uint8_t want = b ? (uint8_t)TS_BAND(b) : (uint8_t)TS_BG;

    return host_ch[y][x] == want && host_ch[y][x + 1] == want && host_ch[y][x + 3] == TS_EDGE(b);
}

static void test_four_blocks_frame_page(void)
{
    sl_view_t v = stepv(1, 64);
    uint8_t i, x0 = LS_BLK_X(0), x1 = LS_BLK_X(1);

    show(&v);
    /* the white frame round block 1 (page 1), none round block 2 */
    CHECK(host_ch[LS_FRAME_Y0][x0 - 1] == TL_FRAME_TL && host_ch[LS_FRAME_Y0][x0 + LS_BLK_W] == TL_FRAME_TR);
    CHECK(host_ch[LS_FRAME_Y1][x0 - 1] == TL_FRAME_BL && host_ch[LS_FRAME_Y1][x0 + LS_BLK_W] == TL_FRAME_BR);
    CHECK(host_ch[LS_FRAME_Y0][x0 + 5] == TL_FRAME_T && host_ch[LS_FRAME_Y1][x0 + 5] == TL_FRAME_B);
    CHECK(host_ch[LS_TILE_Y(5)][x0 - 1] == TL_FRAME_L && host_ch[LS_TILE_Y(5)][x0 + LS_BLK_W] == TL_FRAME_R);
    CHECK(host_ch[LS_FRAME_Y0][x1 - 1] == 0 && host_ch[LS_TILE_Y(5)][x1 - 1] == 0);
    /* the key letters on the tiles of block 1 only: 1 2 3 4 / Q W E R / A S D F / Z X C V */
    for (i = 0; i < 16; i++) {
        CHECK(host_ch[LS_TILE_Y(i) + LS_KEY_DY][LS_TILE_X(0, i)] == (uint8_t)(KEYS[i] - 32));
        CHECK(host_ch[LS_TILE_Y(i) + LS_KEY_DY][LS_TILE_X(1, i)] == TS_BG);
    }
    CHECK(host_pal[LS_TILE_Y(0) + LS_KEY_DY][LS_TILE_X(0, 0)] == PS_KEY);
    /* the four blocks: their steps and KEY 5..8, white on the page */
    CHECK(has(LS_BLABEL_Y, x0, "1-16") && host_pal[LS_BLABEL_Y][x0] == PAL_WHITE);
    CHECK(has(LS_BLABEL_Y, x0 + LS_BLK_W - 5, "KEY 5") && host_pal[LS_BLABEL_Y][x0 + LS_BLK_W - 5] == PAL_WHITE);
    CHECK(has(LS_BLABEL_Y, x1, "17-32") && host_pal[LS_BLABEL_Y][x1] == PAL_G3);
    CHECK(has(LS_BLABEL_Y, LS_BLK_X(3), "49-64") && has(LS_BLABEL_Y, LS_BLK_X(3) + LS_BLK_W - 5, "KEY 8"));
    CHECK(label(0, 1, "1", PAL_HELP) && label(15, 1, "16", PAL_HELP) && label(63, 1, "64", PAL_HELP));
    /* the header: the title, the sub line, the track */
    CHECK(host_ch[0][LS_TITLE_X] >= TL_COUNT && host_pal[0][LS_TITLE_X] == PS_TK);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "TRACK 2   PAGE 1/4") && host_pal[LS_SUB_Y][LS_SUB_X] == PAL_G3);
    CHECK(has(LS_TRACK_Y, LS_TRACK_X, "TRACK") && has(LS_TRACK_Y, LS_TTILE_X, " 2 "));
    CHECK(host_pal[LS_TRACK_Y][LS_TTILE_X + 1] == PS_NORM);
    /* the text styles: the fills in the colours of track 2 */
    CHECK(host_styles[PS_NORM].bg == C_T2 && host_styles[PS_SOFT].bg == C_T2_MID);
    CHECK(host_styles[PS_GHOST].bg == C_T2_DIM && host_styles[PS_NORM].ink == C_BLACK);
    CHECK(host_styles[PS_TK].ink == C_T2 && host_styles[PS_TK].bg == C_BLACK);
    CHECK(host_styles[PS_KEY].ink == C_G3 && host_styles[PS_KEY].bg == C_G1);   /* readable on the KS3 */
    CHECK(!steps_work.over);
}

static void test_tile_labels(void)
{
    sl_view_t v = stepv(1, 64);

    show(&v);
    note(1, 0, 60, SLP_LV_NORM);              /* C4 */
    step(1, 2)[SLP_S_TIME] = SLP_ST_TIE;
    note(1, 3, 51, SLP_LV_GHOST);             /* D#3 */
    note(1, 4, 55, SLP_LV_SOFT);
    note(1, 5, 67, SLP_LV_HARD);
    again(&v, SLD_PAT(1));
    CHECK(label(0, 1, "C4", PS_NORM));
    CHECK(label(1, 1, "2", PAL_HELP));        /* empty: its number */
    CHECK(label(2, 1, "--", PAL_HELP));       /* a tie */
    CHECK(label(3, 0, "D#3", PS_GHOST));      /* the fill shows the level */
    CHECK(label(4, 1, "G3", PS_SOFT));
    CHECK(label(5, 1, "G4", PAL_INV_WHITE));
    CHECK(label(11, 1, "12", PAL_HELP));
    /* a nudge or a lock: a dot at the top right */
    PAT(1)[SLP_MICRO + 1] = 4;
    PAT(1)[SLP_LOCKS + 4 * 7] = 4;
    again(&v, SLD_PAT(1));
    CHECK(host_ch[LS_TILE_Y(1)][LS_TILE_X(0, 1) + 2] == TS_DOT(0));
    CHECK(host_ch[LS_TILE_Y(4)][LS_TILE_X(0, 4) + 2] == TS_DOT(0));
    CHECK(host_ch[LS_TILE_Y(0)][LS_TILE_X(0, 0) + 2] == TS_BG);
    /* no good copy of the track yet (a torn copy, the ruling of T13): the tiles show empty */
    steps_draw(&v, &vl, SLD_PAT(1), 0, 0x0D);
    CHECK(label(0, 1, "1", PAL_HELP) && label(3, 1, "4", PAL_HELP));
    CHECK(host_ch[LS_TILE_Y(1)][LS_TILE_X(0, 1) + 2] == TS_BG);
    steps_draw(&v, &vl, SLD_PAT(1), 0, 0x0F);
    CHECK(label(0, 1, "C4", PS_NORM));
}

static void test_beyond_len_black(void)
{
    sl_view_t v = stepv(1, 48);
    uint8_t j;

    show(&v);
    for (j = 48; j < 64; j++)
        CHECK(black(j));
    CHECK(!black(47) && label(47, 1, "48", PAL_HELP));
    CHECK(has(LS_SUB_Y, LS_SUB_X, "TRACK 2   PAGE 1/3"));
    v.trk[1].slen = 64;                       /* longer: block 4 comes back */
    again(&v, SLD_TRK(1));
    CHECK(!black(48) && label(63, 1, "64", PAL_HELP));
    v.trk[1].slen = 16;                       /* one page: no PAGE */
    again(&v, SLD_TRK(1));
    CHECK(black(16) && has(LS_SUB_Y, LS_SUB_X, "TRACK 2 ") && !has(LS_SUB_Y, LS_SUB_X + 8, "  PAGE"));
}

static void test_held_red_band_and_sub(void)
{
    sl_view_t v = stepv(1, 64);

    show(&v);
    CHECK(band(4, 0));
    v.held_n = 1;
    v.held_step = 4;                          /* Q */
    strcpy(v.txt[0], "CUT");
    strcpy(v.txt[1], "30");
    v.vals[4] = 3;
    v.vals[5] = 30;
    again(&v, SLD_VALS);
    CHECK(band(4, 2) && band(3, 0) && band(5, 0));
    CHECK(host_tdef[TS_BAND(2)][0] == (ART_RED << 4 | ART_RED) && host_tdef[TS_BAND(2)][12] == 0);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "LOCK CUT 30 ") && host_pal[LS_SUB_Y][LS_SUB_X] == PAL_G4);
    /* the playhead: a white band, under the red one of a held step */
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 9;
    again(&v, SLD_POS | SLD_HEAD);
    CHECK(band(9, 1) && host_tdef[TS_BAND(1)][0] == (ART_WHITE << 4 | ART_WHITE));
    v.trk[1].pos = 4;
    again(&v, SLD_POS);
    CHECK(band(4, 2) && band(9, 0));
    /* let go: no band, TRACK again */
    v.held_n = 0;
    v.held_step = 0xFF;
    again(&v, SLD_VALS);
    CHECK(band(4, 1) && has(LS_SUB_Y, LS_SUB_X, "TRACK 2   PAGE 1/4"));
}

static void test_page_keys(void)
{
    sl_view_t v = stepv(1, 64);
    uint8_t x2 = LS_BLK_X(2);

    show(&v);
    CHECK(key(ACT_PAGE, 2, &v) == 1 && steps_page == 2);
    again(&v, 0);
    CHECK(host_ch[LS_FRAME_Y0][x2 - 1] == TL_FRAME_TL && host_ch[LS_FRAME_Y0][LS_BLK_X(0) - 1] == 0);
    CHECK(host_ch[LS_TILE_Y(4) + LS_KEY_DY][LS_TILE_X(2, 4)] == (uint8_t)(KEYS[4] - 32));
    CHECK(host_ch[LS_TILE_Y(4) + LS_KEY_DY][LS_TILE_X(0, 4)] == TS_BG);
    CHECK(host_pal[LS_BLABEL_Y][x2] == PAL_WHITE && host_pal[LS_BLABEL_Y][LS_BLK_X(0)] == PAL_G3);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "TRACK 2   PAGE 3/4"));
    n_ops = 0;
    CHECK(key(ACT_TILE, 4, &v) == 1);         /* Q */
    CHECK(n_ops == 1 && ops[0] == SLC_STEP && args[0][0] == 36 && args[0][1] == 1);
    kbd_st[2 * 2 + 1] = 0x01;                 /* Q held: row 2 (0xFBFE), bit 0 */
    CHECK(key(ACT_PAGE, 0, &v) == 1 && steps_page == 2);   /* no page while a step is held */
    CHECK(key(ACT_TILE, 4 | 0x80, &v) == 1);
    CHECK(n_ops == 2 && ops[1] == SLC_STEP && args[1][0] == 36 && args[1][1] == 0);
    kbd_st[2 * 2 + 1] = 0;
    CHECK(key(ACT_PAGE, 3, &v) == 1 && steps_page == 3);
}

static void test_tile_down_up_send(void)
{
    sl_view_t v = stepv(0, 32);

    show(&v);
    CHECK(key(ACT_TILE, 5, &v) == 1);         /* W */
    CHECK(n_ops == 1 && ops[0] == SLC_STEP && args[0][0] == 5 && args[0][1] == 1 && steps_down == 0x20);
    kbd_st[2 * 2 + 1] = 0x02;                 /* W held: row 2 (0xFBFE), bit 1 */
    CHECK(key(ACT_TILE, 0, &v) == 1);         /* and 1: two held */
    CHECK(n_ops == 2 && args[1][0] == 0 && args[1][1] == 1 && steps_down == 0x21);
    kbd_st[2 * 3 + 1] = 0x01;                 /* 1 held: row 3 (0xF7FE), bit 0 */
    CHECK(key(ACT_TILE, 5 | 0x80, &v) == 1);
    CHECK(n_ops == 3 && args[2][0] == 5 && args[2][1] == 0 && steps_down == 0x01);
    kbd_st[2 * 2 + 1] = 0;
    CHECK(key(ACT_TILE, 5 | 0x80, &v) == 1 && n_ops == 3);   /* up again: nothing */
    /* 1 went up but its code was lost: the next key sends its up first (kbd_held no longer shows it) */
    kbd_st[2 * 3 + 1] = 0;
    CHECK(key(ACT_DIAL_NEXT, 0, &v) == 1);
    CHECK(n_ops == 4 && args[3][0] == 0 && args[3][1] == 0 && steps_down == 0);
    /* past the length: page 3 of a 32-step track is black, its keys send nothing */
    CHECK(key(ACT_PAGE, 2, &v) == 1);
    CHECK(key(ACT_TILE, 0, &v) == 1 && key(ACT_TILE, 0x80, &v) == 1 && n_ops == 4 && steps_down == 0);
    /* the keys main handles */
    CHECK(key(ACT_PLAY, 0, &v) == 0 && key(ACT_REC, 0, &v) == 0 && key(ACT_TRACK, 2, &v) == 0);
    CHECK(key(ACT_UNDO, 0, &v) == 0 && key(ACT_LAYER, LET_F, &v) == 0);
}

static void test_delete_held_clear(void)
{
    sl_view_t v = stepv(1, 64);
    al_t link;
    int i, clears = 0;

    show(&v);
    memset(&link, 0, sizeof link);
    link.send = fake_send;
    link.linked = 1;
    al_view(&link, SLV_STEPS, 0);
    n_ops = 0;
    /* DELETE tapped with nothing held: nothing (DELETE held still clears the track, hold.h). held is the Pi's
     * SLS_HELD_N, as main.c switched sets it (screens.h screens_switched) */
    link.held = 0;
    al_delete(&link, 1, 0, 1);
    al_delete(&link, 0, 100, 1);
    CHECK(n_ops == 0);
    /* a step held: SLE_H_CLEAR, once, when DELETE is let go before 0.7 s */
    key(ACT_TILE, 4, &v);
    kbd_st[2 * 2 + 1] = 0x01;
    link.held = 1;                            /* the state that follows the step down: SLS_HELD_N 1 */
    al_delete(&link, 1, 1000, 1);
    al_delete(&link, 1, 1020, 1);
    al_delete(&link, 0, 1100, 1);
    for (i = 0; i < n_ops; i++)
        clears += ops[i] == SLC_EDIT && args[i][0] == SLE_H_CLEAR;
    CHECK(clears == 1 && n_ops == 2 && ops[0] == SLC_STEP);
    /* held past 0.7 s (and let go before the 2 s clear): nothing, so the step keeps its nudge, locks and fill, and
     * no undo takes back the edits of this STEPS opening (final review, Critical 1) */
    n_ops = 0;
    for (i = 2000; i <= 3800; i += 20)        /* a frame each 20 ms: one event a call (hold.h) */
        al_delete(&link, 1, (uint16_t)i, 1);
    al_delete(&link, 0, 3820, 1);
    CHECK(n_ops == 0);
}

static void test_drum_track_sound_dial(void)
{
    sl_view_t v = stepv(DRUMS, 16);

    hit(0, 2, SLP_LV_NORM);                   /* SNARE on step 1 */
    hit(5, 0, SLP_LV_SOFT);                   /* KICK on step 6 */
    hit(6, 2, SLP_LV_GHOST);
    v.vals[0] = 2;                            /* the pen lane: SNARE */
    strcpy(v.txt[0], "SNARE");
    show(&v);
    CHECK(label(0, 1, "1", PS_NORM));         /* the steps of the pen lane, by their number */
    CHECK(label(5, 1, "6", PAL_HELP));
    CHECK(label(6, 1, "7", PS_GHOST));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(0) - 2, "SOUND") && has(LS_DVALUE_Y, LS_DIAL_CX(0) - 2, "SNARE"));
    CHECK(host_styles[PS_NORM].bg == C_T4);   /* orange */
    /* dial 1 picks the lane: SLE_PEN */
    n_ops = 0;
    CHECK(key(ACT_DIAL_CHANGE, -1, &v) == 1);
    CHECK(vals_flush(&vl, DRUMS, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_PEN && args[0][1] == SLC_MODE_ADD &&
          args[0][2] == 0xFF && args[0][3] == 0xFF);
    v.vals[0] = 0;                            /* KICK now */
    strcpy(v.txt[0], "KICK");
    again(&v, SLD_VALS);
    CHECK(label(0, 1, "1", PAL_HELP) && label(5, 1, "6", PS_SOFT));
    CHECK(has(LS_DVALUE_Y, LS_DIAL_CX(0) - 2, "KICK "));
    /* a step held: SOUND (the lane, SLE_PEN), LEVEL, RATCHET, NUDGE */
    v.held_n = 1;
    v.held_step = 5;
    v.vals[0] = 0;
    v.vals[1] = 1;                            /* SOFT */
    v.vals[2] = 1;
    v.vals[3] = -3;
    strcpy(v.txt[0], "TUNE");
    strcpy(v.txt[1], "--");
    again(&v, SLD_VALS);
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(0) - 2, "SOUND") && has(LS_DVALUE_Y, LS_DIAL_CX(0) - 2, "KICK"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(1) - 2, "LEVEL") && has(LS_DVALUE_Y, LS_DIAL_CX(1) - 2, "SOFT"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(2) - 3, "RATCHET") && has(LS_DVALUE_Y, LS_DIAL_CX(2) - 1, "X2"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(3) - 2, "NUDGE") && has(LS_DVALUE_Y, LS_DIAL_CX(3) - 1, "-3"));
    n_ops = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1, &v) == 1);
    CHECK(vals_flush(&vl, DRUMS, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_PEN && args[0][2] == 1);
}

/* The dials and the panel, no step held and a step held (spec 10.7, the two cards of m3-seq.html) */
static void test_dials_and_panel(void)
{
    sl_view_t v = stepv(1, 48);
    uint8_t px = LS_PANEL_X;

    strcpy(v.txt[0], "C4");
    v.vals[4] = 3;
    v.vals[5] = 0;
    v.vals[6] = 1;
    show(&v);
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(0) - 2, "NOTE") && has(LS_DVALUE_Y, LS_DIAL_CX(0) - 1, "C4"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(1) - 1, "DIV") && has(LS_DVALUE_Y, LS_DIAL_CX(1) - 2, "1/16"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(2) - 2, "SWING") && has(LS_DVALUE_Y, LS_DIAL_CX(2) - 1, "50%"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(3) - 2, "STEPS") && has(LS_DVALUE_Y, LS_DIAL_CX(3) - 1, "48"));
    CHECK(has(LS_PANEL_Y(0), px, "LOCKS") && has(LS_PANEL_Y(0), px + LS_PANEL_VDX, "3/24"));
    CHECK(has(LS_PANEL_Y(1), px, "FILL STEPS") && has(LS_PANEL_Y(1), px + LS_PANEL_VDX, "0"));
    CHECK(has(LS_PANEL_Y(2), px, "NUDGED") && has(LS_PANEL_Y(2), px + LS_PANEL_VDX, "1"));
    /* the white frame on the first value; DOWN moves it to DIV, RIGHT sends SLC_PARAM SL_P_SDIV */
    CHECK(host_ch[LS_DFRAME_Y0][LS_DIAL_CX(0) - 7] == TL_FRAME_TL);
    CHECK(host_pal[LS_DVALUE_Y][LS_DIAL_CX(0)] == PAL_WHITE && host_pal[LS_DVALUE_Y][LS_DIAL_CX(1)] == PAL_G4);
    CHECK(key(ACT_DIAL_NEXT, 0, &v) == 1);
    again(&v, 0);
    CHECK(host_ch[LS_DFRAME_Y0][LS_DIAL_CX(1) - 7] == TL_FRAME_TL && host_ch[LS_DFRAME_Y0][LS_DIAL_CX(0) - 7] == 0);
    n_ops = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1, &v) == 1);
    CHECK(vals_flush(&vl, 1, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_PARAM && args[0][0] == 1 && args[0][1] == SL_P_SDIV && args[0][3] == 1);
    /* a step held: NOTE VEL RATCHET NUDGE, then the panel LOCK, its value and FILL (seven values) */
    v.held_n = 1;
    v.held_step = 4;
    v.vals[0] = 43;                           /* G2 */
    v.vals[1] = 100;
    v.vals[2] = 0;
    v.vals[3] = 4;
    v.vals[6] = 0;
    v.vals[7] = 1;
    strcpy(v.txt[0], "CUT");
    strcpy(v.txt[1], "30");
    again(&v, SLD_VALS);
    CHECK(has(LS_DVALUE_Y, LS_DIAL_CX(0) - 1, "G2") && has(LS_DLABEL_Y, LS_DIAL_CX(1) - 1, "VEL"));
    CHECK(has(LS_DVALUE_Y, LS_DIAL_CX(1) - 1, "100") && has(LS_DVALUE_Y, LS_DIAL_CX(2) - 1, "X1"));
    CHECK(has(LS_DVALUE_Y, LS_DIAL_CX(3) - 1, "+4"));
    CHECK(has(LS_PANEL_Y(0), px, "LOCK") && has(LS_PANEL_Y(0), px + LS_LPAR_DX, "CUT"));
    CHECK(host_pal[LS_PANEL_Y(0)][px + LS_LPAR_DX] == PS_TK);
    CHECK(has(LS_PANEL_Y(0), px + LS_LVAL_DX, "30"));
    CHECK(has(LS_FILL_Y, px, "FILL") && has(LS_FILL_Y, px + LS_LPAR_DX, "NORMAL"));
    CHECK(has(LS_FILL_Y + 2, px, "STEP 5") && has(LS_FILL_Y + 3, px, "LOCKS ON IT 1"));
    CHECK(!has(LS_PANEL_Y(1), px, "FILL STEPS"));
    CHECK(vl.n == 7 && vl.sel == 0 && host_ch[LS_DFRAME_Y0][LS_DIAL_CX(0) - 7] == TL_FRAME_TL);
    /* UP from NOTE wraps to FILL: its box in the panel, no dial framed */
    CHECK(key(ACT_DIAL_PREV, 0, &v) == 1);
    again(&v, 0);
    CHECK(host_ch[LS_FILL_Y - 1][px + LS_LPAR_DX - 1] == TL_FRAME_TL);
    CHECK(host_ch[LS_DFRAME_Y0][LS_DIAL_CX(0) - 7] == 0);
    n_ops = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1, &v) == 1 && vals_flush(&vl, 1, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_H_FILL);
    CHECK(key(ACT_DIAL_PREV, 0, &v) == 1 && key(ACT_DIAL_CHANGE, -1, &v) == 1 &&
          vals_flush(&vl, 1, fake_send) == 1);
    CHECK(n_ops == 2 && args[1][0] == SLE_H_LOCKVAL && args[1][2] == 0xFF);
    again(&v, 0);
    CHECK(host_ch[LS_PANEL_Y(0) - 1][px + LS_LVAL_DX - 1] == TL_FRAME_TL);
}

/* S+S and BREAK close the layer back to the screen it came from; it takes the values on entry (vals.h) */
static void test_open_close(void)
{
    sl_view_t v = stepv(1, 64);

    app_screen = SCREEN_CARDS;
    steps_open();
    CHECK(app_screen == SCREEN_STEPS && steps_from == SCREEN_CARDS);
    CHECK(key(ACT_LAYER, LET_S, &v) == 1 && app_screen == SCREEN_CARDS);
    app_screen = SCREEN_TRACKS;
    steps_open();
    CHECK(key(ACT_HOME, 0, &v) == 1 && app_screen == SCREEN_TRACKS);
    /* main clears the table at the switch: the full draw sets the table of the layer */
    steps_open();
    memset(&vl, 0, sizeof vl);
    steps_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(vl.tab != 0 && vl.n == 4);
    if (vl.tab) {
        CHECK(vl.tab[0].id == SLE_PEN && vl.tab[1].kind == VK_PARAM && vl.tab[1].id == SL_P_SDIV);
        CHECK(vl.tab[2].id == SL_P_SSWING && vl.tab[3].id == SL_P_SLEN);
    }
    /* and so does a key before it */
    memset(&vl, 0, sizeof vl);
    CHECK(key(ACT_DIAL_NEXT, 0, &v) == 1 && vl.tab && vl.tab[0].id == SLE_PEN && vl.sel == 1);
}

static void test_help_line(void)
{
    sl_view_t v = stepv(1, 64);
    int f;

    show(&v);
    CHECK(has(LS_HELP_Y, 1, "TAP: SET/CLEAR") && host_pal[LS_HELP_Y][0] == PAL_HELP);
    CHECK(host_pal[LS_HELP_Y][79] == PAL_HELP);
    steps_help("NOT YET");
    CHECK(has(LS_HELP_Y, 1, "NOT YET ") && host_pal[LS_HELP_Y][1] == PAL_MSG);
    for (f = 0; f < STEPS_HELP_FRAMES; f++)
        again(&v, 0);
    CHECK(has(LS_HELP_Y, 1, "TAP: SET/CLEAR"));
    steps_status("NO PI");
    CHECK(has(LS_HELP_Y, 1, "NO PI "));
    steps_status(0);
    v.held_n = 1;
    v.held_step = 4;
    again(&v, SLD_VALS);
    CHECK(has(LS_HELP_Y, 1, "HOLDING Q:"));
    steps_leave();                            /* gone: a status waits for the next full draw */
    app_screen = SCREEN_TRACKS;
    steps_status("NO PI");
    steps_help("NOT YET");
    CHECK(host_ch[LS_HELP_Y][1] == 0);
    app_screen = SCREEN_STEPS;
    steps_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(has(LS_HELP_Y, 1, "NOT YET "));
    steps_help(0);
    steps_status(0);
}

/* Fix round 2 (owner O1: a red box flickered top left at the switch). Entering: the screen before is cleared in its
 * own colours, then the styles of the layer load before any other cell is drawn, with no state too (no red slot);
 * nothing of the layer, the help line included, goes on the screen before its full draw. Leaving: the clear while
 * the colours of the layer are loaded, then scr_styles_m2. */
static void test_switch_order(void)
{
    sl_view_t v = stepv(2, 64);
    uint8_t x, y;
    int n = 0;

    steps_leave();                            /* main, when the layer went last */
    scr_init();                               /* TRACKS on the screen: a cell in each row */
    for (y = 0; y < SCR_H; y++)
        scr_put(5, y, CH_A, PAL_INV_T(0));
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    steps_open();                             /* the key: nothing drawn until the full draw, not even a message */
    steps_help("NOT YET");
    steps_status("NO PI");
    for (y = 0; y < SCR_H; y++)
        n += host_ch[y][5] != CH_A - 32;
    CHECK(n == 0);
    steps_help(0);
    steps_status(0);
    host_cells = 0;
    host_styles_cells = 99999;
    steps_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(host_styles_cells == SCR_W * SCR_H);    /* the styles right after the clear, before any other cell */
    CHECK(host_styles[PS_TK].ink == C_T3 && host_styles[PS_TK].bg == C_BLACK);
    CHECK(host_ch[0][LS_TITLE_X] >= TL_COUNT && host_pal[0][LS_TITLE_X] == PS_TK);
    /* no state yet: the colours of track 1, and no slot white on red */
    scr_init();
    host_cells = 0;
    steps_draw(0, &vl, 0, 1, 0x0F);
    CHECK(host_styles_cells == SCR_W * SCR_H);
    CHECK(host_styles[PS_TK].ink == C_T1);
    for (n = 0, x = 0; x < 16; x++)
        n += host_styles[x].bg == C_RED;
    CHECK(n == 0);
    CHECK(has(LS_HELP_Y, 1, "TAP: SET/CLEAR"));
    /* the state comes: the styles of its track, no full draw */
    memset(&steps_work, 0, sizeof steps_work);
    steps_draw(&v, &vl, SLD_ALL, 0, 0x0F);
    CHECK(host_styles[PS_TK].ink == C_T3 && steps_work.fulls == 0);
    /* leaving: the screen clear first, then the milestone 2 table */
    host_cells = 0;
    steps_leave();
    CHECK(host_styles == scr_styles_m2 && host_styles_cells == SCR_W * SCR_H);
    for (n = 0, y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] != 0 || host_pal[y][x] != PAL_WHITE;
    CHECK(n == 0);
    app_screen = SCREEN_STEPS;
}

/* What each cell shows */
typedef uint8_t snap_t[SCR_H][SCR_W][2];

static void snap(snap_t s)
{
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            s[y][x][0] = host_ch[y][x];
            s[y][x][1] = host_pal[y][x];
        }
}

/* The cells that differ between a and b inside x0..x1, y0..y1, and outside */
static int n_in, n_out;

static void diffs(snap_t a, snap_t b, uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1)
{
    uint8_t x, y;

    n_in = n_out = 0;
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            if (a[y][x][0] != b[y][x][0] || a[y][x][1] != b[y][x][1]) {
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1)
                    n_in++;
                else
                    n_out++;
            }
}

/* O1: a small change writes only the cells that changed: no clear, no tile defined again, and no cell written
 * that shows what it showed (host_cells counts every cell any call wrote) */
static void test_partial_redraws(void)
{
    static snap_t a, b;
    sl_view_t v = stepv(1, 64);
    uint8_t x, y;

    note(1, 2, 60, SLP_LV_NORM);
    show(&v);
    memset(&steps_work, 0, sizeof steps_work);
    /* the playhead: the band rows of the tile it leaves and the one it reaches (and bar.beat) */
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 2;
    again(&v, SLD_POS | SLD_HEAD);
    snap(a);
    host_cells = 0;
    v.trk[1].pos = 3;
    again(&v, SLD_POS);
    snap(b);
    x = LS_TILE_X(0, 2);
    y = LS_TILE_Y(2);
    diffs(a, b, x, y, x + 7, y);
    CHECK(n_in == 8 && n_out <= 2 && host_cells == (uint32_t)(n_in + n_out));   /* n_out: bar.beat 1.1 */
    /* one tile: a note set on step 6 */
    snap(a);
    host_cells = 0;
    note(1, 6, 62, SLP_LV_HARD);
    again(&v, SLD_PAT(1));
    snap(b);
    x = LS_TILE_X(0, 6);
    y = LS_TILE_Y(6);
    diffs(a, b, x, y, x + LS_TILE_W - 1, y + LS_TILE_H - 1);
    CHECK(n_in > 0 && n_out == 0 && host_cells == (uint32_t)n_in);
    /* a dial value */
    snap(a);
    host_cells = 0;
    v.vals[2] = 55;
    again(&v, SLD_VALS);
    snap(b);
    diffs(a, b, LS_DIAL_CX(2) - 6, LS_DVALUE_Y, LS_DIAL_CX(2) + 5, LS_DVALUE_Y);
    CHECK(n_in == 1 && n_out == 0 && host_cells == 1);
    /* a step key held: the red band of its tile */
    snap(a);
    host_cells = 0;
    key(ACT_TILE, 9, &v);
    again(&v, 0);
    snap(b);
    x = LS_TILE_X(0, 9);
    y = LS_TILE_Y(9);
    diffs(a, b, x, y, x + LS_TILE_W - 1, y);
    CHECK(n_in == 4 && n_out == 0 && host_cells == 4);
    key(ACT_TILE, 9 | 0x80, &v);
    again(&v, 0);
    /* a page: the frames, the block labels and the key rows of the two blocks, nothing below them */
    snap(a);
    host_cells = 0;
    key(ACT_PAGE, 1, &v);
    again(&v, 0);
    snap(b);
    diffs(a, b, 0, LS_SUB_Y, SCR_W - 1, LS_FRAME_Y1);
    CHECK(n_in > 0 && n_out == 0 && host_cells == (uint32_t)n_in);
    for (y = 0; y < 16; y++) {                /* no label row of a tile changed (the frame crosses them) */
        x = LS_TILE_Y(4 * (y & 3)) + LS_LABEL_DY;
        CHECK(memcmp(a[x][LS_BLK_X(y >> 2)], b[x][LS_BLK_X(y >> 2)], LS_BLK_W * 2) == 0);
    }
    /* the frame walking to the next dial */
    snap(a);
    host_cells = 0;
    key(ACT_DIAL_NEXT, 0, &v);
    again(&v, 0);
    snap(b);
    diffs(a, b, LS_DIAL_CX(0) - 7, LS_DFRAME_Y0, LS_DIAL_CX(1) + 6, LS_DFRAME_Y1);
    CHECK(n_in > 0 && n_out == 0 && host_cells == (uint32_t)n_in);
    /* the track: no full draw either */
    v.sel = 2;
    v.trk[2].slen = 64;
    memset(PAT(2), 0, SLP_IMAGE_MAX);
    again(&v, SLD_HEAD | SLD_PAT(2));
    CHECK(host_styles[PS_NORM].bg == C_T3 && label(2, 1, "3", PAL_HELP));
    CHECK(steps_work.fulls == 0);
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (O1). z88dk-ticks times the full draw of the zsdcc
 * build (-SO3, z80n) of this look (every step a note, locks, nudges, a step held, playing) at 1.47 M T-states
 * (task-13 report), against 2.42 M for the TRACKS full draw of 91 ms at O1 (26.6 T-states a microsecond) and 19.9
 * to 22.6 for the REC frame: 55 ms, and 74 ms by the slowest rate. The bounds are some 15 % over what the draw
 * takes now (85 ms by the slowest rate). */
static void test_full_draw_work(void)
{
    sl_view_t v = stepv(1, 64);
    uint8_t j;

    for (j = 0; j < 64; j++)
        note(1, j, (uint8_t)(36 + j), (uint8_t)(j & 3));
    for (j = 0; j < 24; j++)
        PAT(1)[SLP_LOCKS + 4 * j] = (uint8_t)(j * 2);
    for (j = 0; j < 64; j += 3)
        PAT(1)[SLP_MICRO + j] = 1;
    v.held_n = 1;
    v.held_step = 5;
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 9;
    strcpy(v.txt[0], "CUT");
    strcpy(v.txt[1], "30");
    scr_init();
    memset(&vl, 0, sizeof vl);
    memset(&steps_work, 0, sizeof steps_work);
    host_calls = host_cells = 0;
    steps_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(steps_work.fulls == 1 && steps_work.tiles == 64);
    CHECK(host_calls <= 440);                 /* calls of scr.h: 385 now */
    CHECK(host_cells <= 4480);                /* cells written: 4,224 now, the clear screen of 2,560 among them */
}

int main(void)
{
    RUN(test_four_blocks_frame_page);
    RUN(test_tile_labels);
    RUN(test_beyond_len_black);
    RUN(test_held_red_band_and_sub);
    RUN(test_page_keys);
    RUN(test_tile_down_up_send);
    RUN(test_delete_held_clear);
    RUN(test_drum_track_sound_dial);
    RUN(test_dials_and_panel);
    RUN(test_open_close);
    RUN(test_help_line);
    RUN(test_switch_order);
    RUN(test_partial_redraws);
    RUN(test_full_draw_work);
    T_DONE();
}
