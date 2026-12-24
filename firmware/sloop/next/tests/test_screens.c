/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the screen table (screentab.c, screens.h): every screen has a row, with a bank of the screens and
 * the entries main calls; the status goes to every screen through screens_status; and the adapters of the rows keep
 * what main did before the table (the PRESETS keys do not repeat). Built with all the screens (tracks.c, rec.c,
 * cards.c, steps.c, notes.c, drums.c, erase.c; the rows of milestone 4, savel.c, song.c, open.c, saveas.c; the
 * four layers of plan 5a, lpunch.c, lroll.c, lkey.c, lmix.c; the page screens of plan 5b, pages.c, and HOME and
 * ABOUT, home.c) and what they use, through the host screen (scr_host.c). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../screens.h"
#include "../tracks.h"
#include "../cards.h"
#include "../rec.h"
#include "../steps.h"
#include "../notes.h"
#include "../drums.h"
#include "../erase.h"
#include "../savel.h"
#include "../song.h"
#include "../open.h"
#include "../saveas.h"
#include "../lpunch.h"
#include "../lroll.h"
#include "../lkey.h"
#include "../lmix.h"
#include "../pages.h"
#include "../home.h"
#include "../files.h"
#include "../layout.h"
#include "../launch.h"
#include "../../proto/sloop_cmd.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"                /* SL_G_FXFADE */

/* What kbd.asm owns on the Next (kbd_ticks feeds the DEV MODE hold of home.c) */
uint8_t kbd_track, kbd_base = 48;
volatile uint8_t kbd_st[2 * KBD_ROWS];
volatile uint16_t kbd_ticks;
/* What main.c owns on the Next (screens.h) */
sl_view_t app_view;
vals_t app_vals;
dials_t app_dials;
al_t app_link;
/* What main.c and files.c own on the Next (files.h): what the SAVE layer calls and shows */
char files_title[41];
char files_cnr[6];
uint8_t files_opts, files_age;
char app_fname[33];
uint8_t app_again;
/* What launch.c owns on the Next: the launch block (LV.files: OPEN and SAVE AS read no card while it is LV_F_RUN) */
lv_t launch_lv;
/* The list page of OPEN (open.h): none here, so OPEN reads no card */
uint8_t app_list_page;
uint8_t files_host_list[OL_PAGE];

uint8_t app_file(uint8_t job, uint16_t arg)
{
    (void)job;
    (void)arg;
    return FR_STARTED;
}

static uint8_t sent_n, sent_op, sent_a[5];

static uint8_t cap(uint8_t op, const uint8_t *a5)
{
    memcpy(sent_a, a5, 5);
    sent_n++;
    sent_op = op;
    return 1;
}

/* A project with notes, armed on track 1 (so REC READY shows), stopped */
static sl_view_t state(void)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 90;
    v.theme = 4;                      /* MONO, the default of SLOOP (theme.h) */
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].level = 104;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.trk[0].occ[0] = 0x11;
    v.rec = SLS_R_ARMED;
    v.held_step = 0xFF;
    return v;
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

/* Screen s comes up as the app gets there (the key or the state), drawn in full through its row */
static void show(uint8_t s, const sl_view_t *v)
{
    app_screen = SCREEN_TRACKS;
    if (s == SCREEN_CARDS)
        cards_open();
    else if (s == SCREEN_REC)
        rec_follow(v->rec);
    else if (s == SCREEN_STEPS)
        steps_open();
    else if (s == SCREEN_NOTES)
        notes_open();
    else if (s == SCREEN_DRUMS)
        drums_open();
    else if (s == SCREEN_ERASE)
        erase_open();
    else if (s == SCREEN_SAVE)
        savel_open();
    else if (s == SCREEN_SONG)
        song_open();
    else if (s == SCREEN_OPEN)
        open_open();
    else if (s == SCREEN_SAVEAS)
        saveas_open();
    else if (s == SCREEN_PUNCH)
        lpunch_open();
    else if (s == SCREEN_ROLL)
        lroll_open();
    else if (s == SCREEN_KEY)
        lkey_open();
    else if (s == SCREEN_MIX)
        lmix_open();
    else if (s == SCREEN_PAGES)
        pages_go(LET_N);
    else if (s == SCREEN_HOME)
        home_open();                  /* S+BREAK */
    else if (s == SCREEN_ABOUT)
        app_screen = s;               /* 0 on the ABOUT row of HOME */
    CHECK(app_screen == s);
    scr_init();
    screen_map(s)->draw(v, SLD_ALL, 1);
}

