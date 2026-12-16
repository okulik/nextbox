/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of tracks.c through the host screen (scr_host.c): what the TRACKS screen puts where (layout.h), in
 * which tile and text style, and that a partial redraw leaves the rest of the screen alone. Built with cards.c,
 * for the screen switch (test_dials_after_cards_no_debris). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "../tracks.h"
#include "../cards.h"
#include "../layout.h"
#include "../screens.h"

/* What kbd.asm owns on the Next: the octave the status bar of cards.c shows */
uint8_t kbd_track, kbd_base = 48;
/* What main.c owns on the Next (screens.h): the dials TRACKS frames, the link cards_tab_key sends through */
dials_t app_dials;
al_t app_link;
/* What files.c owns (resident): the song name and the corner, as tiles; the autosave choice and the age of the
 * last save (the FILE card of cards.c) */
char files_title[41];
char files_cnr[6];
uint8_t files_opts, files_age;
/* What main.c owns (files.h): the file job and the AGAIN time, which the SAVE pages of cards.c use */
uint8_t app_again;

uint8_t app_file(uint8_t job, uint16_t arg)
{
    (void)job;
    (void)arg;
    return 1;
}

/* A new project, as the engine reports it: 90 BPM, the four default sounds, stopped, track 1 (index 0) selected */
static sl_view_t fresh(void)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 90;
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
    v.trk[3].sound = 5;            /* the kit 808 */
    return v;
}

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_dials, 0, sizeof app_dials);
    tracks_draw(v, SLD_ALL, 1);
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

static void test_names(void)
{
    sl_view_t v = fresh();

    show(&v);
    CHECK(has(LY_TRK_Y(0), 5, "808 BOOM ANALOG"));
    CHECK(has(LY_TRK_Y(1), 5, "RHODES DIGITAL"));
    CHECK(has(9, 5, "RHODES"));
    CHECK(has(LY_TRK_Y(3), 5, "808 DRUMS"));
    CHECK(host_pal[4][5] == PAL_WHITE);              /* the selected track: the name in white, the engine in */
    CHECK(host_pal[4][14] == PAL_T1);                /* its colour; the others in G4 and G3 */
    CHECK(host_pal[9][5] == PAL_G4 && host_pal[9][12] == PAL_G3);
    CHECK(has(LY_TITLE_Y, LY_TITLE_X, "TRACKS"));
    CHECK(has(LY_HELP_Y, 1, "SPACE PLAY"));
}

static void test_values(void)
{
    sl_view_t v = fresh();

    v.trk[0].pan = -12;
    show(&v);
    CHECK(has(4, LY_LVL_X, "LVL 81"));               /* 104 of 127, shown as SLOOP does: 0..100 */
    CHECK(has(4, LY_PAN_X, "PAN -12"));
    CHECK(has(4, LY_LEN_X, "LEN 16"));
    CHECK(has(9, LY_LVL_X, "LVL 81"));
    /* the BPM in large digits: 9 then 0, each 2 x 2 cells */
    CHECK(host_ch[0][0] >= TL_COUNT && host_glyph[host_ch[0][0]] == 57);
    CHECK(host_ch[1][1] == host_ch[0][0] + 3);
    CHECK(host_ch[0][2] >= TL_COUNT && host_glyph[host_ch[0][2]] == 48);
    CHECK(host_ch[0][4] == 0 && host_ch[1][5] == 0);   /* no third digit */
    CHECK(has(LY_BPM_UNIT_Y, LY_BPM_UNIT_X, "BPM"));
    /* the dial values: swing 0, level 81, steps 16, pan 0 */
    CHECK(has(LY_DLABEL_Y, 8, "SWING") && has(LY_DVALUE_Y, 9, "0%"));
    CHECK(has(LY_DLABEL_Y, 28, "LEVEL") && has(LY_DVALUE_Y, 29, "81"));
    CHECK(has(LY_DLABEL_Y, 48, "STEPS") && has(LY_DVALUE_Y, 49, "16"));
    CHECK(has(LY_DLABEL_Y, 69, "PAN") && has(LY_DVALUE_Y, 69, "-12"));
}

