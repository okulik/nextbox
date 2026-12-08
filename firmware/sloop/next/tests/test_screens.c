/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the screen table (screentab.c, screens.h): every screen has a row, with a bank of the screens and
 * the entries main calls; the status goes to every screen through screens_status; and the adapters of the rows keep
 * what main did before the table (the PRESETS keys do not repeat). Built with all the screens (tracks.c, rec.c,
 * cards.c, steps.c, notes.c, drums.c, erase.c) and what they use, through the host screen (scr_host.c). */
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
#include "../layout.h"
#include "../../proto/sloop_cmd.h"

/* What kbd.asm owns on the Next */
uint8_t kbd_track, kbd_base = 48;
volatile uint8_t kbd_st[2 * KBD_ROWS];
/* What main.c owns on the Next (screens.h) */
sl_view_t app_view;
vals_t app_vals;
dials_t app_dials;
al_t app_link;

static uint8_t sent_n, sent_op;

static uint8_t cap(uint8_t op, const uint8_t *a5)
{
    (void)a5;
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
        cards_open(LET_G);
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
    CHECK(app_screen == s);
    scr_init();
    screen_map(s)->draw(v, SLD_ALL, 1);
}

/* A missing row, or one without the entries main calls, fails here */
static void test_rows(void)
{
    uint8_t s, b;

    for (s = 0; s < SCREEN_N; s++) {
        b = screen_tab[s].bank;
        CHECK(b == SB_TRACKS || b == SB_CARDS || b == SB_LAYERS || b == SB_DRUMS || b == SB_NOTES);
        CHECK(screen_tab[s].draw != 0 && screen_tab[s].key != 0 && screen_tab[s].help != 0);
        CHECK(screen_map(s) == &screen_tab[s]);
    }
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
    CHECK(SCREEN_ERASE == SLV_ERASE && SCREEN_N == SLV_N);
}

/* The line where each screen shows NO PI: the key-help line, the status bar of the cards */
static const uint8_t STATUS_Y[SCREEN_N] = { LY_HELP_Y, LC_BAR_Y, LY_HELP_Y, LS_HELP_Y, LC_BAR_Y, LD_HELP_Y, LE_HELP_Y };

/* NO PI reaches every screen, the one shown and the others, and goes from every screen */
static void test_status(void)
{
    sl_view_t v = state();
    uint8_t s;

    app_screen = SCREEN_TRACKS;
    screens_status("NO PI");
    for (s = 0; s < SCREEN_N; s++) {
        show(s, &v);
        CHECK(has(STATUS_Y[s], 1, "NO PI"));
        if (screen_tab[s].leave)
            screen_tab[s].leave();
    }
    app_screen = SCREEN_TRACKS;
    screens_status(0);
    for (s = 0; s < SCREEN_N; s++) {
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
 * on GLO they do */
static void test_keys(void)
{
    sl_view_t v = state();

    app_link.send = cap;
    show(SCREEN_TRACKS, &v);
    CHECK(screen_map(SCREEN_TRACKS)->key(act(ACT_DIAL_CHANGE, 1), 0) == 0);
    show(SCREEN_CARDS, &v);
    cards_open(LET_P);
    screen_map(SCREEN_CARDS)->draw(&v, SLD_ALL, 1);
    sent_n = 0;
    CHECK(screen_map(SCREEN_CARDS)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 0);
    CHECK(screen_map(SCREEN_CARDS)->key(act(ACT_DIAL_CHANGE, 1), 0) == 1 && sent_n == 1 && sent_op == SLC_SOUND);
    app_screen = SCREEN_TRACKS;
    cards_open(LET_G);
    screen_map(SCREEN_CARDS)->draw(&v, SLD_ALL, 1);
    sent_n = 0;
    CHECK(screen_map(SCREEN_CARDS)->key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 1);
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

/* The key of main on a layer: the layer first, then main (ACT_LAYER: the other layer opens over it) */
static void layer_key(uint8_t let)
{
    act_t a = act(ACT_LAYER, let);

    if (app_screen == SCREEN_TRACKS || !screen_map(app_screen)->key(a, 0)) {
        if (let == LET_E)
            erase_open();
        else
            steps_open();
    }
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

int main(void)
{
    RUN(test_rows);
    if (t_fail)
        T_DONE();                 /* the tests below call through the rows */
    RUN(test_status);
    RUN(test_keys);
    RUN(test_layers_origin);
    T_DONE();
}
