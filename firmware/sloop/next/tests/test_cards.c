/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of cards.c through the host screen (scr_host.c): the GLOBAL card of GLO and the PRESETS card, where
 * they put what (layout.h, LC_*), the commands their keys send, and the switch back to TRACKS. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../../proto/sloop_cmd.h"
#define SL_IDS_NO_LANES
#include "sloop_ids.h"
#include "sloop_font8.h"
#include "../cards.h"
#include "../layout.h"
#include "../screens.h"

/* What kbd.asm owns on the Next: the octave the status bar shows */
uint8_t kbd_track, kbd_base = 48;
/* What main.c owns on the Next (screens.h): the link cards_tab_key sends through */
al_t app_link;

/* A new project, as the engine reports it (test_tracks.c fresh), track 1 (index 0) selected */
static sl_view_t fresh(void)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = SL_G_BPM_DEF;
    v.swing = SL_G_SWING_DEF;
    v.click = SL_G_CLOCK_DEF;
    v.tune = SL_G_TUNE_DEF;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].level = 104;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.trk[0].sound = 0;            /* 808 BOOM */
    v.trk[1].sound = 22;           /* RHODES */
    v.trk[2].sound = 90;
    v.trk[3].sound = 5;            /* a kit */
    return v;
}

/* The commands sent (cards_send_t) */
static uint8_t sent_n, sent_op, sent_a[5];

static uint8_t cap(uint8_t op, const uint8_t *a5)
{
    sent_n++;
    sent_op = op;
    memcpy(sent_a, a5, 5);
    return 1;
}

static int sent(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4)
{
    return sent_n == 1 && sent_op == op && sent_a[0] == a0 && sent_a[1] == a1 && sent_a[2] == a2 &&
           sent_a[3] == a3 && sent_a[4] == a4;
}

static act_t act(act_kind_t k, int arg)
{
    act_t a;

    a.k = k;
    a.arg = (int8_t)arg;
    return a;
}

static uint8_t key(act_kind_t k, int arg)
{
    sent_n = 0;
    return cards_key(act(k, arg), cap);
}

