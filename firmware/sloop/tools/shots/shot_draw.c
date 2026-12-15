/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_draw (shot_draw.h): the app's frame of main.c on the host, with the core of shot_core --serve as its Pi. What
 * main.c, kbd.asm, mailbox.c, evring.c, cmdring.c, files.c and the platform loaders (nbboot.c, nbfiles.c) own on the
 * Next is here: the main frame and its dispatch as main.c has them (main.c is Z80 code and not built on the host),
 * the keyboard ISR and the rings as doubles. No mouse (none answers: the pointer stays hidden). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "kbd.h"
#include "nbboot.h"
#include "nbfiles.h"
#include "stread.h"
#include "../../../../platform/next/common/pages.h"   /* PG_NEX_BANKS (the pages.h of the app is the page screens) */
#include "../../../platform/proto/nbnx.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_state.h"
#include "../../proto/sloop_pattern.h"
#include "../../proto/sloop_page.h"
#include "scr_host.h"
#include "esx_fake.h"
#include "../../next/model.h"
#include "../../next/keys.h"
#include "../../next/dials.h"
#include "../../next/tracks.h"
#include "../../next/cards.h"
#include "../../next/rec.h"
#include "../../next/steps.h"
#include "../../next/notes.h"
#include "../../next/drums.h"
#include "../../next/erase.h"
#include "../../next/savel.h"
#include "../../next/song.h"
#include "../../next/open.h"
#include "../../next/saveas.h"
#include "../../next/lpunch.h"
#include "../../next/lroll.h"
#include "../../next/lkey.h"
#include "../../next/lmix.h"
#include "../../next/files.h"
#include "../../next/screens.h"
#include "../../next/shared.h"
#include "../../next/applink.h"
#include "../../next/vals.h"
#include "../../next/pages.h"
#include "../../next/home.h"
#include "../../next/launch.h"
#include "raster.h"
#include "shot_core.h"
#include "shot_draw.h"

#ifndef SHOT_SONG_NAME
#error "SHOT_SONG_NAME: the name of the release's song on the card (module.mk)"
#endif

static const char SONG_NAME[] = SHOT_SONG_NAME;

#define FRAME_TICKS 20            /* kbd_ticks a frame (main.c) */
#define SEL_WAIT    25
#define SEL_NONE    0xFF

/* ---- what kbd.asm owns on the Next, and its ISR (a double) ---- */

uint8_t kbd_track, kbd_base = 48, kbd_flags = KBD_F_NOTES, kbd_ev_d2 = KBD_VEL, kbd_fe;
uint8_t kbd_hold[4];
volatile uint8_t kbd_st[2 * KBD_ROWS];
volatile uint16_t kbd_ticks;
const uint8_t kbd_map[8 * 5] = {   /* kbd.asm _kbd_map */
    0xFF, 0, 2, 4, 5,  0xFF, 1, 3, 0xFF, 6,  12, 14, 16, 17, 19,  0xFF, 13, 15, 0xFF, 18,
    0xFF, 0xFF, 0xFF, 22, 20,  0xFF, 0xFF, 0xFF, 23, 21,  0xFF, 0xFF, 0xFF, 10, 8,  0xFF, 0xFF, 11, 9, 7,
};
const uint8_t *kbd_keymap = kbd_map;

static uint8_t ui_ring[64];
static unsigned ui_head, ui_tail;
static uint8_t isr_sent[8 * 5][2];   /* the status and note each matrix key sent at its down (0: none) */
static uint8_t isr_hb;               /* the hold bits */

uint8_t kbd_ui_pop(void)
{
    return ui_tail == ui_head ? 0xFF : ui_ring[ui_tail++ % sizeof ui_ring];
}

/* ---- the requests to the core (shot_core.h): the commands, the key events, then the period after the frame ---- */

static int srv_in = -1, srv_out = -1;   /* to the server, from it */
static pid_t srv_pid;
static const char *g_nxb;                /* the song the core opened */
static uint8_t rq_buf[4096];
static size_t rq_n;

static void rq(uint8_t q, const uint8_t *b, size_t n)
{
    if (rq_n + 1 + n > sizeof rq_buf) {
        fprintf(stderr, "shot_draw: more than %zu bytes of requests in a frame\n", sizeof rq_buf);
        exit(1);
    }
    rq_buf[rq_n++] = q;
    if (n)
        memcpy(rq_buf + rq_n, b, n);
    rq_n += n;
}

/* cmdring.c: the ring always has room */
uint8_t cr_send(uint8_t op, const uint8_t *a5)
{
    uint8_t a[6];

    a[0] = op;
    memcpy(a + 1, a5, 5);
    rq(SHOT_RQ_CMD, a, 6);
    return 1;
}

/* evring.c */
uint8_t evr_push(uint8_t status, uint8_t d1, uint8_t d2, uint8_t tick)
{
    const uint8_t e[4] = { status, d1, d2, tick };

    rq(SHOT_RQ_EVENT, e, 4);
    return 1;
}

