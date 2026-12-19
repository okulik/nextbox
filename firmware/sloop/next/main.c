/* SPDX-License-Identifier: GPL-3.0-only */
/* nextbox: the SLOOP app on the Next. The engine runs on the Pi (nextboxd with the fm1 engine); this app
 * talks to it through the NBNX mailbox (v5): key events on the event ring (the keyboard ISR, kbd.h; their flags
 * byte keys.h keys_flags), commands on the
 * command ring (cmdring.h), the state on the state block (stread.h, model.h), the pattern images in the bulk pages
 * (applink.h al_slots). This file keeps the Z80 parts: the mailbox reads, the mapping, the frame wait, and the
 * dispatch of the keys into the screens; the link logic is applink.c (host-tested).
 *
 * Memory: docs/next-memory.md (the mailbox in MMU slot 1, the screen in bank 5, the stack at 0x5900-0x5FFF, the
 * IM2 table at 0x5800). mb_open, then kbd_start, then shared_map (the shared page over the ROM in slot 0: shared.h),
 * then scr_init; no ROM call after that. The screens run in banks seen through slots 6 and 7 (screens.h): main
 * calls a screen through its row of screen_tab, whose bank screen_map maps first, the screen shown last in each
 * frame (draw). The pattern copy maps the bulk page into slot 6 for al_slots, then the bank of the screen shown
 * again.
 *
 * Each frame (20 kbd_ticks, 20 ms): APP_HB moves (nextboxd attaches to a live app only), the state block is read
 * and diffed with the last copy, the link is kept (al_frame: NO PI, SLC_VIEW), the changed pattern images are
 * copied, the UI keys become actions (keys.h, spec 10.3) and commands, the dials and the values send what is
 * pending (dials.h, vals.h), and the screen shown draws again what changed: TRACKS (tracks.h), SAVE page screen
 * (cards.h), which C+P opens and BREAK closes, the page screens of the sound buttons (pages.h: ENV, LFO, FX, SEL,
 * EDIT, ARP, GLO, which the page keys open, pages_go, and the selected track may close, pages_follow), HOME
 * (S+BREAK, home_open) and ABOUT (home.h), or the REC screens (rec.h), which follow the state: REC armed, the
 * count-in or a free take show them (rec_follow, with each new state), and the screen they came from shows again
 * after. Each switch sends SLC_VIEW at once, where the screen changes (al_view:
 * the keys after it in the same frame reach the engine on the new view), and draws the new screen in full. The
 * card screens and the REC screens take the keys they use first (cards_key, pages_tab_key, rec_key); on the card
 * screens NOT YET, NO PI, the messages and the clear ring go over the status bar instead of the key-help line (REC
 * shares the key-help line of TRACKS, in the same bank).
 * The arrows and the tempo keys repeat while held (keys_hold, keys_repeat: 400 ms, then every 80 ms).
 * The Kempston mouse (mouse.h), after the keys: on TRACKS a move onto a dial frames it (only a move: a still pointer
 * never takes back a dial the keys framed), a click on a track row selects that track; a click on a dial frames it,
 * and dragging it up or down with the left button held, or the wheel over it, changes it (dials_step); on a page
 * screen the same with a value (pages_point). The pointer is sprite 0, hidden while no mouse answers.
 *
 * No SLC_NEW, ever (row 66): the project is the one on the Pi, kept across a stall or a re-attach (applink.h).
 * ENTER is SLC_REC SLR_TOGGLE on every screen (arm, record at once while playing, off again), but on FREE TAKE,
 * where rec_key makes it SLR_CLOSE and SPACE SLR_DROP; elsewhere SPACE toggles the transport.
 * EDIT is SLC_UNDO 0 and C+EDIT SLC_UNDO 1 on every screen. DELETE goes through hold.h (al_delete): its tap acts at
 * the press on NOTES, at the release on STEPS; the ring shows on the key-help line from the press (CLEAR, TRACK n,
 * KEEP HOLDING and its fill); at 2.0 s the track is cleared. A SLOOP message (SLS_MSG, on a new SLS_MSG_SEQ) shows
 * for 1.5 s through help().
 *
 * The file job (files.h, bank 31): files_start once after scr_init; files_frame each frame after the state; every
 * key goes through files_hold first (a play key waits while a job the user asked for runs, and comes back through
 * files_held once it ends; during an autosave it cancels it and acts at once); a message the job leaves in app_msg
 * shows through help (fsay). Banks reach the jobs only through app_file.
 *
 * The selected track: kbd_track (keys_apply_track) is the one the keys play and the dials change. S+1..4 change
 * it at once and send SLC_SELECT (again each frame until the ring takes it); the solos stay (SLOOP track_select
 * keeps them; SLC_SOLO sets them, from the GLO layer later). The state block says which track the engine has
 * selected; once no SELECT has been in flight for SEL_WAIT frames, the app takes that track if it differs, so the
 * two cannot disagree for long.
 * The launch of a release (launch.h, spec 7): the NEX handle (_z_fd_nex, which the NEX loader writes) decides release
 * or dev before mb_open (launch_mode, bank 35); a release takes its boot and ring pages before kbd_start, into the
 * launch block (mb_alloc_page is called from here: IDE_BANK pages RAM 7 into slot 6 while it runs); after files_start
 * launch_choose says start, install or ask. An install or the question block on the install screen (lframe each
 * frame, the heartbeat moving) until it ends; then TRACKS. A start shows TRACKS at once, and lframe each frame takes a
 * step and says what the status bar shows: NO PI or nothing as before, or the text of the launch (LV.status, in the
 * launch block in bank 5). ENTER (ACT_REC) goes to launch_enter: the retry of the launch while the app is not
 * connected, else SLC_REC. Once the launch ends connected (launch.h), lframe runs its files step too (bank 25): the
 * songs of the release copied to the card when missing, one esxDOS call a frame; meanwhile no files_frame runs and
 * app_file starts nothing (BUSY).
 * The screenshots of the manual run this frame on the host: tools/shots/shot_draw.c holds a copy of its functions and
 * of the body of the loop of main, which tools/maincopy.py checks against this file (make test). A change here goes
 * into the copy too, then make screenshots.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdint.h>
#include <string.h>
#include "kbd.h"
#include "mailbox.h"
#include "cmdring.h"
#include "stread.h"
#include "../../../platform/proto/nbnx.h"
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
#include "savel.h"               /* savel_open: S+O the SAVE layer */
#include "song.h"                /* song_open: C+O on TRACKS or DRUMS */
#include "open.h"                /* open_open, saveas_open: app_file */
#include "saveas.h"
#include "lpunch.h"              /* the layers of plan 5a: S+F, S+A, S+K, S+G */
#include "lroll.h"
#include "lkey.h"
#include "lmix.h"
#include "files.h"               /* files_frame, files_request: app_file */
#include "mouse.h"
#include "screens.h"
#include "shared.h"
#include "applink.h"
#include "vals.h"
#include "pages.h"               /* pages_go, pages_follow, pages_hit, pages_point: the page screens */
#include "home.h"                /* home_open, HOME_KL: S+BREAK HOME */
#include "launch.h"              /* the launch of a release: banks 25, 35 and 36 */
#include "lpic.h"                /* the splash at a release start: bank 36 */
#include "nb_release.h"          /* NB_FWID: the firmware id of mb_open */