/* The page screen of button, drawn in full from TRACKS */
static void show(uint8_t button, const sl_view_t *v)
{
    scr_init();
    app_screen = SCREEN_TRACKS;
    cards_open(button);
    cards_draw(v, 1);
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

/* The 2 x characters at (x, y): 2 x 2 tiles each, recorded by scr_glyph_big; then a blank cell */
static int big2(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t i, t;

    for (i = 0; s[i]; i++, x += 2) {
        t = host_ch[y][x];
        if (t < TL_COUNT || host_glyph[t] != (uint8_t)s[i] || host_pal[y][x] != pal)
            return 0;
        if (host_ch[y][x + 1] != t + 1 || host_ch[y + 1][x] != t + 2 || host_ch[y + 1][x + 1] != t + 3)
            return 0;
    }
    return host_ch[y][x] == 0;
}

/* Pixel (px, py) of the tile definition a screen wrote for tile t */
static uint8_t tpix(uint8_t t, uint8_t px, uint8_t py)
{
    uint8_t b = host_tdef[t][py * 4 + px / 2];

    return (px & 1) ? b & 15 : b >> 4;
}

/* The 4 x characters at (x, y): 4 x 4 cells each in style pal, every pixel of their tiles the glyph pixel it
 * scales (2 x 2 glyph pixels a cell, ink 1 on 0); then a blank cell */
static int big4(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    const uint8_t *g;
    uint8_t i, cx, cy, px, py, t, gx, gy;

    for (i = 0; s[i]; i++, x += 4) {
        g = sl_font8[(uint8_t)s[i] - 32];
        for (cy = 0; cy < 4; cy++)
            for (cx = 0; cx < 4; cx++) {
                t = host_ch[y + cy][x + cx];
                if (t < TL_COUNT || host_pal[y + cy][x + cx] != pal)
                    return 0;
                for (py = 0; py < 8; py++)
                    for (px = 0; px < 8; px++) {
                        gx = (uint8_t)(2 * cx + px / 4);
                        gy = (uint8_t)(2 * cy + py / 4);
                        if (tpix(t, px, py) != (((g[gy] >> (7 - gx)) & 1) ? ART_INK : ART_BG))
                            return 0;
                    }
            }
    }
    return host_ch[y][x] == 0;
}

/* Column of the first cell of a line w cells wide, centred inside the frame of value i */
static uint8_t cx(uint8_t i, uint8_t w)
{
    return (uint8_t)(LC_VFRAME_X0(i) + 1 + (LC_VAL_W - w) / 2);
}

/* The value rows of value i: the cells drawn (not blank) are inside the frame, and as many blank columns are left
 * of them as right, give or take one */
static int centred(uint8_t i)
{
    int x, y, lo = SCR_W, hi = -1;

    for (y = LC_VALUE_Y(i); y < LC_VALUE_Y(i) + 4; y++)
        for (x = LC_VFRAME_X0(i) - 1; x <= LC_VFRAME_X1(i) + 1; x++)
            if (x <= LC_VFRAME_X0(i) || x >= LC_VFRAME_X1(i)) {
                if (host_ch[y][x] != 0 && host_ch[y][x] != TL_FRAME_L && host_ch[y][x] != TL_FRAME_R &&
                    host_ch[y][x] != (uint8_t)(163 + 6) && host_ch[y][x] != (uint8_t)(163 + 7) &&
                    x != LC_VRULE_X)
                    return 0;           /* only the frame (or the card box, or the rule) out there */
            } else if (host_ch[y][x] != 0) {
                lo = x < lo ? x : lo;
                hi = x > hi ? x : hi;
            }
    x = (lo - (LC_VFRAME_X0(i) + 1)) - ((LC_VFRAME_X1(i) - 1) - hi);
    return hi >= 0 && x >= -1 && x <= 1;
}

/* The white frame round value i (corners) */
static int framed(uint8_t i)
{
    return host_ch[LC_VFRAME_Y0(i)][LC_VFRAME_X0(i)] == TL_FRAME_TL &&
           host_ch[LC_VFRAME_Y0(i)][LC_VFRAME_X1(i)] == TL_FRAME_TR &&
           host_ch[LC_VFRAME_Y1(i)][LC_VFRAME_X0(i)] == TL_FRAME_BL &&
           host_ch[LC_VFRAME_Y1(i)][LC_VFRAME_X1(i)] == TL_FRAME_BR;
}

static void test_global_values(void)
{
    sl_view_t v = fresh();

    v.swing = 50;                  /* as the mock-up shows it (a new project has SL_G_SWING_DEF) */
    show(LET_G, &v);
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(has(LC_TITLE_Y, LC_TITLE_X, "GLOBAL"));
    CHECK(host_pal[LC_TITLE_Y][LC_TITLE_X] == PAL_WHITE);
    /* the labels at 2 x in the knob colours, the values at 4 x: G4, white when framed (BPM, the first), the units
     * at 2 x in G3 on the lower half, each line centred in the frame of its quarter (owner O2) */
    CHECK(LC_LABEL_Y(0) == 6 && LC_VALUE_Y(0) == 9 && LC_LABEL_Y(2) == 19 && LC_VALUE_Y(2) == 22);
    CHECK(big2(17, LC_LABEL_Y(0), "BPM", PAL_T1) && cx(0, 6) == 17);
    CHECK(big4(16, LC_VALUE_Y(0), "90", PAL_WHITE) && cx(0, 8) == 16);
    CHECK(big2(54, LC_LABEL_Y(1), "SWING", PAL_T2) && cx(1, 10) == 54);
    CHECK(big4(54, LC_VALUE_Y(1), "50", PAL_G4) && cx(1, 11) == 54);
    CHECK(host_ch[LC_VALUE_Y(1) + 2][62] == 0 && big2(63, LC_VALUE_Y(1) + 2, "%", PAL_G3));
    CHECK(host_ch[LC_VALUE_Y(1)][63] == 0 && host_ch[LC_VALUE_Y(1) + 1][64] == 0);   /* nothing over the unit */
    CHECK(big2(15, LC_LABEL_Y(2), "CLICK", PAL_T3));
    CHECK(SL_G_CLOCK_DEF == 0 && big4(14, LC_VALUE_Y(2), "OFF", PAL_G4));             /* G_CLOCK 0: OFF */
    CHECK(big2(55, LC_LABEL_Y(3), "TUNE", PAL_T4));
    CHECK(big4(55, LC_VALUE_Y(3), "0", PAL_G4) && big2(60, LC_VALUE_Y(3) + 2, "CT", PAL_G3));
    CHECK(centred(0) && centred(1) && centred(2) && centred(3));
    /* the frame round the label and the value, centred in the quarter (columns 1..39, rows 4..14) */
    CHECK(LC_VFRAME_X0(0) - 1 == 39 - LC_VFRAME_X1(0) && LC_VFRAME_Y0(0) - 4 == 14 - LC_VFRAME_Y1(0));
    CHECK(LC_VFRAME_X0(1) - 41 + 1 >= 78 - LC_VFRAME_X1(1) && LC_VFRAME_X0(1) - 41 <= 78 - LC_VFRAME_X1(1));
    CHECK(framed(0) && !framed(1) && !framed(2) && !framed(3));
    /* the status bar and the footer */
    CHECK(has(LC_BAR_Y, LC_BPM_X, "BPM 90"));
    CHECK(has(LC_BAR_Y, LC_TRACK_X, "TRACK"));
    CHECK(has(LC_BAR_Y, LC_TTILE_X, " 1 ") && host_pal[LC_BAR_Y][LC_TTILE_X] == PAL_INV_T1);
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "GLO") && host_pal[LC_BAR_Y][LC_BUTTON_X] == PAL_WHITE);
    CHECK(!has(LC_BAR_Y, LC_OCT_X, "OCT"));          /* octave 0: no OCT */
    CHECK(host_ch[LC_RULE_Y][10] == TL_RULE && host_ch[LC_FRULE_Y][10] == TL_RULE);
    CHECK(has(LC_FTEXT_Y, LC_FENGINE_X, "ANALOG 808 BOOM"));
    CHECK(host_pal[LC_FTEXT_Y][LC_FENGINE_X] == PAL_WHITE && host_pal[LC_FTEXT_Y][LC_FENGINE_X + 7] == PAL_G4);
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "GLO  1 PAGE  GLOBAL"));
    /* the footer steps: 16, all empty, then blank */
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == TL_STEP_OFF && host_ch[LC_FSTEP_Y][LC_FSTEP_X(15)] == TL_STEP_OFF);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(16)] == 0);
    /* swing 0, a new project: 0 % */
    v.swing = 0;
    cards_draw(&v, 0);
    CHECK(big4(56, LC_VALUE_Y(1), "0", PAL_G4) && big2(61, LC_VALUE_Y(1) + 2, "%", PAL_G3) && centred(1));
    CHECK(host_ch[LC_VALUE_Y(1)][54] == 0 && host_ch[LC_VALUE_Y(1) + 3][55] == 0);   /* 50 % is gone */
    CHECK(host_ch[LC_VALUE_Y(1) + 2][63] == 0 && host_ch[LC_VALUE_Y(1) + 3][64] == 0);
    CHECK(big2(54, LC_LABEL_Y(1), "SWING", PAL_T2));
}