/* kbd.h kbd_decode for one key: its UI code, then its hold event, or its note on or off (rows 0..7) */
static void isr_key(uint8_t code, uint8_t down)
{
    uint8_t row = code >> 3, bit = code & 7, i = (uint8_t)(row * 5 + bit), e, h;

    if (down)
        kbd_st[2 * row + 1] |= (uint8_t)(1 << bit);
    else
        kbd_st[2 * row + 1] &= (uint8_t)~(1 << bit);
    kbd_st[2 * row] = kbd_st[2 * row + 1];
    ui_ring[ui_head++ % sizeof ui_ring] = (uint8_t)(code | (down ? 0 : KC_REL));
    for (h = 0; h < 2; h++)
        if (kbd_hold[2 * h + 1] && kbd_hold[2 * h] == row && kbd_hold[2 * h + 1] == (1 << bit)) {
            if (down)
                isr_hb |= h ? KBD_EV_H1 : KBD_EV_H0;
            else
                isr_hb &= (uint8_t)~(h ? KBD_EV_H1 : KBD_EV_H0);
            if (kbd_flags & KBD_F_NOTES)
                evr_push((uint8_t)(NBNX_EV_CTL | kbd_track), 0, kbd_ev_d2 | isr_hb, (uint8_t)kbd_ticks);
            return;
        }
    if (row > 7 || bit > 4)
        return;
    if (!down) {
        if (isr_sent[i][0]) {
            evr_push((uint8_t)(NBNX_EV_OFF | (isr_sent[i][0] & 0x0F)), isr_sent[i][1], kbd_ev_d2 | isr_hb,
                     (uint8_t)kbd_ticks);
            isr_sent[i][0] = 0;
        }
        return;
    }
    e = kbd_keymap[i];
    if (!(kbd_flags & KBD_F_NOTES) || e == 0xFF || (kbd_held(0) & 1) || (kbd_held(7) & 2))
        return;
    isr_sent[i][0] = (uint8_t)(NBNX_EV_ON | kbd_track);
    isr_sent[i][1] = (kbd_flags & KBD_F_FIXED) ? e : (uint8_t)((kbd_base + e) & 0x7F);
    evr_push(isr_sent[i][0], isr_sent[i][1], kbd_ev_d2 | isr_hb, (uint8_t)kbd_ticks);
}

/* The tilemap palette (lscreen.c writes the colours of the logo this way) */
void nr_write16(uint16_t reg_val)
{
    host_nr((uint8_t)reg_val, (uint8_t)(reg_val >> 8));
}

/* ---- the mailbox (mailbox.c: MB is host_mb), the bulk pages, the NEX header (launch.c) ---- */

uint8_t host_mb[8192];
static uint8_t bulk0[4 * NBNX_BULK_SLOT];   /* page BULK0: slots 0..3; BULK1 is scr_host.c host_bulk1 */
static uint8_t slot_seq[NBNX_BULK_SLOTS];
uint8_t pg_banks[PG_NEX_BANKS];
const uint8_t *mb_nex_banks;

/* ---- what files.c and open.c own (no file job runs: the names as after OPEN of the release's song) ---- */

char files_title[41];
char files_cnr[6];
uint8_t files_say, files_opts, files_age;
act_t files_held;
uint8_t files_host_list[OL_PAGE];

/* ---- the Pi loader and the files step of the launch (doubles of nbboot.c and nbfiles.c) ---- */

#define L_DEV       0
#define L_INSTALL   1             /* installing: CHECKING THE PI */
#define L_INSTALLED 2
#define L_FAILED    3             /* NBB_E_NOUART */
#define L_START     4             /* a start, the files step running */
static const char *const L_NAMES[] = { "", "install", "installed", "failed", "start" };
#define L_N 5
static uint8_t g_launch;

nbb_t nbb;

uint8_t nbb_probe(uint8_t fd, const char *fwid, uint8_t *banks)
{
    (void)fwid;
    (void)banks;
    nbb.fd = fd;
    return NBB_REL;
}

uint8_t nbb_choose(const char *installed)
{
    (void)installed;
    nbb.mode = g_launch == L_START ? NBB_M_START : NBB_M_INSTALL;
    return nbb.mode;
}

void nbb_begin(void)
{
    nbb.step = NBB_S_WAIT;
    nbb.err = nbb.warn = nbb.pct = nbb.secs = nbb.ro = 0;
}

void nbb_answer(uint8_t install)
{
    (void)install;
}

void nbb_hw_nr7f(uint8_t page)
{
    (void)page;
}

uint8_t nbb_frame(uint8_t filebusy)
{
    (void)filebusy;
    if (g_launch == L_INSTALL) {
        nbb.step = NBB_S_CHECK;
    } else if (g_launch == L_FAILED) {
        nbb.step = NBB_S_FAIL;
        nbb.err = NBB_E_NOUART;
    } else {
        nbb.step = NBB_S_DONE;
    }
    return nbb.step == NBB_S_DONE ? NBB_OK : nbb.step == NBB_S_FAIL ? NBB_FAIL : NBB_BUSY;
}

void nbf_begin(void)
{
}

uint8_t nbf_frame(void)
{
    return NBF_RUN;               /* the copy of the songs never ends in a shot */
}

/* ---- what main.c owns (screens.h, files.h, launch.h, open.h) ---- */

uint16_t app_launch_ms;
uint8_t app_page = 0x40;
uint16_t app_frames;
al_t app_link;
uint8_t app_nopi;
sl_view_t app_view;
vals_t app_vals;
dials_t app_dials;
uint8_t app_sel_pend = SEL_NONE;
uint8_t app_shown;
char app_fname[33];
char app_msg[SLS_MSG_LEN + 1];
uint8_t app_again;
uint8_t app_list_page;

static uint8_t model_buf[SLS_LEN];
static sl_view_t model_next;
static char ring_buf[HOLD_TEXT_LEN + 1];
static uint8_t sel_wait;
static const char NOTYET[] = "NOT YET";
static const char BUSY[] = "BUSY";
static const char DRUMTRK[] = "DRUM TRACK";
static const char *g_shot;        /* the shot running, for the messages */

/* ---- main.c: keys and commands ---- */

static uint8_t send(uint8_t op, const uint8_t *a5)
{
    if (!app_link.linked)
        return 0;
    return cr_send(op, a5) != 0;
}

