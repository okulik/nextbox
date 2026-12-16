/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of savel.c (the SAVE layer, spec 10.12, mockup m4-files.html screen 1) through the host screen
 * (scr_host.c): the 16 tiles at the cells of layout.h (LV_*), the sections lit and framed, the title line (the song
 * name, the unsaved dot, the quick chain); its keys (SLC_SECTION PLAY and STORE, SLC_SONG MODE and SREC, the file
 * jobs through app_file after the layer closed, AGAIN: NEW SONG, V to SONG, closing). Built with song.c, vals.c,
 * names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../savel.h"
#include "../song.h"
#include "../files.h"
#include "../cards.h"
#include "../layout.h"
#include "../screens.h"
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

/* main.c app_file: records the job, its arg and the screen at the call (the layer must be closed by then) */
static int n_files;
static uint8_t file_job, file_screen;
static uint16_t file_arg;

uint8_t app_file(uint8_t job, uint16_t arg)
{
    n_files++;
    file_job = job;
    file_arg = arg;
    file_screen = app_screen;
    if (job == FJ_OPEN_SCREEN)
        app_screen = SCREEN_OPEN;
    else if (job == FJ_SAVEAS_SCREEN)
        app_screen = SCREEN_SAVEAS;
    return FR_STARTED;
}

/* Stopped, loop mode, A and B used, A playing, saved */
static sl_view_t state(void)
{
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
    v.view = SLV_SAVE;
    v.sec_used = 0x03;
    v.sec_live = 0;
    v.sec_next = -1;
    v.song_n = 1;
    v.song_pos = 0xFF;
    v.song_e[0][1] = 4;
    v.chg = v.chg_saved = 7;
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
    return savel_key(act(k, a), 0);
}

/* The layer opened from TRACKS and drawn in full from v */
static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    app_view = *v;
    app_link.send = fake_send;
    app_screen = SCREEN_TRACKS;
    savel_status(0);
    savel_open();
    savel_draw(v, SLD_ALL, 1);
    n_ops = 0;
    n_files = 0;
}

static void again(const sl_view_t *v, sl_diff_t d)
{
    app_view = *v;
    savel_draw(v, d, 0);
}

/* The pal of the cell at the middle of tile i, its label row */
static uint8_t tile_pal(uint8_t i)
{
    return host_pal[LV_TILE_Y(i) + LV_LABEL_DY][LV_TILE_X(i) + 1];
}