/* A missing row, or one without the entries main calls, fails here */
static void test_rows(void)
{
    uint8_t s, b;

    CHECK(SCREEN_N == 18);
    for (s = 0; s < SCREEN_N; s++) {
        b = screen_tab[s].bank;
        CHECK(b == SB_TRACKS || b == SB_CARDS || b == SB_LAYERS || b == SB_DRUMS || b == SB_NOTES || b == SB_SONG ||
              b == SB_OPEN || b == SB_PAGES || b == SB_HOME);
        CHECK(screen_tab[s].draw != 0 && screen_tab[s].key != 0 && screen_tab[s].help != 0);
        CHECK(screen_map(s) == &screen_tab[s]);
    }
    /* the screens of milestone 4 (plan 4 T9): the SAVE layer and SONG in bank 30, OPEN and SAVE AS in bank 32 (the
     * list page); the file job (bank 31) is no screen */
    CHECK(SB_SONG == 30 && SB_FILES == 31 && SB_OPEN == 32);
    CHECK(screen_tab[SCREEN_SAVE].bank == SB_SONG && screen_tab[SCREEN_SONG].bank == SB_SONG);
    CHECK(screen_tab[SCREEN_OPEN].bank == SB_OPEN && screen_tab[SCREEN_SAVEAS].bank == SB_OPEN);
    CHECK(screen_tab[SCREEN_OPEN].leave == open_leave);   /* its own styles (open.h) */
    CHECK(screen_tab[SCREEN_SAVEAS].leave == open_leave); /* the same: the folder closed, the styles (saveas.h) */
    /* REC shares the key-help line of TRACKS, in its bank (tracks.h) */
    CHECK(screen_tab[SCREEN_REC].bank == screen_tab[SCREEN_TRACKS].bank);
    CHECK(screen_tab[SCREEN_REC].help == screen_tab[SCREEN_TRACKS].help);
    /* STEPS clears in its colours and loads scr_styles_m2 when it goes (steps.h) */
    CHECK(screen_tab[SCREEN_STEPS].leave == steps_leave);
    /* NOTES is in its own bank, and leaves as STEPS does (notes.h) */
    CHECK(screen_tab[SCREEN_NOTES].bank == SB_NOTES && screen_tab[SCREEN_NOTES].leave == notes_leave);
    CHECK(screen_tab[SCREEN_NOTES].status == notes_status && screen_tab[SCREEN_NOTES].help == notes_help);
    /* DRUMS is in the bank of model.c, and leaves as STEPS does (drums.h) */
    CHECK(screen_tab[SCREEN_DRUMS].bank == SB_DRUMS && screen_tab[SCREEN_DRUMS].leave == drums_leave);
    CHECK(screen_tab[SCREEN_DRUMS].status == drums_status && screen_tab[SCREEN_DRUMS].help == drums_help);
    /* ERASE is in the bank of STEPS, with its own help and status, and leaves as STEPS does (erase.h) */
    CHECK(screen_tab[SCREEN_ERASE].bank == SB_LAYERS && screen_tab[SCREEN_ERASE].leave == erase_leave);
    CHECK(screen_tab[SCREEN_ERASE].status == erase_status && screen_tab[SCREEN_ERASE].help == erase_help);
    /* the SAVE layer and SONG share the key-help line of bank 30 (its status on the SAVE row), and leave as STEPS
     * does (savel.h, song.h) */
    CHECK(screen_tab[SCREEN_SAVE].status == savel_status && screen_tab[SCREEN_SONG].status == 0);
    CHECK(screen_tab[SCREEN_SAVE].leave == savel_leave && screen_tab[SCREEN_SONG].leave == song_leave);
    /* the four layers of plan 5a (T6: stubs) in bank 30 */
    for (s = SCREEN_PUNCH; s <= SCREEN_MIX; s++)
        CHECK(screen_tab[s].bank == SB_SONG && screen_tab[s].leave != 0);
    CHECK(screen_tab[SCREEN_PUNCH].draw == lpunch_tab_draw && screen_tab[SCREEN_ROLL].key == lroll_tab_key);
    CHECK(screen_tab[SCREEN_KEY].leave == lkey_leave && screen_tab[SCREEN_MIX].draw == lmix_tab_draw);
    /* the page screen of plan 5b in bank 33, which forgets its image when it goes (pages.h) */
    CHECK(SB_PAGES == 33 && screen_tab[SCREEN_PAGES].bank == SB_PAGES);
    CHECK(screen_tab[SCREEN_PAGES].draw == pages_tab_draw && screen_tab[SCREEN_PAGES].key == pages_tab_key);
    CHECK(screen_tab[SCREEN_PAGES].help == pages_help && screen_tab[SCREEN_PAGES].status == pages_status);
    CHECK(screen_tab[SCREEN_PAGES].leave == pages_leave);
    /* HOME and ABOUT in bank 34 (home.h), one draw, key, help and leave for both; the status on the HOME row */
    CHECK(SB_HOME == 34 && screen_tab[SCREEN_HOME].bank == SB_HOME && screen_tab[SCREEN_ABOUT].bank == SB_HOME);
    for (s = SCREEN_HOME; s <= SCREEN_ABOUT; s++)
        CHECK(screen_tab[s].draw == home_tab_draw && screen_tab[s].key == home_tab_key &&
              screen_tab[s].help == home_help && screen_tab[s].leave == home_leave);
    CHECK(screen_tab[SCREEN_HOME].status == home_status && screen_tab[SCREEN_ABOUT].status == 0);
    /* SAVE pages load scr_styles_m2 again when they go to a screen without a theme (theme.h) */
    CHECK(screen_tab[SCREEN_CARDS].leave == cards_leave);
    /* each screen is the SLV_* of its view (al_view sends it as it is) */
    CHECK(SCREEN_TRACKS == SLV_TRACKS && SCREEN_CARDS == SLV_CARDS && SCREEN_REC == SLV_REC);
    CHECK(SCREEN_STEPS == SLV_STEPS && SCREEN_NOTES == SLV_NOTES && SCREEN_DRUMS == SLV_DRUMS);
    CHECK(SCREEN_ERASE == SLV_ERASE && SCREEN_SAVE == SLV_SAVE && SCREEN_SONG == SLV_SONG);
    CHECK(SCREEN_OPEN == SLV_OPEN && SCREEN_SAVEAS == SLV_SAVEAS && SCREEN_PUNCH == SLV_PUNCH);
    CHECK(SCREEN_ROLL == SLV_ROLL && SCREEN_KEY == SLV_KEY && SCREEN_MIX == SLV_MIX);
    CHECK(SCREEN_PAGES == SLV_PAGES && SCREEN_HOME == SLV_HOME && SCREEN_ABOUT == SLV_ABOUT);
    CHECK(SCREEN_N == SLV_N);
}