static void test_steps(void)
{
    sl_view_t v = fresh();
    uint8_t y = LY_TRK_Y(1) + LY_STEP_DY;            /* row 10 */

    v.trk[1].slen = 64;
    v.trk[1].occ[0] = 0x01;                          /* step 0 */
    v.trk[1].occ[2] = 0x02;                          /* step 17 */
    v.sel = 1;
    show(&v);
    CHECK(y == 10);
    CHECK(host_ch[10][5] == TL_STEP_ON && host_pal[10][5] == PAL_T2);
    CHECK(host_ch[11][5] == TL_STEP_ON_LO && host_pal[11][5] == PAL_T2);
    CHECK(host_ch[10][23] == TL_STEP_ON && host_pal[10][23] == PAL_T2);
    CHECK(host_ch[10][6] == TL_STEP_OFF && host_ch[11][6] == TL_STEP_OFF_LO);
    CHECK(host_ch[10][21] == 0 && host_ch[11][21] == 0);   /* the gap between the groups */
    CHECK(host_ch[10][22] == TL_STEP_OFF);                 /* step 16 */
    /* the tile: the track colour with a black number when selected */
    CHECK(host_ch[9][0] == 0 && host_pal[9][0] == PAL_INV_T2 && host_pal[10][1] == PAL_INV_T2);
    CHECK(host_ch[10][1] == 49 + 1 - 32);
    /* not selected: the two-thirds shade, in the same style */
    v.sel = 0;
    tracks_draw(&v, SLD_HEAD, 0);
    CHECK(host_ch[10][5] == TL_STEP_MID && host_pal[10][5] == PAL_T2);
    CHECK(host_ch[11][5] == TL_STEP_MID_LO && host_pal[11][5] == PAL_T2);
    CHECK(host_ch[10][23] == TL_STEP_MID && host_pal[10][23] == PAL_T2);
    CHECK(host_ch[9][0] == TL_SOLID + ART_DIM && host_pal[9][0] == PAL_T2);   /* the DIM box, the number in */
    CHECK(host_ch[10][1] >= TL_COUNT && host_glyph[host_ch[10][1]] == 50);    /* the track colour on it */
    /* the drum track when not selected: G3 */
    v.trk[3].occ[0] = 0x01;
    tracks_draw(&v, SLD_STEPS(3), 0);
    CHECK(host_ch[LY_TRK_Y(3) + 1][5] == TL_STEP_G3 && host_ch[LY_TRK_Y(3) + 2][5] == TL_STEP_G3_LO);
    /* a muted track: G3, and the MUTE badge */
    v.trk[1].flags = SLS_TF_MUTE;
    tracks_draw(&v, SLD_TRK(1), 0);
    CHECK(host_ch[10][5] == TL_STEP_G3);
    CHECK(has(9, LY_BADGE_X + 1, "MUTE") && host_pal[9][LY_BADGE_X + 1] == PAL_G3);
    /* track 3 soloed: its SOLO badge black on white over the whole badge (inventory 2.1), SOLO in the header */
    v.trk[1].flags = 0;
    v.solo = 1 << 2;
    tracks_draw(&v, SLD_HEAD, 0);
    CHECK(has(14, LY_BADGE_X + 1, "SOLO"));
    CHECK(host_pal[14][LY_BADGE_X] == PAL_INV_WHITE && host_pal[14][LY_BADGE_X + LY_BADGE_W - 1] == PAL_INV_WHITE);
    CHECK(host_pal[14][LY_BADGE_X + 1] == PAL_INV_WHITE);
    CHECK(has(LY_SOLO_Y, LY_SOLO_X, "SOLO"));
    CHECK(!has(9, LY_BADGE_X + 1, "SOLO") && host_pal[9][LY_BADGE_X] != PAL_INV_WHITE);
}