static void use_track(uint8_t k)
{
    if (k != kbd_track) {
        dials_track_change(&app_dials, kbd_track, send);
        if (!vals_flush(&app_vals, kbd_track, send))
            app_vals.pend = 0;
    }
    screen_bank(SB_LMAP);
    keys_apply_track(k);
}

static void select_track(uint8_t k)
{
    use_track(k);
    app_sel_pend = k;
    sel_wait = SEL_WAIT;
}

static void send_select(void)
{
    uint8_t a[5];

    if (app_sel_pend == SEL_NONE)
        return;
    a[0] = app_sel_pend;
    a[1] = a[2] = a[3] = a[4] = 0;
    if (send(SLC_SELECT, a)) {
        app_sel_pend = SEL_NONE;
        sel_wait = SEL_WAIT;
    }
}

static void follow_sel(void)
{
    if (sel_wait) {
        sel_wait--;
        return;
    }
    if (app_link.have && app_sel_pend == SEL_NONE && app_view.sel < SL_NTRACKS && app_view.sel != kbd_track)
        use_track(app_view.sel);
}

static void help(const char *msg)
{
    screen_map(app_screen)->help(msg);
}

static void act(act_t a, uint8_t rep)
{
    static const uint8_t TOGGLE[5] = { SLC_TR_TOGGLE, 0, 0, 0, 0 };
    uint8_t b[5] = { 0, 0, 0, 0, 0 };

    if (a.k == ACT_NONE)
        return;
    if (screen_map(app_screen)->key(a, rep))
        return;
    if (!keys_ready(a)) {
        help(NOTYET);
        return;
    }
    switch (a.k) {
    case ACT_PLAY:        send(SLC_TRANSPORT, TOGGLE); break;
    case ACT_REC:
        screen_bank(SB_LAUNCH);
        launch_enter();
        break;
    case ACT_UNDO:
    case ACT_REDO:        b[0] = a.k == ACT_REDO; send(SLC_UNDO, b); break;
    case ACT_OCT_DN:      keys_octave(-1); break;
    case ACT_OCT_UP:      keys_octave(1); break;
    case ACT_TRACK:       select_track((uint8_t)a.arg); break;
    case ACT_SOUND:       app_dials.snd_pend += a.arg; break;
    case ACT_TEMPO:       app_dials.bpm_pend += a.arg; break;
    case ACT_DIAL_PREV:   dials_select(&app_dials, -1); break;
    case ACT_DIAL_NEXT:   dials_select(&app_dials, 1); break;
    case ACT_DIAL_CHANGE: dials_step(&app_dials, a.arg); break;
    case ACT_PAGES:
        if (kbd_track == SLC_DRUMS && (a.arg == LET_S || a.arg == LET_E)) {
            screen_bank(SB_DRUMS);
            drums_open();
        } else if (a.arg == LET_S) {
            screen_bank(SB_NOTES);
            notes_open();
        } else if (a.arg == LET_O && (app_screen == SCREEN_TRACKS || app_screen == SCREEN_DRUMS)) {
            screen_bank(SB_SONG);
            song_open();
        } else if (a.arg == LET_O || a.arg == LET_P) {
            screen_bank(SB_CARDS);
            cards_open();
        } else {
            screen_bank(SB_PAGES);
            if (pages_go((uint8_t)a.arg))
                help(DRUMTRK);
        }
        break;
    case ACT_MENU:
        screen_bank(SB_HOME);
        home_open();
        break;
    case ACT_LAYER:
        if (a.arg == LET_S || a.arg == LET_E) {
            screen_bank(SB_LAYERS);
            if (a.arg == LET_E)
                erase_open();
            else
                steps_open();
            break;
        }
        screen_bank(SB_SONG);
        if (a.arg == LET_O)
            savel_open();
        else if (a.arg == LET_F)
            lpunch_open();
        else if (a.arg == LET_A)
            lroll_open();
        else if (a.arg == LET_K)
            lkey_open();
        else
            lmix_open();
        break;
    default: break;
    }
}

static void del(uint8_t down, uint16_t now)
{
    uint8_t e;

    e = al_delete(&app_link, down, now, kbd_track);
    if ((e = hold_line(ring_buf, e, app_link.del_trk)) != 0)
        help(e == HOLD_LINE_SHOW ? ring_buf : 0);
}

static const uint8_t SCREEN_KL[SCREEN_N] = {
    [SCREEN_STEPS] = KL_TILES, [SCREEN_SAVE] = KL_TILES, [SCREEN_OPEN] = KL_LIST, [SCREEN_SAVEAS] = KL_TEXT,
    [SCREEN_PUNCH] = KL_NOTES, [SCREEN_ROLL] = KL_NOTES, [SCREEN_KEY] = KL_NOTES, [SCREEN_MIX] = KL_NOTES,
    [SCREEN_HOME] = HOME_KL, [SCREEN_ABOUT] = HOME_KL,
};

static void switched(void)
{
    uint8_t f;

    screen_bank(SB_PAGES);
    f = pages_follow();
    screen_bank(SB_DRUMS);
    if (f == PG_F_DRUMS)
        drums_open();
    drums_follow(kbd_track);
    if (app_screen != app_link.view) {
        app_vals.tab = 0;
        keys_layer(SCREEN_KL[app_screen]);
        keys_apply_track(kbd_track);
    }
    if (app_screen == SCREEN_DRUMS)
        keys_layer(DRUMS_KL(drums_group));
    else if (app_screen == SCREEN_ERASE)
        keys_layer(ERASE_KL(kbd_track));
    keys_flags();
    al_view(&app_link, app_screen,
            app_screen == SCREEN_DRUMS ? drums_group : app_screen == SCREEN_PAGES ? pages_btn : 0);
    screens_switched();
    if (f == PG_F_BACK)
        help(DRUMTRK);
}

