/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of cards.c through the host screen (scr_host.c): SAVE page screen (PRESETS, USER, SECTION, TOOLS, FILE),
 * where it puts what (layout.h, LC_*), the commands its keys send, the GO values, the file job it asks for
 * (app_file), and the switch back to TRACKS. GLO is on the page path since plan 5b T5 (pages.c, test_pages.c). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../../proto/sloop_cmd.h"
#define SL_IDS_NO_LANES
#include "sloop_ids.h"
#include "../cards.h"
#include "../files.h"
#include "../layout.h"
#include "../screens.h"
#include "../theme.h"

/* What kbd.asm owns on the Next: the octave the status bar shows */
uint8_t kbd_track, kbd_base = 48;
/* What main.c owns on the Next (screens.h): the link cards_tab_key sends through */
al_t app_link;
/* What main.c and files.c own on the Next (files.h): what the FILE card shows, and the file job it asks for */
char files_title[41] = "SONG-001";
uint8_t files_opts = 1;
uint8_t files_age = FILES_AGE_NONE;
uint8_t app_again;
static uint8_t fj_n, fj_job;
static uint16_t fj_arg;

uint8_t app_file(uint8_t job, uint16_t arg)
{
    fj_n++;
    fj_job = job;
    fj_arg = arg;
    return FR_STARTED;
}

/* A new project, as the engine reports it (test_tracks.c fresh), track 1 (index 0) selected */
static sl_view_t fresh(void)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = SL_G_BPM_DEF;
    v.theme = TH_MONO;                /* the default of SLOOP */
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

/* SAVE page screen, drawn in full from TRACKS */
static void show(const sl_view_t *v)
{
    scr_init();
    app_screen = SCREEN_TRACKS;
    cards_open();
    cards_draw(v, 1);
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

/* A partial redraw: what did not change is left alone (the bar and the footer) */
static void test_partial_redraw(void)
{
    sl_view_t v = fresh();

    show(&v);
    host_ch[LC_BAR_Y][LC_TRACK_X] = 0x55;
    host_ch[LC_FTEXT_Y][LC_FENGINE_X] = 0x55;
    host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] = 0x55;
    cards_draw(&v, 0);                               /* nothing changed */
    CHECK(host_ch[LC_BAR_Y][LC_TRACK_X] == 0x55);
    CHECK(host_ch[LC_FTEXT_Y][LC_FENGINE_X] == 0x55 && host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == 0x55);
    v.bpm = 120;
    cards_draw(&v, 0);
    CHECK(has(LC_BAR_Y, LC_BPM_X, "BPM 120") && host_ch[LC_BAR_Y][LC_TRACK_X] == 0x55);
    CHECK(host_ch[LC_FTEXT_Y][LC_FENGINE_X] == 0x55 && host_ch[LC_FSTEP_Y][LC_FSTEP_X(0)] == 0x55);
    /* a step and the playhead: the footer steps only */
    v.trk[0].occ[0] = 0x02;
    v.trk[0].pos = 3;
    v.flags = SLS_F_PLAYING;
    cards_draw(&v, 0);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(1)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(1)] == PAL_T1);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(3)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(3)] == PAL_WHITE);
    CHECK(host_ch[LC_FTEXT_Y][LC_FENGINE_X] == 0x55);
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
    uint8_t x = LC_LIST_X;

    show(&v);
    CHECK(has(LC_LIST_Y, x + LC_KIND_DX, "BASS 808 BOOM"));
    CHECK(has(LC_LIST_Y, x + LC_MARK_DX, ">"));      /* the sound of track 1, framed */
    CHECK(host_pal[LC_LIST_Y][x] == PAL_INV_WHITE && host_pal[LC_LIST_Y][x + LC_COL_W - 1] == PAL_INV_WHITE);
    CHECK(host_pal[LC_LIST_Y + 1][x + LC_NAME_DX] == PAL_G4 && host_pal[LC_LIST_Y + 1][x + LC_KIND_DX] == PAL_G3);
    CHECK(LC_LIST_N == 24 && has(LC_LIST_Y + LC_LIST_N - 1, x + LC_KIND_DX, "KEYS"));   /* one column */
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  5 PAGES  PRESETS"));
    /* track 2 has RHODES (row 22): the frame is on it */
    v.sel = 1;
    show(&v);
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
    /* a sound changed elsewhere (the full stop key): the frame follows it, to the third page */
    v.trk[1].sound = 60;
    cards_draw(&v, 0);
    CHECK(has(LC_LIST_Y + 12, x + LC_MARK_DX, ">"));              /* row 60 - 48 of the third page */
    CHECK(host_pal[LC_LIST_Y + 12][x + LC_NAME_DX] == PAL_INV_WHITE);
    /* LEFT loads too */
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && sent(SLC_SOUND, 1, SLC_MODE_SET, 60, 0, 0));
}