static void test_len_blank(void)
{
    sl_view_t v = fresh();
    uint8_t x, y = LY_TRK_Y(2) + LY_STEP_DY, ok = 1;

    v.trk[2].occ[0] = 0xFF;
    v.trk[2].occ[3] = 0xFF;                          /* steps 24..31, beyond the length */
    show(&v);
    for (x = 5; x < 21; x++)
        ok &= host_ch[y][x] == TL_STEP_MID || host_ch[y][x] == TL_STEP_OFF;
    for (x = 22; x < SCR_W; x++)                    /* the lower row has the level bar at the end */
        ok &= host_ch[y][x] == 0 && (x >= LY_LBAR_X || host_ch[y + 1][x] == 0);
    CHECK(ok);
    /* a longer pattern fills in, a shorter one blanks again */
    v.trk[2].slen = 32;
    tracks_draw(&v, SLD_TRK(2), 0);
    CHECK(host_ch[y][LY_STEP_X(31)] == TL_STEP_MID && host_ch[y][LY_STEP_X(32)] == 0);
    v.trk[2].slen = 16;
    tracks_draw(&v, SLD_TRK(2), 0);
    CHECK(host_ch[y][LY_STEP_X(31)] == 0 && host_ch[y][LY_STEP_X(7)] == TL_STEP_MID);
}

static void test_playhead(void)
{
    sl_view_t v = fresh();
    uint8_t y = LY_TRK_Y(0) + LY_PLAYHEAD_DY;

    show(&v);
    CHECK(host_ch[y][8] == 0);
    CHECK(has(LY_BARBEAT_Y, LY_BARBEAT_X, "LOOP"));
    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 3;
    v.trk[3].pos = 3;
    tracks_draw(&v, SLD_POS | SLD_HEAD, 0);
    CHECK(host_ch[y][8] == TL_PLAYHEAD);
    CHECK(host_ch[LY_TRK_Y(3) + LY_PLAYHEAD_DY][8] == TL_PLAYHEAD);
    CHECK(has(LY_BARBEAT_Y, LY_BARBEAT_X, "1.1 "));
    CHECK(host_ch[LY_BEAT_Y][LY_BEAT_X] == TL_LIGHT_RED);
    v.trk[0].pos = 20;                               /* the next group: one gap further on */
    tracks_draw(&v, SLD_POS, 0);
    CHECK(host_ch[y][8] == 0 && host_ch[y][LY_STEP_X(20)] == TL_PLAYHEAD && LY_STEP_X(20) == 26);
    CHECK(has(LY_BARBEAT_Y, LY_BARBEAT_X, "2.2"));
    CHECK(host_ch[LY_BEAT_Y][LY_BEAT_X] == TL_LIGHT_OFF);
    CHECK(host_ch[LY_BEAT_Y][LY_BEAT_X + LY_BEAT_DX] == TL_LIGHT_WHITE);
    v.flags = 0;                                     /* stopped: the engine sends -1 */
    v.trk[0].pos = v.trk[3].pos = -1;
    tracks_draw(&v, SLD_POS | SLD_HEAD, 0);
    CHECK(host_ch[y][26] == 0 && host_ch[LY_TRK_Y(3) + LY_PLAYHEAD_DY][8] == 0);
    CHECK(has(LY_BARBEAT_Y, LY_BARBEAT_X, "LOOP"));
}

static void test_dial_frame(void)
{
    sl_view_t v = fresh();

    show(&v);
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(0)] == TL_FRAME_RTL);   /* sel 0 at the start */
    app_dials.sel = 2;
    tracks_draw(&v, 0, 0);
    CHECK(host_ch[LY_DRULE_Y][42] == TL_FRAME_RTL && host_ch[LY_DRULE_Y][57] == TL_FRAME_RTR);
    CHECK(host_ch[LY_DRULE_Y][50] == TL_FRAME_RT);
    CHECK(host_ch[LY_FRAME_Y1][42] == TL_FRAME_BL && host_ch[LY_FRAME_Y1][57] == TL_FRAME_BR);
    CHECK(host_ch[LY_FRAME_Y1][50] == TL_FRAME_B);
    CHECK(host_ch[26][42] == TL_FRAME_L && host_ch[29][57] == TL_FRAME_R);
    CHECK(host_pal[26][42] == PAL_WHITE);
    /* dial 0 lost its frame: the rule again, nothing at the sides */
    CHECK(host_ch[LY_DRULE_Y][2] == TL_RULE && host_ch[LY_DRULE_Y][10] == TL_RULE);
    CHECK(host_ch[26][2] == 0 && host_ch[LY_FRAME_Y1][2] == 0 && host_ch[LY_FRAME_Y1][17] == 0);
}

