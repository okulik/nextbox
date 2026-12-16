/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of open.c (OPEN, the file browser, spec 10.16, mockup m4-files.html screen 3) on a fake card
 * (esx_fake.c), through the host screen (scr_host.c): the list page it builds (only .nxb, the cap at 255 and the full
 * page, a name cut at 40, a long name skipped), its sorts, the sections from the headers, the open song marked, and
 * its keys (ENTER AGAIN when unsaved, DELETE AGAIN, the open song refused, NO PI, the keys it takes). app_file is a
 * double that records the job. Built with shared.c and names.c. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "t.h"
#include "scr_host.h"
#include "esx_fake.h"
#include "kbd.h"
#include "../open.h"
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

/* main.c app_file: records the job, its arg and the screen at the call; answers file_ret */
static int n_files;
static uint8_t file_job, file_screen, file_ret = FR_STARTED;
static uint16_t file_arg;

uint8_t app_file(uint8_t job, uint16_t arg)
{
    n_files++;
    file_job = job;
    file_arg = arg;
    file_screen = app_screen;
    return file_ret;
}

/* ---- the card ---- */

/* An NXB1 header with mask m, then some bytes */
static void nxb(const char *name, uint8_t m)
{
    uint8_t b[64];
    char p[300];

    memset(b, 0, sizeof b);
    memcpy(b, "NXB1", 4);
    b[4] = 16;
    b[8] = 1;
    b[9] = m;
    b[10] = 0x00;
    b[11] = 0x04;
    memcpy(b + 12, "fm1", 3);
    snprintf(p, sizeof p, DIR "%s", name);
    esx_fake_put(p, b, sizeof b);
}

static void put(const char *name, const char *bytes)
{
    char p[300];

    snprintf(p, sizeof p, DIR "%s", name);
    esx_fake_put(p, (const uint8_t *)bytes, (uint32_t)strlen(bytes));
}

static void card(void)
{
    esx_fake_reset();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir("C:/NEXTBOX/SONGS");
}

/* ---- the list page ---- */

static uint8_t *rec(uint8_t i)
{
    uint8_t *p = files_host_list;

    return p + (p[OL_IDX(i)] | p[OL_IDX(i) + 1] << 8);
}

static uint16_t dirpos(uint8_t i)
{
    return (uint16_t)(rec(i)[OLR_DIRPOS] | rec(i)[OLR_DIRPOS + 1] << 8);
}