static void test_presets_drums(void)
{
    sl_view_t v = fresh();
    uint8_t x = LC_LIST_X;

    v.sel = 3;
    show(&v);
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

    show(&v);
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_TEMPO, 1) == 0 && key(ACT_TRACK, 1) == 0);   /* for main */
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(key(ACT_HOME, 0) == 1 && sent_n == 0);
    CHECK(app_screen == SCREEN_TRACKS);
}

/* NOT YET and NO PI replace the status bar */
static void test_messages(void)
{
    sl_view_t v = fresh();
    uint8_t i;

    show(&v);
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
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
}

/* C+O off TRACKS and DRUMS (plan 4 T9): the SAVE pages, which C+P opens, with the frame on PRESETS */
static void test_open_o_is_save_pages(void)
{
    sl_view_t v = fresh();

    show(&v);
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  5 PAGES  PRESETS"));
    CHECK(has(LC_LIST_Y, LC_LIST_X + LC_KIND_DX, "BASS 808 BOOM"));
}

/* ---- SAVE page screen (spec 10.14, m4-files.html screen 6): PRESETS down the left, then USER, SECTION / TOOLS,
 * FILE; value i = 4 (card - 1) + q ---- */

/* Value i shows s in style pal: the LC_SV_W cells from LC_SV_X(i), blank after s */
static int val_is(uint8_t i, const char *s, uint8_t pal)
{
    uint8_t x = LC_SV_X(i), y = LC_SV_Y(i) + 2, n = (uint8_t)strlen(s), k;

    if (!has(y, x, s) || host_pal[y][x] != pal)
        return 0;
    for (k = n; k < LC_SV_W; k++)
        if (host_ch[y][x + k] != 0)
            return 0;
    return 1;
}

/* The label of value i in G3 over it, under the bar in its knob colour */
static int label_is(uint8_t i, const char *s)
{
    uint8_t x = LC_SV_X(i), y = LC_SV_Y(i);

    return has(y + 1, x, s) && host_pal[y + 1][x] == PAL_G3 && host_ch[y][x] == TL_BAR_ON &&
           host_ch[y][x + LC_SV_W - 1] == TL_BAR_ON && host_pal[y][x] == PAL_T(i & 3) && host_ch[y][x + LC_SV_W] == 0;
}

/* The white frame round value i (corners) */
static int sframed(uint8_t i)
{
    uint8_t x = LC_SV_X(i), y = LC_SV_Y(i);

    return host_ch[y - 1][x - 1] == TL_FRAME_TL && host_ch[y - 1][x + LC_SV_W] == TL_FRAME_TR &&
           host_ch[y + 3][x - 1] == TL_FRAME_BL && host_ch[y + 3][x + LC_SV_W] == TL_FRAME_BR;
}

/* Card k (0 PRESETS, 1..4) titled s: the box in G3 and the title white when it holds the frame, else G2 and G4 */
static int card_is(uint8_t k, const char *s, uint8_t sel)
{
    uint8_t x0 = k ? LC_SCARD_X0(k) : 0, y0 = k ? LC_SCARD_Y0(k) : LC_CARD_Y0;
    uint8_t x1 = k ? LC_SCARD_X1(k) : LC_PBOX_X1, y1 = k ? LC_SCARD_Y1(k) : LC_CARD_Y1;
    uint8_t t = sel ? 163 : 174;            /* TC_BOX, TC_BOX1 of cards.c */

    return has(y0 + 1, x0 + 2, s) && host_pal[y0 + 1][x0 + 2] == (sel ? PAL_WHITE : PAL_G4) &&
           host_ch[y0][x0] == t && host_ch[y0][x1] == t + 1 && host_ch[y1][x0] == t + 2 && host_ch[y1][x1] == t + 3;
}