/* The tiles: A-D, SAVE A-D, the file row, LOOP REC - CHAIN, with their key letters; the panel; the help line */
static void test_tiles_drawn(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(app_screen == SCREEN_SAVE);
    CHECK(has(LV_TILE_Y(0) + LV_LABEL_DY, LV_TILE_X(0) + 5, "A"));
    CHECK(has(LV_TILE_Y(3) + LV_LABEL_DY, LV_TILE_X(3) + 5, "D"));
    CHECK(has(LV_TILE_Y(4) + LV_LABEL_DY, LV_TILE_X(4) + 2, "SAVE A"));
    CHECK(has(LV_TILE_Y(8) + LV_LABEL_DY, LV_TILE_X(8) + 3, "OPEN"));
    CHECK(has(LV_TILE_Y(9) + LV_LABEL_DY, LV_TILE_X(9) + 3, "SAVE"));
    CHECK(has(LV_TILE_Y(10) + LV_LABEL_DY, LV_TILE_X(10) + 2, "SAVE AS"));
    CHECK(has(LV_TILE_Y(11) + LV_LABEL_DY, LV_TILE_X(11) + 1, "NEW SONG"));
    CHECK(has(LV_TILE_Y(12) + LV_LABEL_DY, LV_TILE_X(12) + 1, "LOOP MODE"));
    CHECK(has(LV_TILE_Y(13) + LV_LABEL_DY, LV_TILE_X(13) + 1, "SONG REC"));
    CHECK(has(LV_TILE_Y(15) + LV_LABEL_DY, LV_TILE_X(15) + 3, "SONG"));
    CHECK(has(LV_PANEL_Y(12), LV_PANEL_X, "V SONG      "));
    CHECK(has(LV_TILE_Y(14) + LV_LABEL_DY, LV_TILE_X(14), "           "));   /* C: nothing */
    /* the key letters: a glyph on the section tiles, a tile of the layer on the others */
    CHECK(has(LV_TILE_Y(1) + LV_KEY_DY, LV_TILE_X(1), "2"));
    CHECK(host_ch[LV_TILE_Y(4) + LV_KEY_DY][LV_TILE_X(4)] == SVT_KEY(4));
    CHECK(host_ch[LV_TILE_Y(15) + LV_KEY_DY][LV_TILE_X(15)] == SVT_KEY(15));
    CHECK(host_glyph[SVT_KEY(15)] == 86);   /* V */
    CHECK(has(0, LV_TITLE_X, "~~~~~~~~"));     /* SONG at 2 x */
    CHECK(has(LV_SUB_Y, LV_SUB_X, "PLAY  STORE"));
    CHECK(has(0, LV_BPM_X, "92 BPM"));
    CHECK(has(LV_PLAY_Y, LV_BPM_X, "STOPPED"));
    CHECK(has(LV_PANEL_Y(0), LV_PANEL_X, "SECTIONS"));
    CHECK(has(LV_HELP_Y, 1, "1-4 PLAY"));
    savel_leave();
}

/* The playing section lit (the track colour), a used one the two-thirds shade, an empty one G1; the next framed
 * (the white band) */
static void test_lit_and_framed(void)
{
    sl_view_t v = state();

    v.sec_next = 1;
    show(&v);
    CHECK(tile_pal(0) == PAL_INV_T(0));
    CHECK(tile_pal(1) == PV_USED(1));
    CHECK(tile_pal(2) == PAL_HELP && tile_pal(3) == PAL_HELP);
    CHECK(host_ch[LV_TILE_Y(1)][LV_TILE_X(1) + 3] == SVT_BAND_W_MID);
    CHECK(host_ch[LV_TILE_Y(0)][LV_TILE_X(0) + 3] != SVT_BAND_W_FULL);
    /* B starts playing at the bar: lit, A used, nothing framed */
    v.sec_live = 1;
    v.sec_next = -1;
    again(&v, SLD_SONG);
    CHECK(tile_pal(0) == PV_USED(0) && tile_pal(1) == PAL_INV_T(1));
    CHECK(host_ch[LV_TILE_Y(1)][LV_TILE_X(1) + 3] != SVT_BAND_W_MID);
    CHECK(host_ch[LV_TILE_Y(1)][LV_TILE_X(1) + 3] != SVT_BAND_W_FULL);
    /* song mode: SONG on the Z tile, with the white band */
    v.song = SLS_G_SONGMODE;
    again(&v, SLD_SONG);
    CHECK(has(LV_TILE_Y(12) + LV_LABEL_DY, LV_TILE_X(12) + 1, "SONG MODE"));
    CHECK(host_ch[LV_TILE_Y(12)][LV_TILE_X(12) + 3] == SVT_BAND_W_G2);
    CHECK(has(LV_SUB_Y, LV_SUB_X, "SONG MODE"));
    savel_leave();
}

/* Q stores the loop into A: SLC_SECTION STORE 0, a2 0 (the Pi asks AGAIN over a used section) */
static void test_tile_q_stores_a(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_TILE, 4) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_SECTION);
    CHECK(args[0][0] == SLS_SEC_STORE && args[0][1] == 0 && args[0][2] == 0);
    CHECK(key(ACT_TILE, 7) == 1);
    CHECK(n_ops == 2 && args[1][0] == SLS_SEC_STORE && args[1][1] == 3 && args[1][2] == 0);
    CHECK(key(ACT_TILE, 0x80 | 4) == 1);   /* the release: nothing */
    CHECK(n_ops == 2 && app_screen == SCREEN_SAVE);
    savel_leave();
}