/* The stack, the heaps and the org of the shared page: the pragma output lines of zpragma.inc (the link) */

#define FRAME_TICKS 20            /* kbd_ticks (1 ms) per frame */
#define SEL_WAIT    25            /* frames (500 ms) the state may lag behind a SLC_SELECT */
#define SEL_NONE    0xFF

static const char FWID[] = NB_FWID;
static const char NOTYET[] = "NOT YET";
static const char BUSY[] = "BUSY";               /* app_file while the files step of the launch runs */
static const char DRUMTRK[] = "DRUM TRACK";   /* ENV, LFO, SEL, ARP on the drum track (row 175) */

/* The NEX loader writes the handle of the open NEX file here: appmake puts the address of __z_fd_nex into the NEX
 * header (bytes 140-141, mapcheck checks the symbol). 0xFF: pushed by nxdev push, no file (launch.h) */
uint8_t _z_fd_nex = 0xFF;

/* Public: the map names them, for a look through pidbg */
uint16_t app_launch_ms;           /* kbd_ticks at the first attach (launch.h) */
uint8_t app_page;
uint16_t app_frames;
al_t app_link;                    /* the link (applink.h): pi_ok, have, nopi, the view sent, the slot seqs */
uint8_t app_nopi;                 /* NO PI (1) or a text of the launch (2..254, launch.h) is on the key-help line */
sl_view_t app_view;               /* the last state */
vals_t app_vals;                  /* the values of the screen shown (vals.h): the frame and what is pending */
dials_t app_dials;                /* the TRACKS dials, the sound and the tempo: what is pending */
uint8_t app_sel_pend = SEL_NONE;  /* a SLC_SELECT still to go out (the track), or SEL_NONE */
uint8_t app_draw_ms;              /* kbd_ticks (1 ms) the last draw of a new state took, */
uint8_t app_draw_max;             /* the most one took since the last full draw, */
uint8_t app_full_ms;              /* and the last full draw; 255: that long or longer */
uint8_t app_shown;                /* the screen drawn (app_screen, cards.h, is the one to show) */
mouse_t app_mouse;                /* the Kempston mouse: raw reads, the pointer, live */
char app_fname[33];               /* a typed name on its way to the file job (files.h) */
char app_msg[SLS_MSG_LEN + 1];    /* the message on the screen (help keeps the pointer): SLOOP or the file job */
uint8_t app_again;                /* frames an AGAIN question stays open: no autosave (files.h) */
uint8_t app_list_page;            /* the OPEN list page (open.h, mb_alloc_page before kbd_start), 0 none */

