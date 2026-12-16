/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of saveas.c (SAVE AS, typing a name, spec 10.17, mockup m4-files.html screen 4) on a fake card
 * (esx_fake.c), through the host screen (scr_host.c): the field starts with the current name, typing and rubbing out
 * at the cursor, 32 at most, NAME?, ENTER AGAIN: REPLACE for a name another file has (no case), the own name without
 * asking, BREAK, the names underneath (from the list of open.c) and the keys it takes. app_file is a double that
 * records the job and answers FR_EXISTS as files.c does: FJ_SAVEAS, a file of that name on the card (no case), and not
 * the song own name. Built with open.c, shared.c and names.c. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "t.h"
#include "scr_host.h"
#include "esx_fake.h"
#include "kbd.h"
#include "../saveas.h"
#include "../open.h"
#include "../fname.h"
#include "../files.h"
#include "../cards.h"
#include "../layout.h"
#include "../screens.h"
#include "../launch.h"
#include "../../proto/sloop_cmd.h"

/* What kbd.asm, main.c, cards.c and files.c own on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track, kbd_base = 48;
sl_view_t app_view;
vals_t app_vals;
al_t app_link;
uint8_t app_screen;
char files_title[41];
char files_cnr[6];
char app_fname[33];
uint8_t app_again;
uint8_t app_list_page = 70;
uint8_t files_host_list[OL_PAGE];
lv_t launch_lv;                       /* launch.c: LV.files, the files step of the launch */

#define DIR "C:/NEXTBOX/SONGS/"

/* main.c app_file: records the job, the name and the screen at the call */
static int n_files;
static uint8_t file_job, file_screen, file_ret = FR_STARTED;
static char file_name[40];

uint8_t app_file(uint8_t job, uint16_t arg)
{
    char p[80];

    (void)arg;
    n_files++;
    file_job = job;
    file_screen = app_screen;
    strcpy(file_name, app_fname);
    snprintf(p, sizeof p, DIR "%s.nxb", app_fname);
    if (job == FJ_SAVEAS && !fn_eq(app_fname, files_title) && esx_fake_exists(p))
        return FR_EXISTS;
    return file_ret;
}

/* ---- the card ---- */

static void nxb(const char *name)
{
    uint8_t b[64];
    char p[300];

    memset(b, 0, sizeof b);
    memcpy(b, "NXB1", 4);
    b[4] = 16;
    b[8] = 1;
    b[9] = 1;
    snprintf(p, sizeof p, DIR "%s", name);
    esx_fake_put(p, b, sizeof b);
}

static void card(void)
{
    esx_fake_reset();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir("C:/NEXTBOX/SONGS");
}

/* ---- the screen ---- */

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

static int row_has(uint8_t y, const char *s)
{
    return strstr(host_row(y), s) != 0;
}

static uint8_t key(act_kind_t k, int a)
{
    act_t r;

    r.k = k;
    r.arg = (int8_t)a;
    return saveas_key(r, 0);
}

static void type(const char *s)
{
    while (*s)
        key(ACT_CHAR, *s++);
}

static void frames(int n)
{
    while (n--)
        saveas_draw(&app_view, 0, 0);
}

/* Attached, stopped; the song is title; SAVE AS opened from TRACKS and drawn in full, then n frames */
static void show(const char *title, int n)
{
    memset(&app_view, 0, sizeof app_view);
    app_view.bpm = 92;
    app_link.pi_ok = app_link.have = 1;
    app_list_page = 70;
    memset(files_title, 0, sizeof files_title);
    strncpy(files_title, title, 40);
    memset(app_fname, 0x55, sizeof app_fname);          /* what was there before */
    saveas_forget();
    app_again = 0;
    scr_init();
    app_screen = SCREEN_TRACKS;
    saveas_open();
    saveas_draw(&app_view, SLD_ALL, 1);
    frames(n);
    n_files = 0;
    file_ret = FR_STARTED;
}

/* The cursor is at column x of the name row: that cell in black on white, and no other cell of the field */
static int cursor_at(uint8_t x)
{
    uint8_t i, n = 0;

    for (i = 2; i < LA_BOX_X1; i++)
        n += host_pal[LA_NAME_Y][i] == PAL_INV_WHITE;
    return n == 1 && host_pal[LA_NAME_Y][x] == PAL_INV_WHITE;
}