static void test_partial_redraw(void)
{
    sl_view_t v = fresh();

    show(&v);
    scr_text(5, 9, "SENTINEL", PAL_RED);
    v.bpm = 120;
    tracks_draw(&v, SLD_HEAD, 0);
    CHECK(has(9, 5, "SENTINEL") && host_pal[9][5] == PAL_RED);
    CHECK(host_glyph[host_ch[0][0]] == 49 && host_glyph[host_ch[0][4]] == 48);   /* 1 2 0 */
    /* nothing changed: nothing drawn, not even the header */
    scr_text(0, 0, "XX", PAL_RED);
    tracks_draw(&v, 0, 0);
    CHECK(has(0, 0, "XX"));
    /* a step of track 2 changes: only its steps */
    v.trk[2].occ[0] = 0x01;
    tracks_draw(&v, SLD_STEPS(2), 0);
    CHECK(has(9, 5, "SENTINEL") && has(0, 0, "XX"));
    CHECK(host_ch[LY_TRK_Y(2) + 1][5] == TL_STEP_MID);
}

static void test_not_yet(void)
{
    sl_view_t v = fresh();
    uint8_t i;

    show(&v);
    tracks_help("NOT YET");
    CHECK(has(LY_HELP_Y, 1, "NOT YET ") && host_pal[LY_HELP_Y][1] == PAL_MSG);
    CHECK(host_pal[LY_HELP_Y][79] == PAL_HELP);
    for (i = 0; i < TRACKS_HELP_FRAMES - 1; i++)
        tracks_draw(&v, 0, 0);
    CHECK(has(LY_HELP_Y, 1, "NOT YET "));
    tracks_draw(&v, 0, 0);
    CHECK(has(LY_HELP_Y, 1, "SPACE PLAY"));
    /* a status stays; a message goes over it and comes back to it */
    tracks_status("NO PI");
    CHECK(has(LY_HELP_Y, 1, "NO PI "));
    tracks_help("NOT YET");
    for (i = 0; i < TRACKS_HELP_FRAMES; i++)
        tracks_draw(&v, 0, 0);
    CHECK(has(LY_HELP_Y, 1, "NO PI "));
    tracks_status(0);
    CHECK(has(LY_HELP_Y, 1, "SPACE PLAY"));
}

/* The pixels of colour c in the tiles of dial k (the cells of its 6 x 3 area that hold a tile of this screen) */
static unsigned dial_px(uint8_t k, uint8_t c)
{
    unsigned n = 0;
    uint8_t x, y, i, t;

    for (y = LY_DIAL_Y; y < LY_DIAL_Y + LY_DIAL_H; y++)
        for (x = LY_DIAL_X(k); x < LY_DIAL_X(k) + LY_DIAL_W; x++) {
            t = host_ch[y][x];
            if (t < TL_COUNT)
                continue;
            for (i = 0; i < 32; i++)
                n += (host_tdef[t][i] >> 4 == c) + ((host_tdef[t][i] & 15) == c);
        }
    return n;
}