/* The state read and its decode: in bank 27 with model.c (model_ram.asm), mapped by read_state, not resident */
#define MODEL_BUF  292            /* the bytes model_ram.asm reserves for each */
#define MODEL_NEXT 272
extern uint8_t model_buf[MODEL_BUF];
extern sl_view_t model_next;
typedef char model_fits[SLS_LEN <= MODEL_BUF && sizeof(sl_view_t) <= MODEL_NEXT ? 1 : -1];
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

/* The message the file job left in app_msg (files.h), on the screen to show */
static void fsay(void)
{
    if (files_say) {
        files_say = 0;
        help(app_msg);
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
    case ACT_REC:                                       /* SLC_REC SLR_TOGGLE; not connected: the retry of the */
        screen_bank(SB_LAUNCH);                         /* launch (launch.h) */
        launch_enter();
        break;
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
    case ACT_PAGES:                                     /* every letter (keys_ready) */
        if (kbd_track == SLC_DRUMS && (a.arg == LET_S || a.arg == LET_E)) {
            screen_bank(SB_DRUMS);
            drums_open();
        } else if (a.arg == LET_S) {
            screen_bank(SB_NOTES);
            notes_open();
        } else if (a.arg == LET_O && (app_screen == SCREEN_TRACKS || app_screen == SCREEN_DRUMS)) {
            screen_bank(SB_SONG);                       /* SAVE on TRACKS or DRUMS opens SONG (spec 10.3) */
            song_open();
        } else if (a.arg == LET_O || a.arg == LET_P) {
            screen_bank(SB_CARDS);                      /* O elsewhere: SAVE pages */
            cards_open();
        } else {
            screen_bank(SB_PAGES);                      /* N L F K E A G: the page screens */
            if (pages_go((uint8_t)a.arg))
                help(DRUMTRK);
        }
        break;
    case ACT_MENU:                                      /* S+BREAK */
        screen_bank(SB_HOME);
        home_open();
        break;
    case ACT_LAYER:                                     /* S, E: bank 26; O, F, A, K, G: bank 30 */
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
    default: break;               /* ACT_HOME on TRACKS: the visualiser, later */
    }
}