/* ---- the tests ---- */

/* The field starts with the current name, the cursor after it; the header, the frame, the names underneath */
static void test_starts_with_name(void)
{
    card();
    nxb("MY TUNE.nxb");
    nxb("SONG-001.nxb");
    show("MY TUNE", 0);
    CHECK(app_screen == SCREEN_SAVEAS);
    CHECK(strcmp(app_fname, "MY TUNE") == 0);
    CHECK(has(LA_NAME_Y, LA_NAME_X, "MY TUNE "));
    CHECK(cursor_at(LA_NAME_X + 7));
    CHECK(has(LA_NAME_Y, LA_LEN_X, "7/32"));
    CHECK(has(LA_LABEL_Y, 1, "NAME"));
    CHECK(host_ch[LA_BOX_Y][1] == TL_FRAME_TL && host_ch[LA_BOX_Y][LA_BOX_X1] == TL_FRAME_TR);
    CHECK(host_ch[LA_NAME_Y][1] == TL_FRAME_L && host_ch[LA_NAME_Y][LA_BOX_X1] == TL_FRAME_R);
    CHECK(host_ch[LA_BOX_Y + 2][1] == TL_FRAME_BL && host_ch[LA_BOX_Y + 2][LA_BOX_X1] == TL_FRAME_BR);
    CHECK(has(LV_SUB_Y, LA_SUB_X, "C:/NEXTBOX/SONGS/"));
    CHECK(host_glyph[OT_TITLE] == 'S' && host_glyph[OT_TITLE + 4 * 6] == 'S');   /* SAVE AS at 2 x */
    CHECK(has(0, LV_BPM_X, "92 BPM"));
    CHECK(row_has(LA_NOTE_Y, "ENTER SAVES"));
    CHECK(has(LA_HEAD_Y, 1, "SONGS IN THE FOLDER"));
    CHECK(row_has(LV_HELP_Y, "BREAK CANCEL"));
    CHECK(has(LA_LIST_Y, 1, "READING"));                /* the folder is read a step a frame */
    frames(6);
    CHECK(has(LA_LIST_Y, 1, "MY TUNE ") && host_pal[LA_LIST_Y][1] == PAL_G4);   /* the open song */
    CHECK(has(LA_LIST_Y + 1, 1, "SONG-001 ") && host_pal[LA_LIST_Y + 1][1] == PAL_G3);
    CHECK(esx_fake_open_handles() == 0);
    /* a longer name from elsewhere: the first 32 */
    show("A NAME FROM THE CARD THAT IS LONGER THAN 32", 0);
    CHECK(strlen(app_fname) == 32 && strncmp(app_fname, "A NAME FROM THE CARD THAT IS LON", 32) == 0);
    CHECK(cursor_at(LA_NAME_X + 32));
    /* an empty folder says so */
    card();
    show("", 6);
    CHECK(has(LA_LIST_Y, 1, "NO SONGS"));
    CHECK(app_fname[0] == 0 && cursor_at(LA_NAME_X));
    /* no list page: NO MEMORY underneath (a save needs none) */
    nxb("A.nxb");
    app_list_page = 0;
    scr_init();
    saveas_open();
    saveas_draw(&app_view, SLD_ALL, 1);
    frames(2);
    CHECK(has(LA_LIST_Y, 1, "NO MEMORY"));
    app_list_page = 70;
}

