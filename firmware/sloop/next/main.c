/* SPDX-License-Identifier: GPL-3.0-only */
/* nextbox-sloop: the SLOOP app on the Next. The engine runs on the Pi (nextboxd with the sloop engine); this app
 * talks to it through the SLNX mailbox (v3): notes on the event ring (the keyboard ISR, kbd.h), commands on the
 * command ring (cmdring.h), the state on the state block (stread.h, model.h), the pattern images in the bulk pages
 * (applink.h al_slots). This file keeps the Z80 parts: the mailbox reads, the mapping, the frame wait, and the
 * dispatch of the keys into the screens; the link logic is applink.c (host-tested).
 *
 * Memory: docs/next-memory.md (the mailbox in MMU slot 1, the screen in bank 5, the stack at 0x5400-0x5FFF, the
 * IM2 table at 0x5800). mb_open, then kbd_start, then shared_map (the shared page over the ROM in slot 0: shared.h),
 * then scr_init; no ROM call after that. The screens run in banks seen through slots 6 and 7 (screens.h): main
 * calls a screen through its row of screen_tab, whose bank screen_map maps first, the screen shown last in each
 * frame (draw). The pattern copy maps the bulk page into slot 6 for al_slots, then the bank of the screen shown
 * again.
 *
 * Each frame (20 kbd_ticks, 20 ms): APP_HB moves (nextboxd attaches to a live app only), the state block is read
 * and diffed with the last copy, the link is kept (al_frame: NO PI, SLC_VIEW), the changed pattern images are
 * copied, the UI keys become actions (keys.h, spec 10.3) and commands, the dials and the values send what is
 * pending (dials.h, vals.h), and the screen shown draws again what changed: TRACKS (tracks.h), the page-card
 * screen of GLO or PRESETS (cards.h), which C+G and C+P open and BREAK closes, or the REC screens (rec.h), which
 * follow the state: REC armed, the count-in or a free take show them (rec_follow, with each new state), and the
 * screen they came from shows again after. Each switch sends SLC_VIEW at once, where the screen changes (al_view:
 * the keys after it in the same frame reach the engine on the new view), and draws the new screen in full. The
 * card screen and the REC screens take the keys they use first (cards_key, rec_key); on the card screen NOT YET,
 * NO PI, the messages and the clear ring go over its status bar instead of the key-help line (REC shares the
 * key-help line of TRACKS, in the same bank).
 * The arrows and the tempo keys repeat while held (keys_hold, keys_repeat: 400 ms, then every 80 ms).
 * The Kempston mouse (mouse.h), after the keys: on TRACKS a move onto a dial frames it (only a move: a still pointer
 * never takes back a dial the keys framed), a click on a track row selects that track; a click on a dial or a
 * GLOBAL value frames it, and dragging it up or down with the left button held, or the wheel over it, changes it
 * (dials_step, or the card as LEFT / RIGHT do). The pointer is sprite 0, hidden while no mouse answers.
 *
 * No SLC_NEW, ever (row 66): the project is the one on the Pi, kept across a stall or a re-attach (applink.h).
 * ENTER is SLC_REC SLR_TOGGLE on every screen (arm, record at once while playing, off again), but on FREE TAKE,
 * where rec_key makes it SLR_CLOSE and SPACE SLR_DROP; elsewhere SPACE toggles the transport.
 * EDIT is SLC_UNDO 0 and C+EDIT SLC_UNDO 1 on every screen. DELETE goes through hold.h (al_delete): its tap acts at
 * once, held 0.7 s the ring shows on the key-help line (CLEAR, TRACK n, KEEP HOLDING and its fill), at 2.0 s the
 * track is cleared. A SLOOP message (SLS_MSG, on a new SLS_MSG_SEQ) shows for 1.5 s through help().
 *
 * The selected track: kbd_track (keys_apply_track) is the one the keys play and the dials change. S+1..4 change
 * it at once and send SLC_SELECT (again each frame until the ring takes it); the solos stay (SLOOP track_select
 * keeps them; SLC_SOLO sets them, from the GLO layer later). The state block says which track the engine has
 * selected; once no SELECT has been in flight for SEL_WAIT frames, the app takes that track if it differs, so the
 * two cannot disagree for long.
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
#include "rec.h"
#include "steps.h"
#include "notes.h"               /* notes_open: C+S NOTES */
#include "drums.h"               /* drums_open, drums_follow: C+S, C+E DRUMS */
#include "erase.h"               /* erase_open, ERASE_KL: S+E ERASE */
#include "mouse.h"
#include "screens.h"
#include "shared.h"
#include "applink.h"
#include "vals.h"

