/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of song.c (SONG, spec 10.13, mockup m4-files.html screen 2) through the host screen (scr_host.c): all 16
 * entries at the cells of layout.h (LG_*), each with its number, its section tile and its length bar; the entries
 * past the count dimmed; the cursor; the playhead under the entry playing; the dials ENTRY SECTION BARS LENGTH
 * (SLC_EDIT SLE_S_* through vals.h); its keys (ENTER SLG_STORE, 1 SLG_MODE, 0 SLG_LOAD, BREAK TRACKS). Built with
 * savel.c (the key-help line of the bank), vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../song.h"
#include "../savel.h"
#include "../files.h"
#include "../cards.h"
#include "../layout.h"
#include "../screens.h"
#include "../vals.h"
#include "../../proto/sloop_cmd.h"

/* What kbd.asm owns on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track, kbd_base = 48;
/* What main.c, cards.c and files.c own on the Next */
sl_view_t app_view;
vals_t app_vals;
al_t app_link;
uint8_t app_screen;
char files_title[41];
char files_cnr[6];
char app_fname[33];
uint8_t app_again;

uint8_t app_file(uint8_t job, uint16_t arg)
{
    (void)job;
    (void)arg;
    return FR_STARTED;
}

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

/* Stopped, A B C used, 16 entries A A B C B D A B C D A B C D A B of 8, 8, 16, 4, ... bars, the cursor on 3 */
static sl_view_t state(void)
{
    static const uint8_t SEC[16] = { 0, 0, 1, 2, 1, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1 };
    static const uint8_t BARS[16] = { 8, 8, 16, 4, 16, 2, 8, 1, 64, 3, 5, 6, 7, 9, 10, 11 };
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.held_step = 0xFF;
    v.view = SLV_SONG;
    v.sec_used = 0x07;
    v.sec_live = v.sec_next = -1;
    v.song_n = 16;
    v.song_pos = 0xFF;
    v.song_cur = 2;
    for (k = 0; k < 16; k++) {
        v.song_e[k][0] = SEC[k];
        v.song_e[k][1] = BARS[k];
    }
    return v;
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

static uint8_t key(act_kind_t k, int a)
{
    return song_key(act(k, a), 0);
}

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    app_view = *v;
    app_link.send = fake_send;
    app_screen = SCREEN_TRACKS;
    savel_status(0);
    song_open();
    song_draw(v, SLD_ALL, 1);
    n_ops = 0;
}

static void again(const sl_view_t *v, sl_diff_t d)
{
    app_view = *v;
    song_draw(v, d, 0);
}