/* The widest values of milestone 2 fit inside their frames, centred: BPM 40..240, SWING 0..100 %, CLICK OFF, REC,
 * ON, TUNE -50..50 CT */
static void test_global_widest(void)
{
    sl_view_t v = fresh();

    v.bpm = 240;
    v.swing = 100;
    v.click = 1;
    v.tune = -50;
    show(LET_G, &v);
    CHECK(big4(cx(0, 12), LC_VALUE_Y(0), "240", PAL_WHITE));
    CHECK(big4(cx(1, 15), LC_VALUE_Y(1), "100", PAL_G4) && big2(cx(1, 15) + 13, LC_VALUE_Y(1) + 2, "%", PAL_G3));
    CHECK(big4(cx(2, 12), LC_VALUE_Y(2), "REC", PAL_G4));
    CHECK(big4(cx(3, 17), LC_VALUE_Y(3), "-50", PAL_G4) && big2(cx(3, 17) + 13, LC_VALUE_Y(3) + 2, "CT", PAL_G3));
    CHECK(cx(3, 17) + 17 <= LC_VFRAME_X1(3));
    CHECK(centred(0) && centred(1) && centred(2) && centred(3));
    CHECK(framed(0) && host_ch[LC_VALUE_Y(0)][LC_VFRAME_X0(0)] == TL_FRAME_L);
    CHECK(host_ch[LC_VALUE_Y(0)][LC_VFRAME_X1(0)] == TL_FRAME_R);
    /* the frame on TUNE: the value turns white, BPM grey, nothing outside the frames */
    CHECK(cards_frame(3) == 1);
    cards_draw(&v, 0);
    CHECK(framed(3) && !framed(0));
    CHECK(big4(cx(3, 17), LC_VALUE_Y(3), "-50", PAL_WHITE) && big2(cx(3, 17) + 13, LC_VALUE_Y(3) + 2, "CT", PAL_G3));
    CHECK(big4(cx(0, 12), LC_VALUE_Y(0), "240", PAL_G4));
    CHECK(centred(0) && centred(3));
    v.bpm = 40;
    v.swing = 0;
    v.click = 2;
    v.tune = 50;
    cards_draw(&v, 0);
    CHECK(big4(cx(0, 8), LC_VALUE_Y(0), "40", PAL_G4) && big4(cx(2, 8), LC_VALUE_Y(2), "ON", PAL_G4));
    CHECK(big4(cx(3, 13), LC_VALUE_Y(3), "50", PAL_WHITE));
    CHECK(centred(0) && centred(1) && centred(2) && centred(3));
}