/* SAVE page screen with the frame on value i (C+O twice: USER, then DOWN, which skips the empty value 10), drawn */
static void at_val(const sl_view_t *v, uint8_t i)
{
    uint8_t n = i > 10 ? i - 1 : i;

    show(v);
    cards_open();
    while (n--)
        key(ACT_DIAL_NEXT, 0);
    cards_draw(v, 0);
}

/* SLOT 1 and SECT A again: the choices stay from one opening to the next, as SLOOP keeps them */
static void choices_first(const sl_view_t *v)
{
    uint8_t k;

    at_val(v, 0);
    for (k = 0; k < 4; k++)
        key(ACT_DIAL_CHANGE, -10);
    at_val(v, 4);
    key(ACT_DIAL_CHANGE, -10);
    cards_draw(v, 0);
}

static void test_five_cards(void)
{
    sl_view_t v = fresh();
    uint8_t k;

    choices_first(&v);
    files_opts = 1;
    files_age = FILES_AGE_NONE;
    show(&v);
    CHECK(app_screen == SCREEN_CARDS);
    CHECK(has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  5 PAGES  PRESETS"));
    /* PRESETS holds the frame: its list, the sound of track 1 framed */
    CHECK(card_is(0, "PRESETS", 1) && card_is(1, "USER", 0) && card_is(2, "SECTION", 0));
    CHECK(card_is(3, "TOOLS", 0) && card_is(4, "FILE", 0));
    CHECK(has(LC_LIST_Y, LC_LIST_X + LC_KIND_DX, "BASS 808 BOOM"));
    CHECK(host_pal[LC_LIST_Y][LC_LIST_X + LC_NAME_DX] == PAL_INV_WHITE);
    /* the four cards of SLOOP and FILE, their values in G4 */
    CHECK(label_is(0, "SLOT") && val_is(0, "1", PAL_G4));
    CHECK(label_is(1, "LOAD") && val_is(1, "GO", PAL_G4));
    CHECK(label_is(2, "ERASE") && val_is(2, "GO", PAL_G4));
    CHECK(label_is(3, "SAVE") && val_is(3, "GO", PAL_G4));
    CHECK(label_is(4, "SECT") && val_is(4, "A", PAL_G4));
    CHECK(label_is(5, "ERASE") && label_is(6, "LOAD") && label_is(7, "SAVE") && val_is(7, "GO", PAL_G4));
    CHECK(label_is(8, "CLRSQ") && label_is(9, "INIT") && label_is(11, "NEW") && val_is(11, "GO", PAL_G4));
    CHECK(host_ch[LC_SV_Y(10)][LC_SV_X(10)] == TL_BAR_ON && host_ch[LC_SV_Y(10) + 1][LC_SV_X(10)] == 0);
    CHECK(host_ch[LC_SV_Y(10) + 2][LC_SV_X(10)] == 0);                       /* TOOLS has no third value */
    CHECK(label_is(12, "AUTOSAVE") && val_is(12, "10 S", PAL_G4));
    CHECK(label_is(13, "NAME") && val_is(13, "SONG-001", PAL_G4));
    CHECK(label_is(14, "LAST") && val_is(14, "NOT SAVED", PAL_G4));
    CHECK(label_is(15, "CHANGES") && val_is(15, "NONE", PAL_G4));
    for (k = 0; k < 16; k++)
        CHECK(!sframed(k));
    /* C+O again: the next card, the frame on its first value */
    cards_open();
    cards_draw(&v, 0);
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  5 PAGES  USER   "));
    CHECK(card_is(0, "PRESETS", 0) && card_is(1, "USER", 1));
    CHECK(sframed(0) && val_is(0, "1", PAL_WHITE));
    CHECK(host_pal[LC_LIST_Y][LC_LIST_X + LC_NAME_DX] == PAL_WHITE);         /* the sound of the track, not framed */
    CHECK(has(LC_LIST_Y, LC_LIST_X + LC_MARK_DX, ">"));
    /* C+P too; DOWN walks the values in reading order across the cards, TOOLS skips its empty one */
    cards_open();
    cards_draw(&v, 0);
    CHECK(card_is(1, "USER", 0) && card_is(2, "SECTION", 1) && sframed(4) && !sframed(0));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  5 PAGES  SECTION"));
    for (k = 0; k < 6; k++)
        key(ACT_DIAL_NEXT, 0);
    cards_draw(&v, 0);
    CHECK(sframed(11) && card_is(3, "TOOLS", 1) && card_is(2, "SECTION", 0));
    key(ACT_DIAL_PREV, 0);
    cards_draw(&v, 0);
    CHECK(sframed(9) && !sframed(11));
    /* up from USER SLOT wraps to FILE CHANGES; PRESETS keeps its list for UP and DOWN */
    cards_open();
    cards_open();
    cards_draw(&v, 0);
    CHECK(card_is(0, "PRESETS", 1) && card_is(4, "FILE", 0) && !sframed(12));
    CHECK(has(LC_FTEXT_Y, LC_FPAGE_X, "SAVE  5 PAGES  PRESETS"));
    cards_open();
    key(ACT_DIAL_PREV, 0);
    cards_draw(&v, 0);
    CHECK(sframed(15) && val_is(15, "NONE", PAL_WHITE) && card_is(4, "FILE", 1));
}

/* GLO left this screen for the page path (plan 5b T5): the card screen is SAVE pages only, with no GLOBAL card and
 * no key of it sending SLC_GLOBAL */
static void test_glo_not_in_cards(void)
{
    sl_view_t v = fresh();
    uint8_t y, k;

    show(&v);
    CHECK(app_screen == SCREEN_CARDS && has(LC_BAR_Y, LC_BUTTON_X, "SAVE"));
    for (y = 0; y < SCR_H; y++)
        CHECK(!strstr(host_row(y), "GLOBAL") && !strstr(host_row(y), "GLO "));
    for (k = 0; k < 10; k++) {                       /* twice round the five cards, the frame on the first */
        cards_open();                                /* value of each */
        key(ACT_DIAL_NEXT, 0);
        sent_n = 0;
        key(ACT_DIAL_CHANGE, -1);
        CHECK(sent_n == 0 || sent_op != SLC_GLOBAL);
    }
}

/* A GO value: RIGHT asks AGAIN on the status bar, RIGHT again sends */
/* COLOR (theme.h): each full draw loads the styles of the theme of the state, the titles of the cards without the
 * frame and the labels in the style of step 2; a new theme draws in full again; leaving for a screen without a theme
 * loads scr_styles_m2, for another with one it keeps them */
static void test_theme_on_full_draw(void)
{
    sl_view_t v = fresh();

    v.theme = TH_GREEN;
    show(&v);
    CHECK(host_styles != scr_styles_m2 && host_styles[PAL_G4].ink == SCR_RGB(3, 7, 4));
    CHECK(has(LC_SCARD_Y0(1) + 1, LC_SCARD_X0(1) + 2, "USER") && host_pal[LC_SCARD_Y0(1) + 1][LC_SCARD_X0(1) + 2] == TH_S2);
    CHECK(host_pal[LC_CARD_Y0 + 1][2] == PAL_WHITE);                         /* PRESETS, with the frame */
    CHECK(has(LC_SV_Y(0) + 1, LC_SV_X(0), "SLOT") && host_pal[LC_SV_Y(0) + 1][LC_SV_X(0)] == TH_S2);
    CHECK(has(LC_BAR_Y, LC_TRACK_X, "TRACK") && host_pal[LC_BAR_Y][LC_TRACK_X] == TH_S2);
    CHECK(host_pal[LC_BAR_Y][LC_BPM_X] == TH_S2 && host_pal[LC_BAR_Y][LC_TTILE_X] == PAL_INV_T1);
    v.theme = TH_MONO;
    cards_draw(&v, 0);
    CHECK(host_styles == scr_styles_m2 && card_is(1, "USER", 0) && label_is(0, "SLOT"));
    CHECK(host_pal[LC_BAR_Y][LC_TRACK_X] == PAL_G3 && host_pal[LC_BAR_Y][LC_BPM_X] == PAL_G4);
    v.theme = TH_RED;
    cards_draw(&v, 0);
    app_screen = SCREEN_PAGES;
    cards_leave();
    CHECK(host_styles != scr_styles_m2);
    app_screen = SCREEN_TRACKS;
    cards_leave();
    CHECK(host_styles == scr_styles_m2);
}

static void test_go_needs_two_presses(void)
{
    sl_view_t v = fresh();

    choices_first(&v);
    at_val(&v, 3);                                   /* USER SAVE */
    CHECK(sframed(3) && val_is(3, "GO", PAL_WHITE));
    app_again = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && fj_n == 0);
    CHECK(has(LC_BAR_Y, 1, "AGAIN: SAVE") && !has(LC_BAR_Y, LC_TRACK_X, "TRACK"));
    CHECK(app_again > 0);                            /* no autosave while it asks (files.h) */
    cards_draw(&v, 0);
    cards_draw(&v, 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_USER, SLU_SAVE, 0, 0, 0, 0));
    CHECK(!has(LC_BAR_Y, 1, "AGAIN") && app_again == 0);
    /* a third press asks again */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "AGAIN: SAVE"));
    /* SLOT 3, then USER LOAD twice: slot index 2 */
    key(ACT_DIAL_CHANGE, -1);
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_PREV, 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);
    cards_draw(&v, 0);
    CHECK(sframed(0) && val_is(0, "3", PAL_WHITE));
    key(ACT_DIAL_NEXT, 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "AGAIN: LOAD"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_USER, SLU_LOAD, 2, 0, 0, 0));
    /* SLOT stops at 32 and at 1 */
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_CHANGE, 10);
    key(ACT_DIAL_CHANGE, 10);
    key(ACT_DIAL_CHANGE, 10);
    key(ACT_DIAL_CHANGE, 10);
    cards_draw(&v, 0);
    CHECK(val_is(0, "32", PAL_WHITE) && sent_n == 0);
}