/* 1 when record i keeps exactly the name s */
static int name_is(uint8_t i, const char *s)
{
    return rec(i)[OLR_LEN] == strlen(s) && memcmp(rec(i) + OLR_NAME, s, strlen(s)) == 0;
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

static act_t act(act_kind_t k, int a)
{
    act_t r;

    r.k = k;
    r.arg = (int8_t)a;
    return r;
}

static uint8_t key(act_kind_t k, int a)
{
    return open_key(act(k, a), 0);
}

static void frames(int n)
{
    while (n--)
        open_draw(&app_view, 0, 0);
}

/* Attached, stopped, saved; OPEN opened from TRACKS and drawn in full, then frames to read the folder */
static void show(int n)
{
    memset(&app_view, 0, sizeof app_view);
    app_view.bpm = 92;
    app_view.chg = app_view.chg_saved = 3;
    app_link.pi_ok = app_link.have = 1;
    app_list_page = 70;
    scr_init();
    app_screen = SCREEN_TRACKS;
    open_open();
    open_draw(&app_view, SLD_ALL, 1);
    frames(n);
    n_files = 0;
    file_ret = FR_STARTED;
}

/* ---- the list ---- */

/* Only the .nxb files (no case); folders, other files and a bare .nxb are skipped but counted in dirpos */
static void test_list_only_nxb(void)
{
    card();
    nxb("SONG-001.nxb", 1);
    put("notes.txt", "hello");
    put("SETTINGS.CFG", "cfg");
    esx_fake_mkdir(DIR "old.nxb");
    nxb("MY TUNE.NXB", 3);
    put(".nxb", "x");
    put("~SAVING.TMP", "tmp");
    CHECK(open_list_build() == 2);
    /* by name: MY TUNE, SONG-001; the entries before it counted with . and .. */
    CHECK(name_is(0, "MY TUNE.NXB") && dirpos(0) == 6);
    CHECK(name_is(1, "SONG-001.nxb") && dirpos(1) == 2);
    CHECK(rec(0)[OLR_CUT] == 0 && rec(0)[OLR_SEC] == OL_SEC_NONE);
    CHECK(rec(0) - files_host_list >= OL_REC0);
    CHECK(esx_fake_open_handles() == 0);
    /* no folder: nothing, no crash */
    esx_fake_reset();
    CHECK(open_list_build() == 0);
    CHECK(esx_fake_open_handles() == 0);
    /* no list page: nothing read */
    card();
    nxb("A.nxb", 1);
    app_list_page = 0;
    CHECK(open_list_build() == 0);
    CHECK(esx_fake_calls == 0);
    app_list_page = 70;
}

/* Only C:/NEXTBOX on the card (no SONGS yet): an empty list, no error. The folder of before (C:/NEXTBOX/SLOOP) is
 * never listed: its songs do not show, and nothing there changes */
static void test_open_without_songs_folder_lists_nothing(void)
{
    const uint8_t *d;
    uint32_t len;

    esx_fake_reset();
    esx_fake_mkdir("C:/NEXTBOX");
    CHECK(open_list_build() == 0);
    CHECK(esx_fake_open_handles() == 0);
    esx_fake_mkdir("C:/NEXTBOX/SLOOP");
    esx_fake_put("C:/NEXTBOX/SLOOP/OLD.nxb", (const uint8_t *)"NXB1", 4);
    show(5);
    CHECK(open_list_build() == 0);
    CHECK(has(LV_SUB_Y, LV_SUB_X, "C:/NEXTBOX/SONGS/"));
    CHECK(n_files == 0);
    CHECK(esx_fake_open_handles() == 0);
    CHECK(esx_fake_get("C:/NEXTBOX/SLOOP/OLD.nxb", &d, &len) && len == 4 && memcmp(d, "NXB1", 4) == 0);
    CHECK(!esx_fake_exists("C:/NEXTBOX/SONGS"));
}

/* By name, no case, a name before the longer one it starts; comma and full stop sort again */
static void test_sort_name(void)
{
    card();
    nxb("b.nxb", 1);
    nxb("C.nxb", 1);
    nxb("a.nxb", 1);
    nxb("a b.nxb", 1);
    show(10);
    CHECK(name_is(0, "a.nxb") && name_is(1, "a b.nxb") && name_is(2, "b.nxb") && name_is(3, "C.nxb"));
    CHECK(has(LO_HEAD_Y, LO_SORT_X, "BY NAME"));
    CHECK(has(LO_ROW_Y(0), 1, "A "));
    CHECK(has(LO_ROW_Y(1), 1, "A B "));
    /* full stop: by date, no clock: the card order; the cursor stays on the same file */
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);                  /* on a b */
    CHECK(key(ACT_SOUND, 1) == 1);
    frames(1);
    CHECK(name_is(0, "b.nxb") && name_is(1, "C.nxb") && name_is(2, "a.nxb") && name_is(3, "a b.nxb"));
    CHECK(has(LO_HEAD_Y, LO_SORT_X, "BY DATE"));
    CHECK(host_pal[LO_ROW_Y(3)][1] == PO_CURW);         /* a b, now row 3 */
    CHECK(key(ACT_SOUND, -1) == 1);
    frames(1);
    CHECK(name_is(0, "a.nxb") && name_is(3, "C.nxb"));
    CHECK(host_pal[LO_ROW_Y(1)][1] == PO_CURW);
    CHECK(n_files == 0);
}

#define FAT_DATE(y, m, d) ((uint16_t)(((y) - 1980) << 9 | (m) << 5 | (d)))