static void test_walk_and_change(void)
{
    sl_view_t v = fresh();

    show(LET_G, &v);
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && sent_n == 0);
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);
    cards_draw(&v, 0);
    CHECK(framed(2) && !framed(0) && !framed(1));
    CHECK(host_ch[LC_VFRAME_Y0(0)][LC_VFRAME_X0(0)] == 0);
    CHECK(big4(14, LC_VALUE_Y(2), "OFF", PAL_WHITE));
    CHECK(big4(16, LC_VALUE_Y(0), "90", PAL_G4));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_GLOBAL, SL_G_CLOCK, SLC_MODE_ADD, 1, 0, 0));
    CHECK(key(ACT_DIAL_CHANGE, -10) == 1 && sent(SLC_GLOBAL, SL_G_CLOCK, SLC_MODE_ADD, 0xF6, 0xFF, 0));
    /* the state answers: CLICK 2 shows ON */
    v.click = 2;
    cards_draw(&v, 0);
    CHECK(big4(16, LC_VALUE_Y(2), "ON", PAL_WHITE) && centred(2));
    /* up from BPM wraps to TUNE; the BPM goes as SLC_GLOBAL add */
    CHECK(key(ACT_DIAL_PREV, 0) == 1 && key(ACT_DIAL_PREV, 0) == 1 && key(ACT_DIAL_PREV, 0) == 1);
    CHECK(key(ACT_DIAL_CHANGE, 10) == 1 && sent(SLC_GLOBAL, SL_G_TUNE, SLC_MODE_ADD, 10, 0, 0));
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && key(ACT_DIAL_CHANGE, -1) == 1);
    CHECK(sent(SLC_GLOBAL, SL_G_BPM, SLC_MODE_ADD, 0xFF, 0xFF, 0));
}

/* The mouse (T18): a click frames value i on GLOBAL; on PRESETS (a list) it frames nothing */
static void test_mouse_frame(void)
{
    sl_view_t v = fresh();

    show(LET_G, &v);
    CHECK(cards_frame(3) == 1);
    cards_draw(&v, 0);
    CHECK(framed(3) && !framed(0));
    CHECK(big4(55, LC_VALUE_Y(3), "0", PAL_WHITE) && big2(60, LC_VALUE_Y(3) + 2, "CT", PAL_G3));
    CHECK(cards_frame(4) == 0);
    CHECK(key(ACT_DIAL_CHANGE, 2) == 1 && sent(SLC_GLOBAL, SL_G_TUNE, SLC_MODE_ADD, 2, 0, 0));
    show(LET_P, &v);
    CHECK(cards_frame(1) == 0);
    cards_draw(&v, 0);
    CHECK(host_pal[LC_LIST_Y][LC_COL_X(0)] == PAL_INV_WHITE);   /* the frame stays on the sound of track 1 */
}