static uint8_t deltap(void)
{
    return screen_tab[app_screen].flags & SR_DELTAP;
}

/* main.c keys, the file job's hold aside (no job runs) */
static void keys(void)
{
    uint16_t now = kbd_ticks;
    uint8_t k;
    act_t a;

    while ((k = kbd_ui_pop()) != 0xFF) {
        a = keys_feed(k);
        keys_hold(k, now);
        if ((uint8_t)(k & (uint8_t)~KC_REL) == KC_DELETE && !deltap())
            del((k & KC_REL) ? 0 : 1, now);
        else
            act(a, 0);
        switched();
    }
    del(!deltap() && ((kbd_held(KC_DELETE >> 3) >> (KC_DELETE & 7)) & 1), now);
    keys_cs = kbd_held(0) & 0x01;
    keys_ss = (kbd_held(7) >> 1) & 0x01;
    k = keys_rep;
    if (k != KEYS_REP_NONE)
        act(keys_repeat(now, (uint8_t)((kbd_held(k >> 3) >> (k & 7)) & 1)), 1);
}

/* main.c app_file: the screens of OPEN and SAVE AS, BUSY while the files step of the launch runs; no other job */
uint8_t app_file(uint8_t job, uint16_t arg)
{
    uint8_t b = screen_cur, r = FR_STARTED;

    if (LAUNCH_FILES_RUN) {
        help(BUSY);
        r = FR_REFUSED;
    } else if (job == FJ_OPEN_SCREEN || job == FJ_SAVEAS_SCREEN) {
        screen_bank(SB_OPEN);
        if (job == FJ_OPEN_SCREEN)
            open_open();
        else
            saveas_open();
    } else {
        fprintf(stderr, "shot_draw: %s: the keys ask for file job %u (arg %u): no file job runs in a shot\n", g_shot,
                job, arg);
        exit(1);
    }
    screen_bank(b);
    return r;
}

/* ---- main.c: the link and the draw ---- */

static sl_diff_t read_state(uint8_t *full)
{
    uint16_t len;
    sl_diff_t diff;
    uint8_t ver;

    screen_bank(SB_MODEL);
    len = st_read(model_buf, SLS_LEN, &ver);
    if (len == 0 || !sl_decode(model_buf, len, ver, &model_next))
        return 0;
    if (app_link.have) {
        diff = sl_diff(&app_view, &model_next);
    } else {
        diff = SLD_ALL;
        *full = 1;
    }
    memcpy(&app_view, &model_next, sizeof app_view);
    return diff;
}

static sl_diff_t slots(void)
{
    uint8_t b;

    b = al_slots(&app_link, bulk0);
    screen_map(app_shown);
    return (sl_diff_t)b << 16;
}

static void draw(sl_diff_t diff, uint8_t full)
{
    const sl_view_t *v = app_link.have ? &app_view : 0;
    const screen_row_t *r;

    if (app_screen != app_shown) {
        r = screen_map(app_shown);
        if (r->leave)
            r->leave();
        app_shown = app_screen;
        full = 1;
        if (screen_map(app_shown)->bank != SB_TRACKS) {
            screen_bank(SB_TRACKS);
            tracks_leave();
        }
    }
    screen_map(app_shown)->draw(v, diff, full);
}

static uint8_t lframe(uint8_t filebusy)
{
    uint8_t r;

    screen_bank(SB_LFILES);
    filebusy = lfiles_frame(filebusy);
    screen_bank(SB_LAUNCH);
    r = launch_frame(filebusy);
    screen_bank(SB_LSCREEN);
    lscreen_frame(r);
    return r;
}

/* ---- the Pi: the replies of the core into the mailbox and the bulk pages ---- */

static int wr_all(int fd, const uint8_t *b, size_t n)
{
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w <= 0)
            return -1;
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

static int rd_all(int fd, uint8_t *b, size_t n)
{
    while (n) {
        ssize_t r = read(fd, b, n);
        if (r <= 0)
            return -1;
        b += r;
        n -= (size_t)r;
    }
    return 0;
}

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_state(uint8_t ver, const uint8_t *b, uint16_t n)
{
    host_mb[NBNX_OFF_STATE_SEQ]++;    /* odd while the Pi writes */
    memcpy(host_mb + NBNX_OFF_STATE, b, n);
    host_mb[NBNX_OFF_STATE_LEN] = (uint8_t)n;
    host_mb[NBNX_OFF_STATE_LEN + 1] = (uint8_t)(n >> 8);
    host_mb[NBNX_OFF_STATE_VER] = ver;
    host_mb[NBNX_OFF_STATE_SEQ]++;
}

static void put_slot(uint8_t k, uint8_t ver, const uint8_t *b, uint16_t n)
{
    uint8_t *s = k < 4 ? bulk0 + k * NBNX_BULK_SLOT : host_bulk1 + (k - 4) * NBNX_BULK_SLOT;

    slot_seq[k] += 2;
    if (!slot_seq[k])
        slot_seq[k] = 2;
    s[NBNX_SLOT_SEQ] = (uint8_t)(slot_seq[k] - 1);
    s[NBNX_SLOT_VER] = ver;
    s[NBNX_SLOT_LEN] = (uint8_t)n;
    s[NBNX_SLOT_LEN + 1] = (uint8_t)(n >> 8);
    memcpy(s + NBNX_BULK_HDR, b, n);
    s[NBNX_SLOT_SEQ] = slot_seq[k];
}

/* The dump (shot_core.h): its chunks */
static uint8_t g_dump[SHOT_DUMP_MAX];
static size_t g_dump_n;

