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
#include "../cards.h"
#include "../layout.h"

/* What kbd.asm owns on the Next: the octave the status bar shows */
uint8_t kbd_track, kbd_base = 48;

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

/* The large characters at (x, y): 2 x 2 tiles each, recorded by scr_glyph_big; then a blank cell */
static int big(uint8_t x, uint8_t y, const char *s, uint8_t pal)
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
    /* the labels in the knob colours, the values large: G4, white when framed (BPM, the first) */
    CHECK(has(LC_VAL_Y(0), LC_VAL_X(0), "BPM") && host_pal[LC_VAL_Y(0)][LC_VAL_X(0)] == PAL_T1);
    CHECK(big(LC_VAL_X(0), LC_VAL_Y(0) + 1, "90", PAL_WHITE));
    CHECK(has(LC_VAL_Y(1), LC_VAL_X(1), "SWING") && host_pal[LC_VAL_Y(1)][LC_VAL_X(1)] == PAL_T2);
    CHECK(big(LC_VAL_X(1), LC_VAL_Y(1) + 1, "50", PAL_G4));
    CHECK(has(LC_VAL_Y(1) + 2, LC_VAL_X(1) + 5, "%") && host_pal[LC_VAL_Y(1) + 2][LC_VAL_X(1) + 5] == PAL_G3);
    CHECK(has(LC_VAL_Y(2), LC_VAL_X(2), "CLICK") && host_pal[LC_VAL_Y(2)][LC_VAL_X(2)] == PAL_T3);
    CHECK(SL_G_CLOCK_DEF == 0 && big(LC_VAL_X(2), LC_VAL_Y(2) + 1, "OFF", PAL_G4));   /* G_CLOCK 0: OFF */
    CHECK(has(LC_VAL_Y(3), LC_VAL_X(3), "TUNE") && host_pal[LC_VAL_Y(3)][LC_VAL_X(3)] == PAL_T4);
    CHECK(big(LC_VAL_X(3), LC_VAL_Y(3) + 1, "0", PAL_G4));
    CHECK(has(LC_VAL_Y(3) + 2, LC_VAL_X(3) + 3, "CT") && host_pal[LC_VAL_Y(3) + 2][LC_VAL_X(3) + 3] == PAL_G3);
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
    CHECK(big(LC_VAL_X(1), LC_VAL_Y(1) + 1, "0", PAL_G4) && has(LC_VAL_Y(1) + 2, LC_VAL_X(1) + 3, "%"));
    CHECK(host_ch[LC_VAL_Y(1) + 2][LC_VAL_X(1) + 5] == 0);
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
    CHECK(big(LC_VAL_X(2), LC_VAL_Y(2) + 1, "OFF", PAL_WHITE));
    CHECK(big(LC_VAL_X(0), LC_VAL_Y(0) + 1, "90", PAL_G4));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_GLOBAL, SL_G_CLOCK, SLC_MODE_ADD, 1, 0, 0));
    CHECK(key(ACT_DIAL_CHANGE, -10) == 1 && sent(SLC_GLOBAL, SL_G_CLOCK, SLC_MODE_ADD, 0xF6, 0xFF, 0));
    /* the state answers: CLICK 2 shows ON */
    v.click = 2;
    cards_draw(&v, 0);
    CHECK(big(LC_VAL_X(2), LC_VAL_Y(2) + 1, "ON", PAL_WHITE));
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
    CHECK(big(LC_VAL_X(3), LC_VAL_Y(3) + 1, "0", PAL_WHITE));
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
    host_ch[LC_VAL_Y(1) + 1][LC_VAL_X(1)] = 0x55;
    host_ch[LC_FTEXT_Y][LC_FENGINE_X] = 0x55;
    host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] = 0x55;
    cards_draw(&v, 0);                               /* nothing changed */
    CHECK(host_ch[LC_TITLE_Y][LC_TITLE_X] == 0x55 && host_ch[LC_VAL_Y(1) + 1][LC_VAL_X(1)] == 0x55);
    CHECK(host_ch[LC_FTEXT_Y][LC_FENGINE_X] == 0x55 && host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == 0x55);
    v.bpm = 120;
    cards_draw(&v, 0);
    CHECK(big(LC_VAL_X(0), LC_VAL_Y(0) + 1, "120", PAL_WHITE) && has(LC_BAR_Y, LC_BPM_X, "BPM 120"));
    CHECK(host_ch[LC_VAL_Y(1) + 1][LC_VAL_X(1)] == 0x55 && host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == 0x55);
    /* a step and the playhead: the footer steps only */
    v.trk[0].occ[0] = 0x02;
    v.trk[0].pos = 3;
    v.flags = SLS_F_PLAYING;
    cards_draw(&v, 0);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(1)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(1)] == PAL_T1);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(3)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(3)] == PAL_WHITE);
    CHECK(host_ch[LC_TITLE_Y][LC_TITLE_X] == 0x55 && host_ch[LC_VAL_Y(1) + 1][LC_VAL_X(1)] == 0x55);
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

int main(void)
{
    RUN(test_global_values);
    RUN(test_walk_and_change);
    RUN(test_mouse_frame);
    RUN(test_partial_redraw);
    RUN(test_presets_list);
    RUN(test_presets_drums);
    RUN(test_break_returns);
    RUN(test_messages);
    T_DONE();
}