/* 2 plays B: SLC_SECTION PLAY 1; the layer stays open */
static void test_tile_2_plays_b(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_TILE, 1) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_SECTION && args[0][0] == SLS_SEC_PLAY && args[0][1] == 1);
    CHECK(app_screen == SCREEN_SAVE && n_files == 0);
    savel_leave();
}

/* Z: SLC_SONG MODE; X: SLC_SONG SREC */
static void test_row4_song_keys(void)
{
    sl_view_t v = state();

    show(&v);
    key(ACT_TILE, 12);
    key(ACT_TILE, 13);
    CHECK(n_ops == 2 && ops[0] == SLC_SONG && args[0][0] == SLG_MODE && ops[1] == SLC_SONG && args[1][0] == SLG_SREC);
    CHECK(app_screen == SCREEN_SAVE);
    savel_leave();
}

/* The title line: the song name, with the dot before it while the song has unsaved changes */
static void test_title_dot_when_unsaved(void)
{
    sl_view_t v = state();

    strcpy(files_title, "MY TUNE");
    show(&v);
    CHECK(host_ch[LV_NAME_Y][LV_NAME_X] != SVT_DOT);
    CHECK(has(LV_NAME_Y, LV_NAME_X + 2, "MY TUNE"));
    v.chg = 8;
    again(&v, SLD_FILE);
    CHECK(host_ch[LV_NAME_Y][LV_NAME_X] == SVT_DOT);
    CHECK(host_pal[LV_NAME_Y][LV_NAME_X] == PAL_G4);
    CHECK(has(LV_NAME_Y, LV_NAME_X + 2, "MY TUNE"));
    v.chg_saved = 8;                      /* saved again: the dot goes */
    again(&v, SLD_FILE);
    CHECK(host_ch[LV_NAME_Y][LV_NAME_X] != SVT_DOT);
    /* a new name (SAVE AS) shows at the next draw */
    strcpy(files_title, "SONG-002");
    again(&v, 0);
    CHECK(has(LV_NAME_Y, LV_NAME_X + 2, "SONG-002"));
    files_title[0] = 0;
    savel_leave();
}

/* The corner of the title line: SAVING, SAVED (files_cnr, tiles), each frame */
static void test_corner(void)
{
    sl_view_t v = state();
    static const char C[] = "SAVED";
    uint8_t i;

    show(&v);
    CHECK(has(0, LV_CNR_X, "      "));
    for (i = 0; i < 5; i++)
        files_cnr[i] = (char)(C[i] - 32);
    again(&v, 0);
    CHECK(has(0, LV_CNR_X, "SAVED "));
    CHECK(host_pal[0][LV_CNR_X] == PAL_WHITE);
    memset(files_cnr, 0, sizeof files_cnr);
    again(&v, 0);
    CHECK(has(0, LV_CNR_X, "      "));
    savel_leave();
}

/* The quick chain on the sub line from two taps (the Pi reports none after one) */
static void test_chain_sub_line(void)
{
    sl_view_t v = state();
    static const uint8_t CH[4] = { 0, 1, 1, 2 };

    show(&v);
    v.chain_n = 4;
    memcpy(v.chain, CH, 4);
    again(&v, SLD_SONG);
    CHECK(has(LV_SUB_Y, LV_SUB_X, "CHAIN A B B C "));
    v.chain_n = 8;
    memset(v.chain, 3, 8);
    again(&v, SLD_SONG);
    CHECK(has(LV_SUB_Y, LV_SUB_X, "CHAIN D D D D D D D D"));
    v.chain_n = 0;
    again(&v, SLD_SONG);
    CHECK(has(LV_SUB_Y, LV_SUB_X, "PLAY  STORE          "));
    savel_leave();
}

