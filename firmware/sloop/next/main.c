/* SPDX-License-Identifier: GPL-3.0-only */
/* nextbox-sloop: the SLOOP app on the Next (plan 2). The engine runs on the Pi (nextboxd with the sloop engine);
 * this app talks to it through the SLNX mailbox: notes on the event ring (the keyboard ISR, kbd.h), commands on
 * the command ring (cmdring.h), the state on the state block (stread.h, model.h).
 *
 * Memory: docs/next-memory.md (the mailbox in MMU slot 1, the screen in bank 5, the stack at 0x5400-0x5FFF, the
 * IM2 table at 0x5800). mb_open, then kbd_start, then shared_map (the shared page over the ROM in slot 0: shared.h),
 * then scr_init; no ROM call after that. The screens run in banks seen through slots 6 and 7 (screens.h): each
 * call into a screen maps its bank first (screen_bank), the screen shown last in each frame (draw).
 *
 * Each frame (20 kbd_ticks, 20 ms): APP_HB moves (nextboxd attaches to a live app only), the state block is read
 * and diffed with the last copy, the UI keys become actions (keys.h, spec 10.3) and commands, the dials send what
 * is pending (dials.h), and the screen shown draws again what changed: TRACKS (tracks.h), or the page-card screen
 * of GLO or PRESETS (cards.h), which C+G and C+P open and BREAK closes. Each switch draws the new screen in full;
 * while the card screen shows, it takes the keys it uses first (cards_key), and NOT YET and NO PI go over its
 * status bar instead of the key-help line.
 * The arrows and the tempo keys repeat while held (keys_hold, keys_repeat: 400 ms, then every 80 ms).
 * The Kempston mouse (mouse.h), after the keys: on TRACKS a move onto a dial frames it (only a move: a still pointer
 * never takes back a dial the keys framed), a click on a track row selects that track; a click on a dial or a
 * GLOBAL value frames it, and dragging it up or down with the left button held, or the wheel over it, changes it
 * (dials_step, or the card as LEFT / RIGHT do). The pointer is sprite 0, hidden while no mouse answers.
 * SLC_NEW is sent once PI_HB moves, that is once nextboxd has attached: a command written before the attach
 * would be dropped by it, so no command goes out before SLC_NEW. SLC_NEW keeps the selected track (T11), so
 * SLC_SELECT track 0 follows it, and the keyboard goes to track 0 too.
 *
 * The selected track: kbd_track (keys_apply_track) is the one the keys play and the dials change. S+1..4 change
 * it at once and send SLC_SELECT (again each frame until the ring takes it). The state block says which track the
 * engine has selected; once no SELECT has been in flight for SEL_WAIT frames, the app takes that track if it
 * differs, so the two cannot disagree for long. If PI_HB stands still for 3 s, or no state came within 3 s,
 * the key-help line says NO PI and the app keeps running; when PI_HB moves again (nextboxd attached once more),
 * the app forgets its copy of the state, sends SLC_NEW again and draws everything from the next state.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdint.h>
#include <string.h>
#include "kbd.h"
#include "mailbox.h"
#include "cmdring.h"
#include "stread.h"
#include "../../../platform/proto/slnx.h"
#include "../proto/sloop_cmd.h"
#include "scr.h"
#include "model.h"
#include "keys.h"
#include "dials.h"
#include "tracks.h"
#include "cards.h"
#include "mouse.h"
#include "screens.h"
#include "shared.h"

/* The stack: bank 5 between the tilemap and the tile definitions (docs/next-memory.md) */
#pragma output REGISTER_SP = 0x6000
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0
/* The shared page (shared.h): PAGE_56 at org 0x0000, as MMU slot 0 sees it */
#pragma output CRT_ORG_PAGE_56 = 0x380000

#define FRAME_TICKS 20            /* kbd_ticks (1 ms) per frame */
#define NOPI_FRAMES 150           /* 3 s */
#define SEL_WAIT    25            /* frames (500 ms) the state may lag behind a SLC_SELECT */
#define SEL_NONE    0xFF

static const char FWID[] = "sloop";
static const char NOPI[] = "NO PI: NEXTBOXD NOT RUNNING";
static const char NOTYET[] = "NOT YET";
static const uint8_t NO_ARGS[5] = { 0, 0, 0, 0, 0 };