/* The stack: bank 5 between the tilemap and the tile definitions (docs/next-memory.md) */
#pragma output REGISTER_SP = 0x6000
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0
/* The shared page (shared.h): PAGE_56 at org 0x0000, as MMU slot 0 sees it */
#pragma output CRT_ORG_PAGE_56 = 0x380000

#define FRAME_TICKS 20            /* kbd_ticks (1 ms) per frame */
#define SEL_WAIT    25            /* frames (500 ms) the state may lag behind a SLC_SELECT */
#define SEL_NONE    0xFF

static const char FWID[] = "sloop";
static const char NOPI[] = "NO PI: NEXTBOXD NOT RUNNING";
static const char NOTYET[] = "NOT YET";

/* Public: the map names them, for a look through pidbg */
uint8_t app_page;
uint16_t app_frames;
al_t app_link;                    /* the link (applink.h): pi_ok, have, nopi, the view sent, the slot seqs */
uint8_t app_nopi;                 /* the NO PI message is on the key-help line */
sl_view_t app_view;               /* the last state */
vals_t app_vals;                  /* the values of the screen shown (vals.h): the frame and what is pending */
dials_t app_dials;                /* the TRACKS dials, the sound and the tempo: what is pending */
uint8_t app_sel_pend = SEL_NONE;  /* a SLC_SELECT still to go out (the track), or SEL_NONE */
uint8_t app_draw_ms;              /* kbd_ticks (1 ms) the last draw of a new state took, */
uint8_t app_draw_max;             /* the most one took since the last full draw, */
uint8_t app_full_ms;              /* and the last full draw; 255: that long or longer */
uint8_t app_shown;                /* the screen drawn (app_screen, cards.h, is the one to show) */
mouse_t app_mouse;                /* the Kempston mouse: raw reads, the pointer, live */

static uint8_t st_buf[SLS_LEN];
static sl_view_t next_view;
static char msg_buf[SLS_MSG_LEN + 1];   /* the message on the screen (help keeps the pointer) */
static char ring_buf[HOLD_TEXT_LEN + 1];   /* the clear ring on the screen (hold_text) */
static uint8_t sel_wait;
static uint8_t grab = HIT_NONE;   /* the dial or value the left button went down on, while it is held */

/* ---- keys and commands ---- */

/* Every command goes through here: none before nextboxd has attached once (applink.h) */
static uint8_t send(uint8_t op, const uint8_t *a5)
{
    if (!app_link.linked)
        return 0;
    return cr_send(op, a5) != 0;
}

/* The keyboard, the dials and the values move to track k: what is pending for the old track goes for it */
static void use_track(uint8_t k)
{
    if (k != kbd_track) {
        dials_track_change(&app_dials, kbd_track, send);
        if (!vals_flush(&app_vals, kbd_track, send))
            app_vals.pend = 0;
    }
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
    a[1] = a[2] = a[3] = a[4] = 0;   /* a1 is ignored since plan 3: the solos stay */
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
    if (app_link.have && app_sel_pend == SEL_NONE && app_view.sel < SL_NTRACKS && app_view.sel != kbd_track)
        use_track(app_view.sel);
}