/* By date with a clock: newest first (the time breaks a tie), the date shown; without one the card order, no date */
static void test_sort_date_newest_first(void)
{
    card();
    nxb("x.nxb", 1);
    nxb("y.nxb", 1);
    nxb("z.nxb", 1);
    nxb("w.nxb", 1);
    esx_fake_date(DIR "x.nxb", FAT_DATE(2026, 12, 5), 0);
    esx_fake_date(DIR "y.nxb", FAT_DATE(2026, 12, 9), 10 << 11);
    esx_fake_date(DIR "z.nxb", FAT_DATE(2026, 12, 9), 9 << 11);
    esx_fake_date(DIR "w.nxb", FAT_DATE(2026, 12, 1), 0);
    esx_fake_clock(1);
    show(10);
    CHECK(rec(0)[OLR_DATE + 2] == (uint8_t)FAT_DATE(2026, 12, 1));   /* w, by name first */
    CHECK(key(ACT_SOUND, 1) == 1);
    frames(1);
    CHECK(name_is(0, "y.nxb") && name_is(1, "z.nxb") && name_is(2, "x.nxb") && name_is(3, "w.nxb"));
    CHECK(has(LO_ROW_Y(0), LO_DATE_X, "09.12.2026"));
    CHECK(has(LO_ROW_Y(2), LO_DATE_X, "05.12.2026"));
    /* no clock (the KS3): the card order, the dates blank */
    esx_fake_clock(0);
    show(10);                                           /* the sort stays by date */
    CHECK(has(LO_HEAD_Y, LO_SORT_X, "BY DATE"));
    CHECK(name_is(0, "x.nxb") && name_is(1, "y.nxb") && name_is(2, "z.nxb") && name_is(3, "w.nxb"));
    CHECK(has(LO_ROW_Y(0), LO_DATE_X, "          "));
    key(ACT_SOUND, -1);
}

/* 300 files: 255 listed, 255 SHOWN in the title; 255 files: all of them, no SHOWN */
static void test_list_cap_255(void)
{
    char n[16];
    int i;

    card();
    for (i = 0; i < 300; i++) {
        snprintf(n, sizeof n, "F%03d.nxb", i);
        nxb(n, 1);
    }
    CHECK(open_list_build() == 255);
    show(60);
    CHECK(has(LV_SUB_Y, LO_SHOWN_X, "255 SHOWN"));
    CHECK(row_has(LO_COUNT_Y, "255 SONGS"));
    card();
    for (i = 0; i < 255; i++) {
        snprintf(n, sizeof n, "F%03d.nxb", i);
        nxb(n, 1);
    }
    show(60);
    CHECK(!row_has(LV_SUB_Y, "SHOWN"));
    CHECK(row_has(LO_COUNT_Y, "255 SONGS"));
}

/* 200 files of 40-character names: as many records as fit in the page, n SHOWN */
static void test_list_page_full(void)
{
    char n[48];
    int i, fit = (OL_PAGE - OL_REC0) / (OLR_NAME + 40);
    uint8_t *e;

    card();
    for (i = 0; i < 200; i++) {
        snprintf(n, sizeof n, "A-SONG-WITH-A-NAME-OF-36-CHARS-%05d.nxb", i);
        CHECK(strlen(n) == 40);
        nxb(n, 1);
    }
    CHECK(fit < 200);
    CHECK(open_list_build() == fit);
    e = rec((uint8_t)(fit - 1));
    CHECK(e + OLR_NAME + 40 <= files_host_list + OL_PAGE);
    show(60);
    snprintf(n, sizeof n, "%d SHOWN", fit);
    CHECK(has(LV_SUB_Y, LO_SHOWN_X, n));
}

/* A name over 40: 40 kept, cut; its header read while the list is built (the full name is at hand only then) */
static void test_name_cut_40(void)
{
    const char *full = "SUNDAY JAM WITH THE LONG NAME THAT IS CUT SHORT.nxb";

    card();
    nxb(full, 0x0B);
    nxb("SHORT.nxb", 1);
    CHECK(open_list_build() == 2);
    CHECK(name_is(0, "SHORT.nxb") && rec(0)[OLR_SEC] == OL_SEC_NONE);
    CHECK(rec(1)[OLR_LEN] == OL_KEEP && rec(1)[OLR_CUT] == 1);
    CHECK(memcmp(rec(1) + OLR_NAME, full, OL_KEEP) == 0);
    CHECK(rec(1)[OLR_SEC] == 0x0B);
    CHECK(esx_fake_open_handles() == 0);
    show(10);
    CHECK(has(LO_ROW_Y(1), 1, "SUNDAY JAM WITH THE LONG NAME THAT IS CU"));
    CHECK(host_ch[LO_ROW_Y(1)][41] == 0);
}