static const uint8_t *dump_chunk(const char *tag, uint32_t *n)
{
    size_t off;

    for (off = 0; off + SHOT_CHUNK_HDR <= g_dump_n; off += SHOT_CHUNK_HDR + rd32(g_dump + off + 4))
        if (!memcmp(g_dump + off, tag, 4)) {
            *n = rd32(g_dump + off + 4);
            return off + SHOT_CHUNK_HDR + *n <= g_dump_n ? g_dump + off + SHOT_CHUNK_HDR : 0;
        }
    return 0;
}

/* A reply of the core: into the mailbox and the bulk pages, or (first, the start of the session) checked against
 * the dump, which goes there instead: the state and the pattern images of the dump, the other slots of the core */
static int take_reply(uint8_t first)
{
    static uint8_t b[1 + 4096];
    uint8_t h[SHOT_CHUNK_HDR], k;
    uint32_t n, dn;
    const uint8_t *d;
    char tag[5];

    for (;;) {
        if (rd_all(srv_out, h, sizeof h) < 0)
            return -1;
        n = rd32(h + 4);
        if (!memcmp(h, "END ", 4))
            return n ? -1 : 0;
        if (n < 1 || n > sizeof b || rd_all(srv_out, b, n) < 0)
            return -1;
        if (!memcmp(h, "STAT", 4)) {
            k = 0xFF;
            memcpy(tag, "STAT", 5);
        } else if (!memcmp(h, "BLK", 3) && h[3] >= '0' && h[3] <= '7') {
            k = (uint8_t)(h[3] - '0');
            snprintf(tag, sizeof tag, "PAT%u", k);
        } else {
            return -1;
        }
        if (first && (k == 0xFF || k < 4)) {
            d = dump_chunk(tag, &dn);
            if (!d || dn != n - 1 || memcmp(d, b + 1, dn)) {
                fprintf(stderr, "shot_draw: the core does not start where the dump is (%s)\n", tag);
                return -1;
            }
        }
        if (k == 0xFF)
            put_state(b[0], b + 1, (uint16_t)(n - 1));
        else
            put_slot(k, b[0], b + 1, (uint16_t)(n - 1));
    }
}

/* After a frame: its commands and events, then the periods of the core in its 20 ms (13 or 14 of SHOT_PERIOD_FRAMES
 * samples, the rest carried to the next), each reply into the mailbox in turn; the Pi heartbeat moves */
static void pump(void)
{
    static uint32_t left;             /* samples of the frames not yet in a period */
    uint16_t hb;
    unsigned n, i;

    left += SHOT_RATE / 50;
    n = left / SHOT_PERIOD_FRAMES;
    left %= SHOT_PERIOD_FRAMES;
    for (i = 0; i < n; i++)
        rq(SHOT_RQ_PERIOD, 0, 0);
    if (wr_all(srv_in, rq_buf, rq_n) < 0) {
        fprintf(stderr, "shot_draw: %s: the core does not answer\n", g_shot);
        exit(1);
    }
    for (i = 0; i < n; i++)
        if (take_reply(0) < 0) {
            fprintf(stderr, "shot_draw: %s: the core does not answer\n", g_shot);
            exit(1);
        }
    rq_n = 0;
    hb = (uint16_t)(host_mb[NBNX_OFF_PI_HB] | host_mb[NBNX_OFF_PI_HB + 1] << 8) + 2;
    host_mb[NBNX_OFF_PI_HB] = (uint8_t)hb;
    host_mb[NBNX_OFF_PI_HB + 1] = (uint8_t)(hb >> 8);
}

/* ---- the frames ---- */

static uint8_t g_install;         /* the install screen shows (main.c: the loop before the main one) */

/* One frame of main.c (or of its install loop), then the Pi */
static void frame(void)
{
    uint8_t full = 0, nopi;
    sl_diff_t diff;

    kbd_ticks += FRAME_TICKS;
    app_frames++;
    if (g_install) {
        if (lframe(0) != LAUNCH_SHOWN) {
            fprintf(stderr, "shot_draw: %s: the install screen ended\n", g_shot);
            exit(1);
        }
        pump();
        return;
    }
    diff = read_state(&full);
    if (diff & SLD_REC) {
        screen_bank(SB_TRACKS);
        if (rec_follow(app_view.rec))
            switched();
    }
    al_frame(&app_link, host_mb[NBNX_OFF_PI_HB] | (uint16_t)host_mb[NBNX_OFF_PI_HB + 1] << 8, diff != 0 || full);
    diff |= slots();
    if ((diff & SLD_MSG) && !full && app_view.msg[0]) {
        memcpy(app_msg, app_view.msg, sizeof app_msg);
        help(app_msg);
    }
    follow_sel();
    switched();
    keys();
    nopi = lframe(0);
    if (nopi != app_nopi) {
        app_nopi = nopi;
        screens_status(nopi ? LV.status : 0);
    }
    draw(diff, full);
    send_select();
    dials_flush(&app_dials, kbd_track, send);
    vals_flush(&app_vals, kbd_track, send);
    pump();
}

/* ---- the script ---- */