/* LEFT cancels an armed GO, and so does a move to another value */
static void test_go_cancel_left(void)
{
    sl_view_t v = fresh();

    at_val(&v, 9);                                   /* TOOLS INIT */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && has(LC_BAR_Y, 1, "AGAIN: INIT"));
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && sent_n == 0);
    CHECK(!has(LC_BAR_Y, 1, "AGAIN") && has(LC_BAR_Y, LC_BUTTON_X, "SAVE") && app_again == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);        /* asks again, sends nothing */
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && key(ACT_DIAL_PREV, 0) == 1);
    CHECK(!has(LC_BAR_Y, 1, "AGAIN") && app_again == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_TOOL, SLT_INIT, 0, 0, 0, 0));
    /* the next card (C+O) and BREAK cancel too */
    key(ACT_DIAL_CHANGE, 1);
    cards_open();
    CHECK(!has(LC_BAR_Y, 1, "AGAIN"));
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_PREV, 0);                           /* FILE AUTOSAVE, TOOLS NEW, INIT */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "AGAIN: INIT"));
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS && app_again == 0);
}

/* Any key but the confirming RIGHT cancels an armed GO, and then does its own job */
static void test_go_cancel_any_key(void)
{
    sl_view_t v = fresh();

    choices_first(&v);
    at_val(&v, 3);                                   /* USER SAVE */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && has(LC_BAR_Y, 1, "AGAIN: SAVE"));
    CHECK(key(ACT_PLAY, 0) == 0);                    /* SPACE still plays */
    CHECK(!has(LC_BAR_Y, 1, "AGAIN") && app_again == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "AGAIN: SAVE"));
    key(ACT_TEMPO, 1);
    CHECK(!has(LC_BAR_Y, 1, "AGAIN") && app_again == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_USER, SLU_SAVE, 0, 0, 0, 0));
}