/* A long name over 255 bytes is skipped, but counted in dirpos; 255 is kept */
static void test_long_lfn_skipped(void)
{
    char n[300];

    card();
    memset(n, 'L', 252);
    strcpy(n + 252, ".nxb");                            /* 256 */
    nxb(n, 1);
    memset(n, 'K', 251);
    strcpy(n + 251, ".nxb");                            /* 255 */
    nxb(n, 1);
    nxb("after.nxb", 1);
    CHECK(open_list_build() == 2);
    CHECK(name_is(0, "after.nxb") && dirpos(0) == 4);
    CHECK(rec(1)[OLR_CUT] == 1 && dirpos(1) == 3 && rec(1)[OLR_NAME] == 'K');
}

/* The sections from the header (NXB1 mask), one file a frame, for the rows on screen */
static void test_sections_from_header(void)
{
    uint16_t o;
    uint8_t y = LO_ROW_Y(1);

    card();
    nxb("A.nxb", 0x05);
    nxb("B.nxb", 0x0F);
    nxb("C.nxb", 0x00);
    show(1);
    CHECK(rec(0)[OLR_SEC] == OL_SEC_NONE);              /* the folder read, then sorted: no header yet */
    o = esx_fake_count(ESX_F_OPEN);
    frames(1);
    CHECK(esx_fake_count(ESX_F_OPEN) == o + 1);         /* one file a frame */
    CHECK(rec(0)[OLR_SEC] == 0x05 && rec(1)[OLR_SEC] == OL_SEC_NONE);
    frames(2);
    CHECK(rec(1)[OLR_SEC] == 0x0F && rec(2)[OLR_SEC] == 0x00);
    CHECK(esx_fake_count(ESX_F_OPEN) == o + 3);
    frames(3);
    CHECK(esx_fake_count(ESX_F_OPEN) == o + 3);         /* each once */
    CHECK(esx_fake_open_handles() == 0);
    /* row 0, A: A and C in their colours, B and D not held */
    y = LO_ROW_Y(0);
    CHECK(host_ch[y][LO_SEC_X] == 'A' - 32 && host_pal[y][LO_SEC_X] == PAL_INV_T(0));
    CHECK(host_ch[y][LO_SEC_X + 2] == 0 && host_pal[y][LO_SEC_X + 2] == PAL_HELP);
    CHECK(host_ch[y][LO_SEC_X + 4] == 'C' - 32 && host_pal[y][LO_SEC_X + 4] == PAL_INV_T(2));
    CHECK(host_pal[y][LO_SEC_X + 6] == PAL_HELP);
    y = LO_ROW_Y(1);
    CHECK(host_ch[y][LO_SEC_X + 6] == 'D' - 32 && host_pal[y][LO_SEC_X + 6] == PAL_INV_T(3));
    /* the panel: the file under the cursor */
    CHECK(has(LO_PANEL_Y, 1, "A"));
    CHECK(row_has(LO_PANEL_Y + 2, "2 SECTIONS"));
}

/* A header that does not read: ?, and ENTER says BAD FILE */
static void test_bad_header_question_mark(void)
{
    card();
    put("JUNK.nxb", "THIS IS NOT A SONG AT ALL, NOT EVEN CLOSE");
    put("SHORT.nxb", "NXB1");
    show(5);
    CHECK(rec(0)[OLR_SEC] == OL_SEC_BAD && rec(1)[OLR_SEC] == OL_SEC_BAD);
    CHECK(host_ch[LO_ROW_Y(0)][LO_SEC_X] == '?' - 32);
    CHECK(row_has(LO_PANEL_Y + 2, "BAD FILE"));
    CHECK(key(ACT_REC, 0) == 1);
    frames(1);
    CHECK(n_files == 0);
    CHECK(row_has(LV_HELP_Y, "BAD FILE"));
}