/* Public: the map names them, for a look through pidbg */
uint8_t app_page;
uint16_t app_frames;
uint8_t app_have;                 /* 1 once a state has been decoded since the start or the last re-attach */
uint8_t app_pi_ok;                /* PI_HB moved in the last 3 s */
uint8_t app_nopi;                 /* the NO PI message is on the key-help line */
uint8_t app_news;                 /* SLC_NEW commands sent */
sl_view_t app_view;               /* the last state */
dials_t app_dials;                /* the TRACKS dials, the sound and the tempo: what is pending */
uint8_t app_sel_pend = SEL_NONE;  /* a SLC_SELECT still to go out (the track), or SEL_NONE */
uint8_t app_draw_ms;              /* kbd_ticks (1 ms) the last tracks_draw of a new state took, */
uint8_t app_draw_max;             /* the most one took since the last full draw, */
uint8_t app_full_ms;              /* and the last full draw */
uint8_t app_shown;                /* the screen drawn (app_screen, cards.h, is the one to show) */
mouse_t app_mouse;                /* the Kempston mouse: raw reads, the pointer, live */

static uint8_t st_buf[SLS_LEN];
static sl_view_t next_view;
static uint8_t new_pending, quiet, nostate, sel_wait;
static uint16_t pi_hb;
static uint8_t grab = HIT_NONE;   /* the dial or value the left button went down on, while it is held */

/* ---- keys and commands ---- */

/* Every command goes through here: none before nextboxd has attached and SLC_NEW has gone (see the top) */
static uint8_t send(uint8_t op, const uint8_t *a5)
{
    if (!app_pi_ok || new_pending)
        return 0;
    return cr_send(op, a5) != 0;
}

/* The keyboard and the dials move to track k */
static void use_track(uint8_t k)
{
    if (k != kbd_track)
        dials_track_change(&app_dials, kbd_track, send);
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
    a[1] = 0;                     /* solo 0: clears every solo (T11) */
    a[2] = a[3] = a[4] = 0;
    if (send(SLC_SELECT, a)) {
        app_sel_pend = SEL_NONE;
        sel_wait = SEL_WAIT;
    }
}

/* Takes the track of the state once no SLC_SELECT is in flight */
static void follow_sel(void)
{
    if (sel_wait) {
        sel_wait--;
        return;
    }
    if (app_have && app_sel_pend == SEL_NONE && app_view.sel < SL_NTRACKS && app_view.sel != kbd_track)
        use_track(app_view.sel);
}

/* A message for 1.5 s on the screen shown */
static void help(const char *msg)
{
    if (app_screen == SCREEN_CARDS) {
        screen_bank(SB_CARDS);
        cards_help(msg);
    } else {
        screen_bank(SB_TRACKS);
        tracks_help(msg);
    }
}

/* kbd_ticks whole: the ISR may move it between the two bytes of one read */
static uint16_t ticks(void)
{
    uint16_t t;

    do
        t = kbd_ticks;
    while (t != kbd_ticks);
    return t;
}

/* An action of a key, or of its auto-repeat (rep 1, keys.h): a repeat goes the same way as the press, so the dial
 * steps still coalesce (dials.h). On PRESETS LEFT and RIGHT load the framed sound, so they do not repeat there:
 * a sound load is heavy (the reason comma and full stop never repeat). */
static void act(act_t a, uint8_t rep)
{
    static const uint8_t TOGGLE[5] = { SLC_TR_TOGGLE, 0, 0, 0, 0 };

    if (a.k == ACT_NONE)
        return;
    if (app_screen == SCREEN_CARDS) {
        if (rep && a.k == ACT_DIAL_CHANGE && cards_btn == LET_P)
            return;
        screen_bank(SB_CARDS);
        if (cards_key(a, send))
            return;
    }
    if (!keys_ready(a)) {
        help(NOTYET);
        return;
    }
    switch (a.k) {
    case ACT_PLAY:        send(SLC_TRANSPORT, TOGGLE); break;
    case ACT_OCT_DN:      keys_octave(-1); break;
    case ACT_OCT_UP:      keys_octave(1); break;
    case ACT_TRACK:       select_track((uint8_t)a.arg); break;
    case ACT_SOUND:       app_dials.snd_pend += a.arg; break;
    case ACT_TEMPO:       app_dials.bpm_pend += a.arg; break;
    case ACT_DIAL_PREV:   dials_select(&app_dials, -1); break;
    case ACT_DIAL_NEXT:   dials_select(&app_dials, 1); break;
    case ACT_DIAL_CHANGE: dials_step(&app_dials, a.arg); break;
    case ACT_PAGES:       screen_bank(SB_CARDS); cards_open((uint8_t)a.arg); break;   /* G or P (keys_ready) */
    default: break;               /* ACT_HOME on TRACKS: the visualiser, later */
    }
}