/* The second press counts within 1.5 s (75 frames) of the first */
static void test_go_timeout_1500ms(void)
{
    sl_view_t v = fresh();
    uint8_t i;

    at_val(&v, 8);                                   /* TOOLS CLRSQ */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "AGAIN: CLRSQ"));
    for (i = 0; i < 74; i++)
        cards_draw(&v, 0);
    CHECK(has(LC_BAR_Y, 1, "AGAIN: CLRSQ"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_TOOL, SLT_CLRSQ, 0, 0, 0, 0));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);
    for (i = 0; i < 75; i++)
        cards_draw(&v, 0);
    CHECK(!has(LC_BAR_Y, 1, "AGAIN") && has(LC_BAR_Y, LC_BPM_X, "BPM 90"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);       /* too late: it asks again */
    CHECK(has(LC_BAR_Y, 1, "AGAIN: CLRSQ"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_TOOL, SLT_CLRSQ, 0, 0, 0, 0));
}

/* Two presses on each GO: what goes to the Pi (SECTION SAVE confirmed, a2 1: the card GO is the question) */
static uint8_t go(uint8_t i)
{
    sl_view_t v = fresh();

    at_val(&v, i);
    return key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && key(ACT_DIAL_CHANGE, 1) == 1;
}

static void test_user_save_sends(void)
{
    sl_view_t v = fresh();

    choices_first(&v);
    at_val(&v, 0);
    key(ACT_DIAL_CHANGE, 10);
    key(ACT_DIAL_CHANGE, 1);                         /* SLOT 12 */
    CHECK(go(3) && sent(SLC_USER, SLU_SAVE, 11, 0, 0, 0));
    CHECK(go(1) && sent(SLC_USER, SLU_LOAD, 11, 0, 0, 0));
    CHECK(go(2) && sent(SLC_USER, SLU_ERASE, 11, 0, 0, 0));
    at_val(&v, 4);
    key(ACT_DIAL_CHANGE, 1);
    key(ACT_DIAL_CHANGE, 1);
    key(ACT_DIAL_CHANGE, 1);
    key(ACT_DIAL_CHANGE, 1);                         /* SECT stops at D */
    cards_draw(&v, 0);
    CHECK(val_is(4, "D", PAL_WHITE));
    CHECK(go(7) && sent(SLC_SECTION, SLS_SEC_STORE, 3, 1, 0, 0));
    CHECK(go(6) && sent(SLC_SECTION, SLS_SEC_LOAD, 3, 0, 0, 0));
    CHECK(go(5) && sent(SLC_SECTION, SLS_SEC_ERASE, 3, 0, 0, 0));
    CHECK(go(8) && sent(SLC_TOOL, SLT_CLRSQ, 0, 0, 0, 0));
    CHECK(go(9) && sent(SLC_TOOL, SLT_INIT, 0, 0, 0, 0));
    CHECK(go(11) && sent(SLC_TOOL, SLT_NEW, 0, 0, 0, 0));
    choices_first(&v);
}