/* Characters go in at the cursor; LEFT RIGHT move it; DELETE rubs out the one before it */
static void test_type_and_rub(void)
{
    card();
    show("TUNE", 2);
    CHECK(key(ACT_CHAR, ' ') == 1);
    type("2");
    CHECK(strcmp(app_fname, "TUNE 2") == 0);
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1);
    key(ACT_DIAL_CHANGE, -1);
    type("V");
    CHECK(strcmp(app_fname, "TUNEV 2") == 0);
    frames(1);
    CHECK(has(LA_NAME_Y, LA_NAME_X, "TUNEV 2 "));
    CHECK(cursor_at(LA_NAME_X + 5));
    CHECK(has(LA_NAME_Y, LA_LEN_X, "7/32"));
    CHECK(key(ACT_CLEAR, 0) == 1);                      /* DELETE (SR_DELTAP) */
    CHECK(strcmp(app_fname, "TUNE 2") == 0);
    frames(1);
    CHECK(has(LA_NAME_Y, LA_NAME_X, "TUNE 2 ") && cursor_at(LA_NAME_X + 4));
    CHECK(has(LA_NAME_Y, LA_LEN_X, "6/32"));
    /* to the start: LEFT and DELETE do nothing more; RIGHT stops at the end */
    key(ACT_DIAL_CHANGE, -10);                          /* C+LEFT is LEFT */
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_CLEAR, 0);
    CHECK(strcmp(app_fname, "TUNE 2") == 0);
    type("-_.");
    CHECK(strcmp(app_fname, "-_.TUNE 2") == 0);
    for (int i = 0; i < 12; i++)
        key(ACT_DIAL_CHANGE, 1);
    type("X");
    CHECK(strcmp(app_fname, "-_.TUNE 2X") == 0);
    frames(1);
    CHECK(cursor_at(LA_NAME_X + 10));
    CHECK(n_files == 0);
}

/* 32 characters at most: the 33rd and on do nothing */
static void test_32_max(void)
{
    card();
    show("", 2);
    type("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    CHECK(strlen(app_fname) == 32 && strcmp(app_fname, "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345") == 0);
    key(ACT_DIAL_CHANGE, -1);
    type("Q");
    CHECK(strcmp(app_fname, "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345") == 0);
    key(ACT_CLEAR, 0);
    type("Q");
    CHECK(strcmp(app_fname, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123Q5") == 0);
    frames(1);
    CHECK(has(LA_NAME_Y, LA_NAME_X, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123Q5"));
    CHECK(has(LA_NAME_Y, LA_LEN_X, "32/32"));
    CHECK(host_ch[LA_NAME_Y][LA_BOX_X1] == TL_FRAME_R);  /* the frame stays */
}

/* An empty name, or one of only spaces and dots: NAME?, no job */
static void test_name_refused(void)
{
    card();
    show("", 2);
    CHECK(key(ACT_REC, 0) == 1);
    frames(1);
    CHECK(n_files == 0 && app_screen == SCREEN_SAVEAS);
    CHECK(has(LV_HELP_Y, 1, "NAME?"));
    type(" . .");
    key(ACT_REC, 0);
    CHECK(n_files == 0 && app_screen == SCREEN_SAVEAS);
    /* the message goes after 1.5 s */
    frames(OPEN_HELP_FRAMES + 1);
    CHECK(!row_has(LV_HELP_Y, "NAME?") && row_has(LV_HELP_Y, "BREAK CANCEL"));
    /* a real character: it saves, and SAVE AS goes back to TRACKS */
    type("A");
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS && strcmp(file_name, " . .A") == 0);
    CHECK(file_screen == SCREEN_SAVEAS && app_screen == SCREEN_TRACKS);
}

/* A name another file has: ENTER AGAIN: REPLACE; ENTER within 3 s replaces it; anything between asks again */
static void test_replace_again(void)
{
    card();
    nxb("OTHER.nxb");
    show("MY TUNE", 2);
    for (int i = 0; i < 7; i++)
        key(ACT_CLEAR, 0);
    type("OTHER");
    CHECK(key(ACT_REC, 0) == 1);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS && strcmp(file_name, "OTHER") == 0);
    CHECK(app_screen == SCREEN_SAVEAS);
    frames(1);
    CHECK(has(LV_HELP_Y, 1, "ENTER AGAIN: REPLACE"));
    CHECK(app_again > 0);                               /* no autosave while it asks */
    CHECK(key(ACT_REC, 0) == 1);
    CHECK(n_files == 2 && file_job == FJ_SAVEAS_FORCE && strcmp(file_name, "OTHER") == 0);
    CHECK(app_screen == SCREEN_TRACKS);
    /* a key between: it asks again */
    show("OTHER2", 2);
    key(ACT_CLEAR, 0);
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS);
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_REC, 0);
    CHECK(n_files == 2 && file_job == FJ_SAVEAS);
    /* 3 s later: it asks again */
    frames(OPEN_AGAIN_FRAMES + 1);
    key(ACT_REC, 0);
    CHECK(n_files == 3 && file_job == FJ_SAVEAS && app_screen == SCREEN_SAVEAS);
    key(ACT_REC, 0);
    CHECK(n_files == 4 && file_job == FJ_SAVEAS_FORCE && app_screen == SCREEN_TRACKS);
    /* refused (the reason comes through saveas_help from main): SAVE AS stays with the name */
    show("NEW ONE", 2);
    file_ret = FR_REFUSED;
    key(ACT_REC, 0);
    CHECK(n_files == 1 && app_screen == SCREEN_SAVEAS && strcmp(app_fname, "NEW ONE") == 0);
    saveas_help("STOP FIRST");
    CHECK(has(LV_HELP_Y, 1, "STOP FIRST"));
}

/* Names compare without case: song 1 is the file SONG 1.nxb, so it asks */
static void test_replace_case_twin_asks_again(void)
{
    card();
    nxb("SONG 1.nxb");
    nxb("song 0.nxb");
    show("song 0", 6);
    key(ACT_CLEAR, 0);
    type("1");
    CHECK(strcmp(app_fname, "song 1") == 0);
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS && app_screen == SCREEN_SAVEAS);
    frames(1);
    CHECK(has(LV_HELP_Y, 1, "ENTER AGAIN: REPLACE"));
    key(ACT_REC, 0);
    CHECK(n_files == 2 && file_job == FJ_SAVEAS_FORCE && strcmp(file_name, "song 1") == 0);
    CHECK(app_screen == SCREEN_TRACKS);
}