/* A partial redraw: what did not change is left alone */
static void test_partial_redraw(void)
{
    sl_view_t v = fresh();

    show(LET_G, &v);
    host_ch[LC_TITLE_Y][LC_TITLE_X] = 0x55;
    host_ch[LC_VALUE_Y(1)][LC_QCX(1)] = 0x55;
    host_ch[LC_FTEXT_Y][LC_FENGINE_X] = 0x55;
    host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] = 0x55;
    cards_draw(&v, 0);                               /* nothing changed */
    CHECK(host_ch[LC_TITLE_Y][LC_TITLE_X] == 0x55 && host_ch[LC_VALUE_Y(1)][LC_QCX(1)] == 0x55);
    CHECK(host_ch[LC_FTEXT_Y][LC_FENGINE_X] == 0x55 && host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == 0x55);
    v.bpm = 120;
    cards_draw(&v, 0);
    CHECK(big4(14, LC_VALUE_Y(0), "120", PAL_WHITE) && has(LC_BAR_Y, LC_BPM_X, "BPM 120") && centred(0));
    CHECK(host_ch[LC_VALUE_Y(1)][LC_QCX(1)] == 0x55 && host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == 0x55);
    /* a step and the playhead: the footer steps only */
    v.trk[0].occ[0] = 0x02;
    v.trk[0].pos = 3;
    v.flags = SLS_F_PLAYING;
    cards_draw(&v, 0);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(1)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(1)] == PAL_T1);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(3)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(3)] == PAL_WHITE);
    CHECK(host_ch[LC_TITLE_Y][LC_TITLE_X] == 0x55 && host_ch[LC_VALUE_Y(1)][LC_QCX(1)] == 0x55);
    v.trk[0].pos = 4;
    cards_draw(&v, 0);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(3)] == TL_STEP_OFF && host_pal[LC_FSTEP_Y][LC_FSTEP_X(3)] == PAL_T1);
    CHECK(host_pal[LC_FSTEP_Y][LC_FSTEP_X(4)] == PAL_WHITE);
    /* the octave: OCT +1 */
    kbd_base = 60;
    cards_draw(&v, 0);
    CHECK(has(LC_BAR_Y, LC_OCT_X, "OCT +1"));
    kbd_base = 48;
    cards_draw(&v, 0);
    CHECK(!has(LC_BAR_Y, LC_OCT_X, "OCT"));
}

static void test_presets_list(void)
{
    sl_view_t v = fresh();
    uint8_t x = LC_COL_X(0);

    show(LET_P, &v);
    CHECK(has(LC_LIST_Y, x + LC_KIND_DX, "BASS 808 BOOM"));
    CHECK(has(LC_LIST_Y, x + LC_MARK_DX, ">"));      /* the sound of track 1, framed */
    CHECK(host_pal[LC_LIST_Y][x] == PAL_INV_WHITE && host_pal[LC_LIST_Y][x + LC_COL_W - 1] == PAL_INV_WHITE);
    CHECK(host_pal[LC_LIST_Y + 1][x + LC_NAME_DX] == PAL_G4 && host_pal[LC_LIST_Y + 1][x + LC_KIND_DX] == PAL_G3);
    CHECK(has(LC_LIST_Y + LC_LIST_ROWS - 1, x + LC_KIND_DX, "KEYS"));
    CHECK(has(LC_LIST_Y, LC_COL_X(1) + LC_KIND_DX, "KEYS"));   /* row 27 heads the second column */
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  1 PAGE  PRESETS"));
    /* track 2 has RHODES (row 22): the frame is on it */
    v.sel = 1;
    show(LET_P, &v);
    CHECK(has(LC_LIST_Y + 22, x + LC_KIND_DX, "KEYS RHODES"));
    CHECK(host_pal[LC_LIST_Y + 22][x + LC_NAME_DX] == PAL_INV_WHITE);
    CHECK(host_pal[LC_LIST_Y][x + LC_NAME_DX] == PAL_G4);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_SOUND, 1, SLC_MODE_SET, 22, 0, 0));
    /* down, then ENTER loads the next row; the state answers, and the mark follows */
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && sent_n == 0);
    cards_draw(&v, 0);
    CHECK(host_pal[LC_LIST_Y + 23][x + LC_NAME_DX] == PAL_INV_WHITE);
    CHECK(host_pal[LC_LIST_Y + 22][x + LC_NAME_DX] == PAL_WHITE);      /* the sound the track has: white */
    CHECK(key(ACT_REC, 0) == 1 && sent(SLC_SOUND, 1, SLC_MODE_SET, 23, 0, 0));
    v.trk[1].sound = 23;
    cards_draw(&v, 0);
    CHECK(has(LC_LIST_Y + 23, x + LC_MARK_DX, ">") && !has(LC_LIST_Y + 22, x + LC_MARK_DX, ">"));
    CHECK(host_pal[LC_LIST_Y + 22][x + LC_NAME_DX] == PAL_G4);
    /* a sound changed elsewhere (the full stop key): the frame follows it, to the second page */
    v.trk[1].sound = 60;
    cards_draw(&v, 0);
    CHECK(has(LC_LIST_Y + 6, x + LC_MARK_DX, ">"));               /* row 60 - 54 of the second page */
    CHECK(host_pal[LC_LIST_Y + 6][x + LC_NAME_DX] == PAL_INV_WHITE);
    /* LEFT loads too */
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && sent(SLC_SOUND, 1, SLC_MODE_SET, 60, 0, 0));
}