static void keys(void)
{
    uint16_t now = ticks();
    uint8_t k;
    act_t a;

    while ((k = kbd_ui_pop()) != 0xFF) {
        a = keys_feed(k);
        keys_hold(k, now);
        act(a, 0);
    }
    /* the ring is empty: the shifts as held now (heals a shift code the full ring dropped) */
    keys_cs = kbd_held(0) & 0x01;
    keys_ss = (kbd_held(7) >> 1) & 0x01;
    /* the auto-repeat; a key no longer held stops it (heals a release code the ring dropped) */
    k = keys_rep;
    if (k != KEYS_REP_NONE)
        act(keys_repeat(now, (uint8_t)((kbd_held(k >> 3) >> (k & 7)) & 1)), 1);
}

/* ---- the mouse ---- */

/* Frames dial or value hit on the screen shown and turns it by n steps (n may be 0): dials_step, or the card as
 * LEFT / RIGHT do. 1 if hit is a dial or a value there (PRESETS, a list, has none) */
static uint8_t point(uint8_t hit, int8_t n)
{
    act_t a;

    if (hit >= DIAL_N)
        return 0;
    if (app_screen == SCREEN_CARDS) {
        screen_bank(SB_CARDS);
        if (!cards_frame(hit))
            return 0;
        if (n) {
            a.k = ACT_DIAL_CHANGE;
            a.arg = n;
            cards_key(a, send);
        }
    } else {
        app_dials.sel = hit;
        if (n)
            dials_step(&app_dials, n);
    }
    return 1;
}

static void mouse(void)
{
    mouse_t *m = &app_mouse;
    uint8_t hit;
    int8_t wheel, drag;

    mouse_poll(m);
    hit = layout_hit(app_screen, m->cx, m->cy);
    wheel = mouse_wheel(m);
    drag = mouse_drag(m);
    if (!m->live || !(m->btn & MB_LEFT) || app_screen != app_shown)
        grab = HIT_NONE;               /* a key changed the screen: the drag does not follow onto the new one */
    if (m->live) {
        if (m->click) {
            grab = point(hit, 0) ? hit : HIT_NONE;
            if (HIT_IS_TRACK(hit) && app_screen == SCREEN_TRACKS)
                select_track(hit & 3);
        } else if (m->moved && !m->btn && app_screen == SCREEN_TRACKS) {
            point(hit, 0);             /* hover: only a move, so a still pointer keeps a dial the keys framed */
        }
        if (grab != HIT_NONE && drag)
            point(grab, drag);
        if (wheel)
            point(hit, wheel);
    }
    m->click = m->moved = 0;
}

/* ---- the link ---- */

/* PI_HB moves every 10 ms while nextboxd is attached, and only then */
static void watch_pi(void)
{
    uint16_t hb = MB[SLNX_OFF_PI_HB] | (uint16_t)MB[SLNX_OFF_PI_HB + 1] << 8;

    if (hb != pi_hb) {
        pi_hb = hb;
        quiet = 0;
        if (!app_pi_ok) {          /* (re-)attached: a new project, drawn in full from the next state */
            app_pi_ok = 1;
            app_have = 0;
            nostate = 0;
            new_pending = 1;
            st_forget();
        }
    } else if (quiet < 255 && ++quiet >= NOPI_FRAMES)
        app_pi_ok = 0;
    if (!app_have && nostate < 255)
        nostate++;
}