/* The song own name saves without asking (the file is its own), in any case */
static void test_own_name_no_ask(void)
{
    card();
    nxb("MY TUNE.nxb");
    show("MY TUNE", 6);
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS && strcmp(file_name, "MY TUNE") == 0);
    CHECK(app_screen == SCREEN_TRACKS);
    show("My Tune", 6);
    for (int i = 0; i < 7; i++)
        key(ACT_CLEAR, 0);
    type("MY TUNE");
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_job == FJ_SAVEAS && app_screen == SCREEN_TRACKS);
}

/* BREAK cancels: no job, the song keeps its name, and the next SAVE AS starts from it again */
static void test_break_keeps_typed_name(void)
{
    card();
    show("MY TUNE", 2);
    type(" V2");
    CHECK(key(ACT_HOME, 0) == 1);
    CHECK(app_screen == SCREEN_SAVE && n_files == 0);   /* one level up: the SAVE layer that opened it */
    CHECK(strcmp(files_title, "MY TUNE") == 0);
    app_screen = SCREEN_TRACKS;
    saveas_open();                                      /* the same song: the typed name stays */
    CHECK(strcmp(app_fname, "MY TUNE V2") == 0);
    saveas_draw(&app_view, SLD_ALL, 1);
    CHECK(cursor_at(LA_NAME_X + 10));
    key(ACT_HOME, 0);
    strcpy(files_title, "OTHER");                       /* another song: the field is its name */
    app_screen = SCREEN_TRACKS;
    saveas_open();
    CHECK(strcmp(app_fname, "OTHER") == 0);
    show("MY TUNE", 2);                                 /* a started save: the next SAVE AS refills */
    type("X");
    key(ACT_REC, 0);
    CHECK(n_files == 1 && app_screen == SCREEN_TRACKS);
    app_screen = SCREEN_TRACKS;
    saveas_open();
    CHECK(strcmp(app_fname, "MY TUNE") == 0);
    /* rubbing out only: the shortened name stays across BREAK */
    show("MY TUNE", 2);
    key(ACT_CLEAR, 0);
    key(ACT_HOME, 0);
    app_screen = SCREEN_TRACKS;
    saveas_open();
    CHECK(strcmp(app_fname, "MY TUN") == 0);
    /* two titles of equal digit sum: the typed name is not kept for the other */
    show("SONG-003", 2);
    type("X");
    key(ACT_HOME, 0);
    strcpy(files_title, "SONG-012");
    app_screen = SCREEN_TRACKS;
    saveas_open();
    CHECK(strcmp(app_fname, "SONG-012") == 0);
    /* after a question too: BREAK, no job */
    card();
    nxb("OTHER.nxb");
    show("OTHER", 2);
    type("S");
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_CLEAR, 0);
    CHECK(strcmp(app_fname, "OTHES") == 0);
    key(ACT_HOME, 0);
    CHECK(n_files == 0 && app_screen == SCREEN_SAVE);
}