/* S: the layer closes (back to TRACKS), then app_file(FJ_SAVE, 0); nothing goes to the Pi from here */
static void test_row3_closes_layer_then_file(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_TILE, 9) == 1);
    CHECK(n_files == 1 && file_job == FJ_SAVE && file_arg == 0);
    CHECK(file_screen == SCREEN_TRACKS);
    CHECK(app_screen == SCREEN_TRACKS && n_ops == 0);
    /* A: OPEN, D: SAVE AS (their screens), each after the layer closed */
    show(&v);
    key(ACT_TILE, 8);
    CHECK(n_files == 1 && file_job == FJ_OPEN_SCREEN && file_screen == SCREEN_TRACKS && app_screen == SCREEN_OPEN);
    show(&v);
    key(ACT_TILE, 10);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS_SCREEN && file_screen == SCREEN_TRACKS);
    CHECK(app_screen == SCREEN_SAVEAS);
    /* BREAK there shows the layer again (open.c, saveas.c: app_screen alone, no savel_open): the layer still closes
     * to the screen it was opened from, TRACKS here, SONG below */
    app_screen = SCREEN_SAVE;
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    app_screen = SCREEN_SONG;
    savel_open();
    key(ACT_TILE, 8);
    CHECK(app_screen == SCREEN_OPEN && file_screen == SCREEN_SONG);
    app_screen = SCREEN_SAVE;
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_SONG);
    savel_leave();
}

/* F: a song with unsaved changes asks AGAIN: NEW SONG; F again within 3 s starts it; after 3 s it asks again */
static void test_new_song_again_when_unsaved(void)
{
    sl_view_t v = state();
    int i;

    v.chg = 9;
    show(&v);
    app_again = 0;
    CHECK(key(ACT_TILE, 11) == 1);
    CHECK(n_files == 0 && app_screen == SCREEN_SAVE);
    CHECK(has(LV_HELP_Y, 1, "AGAIN: NEW SONG"));
    CHECK(app_again == SAVEL_AGAIN_FRAMES);   /* no autosave while it asks (files.h) */
    CHECK(key(ACT_TILE, 11) == 1);
    CHECK(n_files == 1 && file_job == FJ_NEW && file_arg == 0 && file_screen == SCREEN_TRACKS);
    /* 3 s later (150 frames) it asks again */
    show(&v);
    key(ACT_TILE, 11);
    for (i = 0; i < 151; i++)
        again(&v, 0);
    key(ACT_TILE, 11);
    CHECK(n_files == 0 && app_screen == SCREEN_SAVE);
    /* another tile in between: asks again */
    key(ACT_TILE, 12);
    key(ACT_TILE, 11);
    CHECK(n_files == 0);
    key(ACT_TILE, 11);
    CHECK(n_files == 1 && file_job == FJ_NEW);
    /* saved: at once */
    v.chg_saved = v.chg;
    show(&v);
    key(ACT_TILE, 11);
    CHECK(n_files == 1 && file_job == FJ_NEW && file_screen == SCREEN_TRACKS);
    savel_leave();
}

/* Any key but the confirming one cancels AGAIN: NEW SONG, and does its own job */
static void test_new_song_again_any_key_cancels(void)
{
    sl_view_t v = state();

    v.chg = 9;
    show(&v);
    key(ACT_TILE, 11);
    CHECK(has(LV_HELP_Y, 1, "AGAIN: NEW SONG"));
    CHECK(key(ACT_PLAY, 0) == 0);
    CHECK(app_again == 0);
    CHECK(!strstr(host_row(LV_HELP_Y), "AGAIN"));
    key(ACT_TILE, 11);
    CHECK(n_files == 0);
    CHECK(has(LV_HELP_Y, 1, "AGAIN: NEW SONG"));
    key(ACT_TILE, 0x80 | 11);
    key(ACT_TILE, 11);
    CHECK(n_files == 1 && file_job == FJ_NEW);
    savel_leave();
}