#define K(n) { #n, n }
static const struct { const char *name; uint8_t code; } KEYS[] = {
    K(KC_CS), K(KC_Z), K(KC_X), K(KC_C), K(KC_V), K(KC_A), K(KC_S), K(KC_D), K(KC_F), K(KC_G),
    K(KC_Q), K(KC_W), K(KC_E), K(KC_R), K(KC_T), K(KC_1), K(KC_2), K(KC_3), K(KC_4), K(KC_5),
    K(KC_0), K(KC_9), K(KC_8), K(KC_7), K(KC_6), K(KC_P), K(KC_O), K(KC_I), K(KC_U), K(KC_Y),
    K(KC_ENTER), K(KC_L), K(KC_K), K(KC_J), K(KC_H), K(KC_SPACE), K(KC_SS), K(KC_M), K(KC_N), K(KC_B),
    K(KC_RIGHT), K(KC_LEFT), K(KC_DOWN), K(KC_UP), K(KC_DOT), K(KC_COMMA), K(KC_QUOTE), K(KC_SEMI),
    K(KC_EXTEND), K(KC_CAPSLOCK), K(KC_GRAPH), K(KC_TRUEVID), K(KC_INVVID), K(KC_BREAK), K(KC_EDIT), K(KC_DELETE),
};
#undef K
#define NKEYS (sizeof KEYS / sizeof KEYS[0])

/* The entries main calls on the keys of each screen (act, app_file), with their bank */
static void e_cards(void) { screen_bank(SB_CARDS); cards_open(); }
static void e_steps(void) { screen_bank(SB_LAYERS); steps_open(); }
static void e_notes(void) { screen_bank(SB_NOTES); notes_open(); }
static void e_drums(void) { screen_bank(SB_DRUMS); drums_open(); }
static void e_erase(void) { screen_bank(SB_LAYERS); erase_open(); }
static void e_save(void) { screen_bank(SB_SONG); savel_open(); }
static void e_song(void) { screen_bank(SB_SONG); song_open(); }
static void e_open(void) { app_file(FJ_OPEN_SCREEN, 0); }
static void e_saveas(void) { app_file(FJ_SAVEAS_SCREEN, 0); }
static void e_punch(void) { screen_bank(SB_SONG); lpunch_open(); }
static void e_roll(void) { screen_bank(SB_SONG); lroll_open(); }
static void e_key(void) { screen_bank(SB_SONG); lkey_open(); }
static void e_mix(void) { screen_bank(SB_SONG); lmix_open(); }
static void e_home(void) { screen_bank(SB_HOME); home_open(); }
static const struct { const char *name; void (*open)(void); } ENTERS[] = {
    { "cards", e_cards }, { "steps", e_steps }, { "notes", e_notes }, { "drums", e_drums }, { "erase", e_erase },
    { "save", e_save }, { "song", e_song }, { "open", e_open }, { "saveas", e_saveas }, { "punch", e_punch },
    { "roll", e_roll }, { "key", e_key }, { "mix", e_mix }, { "home", e_home },
};
#define NENTERS (sizeof ENTERS / sizeof ENTERS[0])

/* A step parsed: its kind and its value */
#define ST_KEY    0               /* v: the code, sh: the shift key (0xFF none) */
#define ST_DOWN   1
#define ST_UP     2
#define ST_FRAMES 3               /* v: the count */
#define ST_ENTER  4               /* v: ENTERS index */
#define ST_LAUNCH 5               /* v: L_* */
typedef struct { uint8_t kind, sh; uint16_t v; } step_t;

static int key_code(const char *s, size_t n)
{
    size_t i;

    for (i = 0; i < NKEYS; i++)
        if (strlen(KEYS[i].name) == n && !memcmp(KEYS[i].name, s, n))
            return KEYS[i].code;
    return -1;
}

/* Step s (n characters) into st: 0, or -1 when it is no step; first: it is the first of its script */
static int parse_step(const char *s, size_t n, uint8_t first, step_t *st)
{
    size_t i;
    unsigned long v;
    char num[8], *end;
    int c;

    st->sh = 0xFF;
    if (n > 3 && (!memcmp(s, "SS+", 3) || !memcmp(s, "CS+", 3))) {
        st->kind = ST_KEY;
        st->sh = s[0] == 'S' ? KC_SS : KC_CS;
        c = key_code(s + 3, n - 3);
        st->v = (uint16_t)c;
        return c < 0 || c == KC_SS || c == KC_CS ? -1 : 0;
    }
    if (n > 6 && (!memcmp(s, "@down:", 6) || !memcmp(s, "@up:", 4))) {
        i = s[1] == 'd' ? 6 : 4;
        st->kind = s[1] == 'd' ? ST_DOWN : ST_UP;
        c = key_code(s + i, n - i);
        st->v = (uint16_t)c;
        return c < 0 ? -1 : 0;
    }
    if (n > 8 && !memcmp(s, "@frames:", 8)) {
        if (n - 8 >= sizeof num)
            return -1;
        memcpy(num, s + 8, n - 8);
        num[n - 8] = 0;
        v = strtoul(num, &end, 10);
        st->kind = ST_FRAMES;
        st->v = (uint16_t)v;
        return *end || num[0] < '0' || num[0] > '9' || v < 1 || v > 9999 ? -1 : 0;
    }
    if (n > 7 && !memcmp(s, "@enter:", 7)) {
        st->kind = ST_ENTER;
        for (i = 0; i < NENTERS; i++)
            if (strlen(ENTERS[i].name) == n - 7 && !memcmp(ENTERS[i].name, s + 7, n - 7)) {
                st->v = (uint16_t)i;
                return 0;
            }
        return -1;
    }
    if (n > 8 && !memcmp(s, "@launch:", 8)) {
        st->kind = ST_LAUNCH;
        for (i = 1; i < L_N; i++)
            if (strlen(L_NAMES[i]) == n - 8 && !memcmp(L_NAMES[i], s + 8, n - 8)) {
                st->v = (uint16_t)i;
                return first ? 0 : -1;
            }
        return -1;
    }
    st->kind = ST_KEY;
    c = key_code(s, n);
    st->v = (uint16_t)c;
    return c < 0 ? -1 : 0;
}

/* The steps of script, one at a time: *at moves on; 1 with the step (its text at *s, *n long), 0 at the end, -1 on
 * one that is no step */