/* ENTER, the sound and tempo keys and the rest never reach main from here (no SLC_REC, no sound or tempo change);
 * SPACE (the transport, from files_held), EDIT and C+EDIT do */
static void test_keys_taken(void)
{
    card();
    show("A", 2);
    CHECK(key(ACT_SOUND, 1) == 1 && key(ACT_SOUND, -1) == 1);
    CHECK(key(ACT_TEMPO, 1) == 1 && key(ACT_TEMPO, -10) == 1);
    CHECK(key(ACT_DIAL_PREV, 0) == 1 && key(ACT_DIAL_NEXT, 0) == 1);
    CHECK(key(ACT_VIS, 0) == 1 && key(ACT_MENU, 0) == 1 && key(ACT_PAGES, 'G') == 1);
    CHECK(key(ACT_NONE, 0) == 1);
    CHECK(strcmp(app_fname, "A") == 0 && n_files == 0 && app_screen == SCREEN_SAVEAS);
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_UNDO, 0) == 0 && key(ACT_REDO, 0) == 0);
    file_ret = FR_REFUSED;
    CHECK(key(ACT_REC, 0) == 1 && n_files == 1);
}

/* The leave of SAVE AS is the one of OPEN: the folder closed when it goes while reading, the screen cleared */
static void test_leave_mid_listing(void)
{
    char n[20];

    card();
    for (int i = 0; i < 30; i++) {
        snprintf(n, sizeof n, "S%02d.nxb", i);
        nxb(n);
    }
    show("S00", 1);
    CHECK(esx_fake_open_handles() == 1);
    open_leave();                                       /* its row in screen_tab (test_screens.c) */
    CHECK(esx_fake_open_handles() == 0);
    CHECK(host_styles == scr_styles_m2);
    /* opened again: read from the start */
    show("S00", 12);
    CHECK(has(LA_LIST_Y, 1, "S00 ") && has(LA_LIST_Y + 17, 1, "S17 ") && has(LA_LIST_Y, 41, "S18 "));
    CHECK(has(LA_LIST_Y + 11, 41, "S29 ") && has(LA_LIST_Y + 12, 41, "    "));
    CHECK(esx_fake_open_handles() == 0);
}

/* While the files step of the launch runs (launch.h LAUNCH_FILES_RUN), the names underneath are not read: READING
 * stays, and the list comes once the step ends */
static void test_waits_for_files_step(void)
{
    int i;

    card();
    nxb("S00.nxb");
    nxb("S01.nxb");
    launch_lv.files = LV_F_RUN;
    show("S00", 20);
    CHECK(esx_fake_calls == 0);
    CHECK(has(LA_LIST_Y, 1, "READING"));
    launch_lv.files = LV_F_DONE;
    for (i = 0; i < 20 && !has(LA_LIST_Y, 1, "S00 "); i++)
        frames(1);
    CHECK(has(LA_LIST_Y, 1, "S00 ") && has(LA_LIST_Y + 1, 1, "S01 "));
    CHECK(esx_fake_open_handles() == 0);
    launch_lv.files = LV_F_NONE;
}

int main(void)
{
    RUN(test_starts_with_name);
    RUN(test_type_and_rub);
    RUN(test_32_max);
    RUN(test_name_refused);
    RUN(test_replace_again);
    RUN(test_replace_case_twin_asks_again);
    RUN(test_own_name_no_ask);
    RUN(test_break_keeps_typed_name);
    RUN(test_keys_taken);
    RUN(test_leave_mid_listing);
    RUN(test_waits_for_files_step);
    T_DONE();
}