/* DELETE down (1) or up (0): al_delete sends, this shows the ring (on the key-help line or the status bar) */
static void del(uint8_t down, uint16_t now)
{
    uint8_t e;

    e = al_delete(&app_link, down, now, kbd_track);

    if ((e = hold_line(ring_buf, e, app_link.del_trk)) != 0)
        help(e == HOLD_LINE_SHOW ? ring_buf : 0);
}

/* The key mode of each screen (keys.h), set at the switch to it: the tiles on STEPS and the SAVE layer, a list on
 * OPEN, the text on SAVE AS, the notes on (the ISR sends the keys) in the four layers of plan 5a, the notes off on
 * HOME and ABOUT (HOME_KL); DRUMS and ERASE set theirs below */
static const uint8_t SCREEN_KL[SCREEN_N] = {
    [SCREEN_STEPS] = KL_TILES, [SCREEN_SAVE] = KL_TILES, [SCREEN_OPEN] = KL_LIST, [SCREEN_SAVEAS] = KL_TEXT,
    [SCREEN_PUNCH] = KL_NOTES, [SCREEN_ROLL] = KL_NOTES, [SCREEN_KEY] = KL_NOTES, [SCREEN_MIX] = KL_NOTES,
    [SCREEN_HOME] = HOME_KL, [SCREEN_ABOUT] = HOME_KL,
};

/* After a key, rec_follow or follow_sel: the screen follows the track (NOTES on the drum track is DRUMS, DRUMS on
 * a synth track TRACKS: drums_follow; on the drum track EDIT is DRUMS, ENV, LFO, SEL and ARP go back to the screen
 * they were opened from with DRUM TRACK: pages_follow); on a switch the layer keys of the new screen and its keymap
 * (keys.h lmap), its value table cleared (vals.h: the screen sets its own), and SLC_VIEW at once (al_view, with the
 * group of DRUMS or the button of a page screen), before the next key. DRUMS: the keys of its group; ERASE: the piano
 * or the pads, by the track (ERASE_KL), so they follow a track change. Then the flags byte of the key events
 * (keys_flags: the layer of the screen and the octave; a change goes to the Pi at once). */