/* ENTER with unsaved changes asks first; the second ENTER within 3 s loads and goes back to TRACKS */
static void test_enter_again_when_unsaved(void)
{
    card();
    nxb("A.nxb", 1);
    nxb("B.nxb", 1);
    show(5);
    app_view.chg = 4;                                   /* unsaved */
    key(ACT_DIAL_NEXT, 0);
    CHECK(key(ACT_REC, 0) == 1);
    frames(1);
    CHECK(n_files == 0 && app_screen == SCREEN_OPEN);
    CHECK(row_has(LV_HELP_Y, "ENTER AGAIN: LOSE CHANGES"));
    CHECK(app_again > 0);                               /* no autosave while it asks */
    CHECK(key(ACT_REC, 0) == 1);
    CHECK(n_files == 1 && file_job == FJ_OPEN && file_arg == 1 && file_screen == SCREEN_OPEN);
    CHECK(app_screen == SCREEN_TRACKS);
    /* another key between: it asks again */
    show(5);
    app_view.chg = 4;
    key(ACT_REC, 0);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_REC, 0);
    CHECK(n_files == 0);
    /* 3 s later: it asks again */
    frames(OPEN_AGAIN_FRAMES + 1);
    key(ACT_REC, 0);
    CHECK(n_files == 0);
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_arg == 1);
    /* saved: at once */
    show(5);
    key(ACT_REC, 0);
    CHECK(n_files == 1 && file_job == FJ_OPEN && file_arg == 0);
    /* refused (the message comes through open_help): OPEN stays */
    show(5);
    file_ret = FR_REFUSED;
    key(ACT_REC, 0);
    CHECK(n_files == 1 && app_screen == SCREEN_OPEN);
    /* no Pi: it lists, ENTER says NO PI */
    show(5);
    app_link.pi_ok = 0;
    key(ACT_REC, 0);
    frames(1);
    CHECK(n_files == 0 && row_has(LV_HELP_Y, "NO PI"));
    CHECK(row_has(LO_ROW_Y(0), "A"));
}

/* DELETE asks, the second DELETE deletes; the row goes at once, the entries after it move up in the folder */
/* SPACE while ENTER AGAIN: LOSE CHANGES asks: main plays, and the question is gone */
static void test_space_cancels_again(void)
{
    card();
    nxb("A.nxb", 1);
    nxb("B.nxb", 1);
    show(5);
    app_view.chg = 4;                                   /* unsaved */
    key(ACT_DIAL_NEXT, 0);
    key(ACT_REC, 0);
    frames(1);
    CHECK(n_files == 0 && row_has(LV_HELP_Y, "ENTER AGAIN: LOSE CHANGES"));
    CHECK(key(ACT_PLAY, 0) == 0);                       /* main plays */
    key(ACT_REC, 0);
    CHECK(n_files == 0);                                /* it asks again */
    frames(1);
    CHECK(row_has(LV_HELP_Y, "ENTER AGAIN: LOSE CHANGES"));
}

static void test_delete_again_then_gone(void)
{
    card();
    nxb("A.nxb", 1);
    nxb("B.nxb", 1);
    nxb("C.nxb", 1);
    show(5);
    app_link.pi_ok = 0;                                 /* DELETE needs no Pi */
    key(ACT_DIAL_NEXT, 0);
    CHECK(key(ACT_CLEAR, 0) == 1);
    frames(1);
    CHECK(n_files == 0 && row_has(LV_HELP_Y, "DELETE AGAIN: GONE"));
    CHECK(key(ACT_CLEAR, 0) == 1);
    CHECK(n_files == 1 && file_job == FJ_DELETE && file_arg == 1);
    CHECK(app_screen == SCREEN_OPEN);
    frames(1);
    CHECK(name_is(0, "A.nxb") && name_is(1, "C.nxb"));
    CHECK(dirpos(0) == 2 && dirpos(1) == 3);
    CHECK(row_has(LO_ROW_Y(1), "C") && !row_has(LO_ROW_Y(2), "C"));
    CHECK(row_has(LO_COUNT_Y, "2 SONGS"));
    /* refused: the row stays */
    file_ret = FR_REFUSED;
    key(ACT_CLEAR, 0);
    key(ACT_CLEAR, 0);
    CHECK(n_files == 2);
    CHECK(name_is(1, "C.nxb"));
}

/* The open song cannot be deleted: OPEN SONG, no question */
static void test_delete_open_song_refused(void)
{
    card();
    nxb("SONG-001.nxb", 1);
    nxb("song-002.nxb", 1);
    strcpy(files_title, "SONG-002");
    show(5);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_CLEAR, 0);
    frames(1);
    CHECK(row_has(LV_HELP_Y, "OPEN SONG"));
    key(ACT_CLEAR, 0);
    CHECK(n_files == 0);
    memset(files_title, 0, sizeof files_title);
}