static void test_dial_art(void)
{
    sl_view_t v = fresh();
    unsigned full, dim;

    show(&v);                                        /* swing 0: the ring all DIM, a white pointer and hub */
    CHECK(host_pal[LY_DIAL_Y][LY_DIAL_X(0)] == PAL_T1 && host_pal[LY_DIAL_Y][LY_DIAL_X(3)] == PAL_T4);
    CHECK(dial_px(0, ART_FULL) == 0);
    dim = dial_px(0, ART_DIM);
    CHECK(dim > 150 && dim < 400);
    CHECK(dial_px(0, ART_WHITE) > 20);
    v.swing = 100;                                   /* all lit */
    tracks_draw(&v, SLD_HEAD, 0);
    full = dial_px(0, ART_FULL);
    CHECK(dial_px(0, ART_DIM) == 0 && full > 150);
    v.swing = 50;                                    /* about half */
    tracks_draw(&v, SLD_HEAD, 0);
    full = dial_px(0, ART_FULL);
    dim = dial_px(0, ART_DIM);
    CHECK(full > 60 && dim > 60);
    CHECK(full * 10 > dim * 7 && dim * 10 > full * 7);
    CHECK(has(LY_DVALUE_Y, 9, "50%"));
    /* the two cells at the bottom middle are always empty */
    CHECK(host_ch[LY_DIAL_Y + 2][LY_DIAL_X(0) + 2] == 0 && host_ch[LY_DIAL_Y + 2][LY_DIAL_X(0) + 3] == 0);
}

/* tracks_prep (main, before the launch: the heartbeat must move across the first full draw) lays out the rings
 * once; a later first full draw over another screen, whatever the dial tile definitions hold then, draws the
 * dials as test_dial_art */
static void test_prep_first(void)
{
    sl_view_t v = fresh();

    scr_init();
    tracks_prep();
    memset(host_tdef, 0x55, sizeof host_tdef);      /* what the install screen and the rest leave there */
    memset(&app_dials, 0, sizeof app_dials);
    tracks_draw(&v, SLD_ALL, 1);
    CHECK(dial_px(0, ART_FULL) == 0);
    CHECK(dial_px(0, ART_DIM) > 150 && dial_px(0, ART_DIM) < 400);
    CHECK(dial_px(0, ART_WHITE) > 20);
}

/* A dial redrawn step by step (only the pixels that change) ends as a dial drawn from scratch at the last value */
static void test_dial_incremental(void)
{
    static const int16_t walk[] = { 50, 20, 21, 100, 99, 0, 37 };
    uint8_t snap[16][32], i, t0;
    sl_view_t v = fresh();

    show(&v);
    for (i = 0; i < sizeof walk / sizeof walk[0]; i++) {
        v.swing = walk[i];
        tracks_draw(&v, SLD_HEAD, 0);
    }
    t0 = host_ch[LY_DIAL_Y][LY_DIAL_X(0)];
    memcpy(snap, host_tdef[t0], sizeof snap);
    scr_init();
    memset(host_tdef, 0x55, sizeof host_tdef);      /* a full draw starts from whatever is there */
    memset(&app_dials, 0, sizeof app_dials);
    tracks_draw(&v, SLD_ALL, 1);
    CHECK(host_ch[LY_DIAL_Y][LY_DIAL_X(0)] == t0);
    CHECK(memcmp(snap, host_tdef[t0], sizeof snap) == 0);
    CHECK(has(LY_DVALUE_Y, 9, "37%"));
}

/* The card tiles in the dial rows (TL_COUNT..249: the frame, the quadrants and the 2 x characters of cards.c) */
static unsigned card_tiles_in_dial_rows(void)
{
    unsigned n = 0;
    uint8_t x, y;

    for (y = LY_DIAL_Y; y < LY_DIAL_Y + LY_DIAL_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] >= TL_COUNT && host_ch[y][x] <= 249;
    return n;
}

/* Plan 2 carried item: a card screen visited before any state, then BREAK. TRACKS draws itself in full with no
 * state, so it has no ring to draw yet; its dial cells must not show the tiles the cards defined (debris). The
 * first state then draws the rings over clean definitions. */