/* A message for 1.5 s on the screen shown; 0 takes it away */
static void help(const char *msg)
{
    screen_map(app_screen)->help(msg);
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
 * steps still coalesce (dials.h). The screen shown takes it first, through its row (screens.h): on PRESETS LEFT
 * and RIGHT do not repeat there, a sound load is heavy (cards_tab_key, cards.h). */
static void act(act_t a, uint8_t rep)
{
    static const uint8_t TOGGLE[5] = { SLC_TR_TOGGLE, 0, 0, 0, 0 };
    uint8_t b[5] = { 0, 0, 0, 0, 0 };

    if (a.k == ACT_NONE)
        return;
    if (screen_map(app_screen)->key(a, rep))   /* cards_key, rec_key, steps_key; TRACKS none */
        return;
    if (!keys_ready(a)) {
        help(NOTYET);
        return;
    }
    switch (a.k) {
    /* ACT_PLAY and ACT_REC: while a free take runs, SPACE is SLC_REC SLR_DROP and ENTER SLR_CLOSE (a transport
     * toggle would close the take; SLR_TOGGLE is ignored then): the REC screen shows then (rec_follow, before the
     * keys) and rec_key takes them first. */
    case ACT_PLAY:        send(SLC_TRANSPORT, TOGGLE); break;
    case ACT_REC:         send(SLC_REC, b); break;                              /* b[0] SLR_TOGGLE */
    case ACT_UNDO:
    case ACT_REDO:        b[0] = a.k == ACT_REDO; send(SLC_UNDO, b); break;   /* on every screen */
    case ACT_OCT_DN:      keys_octave(-1); break;
    case ACT_OCT_UP:      keys_octave(1); break;
    case ACT_TRACK:       select_track((uint8_t)a.arg); break;
    case ACT_SOUND:       app_dials.snd_pend += a.arg; break;
    case ACT_TEMPO:       app_dials.bpm_pend += a.arg; break;
    case ACT_DIAL_PREV:   dials_select(&app_dials, -1); break;
    case ACT_DIAL_NEXT:   dials_select(&app_dials, 1); break;
    case ACT_DIAL_CHANGE: dials_step(&app_dials, a.arg); break;
    case ACT_PAGES:                                                   /* G, P, S, E on the drum track (keys_ready) */
        if (kbd_track == SLC_DRUMS && (a.arg == LET_S || a.arg == LET_E)) {
            screen_bank(SB_DRUMS);
            drums_open();
        } else if (a.arg == LET_S) {
            screen_bank(SB_NOTES);
            notes_open();
        } else {
            screen_bank(SB_CARDS);
            cards_open((uint8_t)a.arg);
        }
        break;
    case ACT_LAYER:                                                   /* S, E (keys_ready): bank 26 both */
        screen_bank(SB_LAYERS);
        if (a.arg == LET_E)
            erase_open();
        else
            steps_open();
        break;
    default: break;               /* ACT_HOME on TRACKS: the visualiser, later */
    }
}

/* DELETE down (1) or up (0): al_delete sends, this shows the ring (on the key-help line or the status bar) */
static void del(uint8_t down, uint16_t now)
{
    uint8_t e;

    app_link.held = steps_down != 0;  /* a step key of the SEQ layer down: a tap clears its step */
    e = al_delete(&app_link, down, now, kbd_track);

    if ((e = hold_line(ring_buf, e, app_link.del_trk)) != 0)
        help(e == HOLD_LINE_SHOW ? ring_buf : 0);
}

/* After a key, rec_follow or follow_sel: the screen follows the track (NOTES on the drum track is DRUMS, DRUMS on
 * a synth track TRACKS: drums_follow); on a switch the layer keys of the new screen, its value table cleared (vals.h:
 * the screen sets its own), and SLC_VIEW at once (al_view), before the next key. DRUMS: the keys of its group;
 * ERASE: the piano or the pads, by the track (ERASE_KL), so they follow a track change. */
static void switched(void)
{
    screen_bank(SB_DRUMS);
    drums_follow(kbd_track);
    if (app_screen != app_link.view) {
        app_vals.tab = 0;
        keys_layer(app_screen == SCREEN_STEPS ? KL_TILES : KL_NONE);
    }
    if (app_screen == SCREEN_DRUMS)
        keys_layer(DRUMS_KL(drums_group));
    else if (app_screen == SCREEN_ERASE)
        keys_layer(ERASE_KL(kbd_track));
    al_view(&app_link, app_screen, app_screen == SCREEN_DRUMS ? drums_group : 0);
}

static void keys(void)
{
    uint16_t now = ticks();
    uint8_t k;
    act_t a;

    while ((k = kbd_ui_pop()) != 0xFF) {
        a = keys_feed(k);
        keys_hold(k, now);
        if ((uint8_t)(k & (uint8_t)~KC_REL) == KC_DELETE)
            del((k & KC_REL) ? 0 : 1, now);
        else
            act(a, 0);
        switched();                   /* a key that switched the screen: SLC_VIEW before the next key */
    }
    /* DELETE as held now: the time of the ring, and a release code the full ring dropped */
    del((kbd_held(KC_DELETE >> 3) >> (KC_DELETE & 7)) & 1, now);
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
    hit = app_screen >= SCREEN_REC ? HIT_NONE : layout_hit(app_screen, m->cx, m->cy);   /* REC, STEPS: keys */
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

/* The parts of the screen a new state changes (0: no new state); *full set for the first state since the start.
 * A re-attach keeps the last state (applink.h): its next state is diffed like any other. */
static sl_diff_t read_state(uint8_t *full)
{
    uint16_t len;
    sl_diff_t diff;
    uint8_t ver;

    len = st_read(st_buf, sizeof st_buf, &ver);
    if (len == 0)
        return 0;
    screen_bank(SB_MODEL);        /* sl_decode and sl_diff; every screen call maps its own bank (slots also) */
    if (!sl_decode(st_buf, len, ver, &next_view))
        return 0;
    if (app_link.have) {
        diff = sl_diff(&app_view, &next_view);
    } else {
        diff = SLD_ALL;
        *full = 1;
    }
    memcpy(&app_view, &next_view, sizeof app_view);
    return diff;
}

/* The pattern images that changed, copied into PAT(k): page BULK0 (bulk slots 0..3, 8 KB) in slot 6 for al_slots,
 * then the screen bank again. SLD_PAT(k) for each track copied. */
static sl_diff_t slots(void)
{
    uint8_t b;

    if (mb_bulk[0] == 0xFF)
        return 0;
    ZXN_WRITE_MMU6(mb_bulk[0]);
    b = al_slots(&app_link, (const volatile uint8_t *)0xC000);
    screen_map(app_shown);        /* the bank of the screen shown again */
    return (sl_diff_t)b << 16;    /* SLD_PAT(k): bit k of b */
}

/* The screen shown, in full when it changed; timed in kbd_ticks for app_draw_ms / app_draw_max / app_full_ms,
 * which stop at 255 (they wrapped: a 521 ms draw, as REC at O1, read as 9) */
static void draw(sl_diff_t diff, uint8_t full)
{
    uint16_t t0 = ticks(), t;
    uint8_t dt;
    const sl_view_t *v = app_link.have ? &app_view : 0;
    const screen_row_t *r;

    if (app_screen != app_shown) {    /* SLC_VIEW went at the switch (al_view) */
        r = screen_map(app_shown);
        if (r->leave)                 /* STEPS: the clear in its colours, then scr_styles_m2 (steps.h, O1) */
            r->leave();
        app_shown = app_screen;
        full = 1;
        if (screen_map(app_shown)->bank != SB_TRACKS) {   /* CARDS, STEPS: a screen of another bank takes */
            screen_bank(SB_TRACKS);   /* over the key-help line of TRACKS and REC (tracks.h) */
            tracks_leave();
        }
    }
    screen_map(app_shown)->draw(v, diff, full);   /* STEPS full: the clear, its styles, then the cells */
    t = ticks() - t0;
    dt = t > 255 ? 255 : (uint8_t)t;
    if (full) {
        app_full_ms = dt;
        app_draw_max = 0;
    } else if (diff) {
        app_draw_ms = dt;
        if (dt > app_draw_max)
            app_draw_max = dt;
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
    sl_diff_t diff;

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
    app_link.send = send;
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
        full = 0;
        diff = read_state(&full);
        if (diff & SLD_REC) {         /* the REC screens follow the state; SLC_VIEW at the switch */
            screen_bank(SB_TRACKS);
            if (rec_follow(app_view.rec))
                switched();
        }
        al_frame(&app_link, MB[SLNX_OFF_PI_HB] | (uint16_t)MB[SLNX_OFF_PI_HB + 1] << 8, diff != 0 || full);
        diff |= slots();
        if ((diff & SLD_MSG) && !full && app_view.msg[0]) {   /* a new SLOOP message (not the one of the start) */
            memcpy(msg_buf, app_view.msg, sizeof msg_buf);
            help(msg_buf);
        }
        follow_sel();
        switched();                   /* a track from the state: NOTES and DRUMS follow it */
        keys();
        mouse();
        nopi = app_link.nopi;
        if (nopi != app_nopi) {
            app_nopi = nopi;
            screens_status(nopi ? NOPI : 0);   /* to every screen, shown or not */
        }
        draw(diff, full);
        send_select();
        dials_flush(&app_dials, kbd_track, send);
        vals_flush(&app_vals, kbd_track, send);
    }
}