static int next_step(const char *script, size_t *at, step_t *st, const char **s, size_t *n)
{
    const char *p = script + *at;

    while (*p == ' ')
        p++;
    if (!*p)
        return 0;
    *s = p;
    while (*p && *p != ' ')
        p++;
    *n = (size_t)(p - *s);
    *at = (size_t)(p - script);
    return parse_step(*s, *n, strspn(script, " ") == (size_t)(*s - script), st) < 0 ? -1 : 1;
}

const char *shot_check(const char *script)
{
    static char bad[SHOT_SCRIPT_MAX + 1];
    size_t at = 0, n = 0;
    const char *s = 0;
    step_t st;
    int r;

    while ((r = next_step(script, &at, &st, &s, &n)) == 1)
        ;
    if (r == 0)
        return 0;
    memcpy(bad, s, n);
    bad[n] = 0;
    return bad;
}

/* ---- the list ---- */

int shot_load(const char *path, shot_t *s, int max)
{
    FILE *f = fopen(path, "r");
    char line[SHOT_NAME_MAX + SHOT_CAPTION_MAX + SHOT_SCRIPT_MAX + 8], *t1, *t2, *nl;
    const char *bad;
    int n = 0, ln = 0, i;

    if (!f) {
        fprintf(stderr, "shot_draw: %s: %s\n", path, strerror(errno));
        return -1;
    }
    while (fgets(line, sizeof line, f)) {
        ln++;
        nl = strchr(line, '\n');
        if (!nl && !feof(f)) {
            fprintf(stderr, "%s:%d: the line is too long\n", path, ln);
            goto fail;
        }
        if (nl)
            *nl = 0;
        if (!line[0])
            continue;
        t1 = strchr(line, '\t');
        t2 = t1 ? strchr(t1 + 1, '\t') : 0;
        if (!t2 || strchr(t2 + 1, '\t')) {
            fprintf(stderr, "%s:%d: not name TAB caption TAB script\n", path, ln);
            goto fail;
        }
        *t1 = *t2 = 0;
        if (n == max) {
            fprintf(stderr, "%s:%d: more than %d shots\n", path, ln, max);
            goto fail;
        }
        if (t1 == line || strlen(line) > SHOT_NAME_MAX ||
            strspn(line, "abcdefghijklmnopqrstuvwxyz0123456789-") != strlen(line)) {
            fprintf(stderr, "%s:%d: the name is not [a-z0-9-]+ (at most %d): %s\n", path, ln, SHOT_NAME_MAX, line);
            goto fail;
        }
        for (i = 0; i < n; i++)
            if (!strcmp(s[i].name, line)) {
                fprintf(stderr, "%s:%d: the name %s is there twice\n", path, ln, line);
                goto fail;
            }
        if (!t1[1] || strlen(t1 + 1) > SHOT_CAPTION_MAX || strlen(t2 + 1) > SHOT_SCRIPT_MAX) {
            fprintf(stderr, "%s:%d: %s: the caption is empty, or the caption or the script too long\n", path, ln,
                    line);
            goto fail;
        }
        if ((bad = shot_check(t2 + 1)) != 0) {
            fprintf(stderr, "%s:%d: %s: %s is no step\n", path, ln, line, bad);
            goto fail;
        }
        strcpy(s[n].name, line);
        strcpy(s[n].caption, t1 + 1);
        strcpy(s[n].script, t2 + 1);
        n++;
    }
    fclose(f);
    return n;
fail:
    fclose(f);
    return -1;
}

/* ---- a shot ---- */