static void test_dials_after_cards_no_debris(void)
{
    sl_view_t v = fresh();
    unsigned ink = 0, placed = 0;
    uint8_t k, i, t, b;

    scr_init();
    memset(&app_dials, 0, sizeof app_dials);
    screen_bank(SB_TRACKS);                          /* as main.c maps them (nothing on the host) */
    tracks_draw(NULL, 0, 1);                    /* the start: no state yet */
    tracks_leave();                                  /* C+P, as main.c draw does it */
    screen_bank(SB_CARDS);
    cards_open();
    cards_draw(NULL, 1);
    /* ink 1 in every definition the cards may have used, glyphs or not: none of it may stay in the dials */
    memset(host_tdef[TL_COUNT], (ART_INK << 4) | ART_INK, (size_t)(256 - TL_COUNT) * 32);
    screen_bank(SB_TRACKS);
    tracks_draw(NULL, 0, 1);                    /* BREAK: TRACKS again, still no state */
    CHECK(card_tiles_in_dial_rows() == 0);
    CHECK(has(LY_DLABEL_Y, 8, "SWING"));             /* the labels need no state */
    tracks_draw(&v, SLD_ALL, 1);                /* the first state (main.c draws it in full) */
    for (k = 0; k < DIAL_N; k++)
        for (i = 0; i < LY_DIAL_W * LY_DIAL_H; i++) {
            t = host_ch[LY_DIAL_Y + i / LY_DIAL_W][LY_DIAL_X(k) + i % LY_DIAL_W];
            if (t < TL_COUNT)
                continue;
            placed++;
            for (b = 0; b < 32; b++)
                ink += (host_tdef[t][b] >> 4) == ART_INK || (host_tdef[t][b] & 15) == ART_INK;
        }
    CHECK(placed == 16 * DIAL_N);                    /* the rings are on the screen */
    CHECK(ink == 0);                                 /* and none of the card pixels is left in them */
}

/* While recording (milestone 3 marks, spec 10.6): the red REC and the disc in the header, the REC badge on the
 * recording track (over SOLO), from SLS_R_REC and SLS_REC_TRK; gone when recording stops */
static void test_rec_marks(void)
{
    sl_view_t v = fresh();

    v.solo = 0x02;
    show(&v);
    CHECK(!has(LY_REC_Y, LY_REC_X, "REC"));
    v.rec = SLS_R_REC;
    v.rec_trk = 1;
    tracks_draw(&v, SLD_REC, 0);
    CHECK(has(LY_REC_Y, LY_REC_X, "REC") && host_pal[LY_REC_Y][LY_REC_X] == PAL_RED);
    CHECK(host_ch[LY_REC_Y][LY_RECDISC_X] >= TL_COUNT && host_ch[LY_REC_Y][LY_RECDISC_X + 1] >= TL_COUNT);
    CHECK(has(LY_TRK_Y(1), LY_BADGE_X + 2, "REC") && host_pal[LY_TRK_Y(1)][LY_BADGE_X] == PAL_REC);
    CHECK(!has(LY_TRK_Y(1), LY_BADGE_X + 1, "SOLO"));
    CHECK(!has(LY_TRK_Y(0), LY_BADGE_X + 2, "REC"));
    v.rec = SLS_R_ARMED;                             /* armed only: not recording yet */
    tracks_draw(&v, SLD_REC, 0);
    CHECK(!has(LY_REC_Y, LY_REC_X, "REC") && host_ch[LY_REC_Y][LY_RECDISC_X] == 0);
    CHECK(has(LY_TRK_Y(1), LY_BADGE_X + 1, "SOLO"));
}

/* The song name under SONG after the unsaved dot (files_title), and the corner left of the title (files_cnr, tiles) */
static void test_song_name_and_corner(void)
{
    sl_view_t v = fresh();
    static const char C[] = "SAVING";
    uint8_t i;

    memset(files_title, 0, sizeof files_title);
    strcpy(files_title, "My Tune");
    memset(files_cnr, 0, sizeof files_cnr);
    v.chg = 2;
    v.chg_saved = 1;
    show(&v);
    CHECK(host_ch[LY_FNAME_Y][LY_FNAME_X] == TL_LIGHT_WHITE);
    CHECK(has(LY_FNAME_Y, LY_FNAME_X + 2, "My Tune "));
    CHECK(host_pal[LY_FNAME_Y][LY_FNAME_X + 2] == PAL_G4);
    CHECK(has(LY_CNR_Y, LY_CNR_X, "       TRACKS"));
    for (i = 0; i < 6; i++)
        files_cnr[i] = (char)(C[i] - 32);
    v.chg_saved = 2;                       /* saved: no dot */
    tracks_draw(&v, 0, 0);                 /* each frame, with no new state too */
    CHECK(host_ch[LY_FNAME_Y][LY_FNAME_X] == 0);
    CHECK(has(LY_CNR_Y, LY_CNR_X, "SAVING TRACKS"));
    memset(files_cnr, 0, sizeof files_cnr);
    strcpy(files_title, "SONG-002");
    tracks_draw(&v, 0, 0);
    CHECK(has(LY_CNR_Y, LY_CNR_X, "       TRACKS"));
    CHECK(has(LY_FNAME_Y, LY_FNAME_X + 2, "SONG-002 "));
    memset(files_title, 0, sizeof files_title);
}