/* DELETE as a tap at the press, no hold ring (main.c keys): OPEN (delete the file) and SAVE AS (rub out) only */
static void test_deltap_rows(void)
{
    uint8_t s;

    CHECK(SR_DELTAP == 0x01 && SR_KEEPLAYER == 0x02);
    CHECK(screen_tab[SCREEN_OPEN].flags & SR_DELTAP);
    CHECK(screen_tab[SCREEN_SAVEAS].flags & SR_DELTAP);
    for (s = 0; s < SCREEN_N; s++)
        if (s != SCREEN_OPEN && s != SCREEN_SAVEAS)
            CHECK(!(screen_tab[s].flags & SR_DELTAP));
}

/* The line where each screen shows NO PI: the key-help line, the status bar of the cards; the SAVE layer and SONG
 * share one (savel.h). OPEN and SAVE AS have no status entry (NO PI is what a refused ENTER says): not checked here. */
#define STATUS_N SCREEN_OPEN
static const uint8_t STATUS_Y[STATUS_N] = {
    LY_HELP_Y, LC_BAR_Y, LY_HELP_Y, LS_HELP_Y, LC_BAR_Y, LD_HELP_Y, LE_HELP_Y, LV_HELP_Y, LG_HELP_Y,
};

/* NO PI reaches every screen, the one shown and the others, and goes from every screen */
static void test_status(void)
{
    sl_view_t v = state();
    uint8_t s;

    app_screen = SCREEN_TRACKS;
    screens_status("NO PI");
    for (s = 0; s < STATUS_N; s++) {
        show(s, &v);
        CHECK(has(STATUS_Y[s], 1, "NO PI"));
        if (screen_tab[s].leave)
            screen_tab[s].leave();
    }
    app_screen = SCREEN_TRACKS;
    screens_status(0);
    for (s = 0; s < STATUS_N; s++) {
        show(s, &v);
        CHECK(!has(STATUS_Y[s], 1, "NO PI"));
        if (screen_tab[s].leave)
            screen_tab[s].leave();
    }
}