/* All 16 entries: the number, the section tile (the letter, in the colour of the section), the bar, the bars */
static void test_16_entries_drawn(void)
{
    sl_view_t v = state();
    uint8_t i;

    show(&v);
    CHECK(app_screen == SCREEN_SONG);
    CHECK(has(LG_ENTRY_Y(0), LG_NUM_X, " 1"));
    CHECK(has(LG_ENTRY_Y(9), LG_NUM_X, "10"));
    CHECK(has(LG_ENTRY_Y(15), LG_NUM_X, "16"));
    for (i = 0; i < 16; i++) {
        CHECK(host_row(LG_ENTRY_Y(i))[LG_SEC_X + 1] == "AABCBDABCDABCDAB"[i]);
        CHECK(host_ch[LG_ENTRY_Y(i)][LG_BAR_X] >= SGT_BAR(0, 0) && host_ch[LG_ENTRY_Y(i)][LG_BAR_X] < SGT_SQUARE);
    }
    CHECK(host_pal[LG_ENTRY_Y(0)][LG_SEC_X] == PAL_INV_T(0));
    CHECK(host_pal[LG_ENTRY_Y(3)][LG_SEC_X] == PAL_INV_T(2));
    CHECK(host_pal[LG_ENTRY_Y(5)][LG_SEC_X] == PAL_HELP);   /* D is empty */
    /* 8 bars: 4 cells and 8 BARS after a blank; 1 bar: 1 cell, 1 BAR; 64: 32 cells */
    CHECK(host_ch[LG_ENTRY_Y(0)][LG_BAR_X + 3] != 0 && host_ch[LG_ENTRY_Y(0)][LG_BAR_X + 4] == 0);
    CHECK(has(LG_ENTRY_Y(0), LG_BAR_X + 5, "8 BARS"));
    CHECK(has(LG_ENTRY_Y(7), LG_BAR_X + 2, "1 BAR "));
    CHECK(host_ch[LG_ENTRY_Y(8)][LG_BAR_X + 31] != 0);
    CHECK(has(LG_ENTRY_Y(8), LG_BAR_X + 33, "64 BARS"));
    CHECK(has(LG_ENTRY_Y(5), LG_BAR_X + 2, "EMPTY"));   /* 2 bars: 1 cell */
    /* the cursor: the marker, the number in white, the bar in the colour of its section */
    CHECK(has(LG_ENTRY_Y(2), LG_MARK_X, ">"));
    CHECK(host_pal[LG_ENTRY_Y(2)][LG_NUM_X + 1] == PAL_WHITE);
    CHECK(host_pal[LG_ENTRY_Y(1)][LG_NUM_X + 1] == PAL_G3);
    CHECK(host_ch[LG_ENTRY_Y(2)][LG_BAR_X] == SGT_BAR(SG_BAR_FULL, 0));
    CHECK(host_pal[LG_ENTRY_Y(2)][LG_BAR_X] == PAL_INV_T(1));
    CHECK(host_ch[LG_ENTRY_Y(1)][LG_BAR_X] == SGT_BAR(SG_BAR_G2, 0));
    /* the header, the panel, the dials, the help */
    CHECK(has(LV_SUB_Y, LV_SUB_X, "LOOP MODE"));
    CHECK(has(LV_PLAY_Y, LV_BPM_X, "STOPPED"));
    CHECK(has(LG_PANEL_Y, LG_PANEL_X, "SECTIONS"));
    CHECK(has(LG_SW_Y(3), LG_PANEL_X + 3, "D EMPTY"));
    CHECK(has(LG_SW_Y(0), LG_PANEL_X + 3, "A USED"));
    CHECK(has(LS_DLABEL_Y, LG_DIAL_CX(0) - 2, "ENTRY"));
    CHECK(has(LS_DVALUE_Y, LG_DIAL_CX(0) - 2, "3/16"));
    CHECK(has(LS_DVALUE_Y, LG_DIAL_CX(1), "B"));
    CHECK(has(LS_DVALUE_Y, LG_DIAL_CX(2) - 1, "16"));
    CHECK(has(LS_DVALUE_Y, LG_DIAL_CX(3) - 1, "16"));
    CHECK(host_ch[LS_DFRAME_Y0][LG_DIAL_CX(0) - 7] == TL_FRAME_TL);
    CHECK(has(LG_HELP_Y, 1, "ENTER STORE LOOP"));
    song_leave();
}

/* The entries past the count dimmed (G2), with a dash for the section; the count grows: they come back */
static void test_past_count_dimmed(void)
{
    sl_view_t v = state();

    v.song_n = 5;
    show(&v);
    CHECK(host_pal[LG_ENTRY_Y(4)][LG_NUM_X + 1] == PAL_G3);
    CHECK(host_pal[LG_ENTRY_Y(5)][LG_NUM_X + 1] == PG_DIM);
    CHECK(host_pal[LG_ENTRY_Y(15)][LG_NUM_X] == PG_DIM);
    CHECK(has(LG_ENTRY_Y(5), LG_SEC_X, "-  "));
    CHECK(host_ch[LG_ENTRY_Y(5)][LG_BAR_X] == 0);
    CHECK(has(LS_DVALUE_Y, LG_DIAL_CX(3), "5"));
    v.song_n = 6;
    again(&v, SLD_SONG);
    CHECK(host_pal[LG_ENTRY_Y(5)][LG_NUM_X + 1] == PAL_G3);
    CHECK(host_row(LG_ENTRY_Y(5))[LG_SEC_X + 1] == 68);   /* D */
    song_leave();
}

/* The playhead: the progress under the entry playing, the marker at the right; the header says PLAYING */
static void test_playhead(void)
{
    sl_view_t v = state();

    show(&v);
    v.flags = SLS_F_PLAYING;
    v.song = SLS_G_SONGMODE | SLS_G_SONGRUN;
    v.song_pos = 1;
    v.song_bar = 3;                       /* bar 4 of 8: 2 of the 4 cells */
    again(&v, SLD_SONG | SLD_HEAD);
    CHECK(host_ch[LG_ENTRY_Y(1)][LG_BAR_X + 1] == SGT_BAR(SG_BAR_G2, 1));
    CHECK(host_ch[LG_ENTRY_Y(1)][LG_BAR_X + 2] == SGT_BAR(SG_BAR_G2, 0));
    CHECK(host_ch[LG_ENTRY_Y(1)][LG_PLAY_X] == SGT_SQUARE);
    CHECK(host_ch[LG_ENTRY_Y(0)][LG_PLAY_X] != SGT_SQUARE);
    CHECK(has(LV_PLAY_Y, LV_BPM_X, "PLAYING"));
    CHECK(has(LV_SUB_Y, LV_SUB_X, "SONG MODE"));
    v.song_pos = 2;
    v.song_bar = 0;
    again(&v, SLD_SONG);
    CHECK(host_ch[LG_ENTRY_Y(1)][LG_PLAY_X] != SGT_SQUARE);
    CHECK(host_ch[LG_ENTRY_Y(1)][LG_BAR_X + 1] == SGT_BAR(SG_BAR_G2, 0));
    CHECK(host_ch[LG_ENTRY_Y(2)][LG_BAR_X] == SGT_BAR(SG_BAR_FULL, 1));
    song_leave();
}