/* The open song is marked: its name equal, no case (a name cut at 40 by its first 40) */
static void test_open_song_marked(void)
{
    const char *full = "SUNDAY JAM WITH THE LONG NAME THAT IS CUT SHORT.nxb";

    card();
    nxb("my tune.nxb", 1);
    nxb("MY TUNE 2.nxb", 1);
    nxb(full, 1);
    strcpy(files_title, "MY TUNE");
    show(5);
    CHECK(has(LO_ROW_Y(0), LO_MARK_X, "OPEN") && host_pal[LO_ROW_Y(0)][LO_MARK_X] == PO_CURG);
    CHECK(!has(LO_ROW_Y(1), LO_MARK_X, "OPEN"));
    CHECK(!has(LO_ROW_Y(2), LO_MARK_X, "OPEN"));
    key(ACT_DIAL_NEXT, 0);
    frames(1);
    CHECK(has(LO_ROW_Y(0), LO_MARK_X, "OPEN") && host_pal[LO_ROW_Y(0)][LO_MARK_X] == PAL_T2);
    memcpy(files_title, full, 40);
    files_title[40] = 0;
    open_draw(&app_view, 0, 1);
    CHECK(has(LO_ROW_Y(2), LO_MARK_X, "OPEN"));
    CHECK(!has(LO_ROW_Y(0), LO_MARK_X, "OPEN"));
    /* a title of 38 whose file name is cut: its first 38, then the dot of .nxb; not a longer name that starts it */
    card();
    nxb("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789AB.nxb", 1);
    nxb("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789ABCD.nxb", 1);
    strcpy(files_title, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789AB");
    show(5);
    CHECK(has(LO_ROW_Y(0), LO_MARK_X, "OPEN"));
    CHECK(!has(LO_ROW_Y(1), LO_MARK_X, "OPEN"));
    memset(files_title, 0, sizeof files_title);
}

/* A cut name is the open song only when the title is 37..40 long and the tail kept is the start of .nxb (no case):
 * SONG is not SONG.backup-... (a name from elsewhere), so that file deletes and the panel says what ENTER replaces */
static void test_open_song_cut_tail(void)
{
    card();
    nxb("SONG.backup-copied-from-another-card-long.nxb", 1);
    nxb("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789A.NXB", 1);    /* 37, then .NX kept */
    nxb("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789A.nqq.nxb", 1);
    strcpy(files_title, "SONG");
    show(5);
    CHECK(name_is(2, "SONG.backup-copied-from-another-card-lon"));
    CHECK(!has(LO_ROW_Y(2), LO_MARK_X, "OPEN"));
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_NEXT, 0);
    frames(1);
    CHECK(row_has(LO_PANEL_Y + 4, "(REPLACES SONG)"));
    key(ACT_CLEAR, 0);
    frames(1);
    CHECK(row_has(LV_HELP_Y, "DELETE AGAIN: GONE"));
    key(ACT_CLEAR, 0);
    CHECK(n_files == 1 && file_job == FJ_DELETE && file_arg == 2);
    strcpy(files_title, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789A");
    show(5);
    CHECK(name_is(1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789A.NX"));   /* .nq sorts before .NX */
    CHECK(!has(LO_ROW_Y(0), LO_MARK_X, "OPEN"));
    CHECK(has(LO_ROW_Y(1), LO_MARK_X, "OPEN"));
    memset(files_title, 0, sizeof files_title);
}

/* The keys it takes (nothing from here reaches main as a record toggle, a sound or a tempo change), the arrows at
 * the ends, BREAK back to the SAVE layer, the full draw and the leave */
static void test_keys_taken(void)
{
    char b[16];
    int n;

    card();
    nxb("A.nxb", 1);
    nxb("B.nxb", 1);
    app_link.pi_ok = 0;
    show(5);
    CHECK(key(ACT_TEMPO, 1) == 1 && key(ACT_TEMPO, -10) == 1);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && key(ACT_TRACK, 0) == 1);
    CHECK(key(ACT_UNDO, 0) == 0 && key(ACT_REDO, 0) == 0);
    CHECK(key(ACT_DIAL_PREV, 0) == 1);
    frames(1);
    CHECK(host_pal[LO_ROW_Y(0)][1] == PO_CURW);
    CHECK(open_key(act(ACT_DIAL_NEXT, 0), 1) == 1 && open_key(act(ACT_DIAL_NEXT, 0), 1) == 1);
    frames(1);
    CHECK(host_pal[LO_ROW_Y(1)][1] == PO_CURW && host_pal[LO_ROW_Y(0)][1] == PAL_G4);
    /* the screen: OPEN at 2 x, the folder, the headings, the help line */
    CHECK(host_glyph[OT_TITLE] == 'O' && host_glyph[OT_TITLE + 12] == 'N');
    CHECK(has(LV_SUB_Y, LV_SUB_X, "C:/NEXTBOX/SONGS/"));
    CHECK(has(LO_HEAD_Y, 1, "NAME") && has(LO_HEAD_Y, LO_SEC_X, "SECTIONS") && has(LO_HEAD_Y, LO_DATE_X, "SAVED"));
    CHECK(row_has(LV_HELP_Y, "ENTER LOAD"));
    CHECK(has(0, LV_BPM_X, "92 BPM"));
    CHECK(OT_END <= 256);
    /* BREAK: one level up, to the SAVE layer that opened it (not to the screen under the layer) */
    CHECK(key(ACT_HOME, 0) == 1);
    CHECK(app_screen == SCREEN_SAVE);
    open_leave();
    CHECK(host_styles == scr_styles_m2);
    /* gone while the folder is still being read: the folder closed; opened again, read again from the start */
    card();
    for (n = 0; n < 40; n++) {
        snprintf(b, sizeof b, "S%02d.nxb", n);
        nxb(b, 1);
    }
    show(0);
    CHECK(esx_fake_open_handles() == 1);
    key(ACT_HOME, 0);
    open_leave();
    CHECK(esx_fake_open_handles() == 0);
    show(0);
    CHECK(esx_fake_open_handles() == 1);
    app_screen = SCREEN_TRACKS;
    open_open();                                        /* (opened again without a leave between) */
    open_draw(&app_view, SLD_ALL, 1);
    frames(10);
    CHECK(esx_fake_open_handles() == 0);
    CHECK(row_has(LO_COUNT_Y, "40 SONGS") && name_is(39, "S39.nxb"));
    /* an empty folder, no state yet: no crash, keys do nothing */
    card();
    scr_init();
    open_open();
    open_draw(0, SLD_ALL, 1);
    frames(2);
    CHECK(row_has(LO_COUNT_Y, "NO SONGS"));
    CHECK(key(ACT_REC, 0) == 1 && key(ACT_CLEAR, 0) == 1 && key(ACT_DIAL_NEXT, 0) == 1);
    CHECK(n_files == 0);
    open_leave();
}


/* The list in steps (open_list_step, a frame each): never more than OPEN_DIR_BATCH folder entries, one header (a
 * name cut at 40) or OPEN_SORT_BATCH records sorted in one step; a sort asked runs in steps too, the rows stay as
 * they were meanwhile, and the cursor stays on its file */
static void test_steps_bounded(void)
{
    char n[64];
    int i, steps = 0, sorting = 0;
    uint16_t rd, op;

    card();
    for (i = 0; i < 100; i++) {
        snprintf(n, sizeof n, "SONG-%03d.nxb", 99 - i);       /* the card order against the name order */
        nxb(n, 1);
    }
    for (i = 0; i < 3; i++) {
        snprintf(n, sizeof n, "A NAME FROM A PC THAT GOES ON PAST FORTY CHARACTERS %d.nxb", i);
        nxb(n, 1);
    }
    open_list_start();
    do {
        rd = esx_fake_count(ESX_F_READDIR);
        op = esx_fake_count(ESX_F_OPEN);
        i = open_list_step();
        CHECK(esx_fake_count(ESX_F_READDIR) - rd <= OPEN_DIR_BATCH);
        CHECK(esx_fake_count(ESX_F_OPEN) - op <= 1);
        if (esx_fake_count(ESX_F_READDIR) == rd && !i)
            sorting++;
        steps++;
    } while (!i && steps < 1000);
    CHECK(i == 1);
    /* 103 records: the last sort step ends the list, so ceil(103 / 16) - 1 steps without a read before it */
    CHECK(sorting == (103 + OPEN_SORT_BATCH - 1) / OPEN_SORT_BATCH - 1);
    CHECK(name_is(0, "A NAME FROM A PC THAT GOES ON PAST FORTY") && name_is(3, "SONG-000.nxb"));
    CHECK(name_is(102, "SONG-099.nxb"));
    CHECK(esx_fake_open_handles() == 0);
    /* on the screen: full stop sorts by date (the card order) in steps; the cursor stays on SONG-001 */
    show(40);
    for (i = 0; i < 4; i++)
        key(ACT_DIAL_NEXT, 0);
    frames(1);
    CHECK(has(LO_PANEL_Y, 1, "SONG-001"));
    key(ACT_SOUND, 1);
    frames(1);
    CHECK(row_has(LO_COUNT_Y, "READING"));
    CHECK(has(LO_ROW_Y(4), 1, "SONG-001"));             /* the rows as they were */
    key(ACT_DIAL_NEXT, 0);                              /* nothing while it sorts */
    frames(10);
    CHECK(row_has(LO_COUNT_Y, "103 SONGS"));
    CHECK(name_is(0, "SONG-099.nxb") && name_is(98, "SONG-001.nxb"));
    CHECK(has(LO_PANEL_Y, 1, "SONG-001"));
    CHECK(host_pal[LO_ROW_Y(LO_ROWS - 1)][1] == PO_CURW);   /* the cursor scrolled into view at the bottom */
    key(ACT_SOUND, -1);
    frames(10);
    CHECK(has(LO_PANEL_Y, 1, "SONG-001"));
}

/* While the files step of the launch runs (launch.h LAUNCH_FILES_RUN), OPEN reads neither the folder nor a header:
 * the list waits, and goes on once the step ends; then the headers wait the same way */
static void test_waits_for_files_step(void)
{
    uint16_t c;
    int i;

    card();
    nxb("SONG-001.nxb", 1);
    nxb("SONG-002.nxb", 3);
    launch_lv.files = LV_F_RUN;
    show(0);
    c = esx_fake_calls;
    frames(20);
    CHECK(esx_fake_calls == c && c == 0);
    CHECK(row_has(LO_COUNT_Y, "READING"));
    launch_lv.files = LV_F_DONE;
    for (i = 0; i < 20 && !row_has(LO_COUNT_Y, "2 SONGS"); i++)
        frames(1);
    CHECK(row_has(LO_COUNT_Y, "2 SONGS"));
    CHECK(esx_fake_open_handles() == 0);

    launch_lv.files = LV_F_NONE;                        /* listed, the headers still to read */
    show(0);
    for (i = 0; i < 20 && !row_has(LO_COUNT_Y, "2 SONGS"); i++)
        frames(1);
    c = esx_fake_count(ESX_F_OPEN);
    launch_lv.files = LV_F_RUN;
    i = esx_fake_calls;
    frames(10);
    CHECK(esx_fake_calls == i);
    launch_lv.files = LV_F_DONE;
    frames(10);
    CHECK(esx_fake_count(ESX_F_OPEN) > c);           /* the headers read once it ended */
    CHECK(esx_fake_open_handles() == 0);
    launch_lv.files = LV_F_NONE;
}

int main(void)
{
    RUN(test_list_only_nxb);
    RUN(test_open_without_songs_folder_lists_nothing);
    RUN(test_sort_name);
    RUN(test_sort_date_newest_first);
    RUN(test_list_cap_255);
    RUN(test_list_page_full);
    RUN(test_name_cut_40);
    RUN(test_long_lfn_skipped);
    RUN(test_sections_from_header);
    RUN(test_bad_header_question_mark);
    RUN(test_enter_again_when_unsaved);
    RUN(test_space_cancels_again);
    RUN(test_delete_again_then_gone);
    RUN(test_delete_open_song_refused);
    RUN(test_open_song_marked);
    RUN(test_open_song_cut_tail);
    RUN(test_keys_taken);
    RUN(test_steps_bounded);
    RUN(test_waits_for_files_step);
    T_DONE();
}