static void test_presets_drums(void)
{
    sl_view_t v = fresh();
    uint8_t x = LC_COL_X(0);

    v.sel = 3;
    show(LET_P, &v);
    CHECK(has(LC_LIST_Y, x + LC_NAME_DX, sl_kit_name[0]));
    CHECK(has(LC_LIST_Y + 5, x + LC_NAME_DX, sl_kit_name[5]));
    CHECK(host_pal[LC_LIST_Y + 5][x + LC_NAME_DX] == PAL_INV_WHITE);
    CHECK(has(LC_FTEXT_Y, LC_FENGINE_X, "DRUM"));
    CHECK(has(LC_BAR_Y, LC_TTILE_X, " 4 ") && host_pal[LC_BAR_Y][LC_TTILE_X] == PAL_INV_T4);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_SOUND, 3, SLC_MODE_SET, 5, 0, 0));
    /* back to track 1 (S+1): the bank again, the frame on its sound */
    v.sel = 0;
    cards_draw(&v, 0);
    CHECK(has(LC_LIST_Y, x + LC_KIND_DX, "BASS 808 BOOM"));
    CHECK(host_pal[LC_LIST_Y][x + LC_NAME_DX] == PAL_INV_WHITE);
    CHECK(has(LC_BAR_Y, LC_TTILE_X, " 1 "));
}

static void test_break_returns(void)
{
    sl_view_t v = fresh();

    show(LET_G, &v);
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_TEMPO, 1) == 0 && key(ACT_TRACK, 1) == 0);   /* for main */
    CHECK(key(ACT_REC, 0) == 0);                     /* ENTER on GLOBAL: not this screen */
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(key(ACT_HOME, 0) == 1 && sent_n == 0);
    CHECK(app_screen == SCREEN_TRACKS);
    show(LET_P, &v);
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
}

/* NOT YET and NO PI replace the status bar */
static void test_messages(void)
{
    sl_view_t v = fresh();
    uint8_t i;

    show(LET_G, &v);
    cards_help("NOT YET");
    CHECK(has(LC_BAR_Y, 1, "NOT YET") && !has(LC_BAR_Y, LC_TRACK_X, "TRACK"));
    for (i = 0; i < 74; i++)
        cards_draw(&v, 0);
    CHECK(has(LC_BAR_Y, 1, "NOT YET"));
    cards_draw(&v, 0);
    CHECK(has(LC_BAR_Y, LC_BPM_X, "BPM 90") && has(LC_BAR_Y, LC_TRACK_X, "TRACK"));
    cards_status("NO PI");
    CHECK(has(LC_BAR_Y, 1, "NO PI"));
    cards_status(0);
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "GLO"));
}

/* C+O off TRACKS and DRUMS (plan 4 T9): the SAVE pages, which C+P opens (PRESETS until T15 adds its cards); C+P
 * then is the same screen, nothing to open again */
static void test_open_o_is_save_pages(void)
{
    sl_view_t v = fresh();

    show(LET_O, &v);
    CHECK(app_screen == SCREEN_CARDS && cards_btn == LET_P);
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  1 PAGE  PRESETS"));
    CHECK(has(LC_LIST_Y, LC_COL_X(0) + LC_KIND_DX, "BASS 808 BOOM"));
}

int main(void)
{
    RUN(test_global_values);
    RUN(test_global_widest);
    RUN(test_walk_and_change);
    RUN(test_mouse_frame);
    RUN(test_partial_redraw);
    RUN(test_presets_list);
    RUN(test_presets_drums);
    RUN(test_break_returns);
    RUN(test_messages);
    RUN(test_open_o_is_save_pages);
    T_DONE();
}