/* ENTER: SLC_SONG STORE (the Pi asks again over a used section) */
static void test_enter_stores(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_REC, 0) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_SONG && args[0][0] == SLG_STORE);
    song_leave();
}

/* 0: SLC_SONG LOAD (the Pi asks 0 AGAIN: LOAD) */
static void test_zero_loads(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_OCT_UP, 0) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_SONG && args[0][0] == SLG_LOAD);
    song_leave();
}

/* 1: SLC_SONG MODE (loop / song) */
static void test_one_mode(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_OCT_DN, 0) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_SONG && args[0][0] == SLG_MODE);
    song_leave();
}

/* The four dials through vals.h: SLC_EDIT SLE_S_ENTRY, SECTION, BARS, COUNT with ADD; the frame walks */
static void test_dials_send_song_fields(void)
{
    static const uint8_t F[4] = { SLE_S_ENTRY, SLE_S_SECTION, SLE_S_BARS, SLE_S_COUNT };
    sl_view_t v = state();
    uint8_t k;

    show(&v);
    for (k = 0; k < 4; k++) {
        n_ops = 0;
        CHECK(key(ACT_DIAL_CHANGE, k == 2 ? 10 : -1) == 1);
        CHECK(vals_flush(&app_vals, kbd_track, fake_send) == 1);
        CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == F[k] && args[0][1] == SLC_MODE_ADD);
        CHECK((int16_t)(args[0][2] | args[0][3] << 8) == (k == 2 ? 10 : -1));
        CHECK(key(ACT_DIAL_NEXT, 0) == 1);
    }
    CHECK(app_vals.sel == 0);             /* wrapped */
    key(ACT_DIAL_PREV, 0);
    CHECK(app_vals.sel == 3);
    again(&v, 0);
    CHECK(host_ch[LS_DFRAME_Y0][LG_DIAL_CX(3) - 7] == TL_FRAME_TL);
    CHECK(host_ch[LS_DFRAME_Y0][LG_DIAL_CX(0) - 7] == 0);
    song_leave();
}

/* BREAK: TRACKS; SPACE and the others go to main */
static void test_break_tracks(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_PLAY, 0) == 0 && app_screen == SCREEN_SONG);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    CHECK(n_ops == 0);
    CHECK(strstr(host_row(LG_HELP_Y), "BREAK TRACKS") && !strstr(host_row(LG_HELP_Y), "BREAK HOME"));
    song_leave();
}

/* A message over the help line, then the help again; a small change writes only what changed */
static void test_help_partial(void)
{
    sl_view_t v = state();
    int i;

    show(&v);
    song_help("STOP FIRST");
    CHECK(has(LG_HELP_Y, 1, "STOP FIRST"));
    for (i = 0; i < 76; i++)
        again(&v, 0);
    CHECK(has(LG_HELP_Y, 1, "ENTER STORE LOOP"));
    host_cells = 0;
    again(&v, SLD_SONG);
    CHECK(host_cells == 0);
    v.song_cur = 3;                       /* the cursor moves: two entries and the dials */
    again(&v, SLD_SONG);
    CHECK(host_cells > 0 && host_cells <= 2 * 50 + 30);
    song_leave();
    CHECK(host_styles == scr_styles_m2);
}

static void test_full_draw_work(void)
{
    sl_view_t v = state();

    scr_init();
    app_screen = SCREEN_TRACKS;
    song_open();
    host_calls = host_cells = 0;
    song_draw(&v, SLD_ALL, 1);
    CHECK(host_calls <= 400);
    CHECK(host_cells <= 4200);
    CHECK(SGT_END <= 256);
    song_draw(0, 0, 1);                   /* no state yet: no crash */
    song_leave();
}

int main(void)
{
    RUN(test_16_entries_drawn);
    RUN(test_past_count_dimmed);
    RUN(test_playhead);
    RUN(test_enter_stores);
    RUN(test_zero_loads);
    RUN(test_one_mode);
    RUN(test_dials_send_song_fields);
    RUN(test_break_tracks);
    RUN(test_help_partial);
    RUN(test_full_draw_work);
    T_DONE();
}