int shot_begin(const char *dump, const char *core, const char *nxb, const char *blocks)
{
    FILE *f = fopen(dump, "rb");
    int in[2], out[2];

    g_nxb = nxb;
    g_dump_n = f ? fread(g_dump, 1, sizeof g_dump, f) : 0;
    if (f)
        fclose(f);
    if (!g_dump_n || g_dump_n == sizeof g_dump) {
        fprintf(stderr, "shot_draw: %s is no dump\n", dump);
        return -1;
    }
    if (pipe(in) != 0 || pipe(out) != 0)
        return -1;
    fflush(stdout);
    srv_pid = fork();
    if (srv_pid == 0) {
        dup2(in[0], 0);
        dup2(out[1], 1);
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        execl(core, core, "--serve", nxb, blocks, (char *)0);
        fprintf(stderr, "shot_draw: %s: %s\n", core, strerror(errno));
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    srv_in = in[1];
    srv_out = out[0];
    signal(SIGPIPE, SIG_IGN);
    return srv_pid > 0 ? 0 : -1;
}

/* The release's song on the card, where the files step of the launch copies it (module.mk NB_RELEASE_FILE_ARGS) */
static void card(void)
{
    static uint8_t b[NBNX_FILE_MAX];
    char path[80];
    uint32_t n;
    FILE *f;

    esx_fake_reset();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir("C:/NEXTBOX/SONGS");
    f = fopen(g_nxb, "rb");
    n = f ? (uint32_t)fread(b, 1, sizeof b, f) : 0;
    if (f)
        fclose(f);
    if (!n) {
        fprintf(stderr, "shot_draw: %s: no song\n", g_nxb);
        exit(1);
    }
    snprintf(path, sizeof path, "C:/NEXTBOX/SONGS/%s.nxb", SONG_NAME);
    esx_fake_put(path, b, n);
}

/* A key down or up: the ISR double, the shift first down and last up */
static void press(uint8_t code, uint8_t sh, uint8_t down)
{
    if (down && sh != 0xFF)
        isr_key(sh, 1);
    isr_key(code, down);
    if (!down && sh != 0xFF)
        isr_key(sh, 0);
}

int shot_run(const shot_t *s)
{
    size_t at = 0, n = 0;
    const char *t = 0;
    step_t st;
    int r;
    uint16_t i;
    uint8_t m;

    g_shot = s->name;
    if ((t = shot_check(s->script)) != 0) {
        fprintf(stderr, "shot_draw: %s: %s is no step\n", s->name, t);
        return -1;
    }
    if (srv_in < 0) {
        fprintf(stderr, "shot_draw: %s: no core (shot_begin)\n", s->name);
        return -1;
    }
    /* the core: a session from the moment of the dump */
    rq(SHOT_RQ_SESSION, 0, 0);
    if (wr_all(srv_in, rq_buf, rq_n) < 0 || take_reply(1) < 0) {
        fprintf(stderr, "shot_draw: %s: the session did not start\n", s->name);
        return -1;
    }
    rq_n = 0;
    /* the files step of the launch copied the song; files.c opened it (files_start: no settings file, 10 S) */
    card();
    memset(files_title, 0, sizeof files_title);
    snprintf(files_title, sizeof files_title, "%s", SONG_NAME);
    files_age = FILES_AGE_FILE;
    files_opts = 1;
    files_held.k = ACT_NONE;
    /* main.c main */
    st_init(host_mb);
    r = next_step(s->script, &at, &st, &t, &n);
    g_launch = r == 1 && st.kind == ST_LAUNCH ? (uint8_t)st.v : L_DEV;
    if (g_launch == L_DEV)
        at = 0;
    screen_bank(SB_LAUNCH);
    m = launch_mode(g_launch == L_DEV ? 0xFF : 3);
    for (i = 0; i < m; i++)
        LV.page[LAUNCH_REL - 1 - i] = (uint8_t)(0x41 + i);
    app_list_page = 0x46;
    host_mb[NBNX_OFF_FLAGS] = NBNX_FLAG_DEV;
    kbd_track = 0;
    kbd_keymap = kbd_map;
    kbd_flags = KBD_F_NOTES;
    kbd_hold[0] = KEYS_HOLD0_ROW;
    kbd_hold[1] = KEYS_HOLD0_BIT;
    kbd_hold[2] = KEYS_HOLD1_ROW;
    kbd_hold[3] = KEYS_HOLD1_BIT;
    app_link.send = send;
    screen_bank(SB_LMAP);
    keys_apply_track(0);
    scr_init();
    screen_bank(SB_TRACKS);
    tracks_prep();
    screen_bank(SB_LAUNCH);
    g_install = launch_choose() >= LAUNCH_INSTALL;
    if (!g_install)
        draw(0, 1);
    for (i = 0; i < SHOT_SETTLE; i++)
        frame();                  /* connected (the Pi heartbeat moves), the first state in: then the keys */
    /* the script */
    while ((r = next_step(s->script, &at, &st, &t, &n)) == 1) {
        switch (st.kind) {
        case ST_KEY:
            press((uint8_t)st.v, st.sh, 1);
            frame();
            press((uint8_t)st.v, st.sh, 0);
            frame();
            break;
        case ST_DOWN:
        case ST_UP:
            press((uint8_t)st.v, 0xFF, st.kind == ST_DOWN);
            frame();
            break;
        case ST_FRAMES:
            for (i = 0; i < st.v; i++)
                frame();
            break;
        case ST_ENTER:
            ENTERS[st.v].open();
            switched();
            frame();
            break;
        default:
            fprintf(stderr, "shot_draw: %s: @launch only first\n", s->name);
            return -1;
        }
    }
    for (i = 0; i < SHOT_SETTLE; i++)
        frame();
    rq(SHOT_RQ_END, 0, 0);
    if (wr_all(srv_in, rq_buf, rq_n) < 0)
        return -1;
    rq_n = 0;
    return 0;
}

#ifndef SHOT_DRAW_NO_MAIN
static uint8_t g_rgb[256][640][3];
static shot_t g_list[SHOT_MAX];

/* OUTDIR/name.rgb, through a temp file */
static int write_rgb(const char *dir, const char *name)
{
    char path[4096], tmp[4200];
    FILE *f;
    int ok;

    snprintf(path, sizeof path, "%s/%s.rgb", dir, name);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    shot_raster(g_rgb);
    f = fopen(tmp, "wb");
    ok = f && fwrite(g_rgb, 1, sizeof g_rgb, f) == sizeof g_rgb;
    if (f && fclose(f) != 0)
        ok = 0;
    if (!ok || rename(tmp, path) != 0) {
        fprintf(stderr, "shot_draw: %s not written\n", path);
        remove(tmp);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    int n, i, st, bad = 0;
    pid_t p;

    if (argc != 7) {
        fprintf(stderr, "usage: shot_draw DUMP SHOTS OUTDIR CORE NXB BLOCKS\n");
        return 2;
    }
    n = shot_load(argv[2], g_list, SHOT_MAX);
    if (n < 0 || shot_begin(argv[1], argv[4], argv[5], argv[6]) < 0)
        return 1;
    for (i = 0; i < n && !bad; i++) {
        fflush(stdout);
        p = fork();
        if (p == 0)
            _exit(shot_run(&g_list[i]) < 0 || write_rgb(argv[3], g_list[i].name) < 0);
        st = 1;
        bad = p < 0 || waitpid(p, &st, 0) != p || !WIFEXITED(st) || WEXITSTATUS(st) != 0;
    }
    close(srv_in);
    waitpid(srv_pid, &st, 0);
    if (bad) {
        fprintf(stderr, "shot_draw: %s failed\n", g_list[i - 1].name);
        return 1;
    }
    return !WIFEXITED(st) || WEXITSTATUS(st) != 0;
}
#endif