/* SECTION ERASE while playing (or REC armed) says STOP BEFORE ERASE and asks nothing */
static void test_section_erase_stop_before_erase(void)
{
    sl_view_t v = fresh();

    choices_first(&v);
    app_again = 0;
    v.flags = SLS_F_PLAYING;
    at_val(&v, 5);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "STOP BEFORE ERASE"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "STOP BEFORE ERASE"));
    CHECK(app_again == 0);
    v.flags = 0;
    v.rec = SLS_R_ARMED;
    cards_draw(&v, 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "STOP BEFORE ERASE"));
    v.rec = 0;
    cards_draw(&v, 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && has(LC_BAR_Y, 1, "AGAIN: ERASE"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_SECTION, SLS_SEC_ERASE, 0, 0, 0, 0));
    /* SECTION SAVE while playing goes to the Pi, which says STOP BEFORE SAVE (SLOOP) */
    v.flags = SLS_F_PLAYING;
    cards_draw(&v, 0);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_NEXT, 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && key(ACT_DIAL_CHANGE, 1) == 1);
    CHECK(sent(SLC_SECTION, SLS_SEC_STORE, 0, 1, 0, 0));
}

/* AUTOSAVE: a new choice goes to the file job (FJ_CFG with it), which writes OPTS; NAME, LAST and CHANGES only show */
static void test_autosave_choice_saves_cfg(void)
{
    sl_view_t v = fresh();
    uint8_t i;

    files_opts = 1;
    at_val(&v, 12);
    CHECK(sframed(12) && val_is(12, "10 S", PAL_WHITE));
    fj_n = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);
    CHECK(fj_n == 1 && fj_job == FJ_CFG && fj_arg == FJ_CFG_OPTS(2));
    files_opts = 2;                                  /* files.c took it */
    cards_draw(&v, 0);
    CHECK(val_is(12, "30 S", PAL_WHITE));
    CHECK(key(ACT_DIAL_CHANGE, 10) == 1 && fj_n == 2 && fj_arg == FJ_CFG_OPTS(4));
    files_opts = 4;
    cards_draw(&v, 0);
    CHECK(val_is(12, "5 MIN", PAL_WHITE));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && fj_n == 2);         /* 5 MIN is the last */
    CHECK(key(ACT_DIAL_CHANGE, -10) == 1 && fj_n == 3 && fj_arg == FJ_CFG_OPTS(0));
    files_opts = 0;
    cards_draw(&v, 0);
    CHECK(val_is(12, "OFF", PAL_WHITE));
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && fj_n == 3);        /* OFF is the first */
    files_opts = 3;
    cards_draw(&v, 0);
    CHECK(val_is(12, "1 MIN", PAL_WHITE));
    CHECK(cards_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && fj_n == 4);   /* a choice repeats */
    for (i = 13; i < 16; i++) {
        key(ACT_DIAL_NEXT, 0);
        CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && key(ACT_DIAL_CHANGE, -1) == 1);
        CHECK(sent_n == 0 && fj_n == 4 && !has(LC_BAR_Y, 1, "AGAIN"));
    }
    /* a GO does not repeat (one held RIGHT never sends) */
    at_val(&v, 11);
    app_link.send = cap;
    sent_n = 0;
    CHECK(cards_tab_key(act(ACT_DIAL_CHANGE, 1), 0) == 1 && has(LC_BAR_Y, 1, "AGAIN: NEW"));
    CHECK(cards_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && sent_n == 0);
    CHECK(cards_tab_key(act(ACT_DIAL_CHANGE, 1), 0) == 1 && sent(SLC_TOOL, SLT_NEW, 0, 0, 0, 0));
    app_link.send = 0;
    files_opts = 1;
}