static void switched(void)
{
    uint8_t f;

    screen_bank(SB_PAGES);
    f = pages_follow();
    screen_bank(SB_DRUMS);        /* and SB_LMAP: keys_apply_track, keys_flags */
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

/* 1 when DELETE is a tap on the screen to show (screens.h SR_DELTAP: ACT_CLEAR at the press, no hold ring) */
static uint8_t deltap(void)
{
    return screen_tab[app_screen].flags & SR_DELTAP;
}

static void keys(void)
{
    uint16_t now = ticks();
    uint8_t k;
    act_t a;

    while ((k = kbd_ui_pop()) != 0xFF) {
        a = keys_feed(k);
        keys_hold(k, now);
        screen_bank(SB_FILES);
        if (files_hold(a))            /* a play key waits for the file job (files.h): files_held gives it back */
            a.k = ACT_NONE;
        if ((uint8_t)(k & (uint8_t)~KC_REL) == KC_DELETE && !deltap())
            del((k & KC_REL) ? 0 : 1, now);
        else
            act(a, 0);                /* SR_DELTAP: ACT_CLEAR at the press to the screen, the release nothing */
        switched();                   /* a key that switched the screen: SLC_VIEW before the next key */
    }
    /* DELETE as held now: the time of the ring, and a release code the full ring dropped. SR_DELTAP: as let go, so
     * no ring starts there and one already running goes */
    del(!deltap() && ((kbd_held(KC_DELETE >> 3) >> (KC_DELETE & 7)) & 1), now);
    /* the ring is empty: the shifts as held now (heals a shift code the full ring dropped) */
    keys_cs = kbd_held(0) & 0x01;
    keys_ss = (kbd_held(7) >> 1) & 0x01;
    /* the auto-repeat; a key no longer held stops it (heals a release code the ring dropped) */
    k = keys_rep;
    if (k != KEYS_REP_NONE)
        act(keys_repeat(now, (uint8_t)((kbd_held(k >> 3) >> (k & 7)) & 1)), 1);
}

/* ---- the file job ---- */

/* The file job (files.h), for any bank: FJ_OPEN_SCREEN and FJ_SAVEAS_SCREEN open those screens (bank 32), any other
 * job goes to files_request (bank 31); while the files step of the launch runs, none (BUSY, FR_REFUSED). The bank of
 * the caller (screen_cur) is mapped again before the return, as the caller runs from it. A typed name travels in
 * app_fname, a file picked in OPEN as its list index in arg. */
uint8_t app_file(uint8_t job, uint16_t arg)
{
    uint8_t b = screen_cur, r = FR_STARTED;

    if (LAUNCH_FILES_RUN) {           /* the files step of the launch runs (launch.h): no job, no folder read */
        help(BUSY);
        r = FR_REFUSED;
    } else if (job == FJ_OPEN_SCREEN || job == FJ_SAVEAS_SCREEN) {
        screen_bank(SB_OPEN);
        if (job == FJ_OPEN_SCREEN)
            open_open();
        else
            saveas_open();
    } else {
        screen_bank(SB_FILES);
        r = files_request(job, arg);
        fsay();
    }
    screen_bank(b);
    return r;
}

/* ---- the mouse ---- */

/* Frames dial or value hit on the screen shown and turns it by n steps (n may be 0): dials_step, or the page screen
 * as LEFT / RIGHT do (pages_point). 1 if hit is a dial or a value there */
static uint8_t point(uint8_t hit, int8_t n)
{
    if (app_screen == SCREEN_PAGES) {
        screen_bank(SB_PAGES);
        return pages_point(hit, n);
    }
    if (hit >= DIAL_N)
        return 0;
    app_dials.sel = hit;
    if (n)
        dials_step(&app_dials, n);
    return 1;
}

static void mouse(void)
{
    mouse_t *m = &app_mouse;
    uint8_t hit;
    int8_t wheel, drag;

    mouse_poll(m);
    hit = HIT_NONE;                    /* REC, STEPS ...: keys */
    if (app_screen == SCREEN_TRACKS) {
        hit = layout_hit(m->cx, m->cy);
    } else if (app_screen == SCREEN_PAGES) {
        screen_bank(SB_PAGES);
        hit = pages_hit(m->cx, m->cy);
    }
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

    screen_bank(SB_MODEL);        /* the buffers, sl_decode and sl_diff; every screen call maps its own bank */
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

/* A frame of the launch (launch.h): the files step (bank 25), bank 35 with the filebusy it gave, then bank 36 with
 * what that returned, which it returns */
static uint8_t lframe(uint8_t filebusy) __z88dk_fastcall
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

/* The next frame, and APP_HB moved (nextboxd attaches to a live app only) */
static void frame_wait(void)
{
    static uint8_t t0;

    while ((uint8_t)(*(volatile uint8_t *)&kbd_ticks - t0) < FRAME_TICKS)
        ;
    t0 = *(volatile uint8_t *)&kbd_ticks;
    app_frames++;
    MB[NBNX_OFF_APP_HB] = (uint8_t)app_frames;
    MB[NBNX_OFF_APP_HB + 1] = (uint8_t)(app_frames >> 8);
}

int main(void)
{
    uint8_t nopi, full, n;
    sl_diff_t diff;

    screen_bank(SB_LAUNCH);
    n = launch_mode(_z_fd_nex);  /* release or dev; esx_mmu0 and esx_mmu1 are 0xFF (the ROM) until files_start */
    app_page = mb_open(FWID);
    if (app_page == 0xFF) {
        z80_outp(0xFE, 2);       /* red border: NextZXOS gave no page */
        for (;;)
            ;
    }
    while (n)                    /* a release: its boot page and ring pages, before the OPEN list */
        LV.page[--n] = mb_alloc_page();
    app_list_page = mb_alloc_page();   /* the OPEN list (open.h): none, and OPEN says NO MEMORY */
    if (app_list_page == 0xFF)
        app_list_page = 0;
    /* mb_open clears the header, not the state block: a page used before may hold an old state */
    MB[NBNX_OFF_STATE_SEQ] = 0;
    MB[NBNX_OFF_STATE_LEN] = 0;
    MB[NBNX_OFF_STATE_LEN + 1] = 0;
    MB[NBNX_OFF_STATE_VER] = 0;
    nr_write(0x07, 0x03);        /* 28 MHz */
    kbd_fe = 0;                  /* border black */
    kbd_track = 0;
    kbd_keymap = kbd_map;
    kbd_flags = KBD_F_NOTES;
    kbd_hold[0] = KEYS_HOLD0_ROW;   /* the hold keys (keys.h): TRUE VIDEO, INV VIDEO, set while every key is up */
    kbd_hold[1] = KEYS_HOLD0_BIT;
    kbd_hold[2] = KEYS_HOLD1_ROW;
    kbd_hold[3] = KEYS_HOLD1_BIT;
    app_link.send = send;
    kbd_start();
    shared_map();                /* the shared page over the ROM (no ROM call after kbd_start) */
    screen_bank(SB_LMAP);
    keys_apply_track(0);         /* interrupts are on from here: it brings them back as they were */
    scr_init();
    screen_bank(SB_TRACKS);
    tracks_prep();               /* the dial rings, before APP_HB moves (tracks.h): not in the first full draw */
    screen_bank(SB_FILES);
    files_start();               /* the temp files recovered, SETTINGS.CFG read (files.h) */
    screen_bank(SB_LAUNCH);
    n = launch_choose();
    if (n >= LAUNCH_INSTALL)
        do                       /* the install screen: it blocks */
            frame_wait();
        while (lframe(0) == LAUNCH_SHOWN);
    else {                       /* a start (lpic_splash_begin takes no other) */
        screen_bank(SB_LSCREEN);
        if (lpic_splash_begin(n))
            do {                 /* the splash (lpic.h): the start runs behind it */
                frame_wait();
                lframe(0);
                screen_bank(SB_LSCREEN);
            } while (lpic_splash_frame());
    }
    screen_bank(SB_LSCREEN);
    mouse_init();                /* the pointer hidden until the mouse moves (mouse.h, bank 36) */
    draw(0, 1);

    for (;;) {
        frame_wait();
        full = 0;
        diff = read_state(&full);
        if (diff & SLD_REC) {         /* the REC screens follow the state; SLC_VIEW at the switch */
            screen_bank(SB_TRACKS);
            if (rec_follow(app_view.rec))
                switched();
        }
        al_frame(&app_link, MB[NBNX_OFF_PI_HB] | (uint16_t)MB[NBNX_OFF_PI_HB + 1] << 8, diff != 0 || full);
        diff |= slots();
        if ((diff & SLD_MSG) && !full && app_view.msg[0]) {   /* a new SLOOP message (not the one of the start) */
            memcpy(app_msg, app_view.msg, sizeof app_msg);
            help(app_msg);
        }
        n = 0;
        if (!LAUNCH_FILES_RUN) {      /* not while the files step of the launch runs (launch.h) */
            screen_bank(SB_FILES);    /* the file job, a step a frame (files.h), after the state, before the keys */
            n = files_frame();
            fsay();
            if (files_held.k != ACT_NONE) {   /* the play key held during the job, now that it ended */
                act(files_held, 0);
                files_held.k = ACT_NONE;
            }
        }
        follow_sel();
        switched();                   /* a track from the state: NOTES and DRUMS follow it */
        keys();
        mouse();
        nopi = lframe(n);             /* a step of the launch, no esxDOS call during a file job; NO PI (1), nothing */
        if (nopi != app_nopi) {       /* (0), or a text of the launch in LV.status (2..254, a new one each change) */
            app_nopi = nopi;
            screens_status(nopi ? LV.status : 0);   /* to every screen, shown or not */
        }
        draw(diff, full);
        send_select();
        dials_flush(&app_dials, kbd_track, send);
        vals_flush(&app_vals, kbd_track, send);
    }
}