/* C does nothing (SLOOP key 15 is empty), and neither do 5-8 nor the arrows */
static void test_c_does_nothing(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_TILE, 14) == 1);
    CHECK(key(ACT_PAGE, 1) == 1);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1);
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);
    CHECK(n_ops == 0 && n_files == 0 && app_screen == SCREEN_SAVE);
    savel_leave();
}

/* V opens SONG (the layer closed first); S+O and BREAK close the layer, to where it was opened; another layer key
 * closes it and goes on to main; SPACE and ENTER go to main */
static void test_v_and_closing(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_TILE, 15) == 1);
    CHECK(app_screen == SCREEN_SONG && n_files == 0);
    show(&v);
    CHECK(key(ACT_LAYER, LET_O) == 1 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_LAYER, LET_S) == 0 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_LAYER, LET_F) == 0 && app_screen == SCREEN_TRACKS);   /* PUNCH (plan 5a T6): as S+S */
    app_screen = SCREEN_PUNCH;            /* opened over PUNCH: S+F goes back to it */
    savel_open();
    CHECK(key(ACT_LAYER, LET_F) == 1 && app_screen == SCREEN_PUNCH);
    show(&v);
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_REC, 0) == 0 && app_screen == SCREEN_SAVE);
    /* opened over SONG: back to SONG */
    app_screen = SCREEN_SONG;
    savel_open();
    CHECK(app_screen == SCREEN_SAVE);
    key(ACT_HOME, 0);
    CHECK(app_screen == SCREEN_SONG);
    savel_leave();
}

/* A message for 1.5 s, NO PI while it lasts; a small change writes only what changed */
static void test_help_status_partial(void)
{
    sl_view_t v = state();
    int i;

    show(&v);
    savel_help("SAVED A");
    CHECK(has(LV_HELP_Y, 1, "SAVED A"));
    for (i = 0; i < 76; i++)
        again(&v, 0);
    CHECK(has(LV_HELP_Y, 1, "1-4 PLAY"));
    savel_status("NO PI");
    CHECK(has(LV_HELP_Y, 1, "NO PI"));
    savel_status(0);
    CHECK(has(LV_HELP_Y, 1, "1-4 PLAY"));
    host_calls = host_cells = 0;
    again(&v, 0);
    CHECK(host_cells == 0);
    v.sec_live = 1;
    again(&v, SLD_SONG);
    CHECK(host_cells > 0 && host_cells <= 2 * 4 * LV_TILE_W + 2);
    savel_leave();
    CHECK(host_styles == scr_styles_m2);
}

/* The full draw: what it costs, and the tiles of the layer within the 256 */
static void test_full_draw_work(void)
{
    sl_view_t v = state();

    scr_init();
    app_screen = SCREEN_TRACKS;
    savel_open();
    host_calls = host_cells = 0;
    savel_draw(&v, SLD_ALL, 1);
    CHECK(host_calls <= 400);
    CHECK(host_cells <= 4200);
    CHECK(SVT_END <= 256);
    savel_draw(0, 0, 1);                  /* no state yet: no crash */
    savel_leave();
}

int main(void)
{
    RUN(test_tiles_drawn);
    RUN(test_lit_and_framed);
    RUN(test_tile_q_stores_a);
    RUN(test_tile_2_plays_b);
    RUN(test_row4_song_keys);
    RUN(test_title_dot_when_unsaved);
    RUN(test_corner);
    RUN(test_chain_sub_line);
    RUN(test_row3_closes_layer_then_file);
    RUN(test_new_song_again_when_unsaved);
    RUN(test_new_song_again_any_key_cancels);
    RUN(test_c_does_nothing);
    RUN(test_v_and_closing);
    RUN(test_help_status_partial);
    RUN(test_full_draw_work);
    T_DONE();
}