/* The section badges (item 8): k lit, a space and its letter in black on the track colour; or dim, the DIM box and
 * a tile of this screen with its letter (black on DIM) in the track style */
static int sect_lit(uint8_t k)
{
    uint8_t x = (uint8_t)(LY_SECT_X + LY_SECT_DX * k);

    return host_ch[LY_SECT_Y][x] == 0 && host_pal[LY_SECT_Y][x] == PAL_INV_T(k)
        && host_ch[LY_SECT_Y][x + 1] == CH_A + k - CH_SPACE && host_pal[LY_SECT_Y][x + 1] == PAL_INV_T(k);
}

static int sect_dim(uint8_t k)
{
    uint8_t x = (uint8_t)(LY_SECT_X + LY_SECT_DX * k), t = host_ch[LY_SECT_Y][x + 1];

    return host_ch[LY_SECT_Y][x] == TL_SOLID + ART_DIM && host_pal[LY_SECT_Y][x] == PAL_T(k)
        && t >= TL_COUNT && host_glyph[t] == CH_A + k && host_pal[LY_SECT_Y][x + 1] == PAL_T(k);
}

/* The lit section is the song entry playing while the order runs (SLS_G_SONGRUN), else the live one (sec_live),
 * none at -1; drawn again with SLD_SONG */
static void test_lit_section_follows_song(void)
{
    sl_view_t v = fresh();
    uint8_t k;

    v.song = SLS_G_SONGRUN;
    v.song_pos = 2;
    v.song_e[2][0] = 2;
    show(&v);
    CHECK(host_pal[LY_SECT_Y][LY_SECT_X + 2 * LY_SECT_DX + 1] == PAL_INV_T(2));
    CHECK(sect_lit(2) && sect_dim(0) && sect_dim(1) && sect_dim(3));
    v.song = 0;
    v.sec_live = 1;
    tracks_draw(&v, SLD_SONG, 0);
    CHECK(sect_lit(1) && sect_dim(0) && sect_dim(2) && sect_dim(3));
    v.sec_live = -1;
    tracks_draw(&v, SLD_SONG, 0);
    for (k = 0; k < 4; k++)
        CHECK(sect_dim(k));
    v.song = SLS_G_SONGRUN;
    v.song_pos = 0xFF;
    v.sec_live = 3;
    tracks_draw(&v, SLD_SONG, 0);
    CHECK(sect_lit(3) && sect_dim(0) && sect_dim(1) && sect_dim(2));
    tracks_draw(NULL, 0, 1);                          /* no state: none lit */
    for (k = 0; k < 4; k++)
        CHECK(sect_dim(k));
}

int main(void)
{
    RUN(test_prep_first);             /* first: the ring layout is done once per run */
    RUN(test_names);
    RUN(test_values);
    RUN(test_steps);
    RUN(test_len_blank);
    RUN(test_playhead);
    RUN(test_dial_frame);
    RUN(test_partial_redraw);
    RUN(test_not_yet);
    RUN(test_dial_art);
    RUN(test_dial_incremental);
    RUN(test_dials_after_cards_no_debris);
    RUN(test_rec_marks);
    RUN(test_song_name_and_corner);
    RUN(test_lit_section_follows_song);
    T_DONE();
}