/* LAST: NOT SAVED, n MIN AGO, or -- (a song read from its file, no clock on the KS3); CHANGES: the dot and UNSAVED;
 * NAME follows the song name */
static void test_last_saved_text(void)
{
    sl_view_t v = fresh();

    files_age = FILES_AGE_NONE;
    at_val(&v, 0);
    CHECK(val_is(14, "NOT SAVED", PAL_G4));
    files_age = 0;
    cards_draw(&v, 0);
    CHECK(val_is(14, "0 MIN AGO", PAL_G4));
    files_age = 12;
    cards_draw(&v, 0);
    CHECK(val_is(14, "12 MIN AGO", PAL_G4));
    files_age = FILES_AGE_MAX;
    cards_draw(&v, 0);
    CHECK(val_is(14, "253 MIN AGO", PAL_G4));
    files_age = FILES_AGE_FILE;
    cards_draw(&v, 0);
    CHECK(val_is(14, "--", PAL_G4));
    v.chg = 4;                                       /* the Pi counter past the last save */
    cards_draw(&v, 0);
    CHECK(host_ch[LC_SV_Y(15) + 2][LC_SV_X(15)] == TL_LIGHT_WHITE);
    CHECK(has(LC_SV_Y(15) + 2, LC_SV_X(15) + 2, "UNSAVED") && host_ch[LC_SV_Y(15) + 2][LC_SV_X(15) + 1] == 0);
    v.chg_saved = 4;
    cards_draw(&v, 0);
    CHECK(val_is(15, "NONE", PAL_G4));
    strcpy(files_title, "A NAME LONGER THAN THE VALUE");
    cards_draw(&v, 0);
    CHECK(val_is(13, "A NAME LONG", PAL_G4));
    strcpy(files_title, "SONG-001");
    cards_draw(&v, 0);
    CHECK(val_is(13, "SONG-001", PAL_G4));
    files_age = FILES_AGE_NONE;
}

int main(void)
{
    RUN(test_partial_redraw);
    RUN(test_presets_list);
    RUN(test_presets_drums);
    RUN(test_break_returns);
    RUN(test_messages);
    RUN(test_open_o_is_save_pages);
    RUN(test_five_cards);
    RUN(test_glo_not_in_cards);
    RUN(test_theme_on_full_draw);
    RUN(test_go_needs_two_presses);
    RUN(test_go_cancel_left);
    RUN(test_go_cancel_any_key);
    RUN(test_go_timeout_1500ms);
    RUN(test_user_save_sends);
    RUN(test_section_erase_stop_before_erase);
    RUN(test_autosave_choice_saves_cfg);
    RUN(test_last_saved_text);
    T_DONE();
}