static act_t act(act_kind_t k, int8_t arg)
{
    act_t a;

    a.k = k;
    a.arg = arg;
    return a;
}

/* The keys through the rows: TRACKS takes none itself; on PRESETS LEFT and RIGHT do not repeat (a sound load),
 * on the page screens they do */
static void test_keys(void)
{
    sl_view_t v = state();

    app_link.send = cap;
    show(SCREEN_TRACKS, &v);
    CHECK(screen_map(SCREEN_TRACKS)->key(act(ACT_DIAL_CHANGE, 1), 0) == 0);
    show(SCREEN_CARDS, &v);
    sent_n = 0;
    CHECK(screen_map(SCREEN_CARDS)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 0);
    CHECK(screen_map(SCREEN_CARDS)->key(act(ACT_DIAL_CHANGE, 1), 0) == 1 && sent_n == 1 && sent_op == SLC_SOUND);
    show(SCREEN_PAGES, &v);
    CHECK(screen_map(SCREEN_PAGES)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1);   /* a step of the frame (test_pages.c) */
    CHECK(screen_map(SCREEN_PAGES)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    pages_leave();
    /* NOTES: comma and full stop zoom, no sound change; BREAK goes back to TRACKS */
    show(SCREEN_NOTES, &v);
    sent_n = 0;
    CHECK(screen_map(SCREEN_NOTES)->key(act(ACT_SOUND, 1), 0) == 1 && sent_n == 0 && notes_zoom == 1);
    CHECK(screen_map(SCREEN_NOTES)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    notes_leave();
    /* DRUMS: C+S the next group (KIT), a repeat on its KIT value does nothing; BREAK goes back to TRACKS */
    show(SCREEN_DRUMS, &v);
    CHECK(screen_map(SCREEN_DRUMS)->key(act(ACT_PAGES, LET_S), 0) == 1 && drums_group == SLV_D_KIT);
    sent_n = 0;
    CHECK(screen_map(SCREEN_DRUMS)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 0 && app_vals.pend == 0);
    CHECK(screen_map(SCREEN_DRUMS)->key(act(ACT_SOUND, 1), 0) == 0);
    CHECK(screen_map(SCREEN_DRUMS)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    drums_leave();
    /* ERASE: a repeat on LENGTH does nothing, on SHIFT it steps; S+E goes back to the screen before */
    kbd_track = 0;
    show(SCREEN_ERASE, &v);
    app_vals.sel = 1;
    sent_n = 0;
    CHECK(screen_map(SCREEN_ERASE)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 0);
    app_vals.sel = 0;
    CHECK(screen_map(SCREEN_ERASE)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 1 && sent_op == SLC_EDIT);
    CHECK(screen_map(SCREEN_ERASE)->key(act(ACT_LAYER, LET_E), 0) == 1 && app_screen == SCREEN_TRACKS);
    erase_leave();
    app_screen = SCREEN_TRACKS;
}

/* The key of main on a layer: the layer first, then main (ACT_LAYER: the other layer opens over it), as main.c act */
static void layer_key(uint8_t let)
{
    act_t a = act(ACT_LAYER, let);

    if (app_screen == SCREEN_TRACKS || !screen_map(app_screen)->key(a, 0)) {
        if (let == LET_O)
            savel_open();
        else if (let == LET_E)
            erase_open();
        else if (let == LET_F)
            lpunch_open();
        else if (let == LET_A)
            lroll_open();
        else if (let == LET_K)
            lkey_open();
        else if (let == LET_G)
            lmix_open();
        else
            steps_open();
    }
}

/* PUNCH, ROLL, KEY and MIX (plan 5a T6) replace each other and STEPS and ERASE, with one origin (steps_from): the
 * same S+ key or BREAK closes any of them to the screen the first was opened from; over the SAVE layer they open from
 * where it was opened */
static void test_layer_replaces_layer(void)
{
    static const uint8_t let[6] = { LET_F, LET_A, LET_K, LET_G, LET_S, LET_E };
    static const uint8_t scr[6] = { SCREEN_PUNCH, SCREEN_ROLL, SCREEN_KEY, SCREEN_MIX, SCREEN_STEPS, SCREEN_ERASE };
    uint8_t i, j;

    kbd_track = 0;
    app_screen = SCREEN_NOTES;
    for (i = 0; i < 6; i++) {
        layer_key(let[i]);
        CHECK(app_screen == scr[i] && steps_from == SCREEN_NOTES);
    }
    layer_key(LET_F);
    CHECK(app_screen == SCREEN_PUNCH && steps_from == SCREEN_NOTES);
    layer_key(LET_F);                         /* the same key closes */
    CHECK(app_screen == SCREEN_NOTES);
    /* every pair: the second replaces the first, then the same key or BREAK goes back to TRACKS */
    for (i = 0; i < 4; i++)
        for (j = 0; j < 6; j++) {
            app_screen = SCREEN_TRACKS;
            layer_key(let[i]);
            layer_key(let[j]);
            CHECK(app_screen == (i == j ? SCREEN_TRACKS : scr[j]));
            if (i != j) {
                if (j & 1)
                    layer_key(let[j]);
                else
                    CHECK(screen_map(app_screen)->key(act(ACT_HOME, 0), 0) == 1);
                CHECK(app_screen == SCREEN_TRACKS);
            }
        }
    /* over the SAVE layer: it closes, and the layer opens from TRACKS */
    app_screen = SCREEN_TRACKS;
    layer_key(LET_O);
    layer_key(LET_G);
    CHECK(app_screen == SCREEN_MIX && steps_from == SCREEN_TRACKS);
    CHECK(screen_map(SCREEN_MIX)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    /* the other keys of the stubs go to main: SPACE, ENTER, S+1, EDIT */
    layer_key(LET_K);
    CHECK(screen_map(SCREEN_KEY)->key(act(ACT_PLAY, 0), 0) == 0);
    CHECK(screen_map(SCREEN_KEY)->key(act(ACT_REC, 0), 0) == 0);
    CHECK(screen_map(SCREEN_KEY)->key(act(ACT_TRACK, 1), 0) == 0);
    CHECK(screen_map(SCREEN_KEY)->key(act(ACT_UNDO, 0), 0) == 0);
    layer_key(LET_K);
    CHECK(app_screen == SCREEN_TRACKS);
}

/* PUNCH and MIX take the octave keys and do nothing (1 is a tile there); PUNCH steps FADE with ; and " */
static void test_punch_mix_keys(void)
{
    app_link.send = cap;
    app_screen = SCREEN_TRACKS;
    kbd_base = 48;
    layer_key(LET_F);
    sent_n = 0;
    CHECK(screen_map(SCREEN_PUNCH)->key(act(ACT_OCT_UP, 0), 0) == 1 && kbd_base == 48);
    CHECK(screen_map(SCREEN_PUNCH)->key(act(ACT_OCT_DN, 0), 0) == 1 && kbd_base == 48 && sent_n == 0);
    CHECK(screen_map(SCREEN_PUNCH)->key(act(ACT_TEMPO, 1), 0) == 1 && sent_n == 1 && sent_op == SLC_GLOBAL);
    CHECK(sent_a[0] == SL_G_FXFADE && sent_a[1] == SLC_MODE_ADD && sent_a[2] == 1 && sent_a[3] == 0);
    CHECK(screen_map(SCREEN_PUNCH)->key(act(ACT_TEMPO, -10), 1) == 1 && sent_n == 2);
    CHECK(sent_a[2] == 0xF6 && sent_a[3] == 0xFF);
    layer_key(LET_G);
    sent_n = 0;
    CHECK(screen_map(SCREEN_MIX)->key(act(ACT_OCT_UP, 0), 0) == 1 && sent_n == 0);
    CHECK(screen_map(SCREEN_MIX)->key(act(ACT_OCT_DN, 0), 0) == 1 && sent_n == 0);
    CHECK(screen_map(SCREEN_MIX)->key(act(ACT_TEMPO, 1), 0) == 0);   /* MIX: the tempo, main */
    layer_key(LET_A);
    CHECK(screen_map(SCREEN_ROLL)->key(act(ACT_OCT_UP, 0), 0) == 0);  /* ROLL, KEY: the octave, main */
    layer_key(LET_A);
    CHECK(app_screen == SCREEN_TRACKS);
}

/* The SAVE layer over STEPS or ERASE: S+S (S+E) goes back to that layer as it was, so BREAK still leaves it to
 * TRACKS; over the other layer, S+S (S+E) opens it with the origin kept (as from that layer) */
static void test_save_layer_over_layers(void)
{
    kbd_track = 0;
    app_screen = SCREEN_TRACKS;
    layer_key(LET_S);
    layer_key(LET_O);
    CHECK(app_screen == SCREEN_SAVE);
    layer_key(LET_S);
    CHECK(app_screen == SCREEN_STEPS);
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    layer_key(LET_E);
    layer_key(LET_O);
    layer_key(LET_E);
    CHECK(app_screen == SCREEN_ERASE);
    CHECK(screen_map(SCREEN_ERASE)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    /* the cross cases: over STEPS, S+E opens ERASE; over ERASE, S+S opens STEPS; BREAK: TRACKS */
    layer_key(LET_S);
    layer_key(LET_O);
    layer_key(LET_E);
    CHECK(app_screen == SCREEN_ERASE);
    CHECK(screen_map(SCREEN_ERASE)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    layer_key(LET_E);
    layer_key(LET_O);
    layer_key(LET_S);
    CHECK(app_screen == SCREEN_STEPS);
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
}

/* The two layers replace each other and share the screen they were opened from: closing either goes back there,
 * never to the other layer (no loop between them) */
static void test_layers_origin(void)
{
    uint8_t k;

    kbd_track = 0;
    /* S+S, S+E, BREAK: TRACKS */
    app_screen = SCREEN_TRACKS;
    layer_key(LET_S);
    layer_key(LET_E);
    CHECK(app_screen == SCREEN_ERASE);
    CHECK(screen_map(SCREEN_ERASE)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    /* S+E, S+S, BREAK: TRACKS */
    layer_key(LET_E);
    layer_key(LET_S);
    CHECK(app_screen == SCREEN_STEPS);
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    /* S+S, S+E, S+S, BREAK: TRACKS, not ERASE; and so from any number of switches, by S+S or S+E */
    layer_key(LET_S);
    layer_key(LET_E);
    layer_key(LET_S);
    CHECK(app_screen == SCREEN_STEPS);
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
    for (k = 0; k < 5; k++)
        layer_key(k & 1 ? LET_E : LET_S);
    CHECK(app_screen == SCREEN_STEPS);
    layer_key(LET_S);
    CHECK(app_screen == SCREEN_TRACKS);
    layer_key(LET_E);
    layer_key(LET_S);
    layer_key(LET_E);
    layer_key(LET_E);
    CHECK(app_screen == SCREEN_TRACKS);
}

/* main.c switched, after every key and every state (final review, Important 2): off STEPS no step key is down any
 * more, so steps_down does not come back with STEPS when a path other than BREAK or S+S left it (rec_follow, S+G,
 * S+P), with a red band and a held step the Pi has let go; and the held of the DELETE tap (applink.h al_delete) is
 * the Pi's (SLS_HELD_N), not steps_down */
static void test_switched_steps_down(void)
{
    sl_view_t v = state();

    app_link.send = cap;
    kbd_track = 0;
    v.rec = 0;
    v.held_step = 0xFF;
    app_view = v;
    show(SCREEN_STEPS, &v);
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_TILE, 4), 0) == 1 && steps_down == 1u << 4);
    screens_switched();                       /* the Pi has not answered yet: no held step */
    CHECK(steps_down == 1u << 4 && app_link.held == 0);
    app_view.held_n = 1;                      /* the state: step 5 held */
    app_view.held_step = 4;
    screens_switched();
    CHECK(steps_down == 1u << 4 && app_link.held == 1);
    /* REC armed: the state takes the screen to REC (rec_follow), and the Pi lets the held step go (a view change) */
    CHECK(rec_follow(SLS_R_ARMED) == 1 && app_screen == SCREEN_REC);
    screens_switched();
    CHECK(steps_down == 0);
    app_view.held_n = 0;
    app_view.held_step = 0xFF;
    screens_switched();
    CHECK(app_link.held == 0);
    CHECK(rec_follow(0) == 1 && app_screen == SCREEN_STEPS);   /* back to STEPS, no steps_open */
    screens_switched();
    CHECK(steps_down == 0 && app_link.held == 0);
    /* C+P from STEPS with a step key down, back by S+S (steps_open clears it too) */
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_TILE, 2), 0) == 1 && steps_down == 1u << 2);
    cards_open();
    CHECK(app_screen == SCREEN_CARDS);
    screens_switched();
    CHECK(steps_down == 0);
    /* on STEPS a stale step key down (the Pi let it go at a track change, S+1..4): held is the Pi's, 0 */
    show(SCREEN_STEPS, &v);
    CHECK(screen_map(SCREEN_STEPS)->key(act(ACT_TILE, 7), 0) == 1 && steps_down == 1u << 7);
    app_view.held_n = 0;
    screens_switched();
    CHECK(steps_down == 1u << 7 && app_link.held == 0);
    steps_leave();
    app_screen = SCREEN_TRACKS;
    screens_switched();
    CHECK(steps_down == 0);
}

/* HOME (S+BREAK) and ABOUT through their rows: ABOUT draws at once, BREAK there goes back to HOME, which waits for
 * its image (home.h); BREAK on HOME goes back to TRACKS; a message shows on both */
static void test_home_about_rows(void)
{
    sl_view_t v = state();

    show(SCREEN_ABOUT, &v);
    CHECK(has(0, 1, "ABOUT") && has(6, 16, "BY OREST KULIK"));
    screen_map(SCREEN_ABOUT)->help("NOT YET");
    screen_map(SCREEN_ABOUT)->draw(&v, 0, 0);
    CHECK(has(0, 1, "NOT YET"));
    CHECK(screen_map(SCREEN_ABOUT)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_HOME);
    show(SCREEN_HOME, &v);
    CHECK(screen_map(SCREEN_HOME)->key(act(ACT_PLAY, 0), 0) == 0);
    CHECK(screen_map(SCREEN_HOME)->key(act(ACT_HOME, 0), 0) == 1 && app_screen == SCREEN_TRACKS);
}

int main(void)
{
    RUN(test_rows);
    if (t_fail)
        T_DONE();                 /* the tests below call through the rows */
    RUN(test_deltap_rows);
    RUN(test_status);
    RUN(test_keys);
    RUN(test_layers_origin);
    RUN(test_save_layer_over_layers);
    RUN(test_switched_steps_down);
    RUN(test_layer_replaces_layer);
    RUN(test_punch_mix_keys);
    RUN(test_home_about_rows);
    T_DONE();
}