/* The parts of the screen a new state changes (0: no new state); *full set for the first state after an attach */
static uint16_t read_state(uint8_t *full)
{
    uint16_t len, diff;
    uint8_t ver;

    len = st_read(st_buf, sizeof st_buf, &ver);
    if (len == 0 || !sl_decode(st_buf, len, ver, &next_view))
        return 0;
    if (app_have) {
        diff = sl_diff(&app_view, &next_view);
    } else {
        diff = SLD_ALL;
        *full = 1;
    }
    memcpy(&app_view, &next_view, sizeof app_view);
    app_have = 1;
    return diff;
}

/* The screen shown, in full when it changed; timed in kbd_ticks for app_draw_ms / app_draw_max / app_full_ms */
static void draw(uint16_t diff, uint8_t full)
{
    uint8_t t0 = *(volatile uint8_t *)&kbd_ticks, dt;
    const sl_view_t *v = app_have ? &app_view : 0;

    if (app_screen != app_shown) {
        app_shown = app_screen;
        full = 1;
        if (app_shown == SCREEN_CARDS) {
            screen_bank(SB_TRACKS);
            tracks_leave();
        }
    }
    if (app_shown == SCREEN_CARDS) {
        screen_bank(SB_CARDS);
        cards_draw(v, full);
    } else {
        screen_bank(SB_TRACKS);
        tracks_draw(v, &app_dials, diff, full);
    }
    dt = (uint8_t)(*(volatile uint8_t *)&kbd_ticks - t0);
    if (full) {
        app_full_ms = dt;
        app_draw_max = 0;
    } else if (diff) {
        app_draw_ms = dt;
        if (dt > app_draw_max)
            app_draw_max = dt;
    }
}

/* SLC_NEW, then SLC_SELECT track 0 (SLC_NEW keeps the selected track): room for both, so they go together */
static void send_new(void)
{
    if (new_pending && app_pi_ok && cr_free() >= 2 && cr_send(SLC_NEW, NO_ARGS)) {
        new_pending = 0;
        app_news++;
        memset(app_dials.pend, 0, sizeof app_dials.pend);   /* steps made before a new project mean nothing in it */
        app_dials.snd_pend = app_dials.bpm_pend = 0;
        select_track(0);
        send_select();
    }
}

static void frame_wait(void)
{
    static uint8_t t0;

    while ((uint8_t)(*(volatile uint8_t *)&kbd_ticks - t0) < FRAME_TICKS)
        ;
    t0 = *(volatile uint8_t *)&kbd_ticks;
}

int main(void)
{
    uint8_t nopi, full;
    uint16_t diff;

    app_page = mb_open(FWID);
    if (app_page == 0xFF) {
        z80_outp(0xFE, 2);       /* red border: NextZXOS gave no page */
        for (;;)
            ;
    }
    /* mb_open clears the header, not the state block: a page used before may hold an old state */
    MB[SLNX_OFF_STATE_SEQ] = 0;
    MB[SLNX_OFF_STATE_LEN] = 0;
    MB[SLNX_OFF_STATE_LEN + 1] = 0;
    MB[SLNX_OFF_STATE_VER] = 0;
    nr_write(0x07, 0x03);        /* 28 MHz */
    kbd_fe = 0;                  /* border black */
    kbd_track = 0;
    kbd_keymap = kbd_map;
    kbd_flags = KBD_F_NOTES;
    kbd_start();
    shared_map();                /* the shared page over the ROM (no ROM call after kbd_start) */
    keys_apply_track(0);         /* interrupts are on from here: it brings them back as they were */
    scr_init();
    mouse_init();                /* the pointer hidden until the mouse moves (mouse.h) */
    draw(0, 1);

    for (;;) {
        frame_wait();
        app_frames++;
        MB[SLNX_OFF_APP_HB] = (uint8_t)app_frames;
        MB[SLNX_OFF_APP_HB + 1] = (uint8_t)(app_frames >> 8);
        watch_pi();
        full = 0;
        diff = read_state(&full);
        follow_sel();
        keys();
        mouse();
        nopi = quiet >= NOPI_FRAMES || (!app_have && nostate >= NOPI_FRAMES);
        if (nopi != app_nopi) {
            app_nopi = nopi;
            screen_bank(SB_TRACKS);
            tracks_status(nopi ? NOPI : 0);
            screen_bank(SB_CARDS);
            cards_status(nopi ? NOPI : 0);
        }
        draw(diff, full);
        send_new();
        send_select();
        dials_flush(&app_dials, kbd_track, send);
    }
}
