/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.h): SLOOP's UI logic for the ops of proto/sloop_cmd.h. Included by sloop_core.c after
 * SLOOP's preview.c, so seq.c's statics (song, trk[], undo, rec_wait, ft_on, ...) are in scope; never compiled alone,
 * and built with -w like the rest of sloop_core.c. Each SLOOP function brought here keeps a comment naming its
 * source. What the FM-1's panel gave (buttons, knobs, its ms timers, the screen) comes as the ops and goes out as
 * the state block; SLOOP's ui struct is the part of it in ed below.
 *
 * One section per area:
 *   messages     edit_msg, and the one-shot flags that become messages (ui_draw)
 *   helpers      SLOOP UI helpers the sections share (step_on, step_clear, step_vel_shown, LV_UP, lvl_rank,
 *                accel, layer_undo_mark, note_name)
 *   the view     edit_view, ed_release (the hook every change of context calls), edit_select, edit_solo
 *   REC          rec_toggle, the free take close and drop, the REC screen fields (rec_knobs)
 *   undo, clear  undo_swap, the clear of holds_input
 *   steps        the SEQ layer: step keys, held steps and their edits, locks, fill (ui_layers.c), the pen
 *   notes        SEQ > NOTES: the note under edit, PITCH LEN FORCE, the sheet, the step entry (ui.c, ui_input.c)
 *   drums        DRUMS: the grid keys and knobs, the sheet, SOUND TUNE and DECAY (ui_studio.c)
 *   erase        the ERASE layer: SHIFT LENGTH TRANSP (ui_layers.c); its keys are key events (sloop_keys.c)
 *   counters     the change and settings counters and fresh (edit_changed, edit_cfg_changed, edit_taken)
 *   song         sections (play, the quick chain, store, load, erase), song mode, SONG REC, the SONG screen, TOOLS
 *                (ui_layers.c LY_SONG, ui_song.c, project.c, ui_input.c), and PLAY in song mode
 *   KEY, MIX     the keys of the KEY and MIX layers (ui_layers.c layer_key, tap_tempo); they come as key events
 *   user, favs   the USER page (upreset.c up_ui) and the favourites (ui.c fav_toggle)
 *   fields       edit_field: the SLC_EDIT dispatch
 *   state        edit_state: the version 2 and 3 fields of the state block */
#include <stdio.h>
#include "sloop_edit.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_page.h"
#include "sloop_files.h"

/* ui.c's ui struct: the part the port keeps */
enum { ED_EN_VEL, ED_EN_LOCK, ED_EN_N };    /* the knobs accel times: VEL (EN_K2), the lock value (EN_PRESET) */
static struct {
    uint8_t view, group;        /* SLC_VIEW: the screen shown (SLV_*), its DRUMS group (SLV_D_*) or page button */
    uint32_t step_sess;         /* ui.step_sess: the undo session of the layer edits, 0 = a new one at the next */
    uint8_t msg_seq;            /* moves with each message */
    char msg[SLS_MSG_LEN];      /* ui.msg, NUL padded (no NUL at full length) */
    uint64_t step_held;         /* ui.step_held, by step 0..63 (the FM-1: by key of the page shown) */
    uint64_t step_pend_off;     /* ui_layers.c step_pend_off: the held steps that clear when let go */
    uint8_t lock_par;           /* ui.lock_par: the parameter a lock sets */
    uint32_t enc_t[ED_EN_N];    /* ui.enc_t of those knobs (accel) */
    uint32_t blocks;            /* blocks rendered (core_render): the time accel reads, as fm1_ms on the FM-1 */
    uint8_t cursor, note_k;     /* ui.cursor, ui.note_k: NOTES, the note under edit (its step, its note of a chord) */
    uint8_t entry_open;         /* ui.entry_open: the step entry has written the cursor step since its first note */
    uint32_t ent_held[4];       /* the notes the entry took, still held (ui_input.c mi_held; fm1_in.notes) */
    uint8_t dcursor;            /* ui_studio.c drum_cursor: the DRUMS grid cursor, a step of the drum track */
    uint32_t msg_blk;           /* ed.blocks + 1 when the last message was set, 0 none (ui.msg_t, for ERASED) */
    uint8_t sec_armed;          /* ui_layers.c:28 sec_armed: STORE over a used section s, again within 3 s (s + 1) */
    uint32_t sec_armed_ms;      /* ui_layers.c:29 sec_armed_ms (ed_ms) */
    uint8_t chain_tap[8], chain_taps;   /* ui_layers.c:30: the section keys tapped while playing on SLV_SAVE */
    uint8_t song_cursor;        /* ui_song.c:4 song_cursor: the SONG entry under the cursor */
    uint8_t song_store_armed, song_load_armed;   /* ui_song.c:4: ENTER (REC) and 0 (OCT+) asked for their again */
    uint32_t song_store_t;      /* ui_song.c:5 song_store_t: when (ed_ms) */
    uint32_t tap_ms[4], tap_n;  /* ui.tap_ms, ui.tap_n: the last taps of MIX TAP (ed_ms), and their count */
} ed = {.lock_par = P_ED_FLT};  /* (ui_layers.c:48 layers_init: the lock parameter until a sound knob is turned) */

/* HOME's STEP ADVANCE (1 OFF) and DRUM PREVIEW (1 ON), SLOOP's panel.c:100 step_adv_off and :102 drum_preview: kept
 * with HOME's other settings in sloop_page.c, which comes after this file (the same statics, tentative here) */
static uint8_t ed_step_adv_off, ed_drum_preview;

/* ------------------------------------------------------------------------------------------------- counters --- */
/* spec 9.2: the change counter of the song, the settings counter, the counters the Next last saved (or a take set),
 * and fresh (the engine has just started: nothing changed or loaded since). One place moves each (sloop_state.h says
 * what moves them). The recording pass: the tracks recording and their passes, as edit_state last saw them. */
static struct {
    uint16_t chg, chg_saved, cfg_chg, cfg_saved;
    uint8_t fresh;
    uint8_t rec_mask;           /* song.rec at the last edit_state */
    uint32_t rec_pass;          /* the sum of trk[k].pass of those tracks */
} fl = {.fresh = 1};

void edit_changed(void)
{
    fl.chg++;
    fl.fresh = 0;
}

void edit_cfg_changed(void)
{
    fl.cfg_chg++;
    fl.fresh = 0;
}

void edit_saved(uint16_t chg) { fl.chg_saved = chg; }
void edit_cfg_saved(uint16_t chg) { fl.cfg_saved = chg; }
uint16_t edit_chg(void) { return fl.chg; }
uint16_t edit_cfg_chg(void) { return fl.cfg_chg; }
int edit_fresh(void) { return fl.fresh; }

/* ------------------------------------------------------------------------------------------------- messages --- */
/* spec 10.6: SLOOP's words for an FM-1 button, and the Next key that does the same; every other word stays */
static const char *const ED_KEYS[][2] = {
    {"OCT- UNDO", "EDIT: UNDO"}, {"OCT+ REDO", "C+EDIT: REDO"},
    {"PRESS REC", "PRESS ENTER"}, {"PRESS PLAY", "PRESS SPACE"},
    {"REC: NEXT BAR", "REC: NEXT BAR"},         /* (SONG REC armed, not the REC key: kept, spec 10.12) */
    {"REC:", "ENTER:"}, {"PLAY:", "SPACE:"},
    {"REC AGAIN", "ENTER AGAIN"}, {"OCT+ AGAIN", "0 AGAIN"},   /* (SONG: ENTER stores, 0 loads, spec 10.13) */
};

/* ui.c:91 ui_say / ui_message, for the state block: in capitals, the Next keys, cut to SLS_MSG_LEN */
void edit_msg(const char *s)
{
    char u[64], out[64];
    uint32_t n = 0, o = 0, i, k;
    for (; s[n] && n < sizeof u - 1u; n++) u[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 'a' + 'A') : s[n];
    u[n] = 0;
    for (i = 0; i < n && o < sizeof out - 1u;) {
        uint32_t hit = 0;
        if (i == 0 || u[i - 1] == ' ')
            for (k = 0; k < sizeof ED_KEYS / sizeof ED_KEYS[0] && !hit; k++) {
                uint32_t len = (uint32_t)strlen(ED_KEYS[k][0]), j;
                if (strncmp(u + i, ED_KEYS[k][0], len)) continue;
                for (j = 0; ED_KEYS[k][1][j] && o < sizeof out - 1u; j++) out[o++] = ED_KEYS[k][1][j];
                i += len;
                hit = 1;
            }
        if (!hit) out[o++] = u[i++];
    }
    out[o] = 0;
    strncpy(ed.msg, out, sizeof ed.msg);       /* (pads with NUL) */
    ed.msg_seq++;
    ed.msg_blk = ed.blocks + 1u;
}

/* ui.c:119 ui.msg_t = 40: a message is on screen for 40 frames (the FM-1 draws ~60 a second at most, ui main.c) */
#define ED_MSG_MS 600u
static int ed_msg_shown(void)
{
    return ed.msg_blk && (uint64_t)(ed.blocks + 1u - ed.msg_blk) * CTL * 1000u / FS < ED_MSG_MS;
}

/* ported from ui_draw.c:1055 ui_draw: SLOOP's one-shot flags (rec_go, ft_bars, er_flash, mono_hint) said once, then
 * cleared */
static void ed_oneshots(void)
{
    if (rec_go) {                               /* the take started: say so */
        rec_go = 0;
        edit_msg("RECORDING");
    }
    if (ft_bars) {                              /* a free take closed: the loop it made */
        char m[24];
        uint32_t n = ft_bars;
        ft_bars = 0;
        if (n == 0xFFu)
            edit_msg("TAKE DROPPED");
        else {
            snprintf(m, sizeof m, "%s%d BPM", n == 1u ? "LOOP 1 BAR " : n == 2u ? "LOOP 2 BARS " : "LOOP 4 BARS ",
                     (int)song.g[G_BPM]);
            edit_msg(m);
            edit_changed();                     /* (the take is the loop) */
        }
    }
    if (er_flash) {                             /* EDIT + key took something out */
        er_flash = 0;
        edit_changed();
        if (!ed_msg_shown())
            edit_msg("ERASED");
    }
    if (srec_done) {                            /* ported from project.c:1171 sections_flush: SONG REC wrote the song */
        char m[24];
        if (srec_done != 0xFFu) {
            snprintf(m, sizeof m, "SONG PARTS %u", (unsigned)srec_done);
            edit_msg(m);
            edit_changed();                     /* (the order played is the song) */
        } else {
            edit_msg("NO SONG");
        }
        srec_done = 0;
    }
    {   /* ported from ui_input.c:629 midi_entry (2.8.3): recording on a MONO / LEGATO sound, a key over a held one
         * replaces it. Said once a session, and last on purpose: a RECORDING from the same state read does not hide
         * it (in SLOOP, RECORDING in the same frame can overwrite the once-only hint) */
        static uint8_t mono_said;
        if (mono_hint && !mono_said) {
            mono_said = 1;
            edit_msg("MONO: SET VOICE POLY");
        }
        mono_hint = 0;
    }
}

/* -------------------------------------------------------------------------------------------------- helpers --- */
/* ported from ui.c:189 step_on */
static int step_on(const step_t *st) { return st->time == ST_NOTE && st->n; }

/* ported from ui.c:252 step_clear */
static void step_clear(step_t *st)
{
    memset(st, 0, sizeof *st);
    st->time = ST_REST;
}

/* ported from ui.c:241 step_vel_shown: a synth step velocity as it plays (seq.c step_vel: ACC 127, else its VEL, 96
 * when 0, through its first note level) */
static uint32_t step_vel_shown(const step_t *st)
{
    uint32_t base = (st->flags & SF_ACCENT) ? 127u : (st->vel ? st->vel : 96u);
    return lvl_vel(st->lvl & 3u, base);
}

/* ported from ui_studio.c:511 LV_UP and lvl_rank: the levels softest first, and the rank of one */
static const uint8_t LV_UP[4] = {LV_GHOST, LV_SOFT, LV_NORM, LV_HARD};
static uint32_t lvl_rank(uint32_t lvl) { return lvl == LV_GHOST ? 0u : lvl == LV_SOFT ? 1u : lvl == LV_NORM ? 2u : 3u; }

/* ported from ui_input.c:270 accel: a fast turn moves more than a value a detent. fm1_ms is the time of the blocks
 * rendered (headless, fm1_ms never moves); MENU > KNOB ACCEL OFF is not in the headless build (accel on). */
#define ACC_GAP 60u
#define ACC_RATE 80u
static uint32_t ed_ms(void) { return (uint32_t)((uint64_t)ed.blocks * CTL * 1000u / FS); }
static int32_t accel(uint32_t role, int32_t s, int32_t range)
{
    uint32_t now = ed_ms() & 0xFFFFFFu, st = ed.enc_t[role], up = s > 0, pi = st >> 25, a, i, m = 1;
    if (range <= 16 || !s)
        return s;
    a = (uint32_t)(s < 0 ? -s : s);
    i = ((now - st) & 0xFFFFFFu) / a;                   /* ms per detent of this read */
    if (!st || ((st >> 24) & 1u) != up || i >= ACC_GAP)
        i = 127u;                                       /* a new turn, or reversed */
    else if (pi < ACC_GAP) {
        m = ACC_RATE / (i > pi ? i : pi ? pi : 1u);
        a = range > 100 ? 16u : range > 64 ? 8u : range > 32 ? 4u : 2u;   /* (the cap) */
        m = m < 1u ? 1u : m > a ? a : m;
    }
    ed.enc_t[role] = now | up << 24 | (i ? i : 1u) << 25;
    return s * (int32_t)m;
}

/* ported from ui_layers.c:55 layer_undo_mark: the layer edits of one opening are one undo */
static void layer_undo_mark(track_t *t)
{
    if (!ed.step_sess)
        ed.step_sess = (undo_sess += 4u) | 3u;
    undo_mark(t, ed.step_sess);
}

/* ported from ui.c:495 note_name: C4 */
static void note_name(char *b, uint32_t n)
{
    str_cpy(b, N_NOTE[n % 12u], 4);
    fmt_int(b + str_len(b), (int32_t)(n / 12u) - 1);
}

/* ------------------------------------------------------------------------------------------------- the view --- */
/* The hook every change of context calls (another screen, another track, the app detached): the held steps, the notes
 * of a step entry and the erase keys are let go here, their edits kept. A held step goes up as its key would, but
 * never clears: a tap clears only when its own key goes up on the screen and track it went down on (spec Review Focus
 * 3). A step entry ends where it is (ui.c:139 and :1040 entry_open = 0; midi_entry drops mi_held off the page). The
 * erase keys all go up (seq.c key_up KS_ERASE), so nothing more is erased as the song plays; MUTE mode stays (seq.c
 * er_mute: it stays when EDIT is let go). A DRUMS group change alone is no change of context: the GRID keys toggle on
 * their down and hold nothing (seq.c KB_GRID: grid_key on the down only), and no step or erase key can be held there. */
static void ed_release(void)
{
    ed.step_held = 0;
    ed.step_pend_off = 0;
    ed.entry_open = 0;
    memset(ed.ent_held, 0, sizeof ed.ent_held);
    fm1_irq_off();
    er_lanes = 0;
    memset(er_notes, 0, sizeof er_notes);
    fm1_irq_on();
}

static void keys_release_all(void);             /* (sloop_keys.c) */
static void keys_view(uint32_t old_view, uint32_t view);
static void keys_codes(uint8_t c[SLS_KEYC_N]);

void edit_detached(void)
{
    ed_release();
    keys_release_all();                         /* (the keys the app held: no up will come) */
    ed.chain_taps = 0;                          /* (the transport stops: no chain to play) */
}

static void chain_release(void);                /* (song, below) */

int edit_view(uint32_t view, uint32_t group)
{
    if (view >= SLV_N || group > (view == SLV_PAGES ? SLG_B_GLO : SLV_D_SOUND))
        return -1;
    if (view != ed.view) {
        if (ed.view == SLV_SAVE)
            chain_release();                    /* Deviation 3: leaving the SAVE layer is letting go of SAVE */
        keys_view(ed.view, view);               /* (the layer views: their keys, the throws, the fill held) */
        ed_release();
        ed.step_sess = 0;                       /* ported from ui_input.c:920: a layer let go, a new undo session */
        ed.view = (uint8_t)view;                /* (NOTES: its step entry is on while it is the view) */
    }
    /* (DRUMS with GRID: the keys are the grid's, SLC_GRID; the pages: the button) */
    ed.group = (uint8_t)(view == SLV_DRUMS || view == SLV_PAGES ? group : 0u);
    return 0;
}

int edit_page(void)
{
    return ed.view == SLV_PAGES ? ed.group : ed.view == SLV_HOME ? SLG_B_HOME : -1;
}

/* ported from ui.c:1035 track_select: recording follows (seq.c rec_follow), the NOTES cursor back to step 0 (and its
 * note 0: SLOOP keeps note_k, which the draw takes modulo the notes there). sync_reload and ui.force are the FM-1
 * editor's and screen's; ui.bank is the FM-1 page. */
int edit_select(uint32_t k)
{
    if (k >= NTRK)
        return -1;
    if (k == song.sel)
        return 0;
    ed_release();
    song.sel = (uint8_t)k;
    rec_follow(k);
    ed.cursor = 0;
    ed.note_k = 0;
    return 0;
}

/* SLC_SOLO (Deviation 4): the solos as a mask, the selection left alone */
int edit_solo(uint32_t mask)
{
    if (mask > 15u)
        return -1;
    song.solo = (uint8_t)mask;
    return 0;
}

/* ------------------------------------------------------------------------------------------------------ REC --- */
/* ported from ui_studio.c:148 rec_toggle. ft_owns_press (seq.c:1439): a free take owns the REC key, SLR_CLOSE
 * closes it; its 300 ms after a close time the FM-1's own key press (fm1_ms, never advanced headless) and are left
 * out. Song mode (FELUCCA_ARRANGER): the song playing does not record, and arming takes song mode off. */
static void ed_rec_toggle(void)
{
    if (ft_on)
        return;
    if (song.playing && arrangement_enabled) {
        edit_msg("STOP THE SONG FIRST");
        return;
    }
    if (song.rec || rec_wait) {
        song.rec = 0;
        rec_wait = 0;
        edit_msg("REC OFF");
        return;
    }
    arrangement_enabled = 0;
    if (song.playing)
        rec_begin();                            /* playing: record now */
    else
        rec_wait = 1;                           /* stopped: the first note starts it */
}

/* The free take: closed as the editor's REC does (editor_live.c:53, transport_req 1: events_block, seq.c:3286, calls
 * ft_close), dropped by a stop (transport_req 2: seq.c:3306, ft_bars 0xFF), as the FM-1's PLAY drops it (seq.c:1452).
 * Without a take both do nothing: a stale press must not start or stop the transport. */
int edit_rec(uint32_t op)
{
    switch (op) {
    case SLR_TOGGLE:
        ed_rec_toggle();
        return 0;
    case SLR_CLOSE:
        if (ft_on)
            transport_req = 1;
        return 0;
    case SLR_DROP:
        if (ft_on)
            transport_req = 2;
        return 0;
    default:
        return -1;
    }
}

/* ported from ui_input.c:985 rec_knobs, a knob's detents as one op: ADD moves one choice by its sign, SET takes a
 * choice by value. Only on the REC screen, armed (ui_input.c:1181); MODE only in an empty project, LENGTH and START
 * only when it records at the tempo. settings_later (save the FM-1 settings) has no flash here. */
static int ed_rec_field(uint32_t field, uint32_t mode, int32_t v)
{
    static const uint8_t LENS[3] = {16u, 32u, 64u};
    uint32_t empty, tempo, set = mode == SLC_MODE_SET;
    if (set && (field == SLE_REC_LEN ? v != 16 && v != 32 && v != 64 : v != 0 && v != 1))
        return -1;
    if (!rec_wait || ft_on || ci_on)
        return 0;
    empty = (uint32_t)project_empty();
    tempo = !empty || rec_tempo;
    switch (field) {
    case SLE_REC_MODE:
        if (empty && (set || v))
            rec_tempo = (uint8_t)(set ? v : v > 0);
        break;
    case SLE_REC_LEN:
        if (tempo && (set || v)) {
            track_t *t = TSEL;
            int32_t len = t->p[P_SLEN], i, to = len;
            if (set)
                to = v;
            else if (v > 0) {
                for (i = 0; i < 3; i++) if (LENS[i] > len) { to = LENS[i]; break; }
            } else {
                for (i = 2; i >= 0; i--) if (LENS[i] < len) { to = LENS[i]; break; }
            }
            t->p[P_SLEN] = (int16_t)to;
        }
        break;
    case SLE_REC_START:
        if (tempo && (set || v))
            rec_count = (uint8_t)(set ? v : v > 0);
        break;
    case SLE_REC_QUANT:                         /* (2.7) QUANT: right ON, left OFF (the timing kept as nudges) */
        if (set || v)
            rec_quant_off = (uint8_t)(set ? !v : v < 0);
        break;
    }
    return 0;
}

/* ----------------------------------------------------------------------------------------------- undo, clear --- */
/* ported from ui.c:259 undo_swap: the marked pattern and the one now swap places (sync_reload and ui.force, the
 * FM-1 editor's and screen's, left out) */
static int ed_undo_swap(int redo)
{
    track_t *t;
    int16_t len;
    uint32_t i;
    if (!undo.valid || (uint32_t)!!redo != undo.undone)
        return 0;
    t = &trk[undo.trk % NTRK];
    for (i = 0; i < NSTEP; i++) {
        step_t x = t->step[i];
        int8_t m = t->micro[i];
        t->step[i] = undo.st[i];
        undo.st[i] = x;
        t->micro[i] = undo.micro[i];            /* (2.7) and its nudge */
        undo.micro[i] = m;
    }
    len = t->p[P_SLEN];
    t->p[P_SLEN] = undo.len;
    undo.len = len;
    undo.undone = (uint8_t)!redo;
    return 1;
}

/* ported from ui_input.c:956 (EDIT + OCT- / OCT+) */
int edit_undo(uint32_t redo)
{
    int done;
    if (redo > 1u)
        return -1;
    done = ed_undo_swap((int)redo);
    edit_msg(redo ? (done ? "REDO" : "NOTHING TO REDO") : (done ? "UNDO" : "NOTHING TO UNDO"));
    if (done)
        edit_changed();
    return 0;
}

/* ported from ui_input.c:1047 holds_input, REC held to the end of the ring (the Next: DELETE held, its ring is the
 * app's): an undo mark, then the empty pattern (ui.c:586 track_defaults_steps is steps_clear) */
int edit_clear(uint32_t k)
{
    char b[24];
    track_t *t;
    if (k >= NTRK)
        return -1;
    t = &trk[k];
    undo_mark(t, (undo_sess += 4u) | 3u);
    steps_clear(t);
    t->nheld = 0;                               /* and the latched arp chord */
    t->arp_phys = 0;
    snprintf(b, sizeof b, "TRACK %u CLEARED", (unsigned)k + 1u);
    edit_msg(b);
    return 0;
}

/* ---------------------------------------------------------------------------------------------------- steps --- */
/* The SEQ layer (ui_layers.c, "SEQ"), Elektron style: an empty step is set at once (drums: the pen lane; synth: the
 * pen, the chord or note played last); a set one goes when its key goes up, unless an edit changed it meanwhile.
 * The FM-1 holds the keys of the page shown; the Next sends the step itself, so the held set is by step. */
#define ED_HELD_MAX 4u                                  /* the keys held at once (the Next 4-key rollover) */

static uint32_t ed_held_n(void)
{
    uint32_t n = 0;
    uint64_t h = ed.step_held;
    for (; h; h &= h - 1u)
        n++;
    return n;
}
static uint32_t ed_held_first(void)                     /* the first step held, NSTEP when none */
{
    uint32_t i;
    for (i = 0; i < NSTEP && !((ed.step_held >> i) & 1u); i++)
        ;
    return i;
}

/* ported from seq.c:3531 (MIDI in, the notes on the selected track): the pen of the SEQ layer is the note played,
 * or the notes held together (a chord), as a MIDI keyboard makes it; for the notes of core_note (the demo, the
 * tests). The Next keys write it in seq.c:2314 key_down itself (the key path, sloop_keys.c), as the FM-1 keys do;
 * mi_pen is SLOOP's own (cleared on a panic). The drum track writes pen_lane itself (seq.c drum_input). */
static void ed_pen(uint32_t k, uint32_t note, uint32_t on)
{
    if (k >= NTRK || note > 127u || is_drum(&trk[k]))
        return;
    if (!on) {
        mi_pen[note >> 5] &= ~(1u << (note & 31u));
        return;
    }
    if (&trk[k] != TSEL)
        return;
    if (!(mi_pen[0] | mi_pen[1] | mi_pen[2] | mi_pen[3]) || pen_n >= 4u)
        pen_n = 0;
    pen_note[pen_n++] = (uint8_t)note;
    mi_pen[note >> 5] |= 1u << (note & 31u);
}

/* ported from ui_layers.c:117 step_is_on */
static int step_is_on(const track_t *t, uint32_t idx)
{
    return is_drum(t) ? dstep_has(&t->dstep[idx], pen_lane) : step_on(&t->step[idx]);
}

/* ported from ui_layers.c:121 step_down (sync_reload is the FM-1 editor's) */
static void step_down(uint32_t idx)
{
    track_t *t = TSEL;
    if (idx >= trk_len(t))
        return;
    if (song.playing && arrangement_enabled) {
        edit_msg("STOP THE SONG FIRST");
        return;
    }
    if (step_is_on(t, idx)) {
        ed.step_pend_off |= 1ull << idx;
        return;
    }
    layer_undo_mark(t);
    fm1_irq_off();
    if (is_drum(t)) {
        dstep_set(&t->dstep[idx], pen_lane, LV_NORM, 0);
    } else {
        step_t *s = &t->step[idx];
        uint32_t i, n = pen_n ? pen_n : 1u;
        memset(s, 0, sizeof *s);
        for (i = 0; i < n && i < 4u; i++)
            s->note[i] = pen_n ? pen_note[i] : last_note;
        s->n = (uint8_t)(t->p[P_VOICE] == V_POLY ? n : 1u);
        s->time = ST_NOTE;
        s->vel = 100;
    }
    t->seq_active = 1;
    fm1_irq_on();
}

/* ported from ui_layers.c:153 step_up */
static void step_up(uint32_t idx)
{
    track_t *t = TSEL;
    if (!((ed.step_pend_off >> idx) & 1u))
        return;
    ed.step_pend_off &= ~(1ull << idx);
    if (idx >= trk_len(t) || !step_is_on(t, idx))
        return;
    layer_undo_mark(t);
    fm1_irq_off();
    if (is_drum(t))
        dstep_clr(&t->dstep[idx], pen_lane);
    else
        step_clear(&t->step[idx]);
    if (!is_drum(t) || !dstep_mask(&t->dstep[idx])) {   /* an empty step keeps no lock, no nudge, no condition */
        lock_del(t, idx, P_COUNT);
        t->micro[idx] = 0;
        step_fill_set(t, idx, FC_NORM);
    }
    fm1_irq_on();
}

/* ported from ui_studio.c:40 drum_hear: a drum sound picked is heard, with HOME's DRUM PREVIEW ON */
static void drum_hear(uint32_t lane)
{
    if (ed_drum_preview)
        audition_lane(lane);
}

/* ported from ui_layers.c:177 pen_lane_move: the drum sound the SEQ layer sets (and DRUMS KNOB 1, ui_studio.c:701
 * and :726), heard when it changes (drum_hear). SET: the lane. */
static void pen_lane_move(int set, int32_t s)
{
    uint8_t l = (uint8_t)clamp(set ? s : pen_lane + s, 0, DRUM_LANES - 1);
    if (l != pen_lane)
        drum_hear(l);
    pen_lane = l;
}

/* ported from ui_layers.c:187 steps_held_edit: KNOB 1..4 with step keys held, their note (every note), velocity
 * (drums: the pen lane level), ratchet, nudge; knob 4 (PRESETS) the lock of ed.lock_par, made at the track value,
 * then moved. SET (the Next) puts the value on each step held: the first note to it (the chord moves with it), the
 * velocity, the level rank, the ratchet, the nudge, the lock value. */
static void steps_held_edit(uint32_t knob, int set, int32_t s)
{
    track_t *t = TSEL;
    uint32_t idx, i;
    /* the accelerated turn once for every step held (a second call would see no time pass: x3 on the others) */
    int32_t sv = !set && knob == 1u && !is_drum(t) ? accel(ED_EN_VEL, s, 126) : 0;
    int32_t sk = !set && knob == 4u ? accel(ED_EN_LOCK, s, lock_desc(t, ed.lock_par % P_COUNT)->max -
                                                           lock_desc(t, ed.lock_par % P_COUNT)->min) : 0;
    layer_undo_mark(t);
    ed.step_pend_off &= ~ed.step_held;                  /* (edited: kept when let go) */
    fm1_irq_off();
    for (idx = 0; idx < NSTEP; idx++) {
        if (!((ed.step_held >> idx) & 1u) || idx >= trk_len(t))
            continue;
        if (knob == 3u) {                               /* NUDGE: the whole step (drums: every lane) */
            t->micro[idx] = (int8_t)clamp(set ? s : t->micro[idx] + s, MICRO_MIN, MICRO_MAX);
            continue;
        }
        if (knob == 4u) {                               /* LOCK (PRESETS): ed.lock_par on this step */
            uint32_t id = ed.lock_par % P_COUNT;
            int k = lock_find(t, idx, id, 0);
            int32_t v = k >= 0 ? t->lock[k].val : t->p[id];
            if (!lock_set(t, idx, id, set ? s : v + sk))
                edit_msg(p_lockable(id) ? "NO LOCK LEFT" : "NOT LOCKABLE");
            continue;
        }
        if (is_drum(t)) {
            dstep_t *d = &t->dstep[idx];
            uint32_t lv = dstep_lvl(d, pen_lane), rt = dstep_rat(d, pen_lane);
            if (!dstep_has(d, pen_lane))
                continue;
            if (knob == 1u)
                lv = LV_UP[clamp(set ? s : (int32_t)lvl_rank(lv) + s, 0, 3)];
            else
                rt = (uint32_t)clamp(set ? s : (int32_t)rt + s, 0, 3);
            dstep_set(d, pen_lane, lv, rt);
        } else {
            step_t *st = &t->step[idx];
            int32_t ds = s;
            if (!step_on(st))
                continue;
            if (knob == 1u) {                           /* VEL (2.6): the step velocity, 1..127; every note */
                int32_t v = clamp(set ? s : (int32_t)step_vel_shown(st) + sv, 1, 127);   /* at it (NORM) */
                st->vel = (uint8_t)v;
                st->lvl = 0;
                st->flags &= (uint8_t)~SF_ACCENT;       /* (ACC would play it at 127) */
                continue;
            }
            if (set && knob == 0u)
                ds = s - st->note[0];                   /* (SET: the first note to the value, the others with it) */
            for (i = 0; i < st->n; i++) {
                uint32_t sh = 2u * i, lv = (st->lvl >> sh) & 3u, rt = (st->rat >> sh) & 3u;
                if (knob == 0u) {
                    st->note[i] = (uint8_t)clamp(st->note[i] + ds, 0, 127);
                    continue;
                }
                rt = (uint32_t)clamp(set ? s : (int32_t)rt + s, 0, 3);   /* (knob 2: RATCHET) */
                st->lvl = (uint8_t)((st->lvl & ~(3u << sh)) | lv << sh);
                st->rat = (uint8_t)((st->rat & ~(3u << sh)) | rt << sh);
            }
        }
    }
    fm1_irq_on();
}

/* the lock parameters lock_par_step walks through (the drum track: not the engine parameters it has no use for) */
static int lock_par_ok(const track_t *t, uint32_t id)
{
    return id < P_COUNT && p_lockable(id) && lock_desc(t, id)->max > lock_desc(t, id)->min &&
           !(is_drum(t) && id > P_E0 && id <= P_E7);
}

/* ported from ui_layers.c:255 lock_par_step: ALGORITHM with step keys held, the lock parameter, through the
 * lockable ones, wrapping round */
static void lock_par_step(int32_t s)
{
    const track_t *t = TSEL;
    uint32_t id = ed.lock_par % P_COUNT, guard = P_COUNT;
    do {
        id = (id + (uint32_t)P_COUNT + (uint32_t)(s > 0 ? 1 : -1)) % P_COUNT;
    } while (guard-- && !lock_par_ok(t, id));
    ed.lock_par = (uint8_t)id;
}

/* ported from ui_layers.c:266 steps_held_clear: OCT- with step keys held (the Next: DELETE tapped), their nudge,
 * locks and fill condition go */
static void steps_held_clear(void)
{
    track_t *t = TSEL;
    uint32_t idx, n = 0;
    layer_undo_mark(t);
    ed.step_pend_off &= ~ed.step_held;
    fm1_irq_off();
    for (idx = 0; idx < NSTEP; idx++) {
        if (!((ed.step_held >> idx) & 1u) || idx >= trk_len(t))
            continue;
        n += step_locked(t, idx) || step_fill(t, idx);
        lock_del(t, idx, P_COUNT);
        t->micro[idx] = 0;
        step_fill_set(t, idx, FC_NORM);
    }
    fm1_irq_on();
    edit_msg(n ? "NUDGE, LOCKS, FILL CLEARED" : "NO NUDGE, LOCK OR FILL");
}

/* ported from ui_layers.c:287 steps_held_fill: OCT+ with step keys held, their fill condition, round: normal -> fill
 * only -> no fill (the first one next). The Next: ADD goes round by its sign (back as well), SET takes v. */
static void steps_held_fill(int set, int32_t s)
{
    track_t *t = TSEL;
    static const char *const MSG[3] = {"FILL: NORMAL", "FILL ONLY", "NO FILL"};
    uint32_t idx, v = 0, first = 1;
    layer_undo_mark(t);
    ed.step_pend_off &= ~ed.step_held;
    fm1_irq_off();
    for (idx = 0; idx < NSTEP; idx++) {
        if (!((ed.step_held >> idx) & 1u) || idx >= trk_len(t))
            continue;
        if (first)
            v = set ? (uint32_t)s : (step_fill(t, idx) + (s > 0 ? 1u : 2u)) % 3u;
        first = 0;
        step_fill_set(t, idx, v);
    }
    fm1_irq_on();
    edit_msg(MSG[v % 3u]);
}

/* SLC_STEP: a step key of the SEQ layer (ui_layers.c:330 layer_key, LY_STEP), up to ED_HELD_MAX held */
int edit_step(uint32_t idx, uint32_t down)
{
    const track_t *t = TSEL;
    uint64_t bit;
    if (idx >= NSTEP || down > 1u)
        return -1;
    bit = 1ull << idx;
    if (idx >= trk_len(t) && !(down == 0u && (ed.step_held & bit)))
        return -1;                                      /* (a held step past a length made shorter still goes up) */
    if (ed.view != SLV_STEPS)
        return 0;
    if (!down) {
        ed.step_held &= ~bit;
        step_up(idx);
        return 0;
    }
    if ((ed.step_held & bit) || ed_held_n() >= ED_HELD_MAX)
        return 0;                                       /* (held already, or a fifth key) */
    ed.step_held |= bit;
    step_down(idx);
    return 0;
}

/* SLC_EDIT on the SEQ layer: layer_knobs (ui_layers.c:480) LY_STEP, the knobs and PRESETS, ALGORITHM, OCT- / OCT+
 * with steps held, each a field. SET takes a value in range (else -1); ADD 0 changes nothing. */
static int ed_seq_field(uint32_t field, uint32_t mode, int32_t v)
{
    track_t *t = TSEL;
    int set = mode == SLC_MODE_SET, drum = is_drum(t);
    int32_t lo = 0, hi = 0;
    if (field != SLE_PEN && !ed.step_held)
        return -1;
    switch (field) {
    case SLE_PEN:
    case SLE_H_NOTE:  hi = drum ? DRUM_LANES - 1 : 127; break;
    case SLE_H_VEL:   lo = drum ? 0 : 1; hi = drum ? 3 : 127; break;
    case SLE_H_RAT:   hi = 3; break;
    case SLE_H_NUDGE: lo = MICRO_MIN; hi = MICRO_MAX; break;
    case SLE_H_LOCKPAR:
        if (set && !lock_par_ok(t, (uint32_t)v))
            return -1;
        lo = hi = v;
        break;
    case SLE_H_LOCKVAL:
        lo = lock_desc(t, ed.lock_par % P_COUNT)->min;
        hi = lock_desc(t, ed.lock_par % P_COUNT)->max;
        break;
    case SLE_H_FILL:  hi = 2; break;
    case SLE_H_CLEAR: steps_held_clear(); return 0;
    default:          return -1;
    }
    if (set ? v < lo || v > hi : !v)
        return set ? -1 : 0;
    switch (field) {
    case SLE_PEN:                                       /* KNOB 1, no step held */
        if (drum) {
            pen_lane_move(set, v);
        } else {
            pen_note[0] = (uint8_t)clamp(set ? v : pen_note[0] + v, 0, 127);
            pen_n = 1;
        }
        break;
    case SLE_H_NOTE:                                    /* KNOB 1 with steps held (drums: SOUND, the pen lane) */
        if (drum)
            pen_lane_move(set, v);
        else
            steps_held_edit(0, set, v);
        break;
    case SLE_H_VEL:   steps_held_edit(1, set, v); break;
    case SLE_H_RAT:   steps_held_edit(2, set, v); break;
    case SLE_H_NUDGE: steps_held_edit(3, set, v); break;
    case SLE_H_LOCKVAL: steps_held_edit(4, set, v); break;
    case SLE_H_LOCKPAR:                                 /* ALGORITHM: a lockable parameter a unit */
        if (set) {
            ed.lock_par = (uint8_t)v;
        } else {                                        /* (|v| walks, at most one round: bounded work) */
            uint32_t n = (uint32_t)(v < 0 ? -v : v), c = 0, id;
            for (id = 0; id < P_COUNT; id++)
                c += (uint32_t)lock_par_ok(t, id);
            if (c && n > c)
                n = (n - 1u) % c + 1u;                  /* (a round of c walks comes back; the first one lands on one) */
            while (c && n--)
                lock_par_step(v);
        }
        break;
    case SLE_H_FILL:  steps_held_fill(set, v); break;
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------------- notes --- */
/* SEQ > NOTES (SLOOP 2.7.2, ui.c "SEQ > NOTES"): the synth tracks' note editor. The note under edit is step ed.cursor,
 * note ed.note_k of its chord. The FM-1's knobs (NOTE, PITCH, LEN, FORCE) and its sheet (OCT+ held: SLIDE, NUDGE,
 * FILL, MOVE, COPY, DELETE) come as SLC_EDIT fields; the Next shows the sheet always, so the field names the row (no
 * ui.sheet). The zoom (PRESETS) is the app's own. */

/* ported from ui.c:195 note_len: a NOTE step's length, the step and the TIEs after it (inside LEN, no wrap) */
static uint32_t note_len(const track_t *t, uint32_t i)
{
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP), n = 1;
    while (i + n < len && t->step[i + n].time == ST_TIE)
        n++;
    return n;
}

/* ported from ui.c:202 note_set_len: longer, the steps after it become clean TIEs (up to the next step holding notes,
 * and LEN); shorter, its last TIEs become RESTs (one holding notes keeps them). Returns the length it got */
static uint32_t note_set_len(track_t *t, uint32_t i, uint32_t want)
{
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP), n = note_len(t, i);
    for (; n > want && n > 1u; n--) {
        if (!t->step[i + n - 1u].n)
            memset(&t->step[i + n - 1u], 0, sizeof(step_t));
        t->step[i + n - 1u].time = ST_REST;
    }
    for (; n < want && i + n < len && !t->step[i + n].n; n++) {
        memset(&t->step[i + n], 0, sizeof(step_t));
        t->step[i + n].time = ST_TIE;
    }
    return n;
}

/* ported from ui.c:222 note_span: LEN, the steps step i's notes sound (2.8.3: under later notes too, seq.c span_len) */
static uint32_t note_span(const track_t *t, uint32_t i)
{
    uint8_t s[4];
    uint32_t ns;
    if (!step_on(&t->step[i]) || !(ns = span_notes(&t->step[i], s)))
        return note_len(t, i);
    return span_len(t, i, s, ns);
}

/* ported from ui.c:230 note_span_set (seq.c span_set; span_why: why it stopped short) */
static uint32_t note_span_set(track_t *t, uint32_t i, uint32_t want)
{
    uint8_t s[4];
    uint32_t ns;
    span_why = 3;
    if (!step_on(&t->step[i]) || !(ns = span_notes(&t->step[i], s)))
        return note_set_len(t, i, want);
    return span_set(t, i, s, ns, want);
}

/* ported from ui.c:289 cursor_set: wraps inside the pattern length, a step entry ends (ui.bank: the FM-1 page) */
static void cursor_set(int32_t c)
{
    int32_t len = TSEL->p[P_SLEN] > 0 ? TSEL->p[P_SLEN] : 1;
    ed.cursor = (uint8_t)((c % len + len) % len);
    ed.entry_open = 0;
    ed.note_k = 0;
}

/* ported from ui.c:298 cursor_fix: LEN got shorter, onto the last step (SLOOP runs it every frame; here before each
 * NOTES op, note entered and state written) */
static void cursor_fix(void)
{
    if (ed.cursor >= (uint32_t)TSEL->p[P_SLEN])
        cursor_set(TSEL->p[P_SLEN] - 1);
    if (ed.note_k && ed.note_k >= TSEL->step[ed.cursor % NSTEP].n)
        ed.note_k = (uint8_t)(TSEL->step[ed.cursor % NSTEP].n ? TSEL->step[ed.cursor % NSTEP].n - 1u : 0u);
}

/* ported from ui.c:317 note_walk: KNOB 1, the notes (a chord's one by one) and the empty steps; the TIEs belong to the
 * note before them */
static void note_walk(int32_t dir)
{
    track_t *t = TSEL;
    uint32_t len = trk_len(t), i = ed.cursor % len, guard = len;
    const step_t *st = &t->step[i];
    if (dir > 0 && step_on(st) && ed.note_k + 1u < st->n) {
        ed.note_k++;
        return;
    }
    if (dir < 0 && step_on(st) && ed.note_k) {
        ed.note_k--;
        return;
    }
    do
        i = dir > 0 ? (i + 1u) % len : (i + len - 1u) % len;
    while (--guard && t->step[i].time == ST_TIE);
    cursor_set((int32_t)i);
    if (dir < 0 && step_on(&t->step[i]))
        ed.note_k = (uint8_t)(t->step[i].n - 1u);      /* (back: the chord's last note) */
}

/* ported from ui.c:313 F_LVL, ui.c:337 note_force and ui.c:344 note_force_set: 0 GHOST .. 3 HARD, 4 ACC (the step's
 * accent) */
static const uint8_t F_LVL[4] = {LV_GHOST, LV_SOFT, LV_NORM, LV_HARD};
static uint32_t note_force(const step_t *st, uint32_t k)
{
    uint32_t l = (st->lvl >> (2u * k)) & 3u;
    if (st->flags & SF_ACCENT)
        return 4u;
    return l == LV_GHOST ? 0u : l == LV_SOFT ? 1u : l == LV_HARD ? 3u : 2u;
}
static void note_force_set(step_t *st, uint32_t k, uint32_t f)
{
    uint32_t sh = 2u * k;
    st->lvl = (uint8_t)((st->lvl & ~(3u << sh)) | (uint32_t)F_LVL[f > 3u ? 3u : f] << sh);
    st->flags = (uint8_t)((st->flags & ~SF_ACCENT) | (f == 4u ? SF_ACCENT : 0u));
}

/* ported from ui.c:350 drop2: a 2-bit field per note, note k's taken out */
static uint8_t drop2(uint32_t v, uint32_t k)
{
    return (uint8_t)((v & ((1u << (2u * k)) - 1u)) | ((v >> (2u * k + 2u)) << (2u * k)));
}

/* ported from ui.c:354 note_del_one: note k out of a chord's step */
static void note_del_one(step_t *st, uint32_t k)
{
    uint32_t j, c;
    for (j = k; j + 1u < st->n; j++)
        st->note[j] = st->note[j + 1u];
    st->lvl = drop2(st->lvl, k);
    st->rat = drop2(st->rat, k);
    c = (st->flags & SF_CONT_ALL) / SF_CONT0;
    c = (c & ((1u << k) - 1u)) | ((c >> (k + 1u)) << k);
    st->flags = (uint8_t)((st->flags & ~SF_CONT_ALL) | c * SF_CONT0);
    st->n--;
}

/* ported from ui.c:366 note_del: one note of a chord; the last one, the step (its TIEs RESTs) */
static void note_del(track_t *t, uint32_t i, uint32_t k)
{
    step_t *st = &t->step[i];
    if (!step_on(st))
        return;
    if (st->n <= 1u) {
        note_span_set(t, i, 1);
        step_clear(st);
        return;
    }
    {   /* (2.8.3) one note of a chord: the chord back to one step, then the others as long again */
        uint32_t w = note_span(t, i);
        if (w > 1u && w != note_len(t, i)) {
            note_span_set(t, i, 1);
            note_del_one(st, k);
            note_span_set(t, i, w);
            return;
        }
    }
    note_del_one(st, k);                                /* (ui.c:384-391, the same lines as note_del_one) */
}

/* ported from ui.c:395 step_free: nothing there, no note, no TIE */
static int step_free(const track_t *t, uint32_t i)
{
    return !step_on(&t->step[i]) && t->step[i].time != ST_TIE;
}

/* ported from ui.c:401 note_shift: a note (its step, TIEs, nudge, fill, locks) one step on or back (copy: to just after
 * it, the original stays); the steps it goes to must be free, inside the pattern. Returns where it is now, or -1 */
static int32_t note_shift(track_t *t, uint32_t i, int32_t dir, int copy)
{
    uint32_t len = trk_len(t), n = note_len(t, i), j, to;
    if (!step_on(&t->step[i]) || note_span(t, i) != n)
        return -1;
    to = copy ? i + n : dir > 0 ? i + 1u : i - 1u;
    if ((!copy && dir < 0 && i == 0u) || to + n > len)
        return -1;
    for (j = 0; j < n; j++)
        if ((to + j < i || to + j >= i + n) && !step_free(t, to + j))
            return -1;
    fm1_irq_off();
    if (copy) {
        for (j = 0; j < n; j++)
            t->step[to + j] = t->step[i + j];
    } else if (dir > 0) {
        for (j = n; j > 0; j--)
            t->step[i + j] = t->step[i + j - 1u];
        step_clear(&t->step[i]);
    } else {
        for (j = 0; j < n; j++)
            t->step[i - 1u + j] = t->step[i + j];
        step_clear(&t->step[i + n - 1u]);
    }
    t->micro[to] = t->micro[i];
    step_fill_set(t, to, step_fill(t, i));
    for (j = 0; j < NLOCK; j++)
        if (t->lock[j].step == i) {
            if (!copy)
                t->lock[j].step = (uint8_t)to;
            else {
                int k = lock_find(t, to, t->lock[j].param, 1);
                if (k >= 0) {
                    t->lock[k].step = (uint8_t)to;
                    t->lock[k].param = t->lock[j].param;
                    t->lock[k].val = t->lock[j].val;
                }
            }
        }
    if (!copy) {
        t->micro[i] = 0;
        step_fill_set(t, i, FC_NORM);
    }
    fm1_irq_on();
    return (int32_t)to;
}

/* ported from ui_input.c:324 note_mark: one undo per note edited (its pitch, length, force, sheet) */
static void note_mark(void)
{
    static uint32_t sess, at = 0xFFFFu;
    uint32_t here = ed.cursor | (uint32_t)song.sel << 8;
    if (here != at || !undo.valid || undo.undone || undo.sess != sess) {
        sess = (undo_sess += 4u) | 3u;
        at = here;
    }
    undo_mark(TSEL, sess);
}

/* ported from ui_input.c:340 note_sheet_knob, KNOB 2 on a row of the sheet (SLIDE, NUDGE, FILL, MOVE: rows 0..3; KNOB 1
 * picking the row is the app's). SET (the Next): SLIDE 0/1, the nudge, the fill condition; MOVE comes as -1 or 1.
 * sync_reload is the FM-1 editor's. */
static void note_sheet_knob(uint32_t row, int set, int32_t steps)
{
    track_t *t = TSEL;
    step_t *st = &t->step[ed.cursor];
    note_mark();
    switch (row) {
    case 0:
        st->flags = (uint8_t)((set ? steps != 0 : steps > 0) ? st->flags | SF_SLIDE : st->flags & ~SF_SLIDE);
        break;
    case 1:
        t->micro[ed.cursor] = (int8_t)clamp(set ? steps : t->micro[ed.cursor] + steps, MICRO_MIN, MICRO_MAX);
        break;
    case 2:
        step_fill_set(t, ed.cursor, set ? (uint32_t)steps
                                        : (uint32_t)clamp((int32_t)step_fill(t, ed.cursor) % 3 + (steps > 0 ? 1 : -1),
                                                          0, 2));
        break;
    case 3: {
        int32_t n = steps;
        while (n) {
            int32_t to = note_shift(t, ed.cursor, n, 0), k = ed.note_k;
            if (to < 0) {
                edit_msg(step_on(st) ? "NO ROOM" : "NO NOTE");
                break;
            }
            cursor_set(to);
            ed.note_k = (uint8_t)k;
            n += n > 0 ? -1 : 1;
        }
        break;
    }
    default:
        break;
    }
}

/* ported from ui_input.c:382 note_sheet_do, OCT+ tapped on the sheet row COPY: the note copied just after it, the
 * cursor on the copy (SLOOP then frames MOVE, ui.sheet = 4: the app's frame here). SLIDE's toggle there is
 * SLE_N_SLIDE; DELETE is ed_note_delete. */
static void note_sheet_copy(void)
{
    track_t *t = TSEL;
    int32_t to, k = ed.note_k;
    note_mark();
    to = note_shift(t, ed.cursor, 1, 1);
    if (to < 0) {
        edit_msg(step_on(&t->step[ed.cursor]) ? "NO ROOM" : "NO NOTE");
        return;
    }
    cursor_set(to);
    ed.note_k = (uint8_t)k;
    edit_msg("COPIED");
}

/* ported from ui_input.c:795 layer_tap (LY_ERASE on the NOTES page): EDIT tapped deletes the note under edit (a
 * chord's others stay), its own undo. The Next: DELETE tapped, and the sheet's DELETE (ui_input.c:399 note_sheet_do
 * row 5 does the same with note_mark; this one says NO NOTE, and keeps the delete one undo of its own, so a DELETE held
 * brings the note back before its clear) */
static void ed_note_delete(void)
{
    undo_mark(TSEL, (undo_sess += 4u) | 3u);
    if (!step_on(&TSEL->step[ed.cursor])) {
        edit_msg("NO NOTE");
        return;
    }
    note_del(TSEL, ed.cursor, ed.note_k);
    cursor_fix();
    edit_msg("NOTE DELETED");
}

/* ported from ui_input.c:408 step_edit, the NOTES page's knobs: 0 NOTE (the cursor), 1 PITCH, 2 LEN, 3 FORCE. SET
 * (the Next): the cursor on a step, the pitch (an empty step: that note), the length, the force. */
#define ED_WALK_MAX (4u * NSTEP)                        /* (an ADD walks at most every note once: 4 a step) */
static void step_edit(uint32_t slot, int set, int32_t steps)
{
    track_t *t = TSEL;
    step_t *st = &t->step[ed.cursor];
    uint32_t k = ed.note_k;
    switch (slot) {
    case 0:                                             /* NOTE: the notes, a chord's one by one, and the empty steps */
        if (set) {
            cursor_set(steps);
            break;
        }
        steps = clamp(steps, -(int32_t)ED_WALK_MAX, (int32_t)ED_WALK_MAX);
        for (; steps > 0; steps--)
            note_walk(1);
        for (; steps < 0; steps++)
            note_walk(-1);
        break;
    case 1:                                             /* PITCH: the note's; an empty step gets your last note */
        note_mark();
        if (!step_on(st)) {
            memset(st, 0, sizeof *st);
            st->note[0] = set ? (uint8_t)steps : last_note;
            st->n = 1;
            st->time = ST_NOTE;
            ed.note_k = 0;
            break;
        }
        st->note[k] = (uint8_t)clamp(set ? steps : st->note[k] + steps, 1, 127);
        st->flags &= (uint8_t)~SF_CONT(k);              /* (2.7: a new pitch starts here, not held over from before) */
        last_note = st->note[k];
        break;
    case 2:                                             /* LEN: the note and the TIEs after it (2.8.3: under later notes) */
        if (step_on(st)) {
            uint32_t was = note_span(t, ed.cursor), n, want;
            want = set ? (uint32_t)steps : (uint32_t)clamp((int32_t)was + steps, 1, NSTEP);
            note_mark();
            fm1_irq_off();
            n = note_span_set(t, ed.cursor, want);
            fm1_irq_on();
            if (want > was && n == was)                 /* (SLOOP: steps > 0 && n == was) */
                edit_msg(ed.cursor + n >= (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP) ? "END OF PATTERN"
                         : span_why == 2u ? "MONO: SET VOICE POLY" : span_why == 1u ? "STEP FULL: 4 NOTES" : "NOTE AHEAD");
        }
        break;
    default:                                            /* FORCE: GHOST SOFT NORM HARD, ACC (the step's accent) */
        if (step_on(st)) {
            note_mark();
            note_force_set(st, k, set ? (uint32_t)steps
                                      : (uint32_t)clamp((int32_t)note_force(st, k) + (steps > 0 ? 1 : -1), 0, 4));
        }
        break;
    }
}

/* SLC_EDIT on SEQ > NOTES (synth tracks; the drum track has its grid: -1). SET takes a value in range (else -1), MOVE
 * -1 or 1; ADD 0 changes nothing. Off the NOTES screen a field changes nothing (a stale op of a screen gone). */
static int ed_notes_field(uint32_t field, uint32_t mode, int32_t v)
{
    const track_t *t = TSEL;
    int set = mode == SLC_MODE_SET;
    int32_t lo = 0, hi = 0;
    if (is_drum(t))
        return -1;
    switch (field) {
    case SLE_N_CURSOR: hi = (int32_t)trk_len(t) - 1; break;
    case SLE_N_PITCH:  lo = 1; hi = 127; break;
    case SLE_N_LEN:    lo = 1; hi = NSTEP; break;
    case SLE_N_FORCE:  hi = 4; break;
    case SLE_N_SLIDE:  hi = 1; break;
    case SLE_N_NUDGE:  lo = MICRO_MIN; hi = MICRO_MAX; break;
    case SLE_N_FILL:   hi = 2; break;
    case SLE_N_MOVE:
        if (v != 1 && v != -1)
            return -1;
        break;
    default:                                            /* COPY, DELETE: the value is ignored */
        break;
    }
    if (set && field < SLE_N_MOVE && (v < lo || v > hi))
        return -1;
    if (ed.view != SLV_NOTES || (!set && !v && field < SLE_N_MOVE))
        return 0;
    cursor_fix();
    switch (field) {
    case SLE_N_CURSOR: step_edit(0, set, v); break;
    case SLE_N_PITCH:  step_edit(1, set, v); break;
    case SLE_N_LEN:    step_edit(2, set, v); break;
    case SLE_N_FORCE:  step_edit(3, set, v); break;
    case SLE_N_SLIDE:  note_sheet_knob(0, set, v); break;
    case SLE_N_NUDGE:  note_sheet_knob(1, set, v); break;
    case SLE_N_FILL:   note_sheet_knob(2, set, v); break;
    case SLE_N_MOVE:   note_sheet_knob(3, 0, v); break;
    case SLE_N_COPY:   note_sheet_copy(); break;
    default:           ed_note_delete(); break;
    }
    return 0;
}

/* ported from ui_input.c:704 seq_entry, the step entry, acid style: the notes played together on the selected track
 * (POLY up to 4, MONO the last one, chord mode the chord) become the cursor step; letting all go moves on (HOME's
 * STEP ADVANCE ON; OFF, the cursor stays). Not while recording or armed: the notes record live then.
 * The Next keys come through the key path (sloop_keys.c): ed_entry_key takes each key as it goes down, as seq_entry
 * takes the keys pressed. ed_entry takes the notes of core_note (the demo, the tests) one by one, as midi_entry
 * (ui_input.c:627) takes a MIDI keyboard; ed.ent_held is its mi_held. All let go: no key down (fm1_in.notes) and no
 * note held (ed.ent_held). */
static int ed_entry_on(const track_t *t)
{
    return ed.view == SLV_NOTES && t == TSEL && !is_drum(t) && !song.rec && !rec_wait && !ft_on;
}
static step_t *ed_entry_step(track_t *t)                /* the cursor step, emptied as the entry opens on it */
{
    step_t *st;
    cursor_fix();
    st = &t->step[ed.cursor];
    if (!ed.entry_open) {
        ed.entry_open = 1;
        undo_mark(t, (undo_sess += 4u) | 3u);
        st->n = 0;
        st->lvl = st->rat = 0;
        st->flags &= (uint8_t)~(SF_CONT_ALL | SF_LEG);  /* (2.7: step entry: the step's own notes only) */
        st->time = ST_NOTE;
    }
    return st;
}
/* note into the step; in chord mode the m notes of c, the chord as it sounds */
static void ed_entry_put(const track_t *t, step_t *st, uint32_t note, const uint8_t *c, uint32_t m)
{
    uint32_t j;
    if (t->p[P_CHORD] && !t->p[P_VOICE]) {
        for (j = 0; j < m && st->n < 4u; j++)
            st->note[st->n++] = c[j];
    } else if (t->p[P_VOICE]) {
        st->note[0] = (uint8_t)note;
        st->n = 1;
    } else if (st->n < 4u) {
        st->note[st->n++] = (uint8_t)note;
    }
    last_note = (uint8_t)note;
    edit_changed();
}
/* ui_input.c:747: all let go, the cursor moves on; STEP ADVANCE OFF, it stays and the next notes write the step
 * again (a chord tried again) */
static void ed_entry_let_go(void)
{
    if (ed.entry_open && !fm1_in.notes && !(ed.ent_held[0] | ed.ent_held[1] | ed.ent_held[2] | ed.ent_held[3])) {
        if (ed_step_adv_off)
            ed.entry_open = 0;
        else
            cursor_set(ed.cursor + 1);
    }
}
/* a note of core_note; in chord mode its chord is built here (seq.c chord_notes) */
static void ed_entry(uint32_t k, uint32_t note, uint32_t on)
{
    uint8_t c[4];
    track_t *t;
    if (k >= NTRK || note > 127u)
        return;
    if (!on) {
        ed.ent_held[note >> 5] &= ~(1u << (note & 31u));
        ed_entry_let_go();
        return;
    }
    t = &trk[k];
    if (!ed_entry_on(t))
        return;
    ed.ent_held[note >> 5] |= 1u << (note & 31u);
    ed_entry_put(t, ed_entry_step(t), note, c, t->p[P_CHORD] && !t->p[P_VOICE] ? chord_notes(t, note, c) : 0u);
}
/* key k just went down (seq.c key_down): its note (kb_root, kb_map when it went down), in chord mode the chord as it
 * sounds (kb_nt: CHORD+, VLEAD), as seq_entry takes it (ui_input.c:731). A key that plays nothing (silent under
 * WHITE, a CHORD+ modifier) writes nothing. */
static void ed_entry_key(uint32_t k)
{
    track_t *t = &trk[kb_trk[k] % NTRK];
    if (kb_kind[k] != KS_NOTE || !kb_n[k] || !ed_entry_on(t))
        return;
    ed_entry_put(t, ed_entry_step(t), kb_root[k], kb_nt[k], kb_n[k] > 4u ? 4u : kb_n[k]);
}

/* ---------------------------------------------------------------------------------------------------- drums --- */
/* DRUMS (SLOOP 2.7, ui_studio.c "DRUMS"): the drum track as one screen, its groups GRID, KIT and SOUND (drum_page, the
 * app sends it as the SLC_VIEW group). The sound picked everywhere is the pen lane (ui_studio.c:10: drum_lane is
 * pen_lane); the grid cursor is ed.dcursor. The GRID knobs (SOUND, STEP, HIT, LEVEL), its sheet (OCT+ held: RATCHET,
 * NUDGE, FILL, MOVE, COPY, DELETE) and SOUND's TUNE and DECAY come as SLC_EDIT fields; the Next shows the sheet always,
 * so the field names the row (no ui.sheet). KIT's knobs are SLC_SOUND, SLC_GLOBAL and SLC_PARAM. On the FM-1 a GRID
 * edit with no layer held is one undo a frame (ui_input.c:920 ui.step_sess = 0 each frame no layer is held): here each
 * op is one undo. sync_reload is the FM-1 editor's. HOME's DRUM PREVIEW ON: the sound picked (drum_hear) and the step
 * the cursor lands on (audition_step) are heard. */

/* ported from ui_studio.c:324 LV_NAME, by LV_* */
static const char *const LV_NAME[4] = {"norm", "ghost", "soft", "hard"};

/* ported from ui_studio.c:370 (drum_screen_draw): the cursor inside the length (SLOOP runs it every frame; here before
 * each DRUMS op and state written) */
static void dcursor_fix(void)
{
    uint32_t len = trk_len(TDRUM);
    if (ed.dcursor >= len)
        ed.dcursor = (uint8_t)(len - 1u);
}

/* ported from ui_studio.c:519 grid_key: a GRID key, its step (the Next sends the step itself: no page, no black key):
 * the pen lane on (NORM) or off; an empty step keeps no lock, no nudge, no condition. The cursor follows. */
static void grid_key(uint32_t idx)
{
    dstep_t *st = &TDRUM->dstep[idx];
    ed.dcursor = (uint8_t)idx;
    if (song.playing && arrangement_enabled) {
        edit_msg("STOP THE SONG FIRST");
        return;
    }
    undo_mark(TDRUM, (undo_sess += 4u) | 3u);
    fm1_irq_off();
    if (dstep_has(st, pen_lane)) {
        dstep_clr(st, pen_lane);
        if (!dstep_mask(st)) {
            lock_del(TDRUM, idx, P_COUNT);
            TDRUM->micro[idx] = 0;
            step_fill_set(TDRUM, idx, FC_NORM);
        }
    } else {
        dstep_set(st, pen_lane, LV_NORM, 0);
        TDRUM->seq_active = 1;
    }
    fm1_irq_on();
}

/* SLC_GRID: only on DRUMS with GRID shown and the drum track selected (ui_studio.c:516 grid_keys_on), in its length */
int edit_grid(uint32_t idx)
{
    if (ed.view != SLV_DRUMS || ed.group != SLV_D_GRID || song.sel != TRK_DRUM || idx >= trk_len(TDRUM))
        return -1;
    grid_key(idx);
    return 0;
}

/* ported from ui_studio.c:697-722 (drum_screen_input, GRID, no sheet): KNOB 1 SOUND (the pen lane), 2 STEP (the
 * cursor), 3 HIT (a plus sets it at NORM, a minus clears it), 4 LEVEL (one level a turn). SET (the Next): the lane,
 * the step, HIT 1 / 0, the level rank. */
static void drum_grid_knob(uint32_t k, int set, int32_t s)
{
    dstep_t *st = &TDRUM->dstep[ed.dcursor];
    if (k == 0u) {
        pen_lane_move(set, s);
        return;
    }
    if (k == 1u) {                              /* the step: what it holds, heard (ui_studio.c:706) */
        uint8_t c = (uint8_t)clamp(set ? s : ed.dcursor + s, 0, (int32_t)trk_len(TDRUM) - 1);
        if (c != ed.dcursor && ed_drum_preview)
            audition_step(&TDRUM->dstep[c]);
        ed.dcursor = c;
        return;
    }
    if (song.playing && arrangement_enabled) {
        edit_msg("STOP THE SONG FIRST");
        return;
    }
    undo_mark(TDRUM, (undo_sess += 4u) | 3u);
    fm1_irq_off();
    if (k == 2u) {
        if (set ? s != 0 : s > 0)
            dstep_set(st, pen_lane, LV_NORM, 0);
        else
            dstep_clr(st, pen_lane);
    } else if (dstep_has(st, pen_lane)) {
        uint32_t r = (uint32_t)(set ? s : clamp((int32_t)lvl_rank(dstep_lvl(st, pen_lane)) + (s > 0 ? 1 : -1), 0, 3));
        dstep_set(st, pen_lane, LV_UP[r & 3u], dstep_rat(st, pen_lane));
    }
    fm1_irq_on();
}

/* ported from ui_studio.c:723-737 (drum_screen_input, SOUND): KNOB 2 TUNE, KNOB 3 DECAY of the pen lane; the next hit
 * has them, heard at once when stopped. KNOB 1 is drum_grid_knob 0, KNOB 4 (the drums level) SLC_GLOBAL. */
static void drum_sound_knob(int decay, int set, int32_t s)
{
    int8_t *p = decay ? &drum_dec[pen_lane % DRUM_LANES] : &drum_tune[pen_lane % DRUM_LANES];
    int32_t lo = decay ? DRUM_DEC_MIN : DRUM_TUNE_MIN, hi = decay ? DRUM_DEC_MAX : DRUM_TUNE_MAX;
    int8_t nv = (int8_t)clamp(set ? s : *p + s, lo, hi);
    if (nv != *p) {
        *p = nv;
        if (!song.playing)
            audition_lane(pen_lane);
    }
}

/* ported from ui_studio.c:558 drum_hit_shift: the hit a step on or back (copy: to the next step); 0 when no room */
static int drum_hit_shift(int32_t dir, int copy)
{
    uint32_t len = trk_len(TDRUM), to = (uint32_t)((int32_t)ed.dcursor + (copy ? 1 : dir));
    dstep_t *st = &TDRUM->dstep[ed.dcursor];
    if (!dstep_has(st, pen_lane) || (!copy && dir < 0 && !ed.dcursor) || to >= len ||
        dstep_has(&TDRUM->dstep[to], pen_lane))
        return 0;
    fm1_irq_off();
    dstep_set(&TDRUM->dstep[to], pen_lane, dstep_lvl(st, pen_lane), dstep_rat(st, pen_lane));
    if (!copy)
        dstep_clr(st, pen_lane);
    fm1_irq_on();
    ed.dcursor = (uint8_t)to;
    return 1;
}

/* ported from ui_studio.c:573 drum_sheet_knob, KNOB 2 on a row of the sheet: 0 RATCHET, 1 NUDGE, 2 FILL, 3 MOVE (KNOB 1
 * picking the row is the app's). SET (the Next): the ratchet, the nudge, the fill condition; MOVE comes as -1 or 1. */
static void drum_sheet_knob(uint32_t row, int set, int32_t s)
{
    dstep_t *st = &TDRUM->dstep[ed.dcursor];
    undo_mark(TDRUM, (undo_sess += 4u) | 3u);
    fm1_irq_off();
    if (row == 0u && dstep_has(st, pen_lane))
        dstep_set(st, pen_lane, dstep_lvl(st, pen_lane),
                  (uint32_t)clamp(set ? s : (int32_t)dstep_rat(st, pen_lane) + s, 0, 3));
    else if (row == 1u)
        TDRUM->micro[ed.dcursor] = (int8_t)clamp(set ? s : TDRUM->micro[ed.dcursor] + s, MICRO_MIN, MICRO_MAX);
    else if (row == 2u)
        step_fill_set(TDRUM, ed.dcursor, set ? (uint32_t)s
                                             : (uint32_t)clamp((int32_t)step_fill(TDRUM, ed.dcursor) % 3 + (s > 0 ? 1 : -1),
                                                               0, 2));
    fm1_irq_on();
    if (row == 3u)
        for (; s; s += s > 0 ? -1 : 1)
            if (!drum_hit_shift(s > 0 ? 1 : -1, 0)) {
                edit_msg(dstep_has(&TDRUM->dstep[ed.dcursor], pen_lane) ? "NO ROOM" : "NO HIT");
                break;
            }
}

/* ported from ui_studio.c:601 drum_sheet_do, OCT+ tapped on the sheet: row COPY (the hit to the next step, the cursor
 * on it; SLOOP then frames MOVE, ui.sheet = 4: the app's frame here) or row DELETE (the hit goes; ui.sheet = 0 closes
 * the FM-1 sheet) */
static void drum_sheet_do(int del)
{
    undo_mark(TDRUM, (undo_sess += 4u) | 3u);
    if (!del) {
        if (drum_hit_shift(1, 1))
            edit_msg("COPIED");
        else
            edit_msg(dstep_has(&TDRUM->dstep[ed.dcursor], pen_lane) ? "NO ROOM" : "NO HIT");
    } else {
        fm1_irq_off();
        dstep_clr(&TDRUM->dstep[ed.dcursor], pen_lane);
        fm1_irq_on();
        edit_msg("HIT DELETED");
    }
}

/* SLC_EDIT on DRUMS (the drum track; a synth track: -1). SET takes a value in range (else -1), MOVE -1 or 1; ADD 0
 * changes nothing. Off the DRUMS screen a field changes nothing (a stale op of a screen gone). The group is the app's
 * frame: SLOOP's knobs act on the group shown, and the Next names the knob by its field. */
static int ed_drum_field(uint32_t field, uint32_t mode, int32_t v)
{
    int set = mode == SLC_MODE_SET;
    int32_t lo = 0, hi = 0;
    if (!is_drum(TSEL))
        return -1;
    switch (field) {
    case SLE_D_SOUND: hi = DRUM_LANES - 1; break;
    case SLE_D_STEP:  hi = (int32_t)trk_len(TDRUM) - 1; break;
    case SLE_D_HIT:   hi = 1; break;
    case SLE_D_LEVEL: hi = 3; break;
    case SLE_D_TUNE:  lo = DRUM_TUNE_MIN; hi = DRUM_TUNE_MAX; break;
    case SLE_D_DECAY: lo = DRUM_DEC_MIN; hi = DRUM_DEC_MAX; break;
    case SLE_D_RAT:   hi = 3; break;
    case SLE_D_NUDGE: lo = MICRO_MIN; hi = MICRO_MAX; break;
    case SLE_D_FILL:  hi = 2; break;
    case SLE_D_MOVE:
        if (v != 1 && v != -1)
            return -1;
        break;
    default:                                            /* COPY, DELETE: the value is ignored */
        break;
    }
    if (set && field < SLE_D_MOVE && (v < lo || v > hi))
        return -1;
    if (ed.view != SLV_DRUMS || (!set && !v && field < SLE_D_MOVE))
        return 0;
    dcursor_fix();
    switch (field) {
    case SLE_D_SOUND: drum_grid_knob(0, set, v); break;
    case SLE_D_STEP:  drum_grid_knob(1, set, v); break;
    case SLE_D_HIT:   drum_grid_knob(2, set, v); break;
    case SLE_D_LEVEL: drum_grid_knob(3, set, v); break;
    case SLE_D_TUNE:  drum_sound_knob(0, set, v); break;
    case SLE_D_DECAY: drum_sound_knob(1, set, v); break;
    case SLE_D_RAT:   drum_sheet_knob(0, set, v); break;
    case SLE_D_NUDGE: drum_sheet_knob(1, set, v); break;
    case SLE_D_FILL:  drum_sheet_knob(2, set, v); break;
    case SLE_D_MOVE:  drum_sheet_knob(3, 0, v); break;
    case SLE_D_COPY:  drum_sheet_do(0); break;
    default:          drum_sheet_do(1); break;
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------------- erase --- */
/* The ERASE layer (EDIT held, seq.c "erase"): a key held takes its note (synth; in chord mode every note of its chord)
 * or sound (drums) out of the selected pattern, stopped from every step, playing from the step playing and each step
 * the sequencer enters while it is held (seq.c:2860, MPC style). The keys are key events with the ERASE layer
 * (sloop_keys.c: seq.c key_down LY_ERASE keeps them in er_notes / er_lanes); SLC_ERASE is retired. On the drum track
 * a black key toggles MUTE mode, which turns the pads into mutes (er_mute, drum_mute). The knobs are the pattern tools
 * (ui_layers.c "tools"). */

/* ported from ui_layers.c:61 pattern_rotate: every step one later (d > 0) or earlier, round the pattern (the drum
 * track too: dstep[] is the same memory as step[]) */
static void pattern_rotate(track_t *t, int32_t d)
{
    uint32_t len = trk_len(t), i;
    step_t keep;
    layer_undo_mark(t);
    fm1_irq_off();
    if (d > 0) {
        keep = t->step[len - 1u];
        for (i = len - 1u; i > 0; i--)
            t->step[i] = t->step[i - 1u];
        t->step[0] = keep;
    } else {
        keep = t->step[0];
        for (i = 0; i + 1u < len; i++)
            t->step[i] = t->step[i + 1u];
        t->step[len - 1u] = keep;
    }
    fm1_irq_on();
}

/* ported from ui_layers.c:80 pattern_length: x2 (the pattern again after itself), or half; says STEPS n */
static void pattern_length(track_t *t, int32_t d)
{
    char b[24];
    uint32_t len = trk_len(t), i;
    layer_undo_mark(t);
    fm1_irq_off();
    if (d > 0 && len * 2u <= NSTEP) {
        for (i = 0; i < len; i++)
            t->step[len + i] = t->step[i];
        t->p[P_SLEN] = (int16_t)(len * 2u);
    } else if (d < 0 && len >= 2u) {
        t->p[P_SLEN] = (int16_t)(len / 2u);
    }
    fm1_irq_on();
    snprintf(b, sizeof b, "STEPS %d", (int)t->p[P_SLEN]);
    edit_msg(b);
}

/* ported from ui_layers.c:99 pattern_transpose: every note a semitone up or down (synth parts) */
static void pattern_transpose(track_t *t, int32_t d)
{
    uint32_t i, j;
    if (is_drum(t))
        return;
    layer_undo_mark(t);
    fm1_irq_off();
    for (i = 0; i < NSTEP; i++)
        for (j = 0; j < t->step[i].n && j < 4u; j++)
            t->step[i].note[j] = (uint8_t)clamp(t->step[i].note[j] + (d > 0 ? 1 : -1), 0, 127);
    fm1_irq_on();
}

/* SLC_EDIT on the ERASE layer: layer_knobs (ui_layers.c:513) LY_ERASE, KNOB 1 SHIFT, 2 LENGTH, 3 TRANSP; SLOOP moves
 * one step a turn by its sign, the Next sends -1 or 1 (else -1). TRANSP on the drum track: -1 (SLOOP shows no knob).
 * Off the ERASE screen a field changes nothing. One opening of the layer is one undo (layer_undo_mark). */
static int ed_erase_field(uint32_t field, int32_t v)
{
    track_t *t = TSEL;
    if ((v != 1 && v != -1) || (field == SLE_E_TRANSP && is_drum(t)))
        return -1;
    if (ed.view != SLV_ERASE)
        return 0;
    if (field == SLE_E_SHIFT)
        pattern_rotate(t, v);
    else if (field == SLE_E_LENGTH)
        pattern_length(t, v);
    else
        pattern_transpose(t, v);
    return 0;
}

/* ----------------------------------------------------------------------------------------------------- song --- */
/* Song mode (SLOOP FELUCCA_ARRANGER): the sections A..D are project.c's proj_slot[], the song order is arranger.c's
 * arrangement, the quick chain and SONG REC are seq.c's (chain_*, srec*, live_req, live_sec). The FM-1's ms timer of
 * the AGAINs is ed_ms. Every op leaves an order arr_valid(&arrangement, 15) accepts (song_sane), so a song image made
 * after it can be taken again (sloop_files.c nxb_take). The section keys of the SAVE layer act as the FM-1's with SAVE
 * held: the view SLV_SAVE is SAVE held, another view is SAVE let go (Deviation 3). */
static const char *const ED_SEC[4] = {"A", "B", "C", "D"};   /* project.c:582 SEC_NAME */

/* ui.c:91 ui_say: two parts of a message */
static void ed_say(const char *a, const char *b)
{
    char m[32];
    snprintf(m, sizeof m, "%s%s", a, b);
    edit_msg(m);
}

static int ed_stopped(void) { return !song.playing && !transport_req; }

/* ported from ui_song.c:7 song_sane: a bad order (a damaged image, a test hook) back to the defaults, the cursor on an
 * entry. SLOOP does not check loop there; arr_valid does, and an image needs it (sloop_files.c nxb_take) */
static void song_sane(void)
{
    uint32_t i, ok = arrangement.count >= 1u && arrangement.count <= ARR_STEPS && arrangement.loop <= 1u;
    for (i = 0; ok && i < arrangement.count; i++)
        ok = arrangement.entry[i].scene < ARR_SCENES && arrangement.entry[i].bars >= 1u &&
             arrangement.entry[i].bars <= 64u;
    if (!ok)
        arr_defaults(&arrangement);
    if (ed.song_cursor >= arrangement.count)
        ed.song_cursor = (uint8_t)(arrangement.count - 1u);
}

/* ported from ui_layers.c:453 chain_release: SAVE let go (the view leaves SLV_SAVE), two or more section taps while it
 * was held play as a chain, from the one already asked for (the first), each for the bars of its pattern, looped; one
 * tap was a plain jump (the audio thread is the only writer: no irq calls) */
static void chain_release(void)
{
    uint32_t i;
    if (ed.chain_taps >= 2u && song.playing && !arrangement_clock.running) {
        for (i = 0; i < ed.chain_taps && i < CHAIN_MAX; i++)
            chain_sec[i] = ed.chain_tap[i];
        chain_i = 0;
        chain_bars = (uint8_t)section_bars(ed.chain_tap[0]);   /* (the first plays already, or is asked for) */
        chain_n = (uint8_t)(ed.chain_taps < CHAIN_MAX ? ed.chain_taps : CHAIN_MAX);
    }
    ed.chain_taps = 0;
}

/* ported from ui_layers.c:369 LY_SONG, keys 1..4: play a section */
static void ed_sec_play(uint32_t s)
{
    if (arrangement_clock.running) {
        edit_msg("SONG PLAYS");
    } else if (!((arrangement_ready() >> s) & 1u)) {
        ed_say("EMPTY ", ED_SEC[s]);
    } else if (song.playing) {
        if (!ed.chain_taps) {                   /* the first tap: as ever, and any chain stops */
            chain_n = 0;
            live_req = (int8_t)s;
            ed_say("NEXT: ", ED_SEC[s]);
        }                                       /* (SLOOP clears the message: its sub line shows the chain) */
        if (ed.chain_taps < CHAIN_MAX && ed.view == SLV_SAVE)
            ed.chain_tap[ed.chain_taps++] = (uint8_t)s;   /* (SAVE held: more taps make a chain) */
    } else {
        core_section_load(s);                   /* project.c:1132 section_load */
        ed_say("LOADED ", ED_SEC[s]);
        edit_changed();                         /* (R14: a load into the loop; a jump while playing is not) */
    }
}

/* ported from ui_layers.c:395 LY_SONG, keys 5..8: store the loop into a section, a used one only at a second press
 * within 3 s (the confirmed store, R12, is the SECTION page SAVE: ed_project_save) */
static void ed_sec_store(uint32_t s)
{
    if (((arrangement_ready() >> s) & 1u) &&
        !(ed.sec_armed == s + 1u && ed_ms() - ed.sec_armed_ms < 3000u)) {
        ed.sec_armed = (uint8_t)(s + 1u);
        ed.sec_armed_ms = ed_ms();
        ed_say("AGAIN: ", ED_SEC[s]);
    } else {
        ed.sec_armed = 0;
        core_section_store(s);                  /* project.c:1123 section_store */
        ed_say("SAVED ", ED_SEC[s]);
        edit_changed();
    }
}

/* ported from project.c:672 project_load (no flash to fetch from): stopped, the section is the loop */
static void ed_project_load(uint32_t s)
{
    if (!ed_stopped()) {
        edit_msg("STOP BEFORE LOAD");
        return;
    }
    if (!proj_ok(&proj_slot[s])) {
        ed_say("EMPTY SECTION ", ED_SEC[s]);
        return;
    }
    core_project_apply(&proj_slot[s]);          /* project.c:650 project_apply */
    ed_say("LOADED SECTION ", ED_SEC[s]);
    edit_changed();
}

/* ported from project.c:583 project_save: the loop into the section. SLOOP says SAVED SECTION A once the flash holds
 * it; here the song file holds it (spec 10.5) */
static void ed_project_save(uint32_t s)
{
    if (!ed_stopped()) {
        edit_msg("STOP BEFORE SAVE");
        return;
    }
    proj_capture(&proj_slot[s]);
    ed_say("SAVED SECTION ", ED_SEC[s]);
    edit_changed();
}

/* ported from project.c:606 project_erase (no flash; song_dirty is the song file's change, task 8): stopped, the
 * section empty again, the song entries that play it taken out (arr_drop_scene: none left, the default song) */
static void ed_project_erase(uint32_t s)
{
    if (!ed_stopped()) {
        edit_msg("STOP BEFORE ERASE");
        return;
    }
    if (!proj_ok(&proj_slot[s])) {
        ed_say("EMPTY SECTION ", ED_SEC[s]);
        return;
    }
    memset(&proj_slot[s], 0, sizeof proj_slot[s]);
    if (live_sec == (int8_t)s)
        live_sec = -1;
    arr_drop_scene(&arrangement, s);
    song_sane();                                /* (the cursor on an entry still there) */
    ed_say("ERASED SECTION ", ED_SEC[s]);
    edit_changed();
}

int edit_section(uint32_t op, uint32_t s, uint32_t ok)
{
    if (op > SLS_SEC_ERASE || s > 3u || (op == SLS_SEC_STORE && ok > 1u))
        return -1;
    switch (op) {
    case SLS_SEC_PLAY:  ed_sec_play(s); break;
    case SLS_SEC_STORE:                         /* R12: a2 1, the SECTION card after its GO, is SLOOP page SAVE */
        if (ok)
            ed_project_save(s);
        else
            ed_sec_store(s);
        break;
    case SLS_SEC_LOAD:  ed_project_load(s); break;
    default:            ed_project_erase(s); break;
    }
    return 0;
}

/* ported from ui_layers.c:406 LY_SONG key 13 (loop / song) and :413 key 14 (SONG REC), and ui_song.c:104-131
 * song_screen_input (OCT- loop / song, REC store, OCT+ load, each needing the transport stopped) */
int edit_song(uint32_t op)
{
    uint32_t scene;
    if (op > SLG_LOAD)
        return -1;
    song_sane();
    scene = arrangement.entry[ed.song_cursor].scene % ARR_SCENES;
    switch (op) {
    case SLG_MODE:
        if (ed.view == SLV_SONG && !ed_stopped()) {
            edit_msg("STOP FIRST");             /* (ui_song.c:106: the SONG screen OCT-) */
        } else if (ed.view != SLV_SONG && srec) {
            edit_msg("REC IS ON");
        } else {
            arrangement_enabled ^= 1u;
            edit_msg(arrangement_enabled ? "SONG MODE" : "LOOP MODE");
        }
        break;
    case SLG_SREC:
        if (srec) {
            fm1_irq_off();
            srec_stop();                        /* (playing: the order so far is the song) */
            fm1_irq_on();
        } else if (arrangement_clock.running) {
            edit_msg("STOP FIRST");
        } else {
            arrangement_enabled = 0;
            srec = 1;
            edit_msg(live_sec < 0 ? "PICK A PART" : "REC: NEXT BAR");
        }
        break;
    case SLG_STORE:                             /* REC: a used section only at a second press within 3 s */
        if (!ed_stopped()) {
            edit_msg("STOP FIRST");
        } else if (proj_ok(&proj_slot[scene]) &&
                   (!ed.song_store_armed || ed_ms() - ed.song_store_t > 3000u)) {
            ed.song_store_armed = 1;
            ed.song_store_t = ed_ms();
            edit_msg("REC AGAIN: REPLACE");
        } else {
            ed_project_save(scene);             /* (settings_save: the order is in the song file) */
            ed.song_store_armed = 0;
        }
        break;
    default:                                    /* OCT+: load at a second press within 3 s (unsaved work goes) */
        if (!ed_stopped()) {
            edit_msg("STOP FIRST");
        } else if (ed.song_load_armed && ed_ms() - ed.song_store_t <= 3000u) {
            ed.song_load_armed = 0;
            ed_project_load(scene);
        } else {
            ed.song_load_armed = 1;
            ed.song_store_armed = 0;
            ed.song_store_t = ed_ms();
            edit_msg("OCT+ AGAIN: LOAD");
        }
        break;
    }
    return 0;
}

/* SLC_EDIT on SONG: ported from ui_song.c:134-148 song_screen_input, KNOB 1 ENTRY (the cursor, playing too), 2 SECTION,
 * 3 BARS, 4 LENGTH (the count), each needing the transport stopped. SET takes a value in range (else -1); ADD 0 changes
 * nothing; off the SONG screen a field changes nothing. */
static int ed_song_field(uint32_t field, uint32_t mode, int32_t v)
{
    int set = mode == SLC_MODE_SET;
    int32_t lo = 0, hi = 0;
    arr_entry_t *e;
    switch (field) {
    case SLE_S_ENTRY:   hi = ARR_STEPS - 1; break;
    case SLE_S_SECTION: hi = ARR_SCENES - 1; break;
    case SLE_S_BARS:    lo = 1; hi = 64; break;
    default:            lo = 1; hi = ARR_STEPS; break;
    }
    if (set && (v < lo || v > hi))
        return -1;
    if (ed.view != SLV_SONG || (!set && !v))
        return 0;
    song_sane();
    ed.song_store_armed = 0;
    ed.song_load_armed = 0;
    e = &arrangement.entry[ed.song_cursor];
    if (field == SLE_S_ENTRY) {
        ed.song_cursor = (uint8_t)clamp(set ? v : ed.song_cursor + v, 0, arrangement.count - 1);
        return 0;
    }
    if (!ed_stopped()) {
        edit_msg("STOP FIRST");
        return 0;
    }
    if (field == SLE_S_SECTION)
        e->scene = (uint8_t)clamp(set ? v : e->scene + v, 0, ARR_SCENES - 1);
    else if (field == SLE_S_BARS)
        e->bars = (uint8_t)clamp(set ? v : e->bars + v, 1, 64);
    else
        arrangement.count = (uint8_t)clamp(set ? v : arrangement.count + v, 1, ARR_STEPS);
    song_sane();                                /* (LENGTH shorter: the cursor on the last entry) */
    return 0;
}

/* ported from ui_input.c:462 project_new (core_new_project, sloop_core.c) with ui_input.c:604 G_NEWPRJ. NEW stops in
 * both modes (SLOOP refuses while the song plays, as the song's stop would bring the old loop back): the loop put
 * aside at PLAY (arranger_scene.c song_kept) is let go first, so the stop restores nothing; the sections, the order
 * and the mode stay. NEW SONG (spec 10.12) is the loop as NEW, then the sections empty as project_erase leaves them,
 * the order SLOOP boots with (project.c persist_boot: arr_defaults), loop mode, no SONG REC and no chain: cleared now,
 * so the stop NEW asks for (transport_req) writes no SONG REC order over them. */
static void ed_new(int song_too)
{
    uint32_t s;
    if (song.playing && arrangement_enabled)
        song_kept = 0;
    core_new_project();
    edit_changed();
    if (!song_too) {
        edit_msg("NEW LOOP, A-D KEPT");
        return;
    }
    for (s = 0; s < ARR_SCENES; s++)
        memset(&proj_slot[s], 0, sizeof proj_slot[s]);
    live_sec = -1;
    live_req = -1;
    chain_n = 0;
    srec = 0;
    srec_n = 0;
    arrangement_enabled = 0;
    arr_defaults(&arrangement);
    ed.song_cursor = 0;
    ed.sec_armed = 0;
    ed.chain_taps = 0;
    ed.song_store_armed = 0;
    ed.song_load_armed = 0;
    edit_msg("NEW SONG");
}

/* the TOOLS GO values: ported from ui_input.c:588-612 (edit_param, G_CLRSEQ, G_INITSND, G_NEWPRJ) */
int edit_tool(uint32_t op)
{
    track_t *t = TSEL;
    switch (op) {
    case SLT_CLRSQ:                             /* (ui.c:586 track_defaults_steps is steps_clear) */
        undo_mark(t, (undo_sess += 4u) | 3u);
        fm1_irq_off();
        steps_clear(t);
        fm1_irq_on();
        edit_msg("PATTERN CLEARED");
        edit_changed();
        return 0;
    case SLT_INIT:                              /* ported from ui.c:673 set_engine_of: the engine defaults, preset 0 */
        if (!is_drum(t)) {
            const engine_t *e = ENGINES[t->eng_req % NENGINES];
            uint32_t i;
            fm1_irq_off();
            locks_restore(t);                   /* (a lock in force: its base first, then the new sound) */
            sound_change(t);
            for (i = 0; i < 8u; i++)
                t->p[P_E0 + i] = e->edit[i].def;
            core_track(song.sel, t->eng_req, 0);    /* ui.c apply_preset_to(t, 0), as the core loads a preset */
            panic_req |= (uint8_t)(1u << song.sel); /* (apply_preset_to: MONO/POLY may change) */
            fm1_irq_on();
        }
        edit_msg("SOUND INIT");
        edit_changed();
        return 0;
    case SLT_NEW:
        ed_new(0);
        return 0;
    case SLT_NEWSONG:
        ed_new(1);
        return 0;
    default:
        return -1;
    }
}

/* SLC_TRANSPORT: ported from ui_input.c:1231 (B_PLAY): in song mode a song with an empty section does not start */
int edit_transport(uint32_t op)
{
    uint32_t on;
    if (op > SLC_TR_TOGGLE)
        return -1;
    on = op == SLC_TR_TOGGLE ? !song.playing : op;   /* (song.playing: the next block sets it from the request) */
    if (on && !song.playing && arrangement_enabled && !arr_valid(&arrangement, arrangement_ready())) {
        edit_msg("EMPTY SECTION: REC");
        return 0;
    }
    core_play(on);
    return 0;
}

/* ------------------------------------------------------------------------------------------------ KEY, MIX --- */
/* The KEY layer (SLOOP SEL, LY_SCALE) and the MIX layer (SLOOP GLO, LY_MIX): seq.c key_down hands their keys to the
 * UI (lk_q), here to these from sloop_keys.c, which gives the KEY layer the pitch class of the key and MIX the key
 * number of each tile. Neither plays a note. The FM-1 ms timer of the taps is ed_ms. */

/* ported from ui_layers.c:356 layer_key LY_SCALE: the key of the song, on every synth part */
static void ed_scale_key(uint32_t root)
{
    uint32_t i;
    for (i = 0; i < NPART; i++)
        trk[i].p[P_ROOT] = (int16_t)root;
    ed_say("KEY ", N_NOTE[root % 12u]);
    edit_changed();
}

/* ported from ui_layers.c:310 tap_tempo: the tempo of the last three gaps between taps (fewer at the start), a gap over
 * 2 s starting a new count (ui.bpm_t, the tempo shown big for a while, is the Next screen: the TAP tile shows it) */
static void tap_tempo(void)
{
    uint32_t now = ed_ms(), i, n, sum = 0;
    if (ed.tap_n && now - ed.tap_ms[(ed.tap_n - 1u) & 3u] > 2000u)
        ed.tap_n = 0;                                   /* a pause: a new count */
    ed.tap_ms[ed.tap_n & 3u] = now;
    ed.tap_n++;
    if (ed.tap_n < 2u)
        return;
    n = ed.tap_n - 1u > 3u ? 3u : ed.tap_n - 1u;
    for (i = 0; i < n; i++)
        sum += ed.tap_ms[(ed.tap_n - 1u - i) & 3u] - ed.tap_ms[(ed.tap_n - 2u - i) & 3u];
    if (sum) {
        song.g[G_BPM] = (int16_t)clamp((int32_t)((60000u * n + sum / 2u) / sum), 40, 240);
        edit_changed();
    }
}

/* ported from ui_layers.c:430 layer_key LY_MIX and :340 (its up): key k of MIX down or up, by its tile w (punch_key) */
static void ed_mix_key(uint32_t k, int down)
{
    int32_t w = punch_key(k);
    if (!down) {
        if (w == 8)
            fill_held = 0;                              /* A let go: the fill ends */
        return;
    }
    if (k == 1u) {
        return;                                         /* (2.6) MIDI LEARN: left out, no MIDI (row 143) */
    } else if (w >= 0 && w < 4) {
        trk[w].p[P_MUTE] = (int16_t)!trk[w].p[P_MUTE];
        edit_changed();
    } else if (w >= 4 && w < 8) {
        song.solo ^= (uint8_t)(1u << (w - 4));          /* (not counted, as SLC_SOLO) */
    } else if (w == 8) {
        fill_held = 1;                                  /* FILL while held */
    } else if (w == 9) {
        fill_arm = (uint8_t)!fill_arm;                  /* FILL NEXT BAR (again: cancelled) */
        edit_msg(fill_arm ? "FILL: NEXT BAR" : "FILL BAR OFF");
    } else if (w == 15) {
        tap_tempo();
    }
}

/* ported from ui_draw.c:549 trk_level: LEVEL 0..127 (the drum track: GLO > DRUMS LEVEL) */
static uint32_t ed_trk_level(uint32_t c)
{
    return (uint32_t)(c == TRK_DRUM ? song.g[G_DRLVL] : trk[c].p[P_LEVEL]) & 127u;
}

/* --------------------------------------------------------------------------------------------- user, favs --- */
/* ported from upreset.c:355 up_ui, the SAVE > USER page GO values (its AGAIN is the Next's): LOAD, SAVE and ERASE,
 * playing too. SLOOP refuses SAVE and ERASE while playing because its flash erase stops the FM-1's audio; the Pi keeps
 * the banks in RAM (the settings image), which the Next writes to the card only once stopped, so nothing stalls: no
 * STOP BEFORE SAVE, NO FLASH or SAVE ERROR. A LOAD changes the song, SAVE and ERASE the settings. */
int edit_user(uint32_t op, uint32_t k)
{
    char l[8];
    if (op > SLU_ERASE || k >= UP_SLOTS)
        return -1;
    snprintf(l, sizeof l, "U%02u", (unsigned)k + 1u);   /* (upreset.c up_slot_label) */
    if (op != SLU_ERASE && is_drum(TSEL)) {
        edit_msg("DRUM TRACK: NO SOUND");
        return 0;
    }
    if (op != SLU_SAVE && !core_user_used(k)) {
        edit_msg("EMPTY SLOT");
        return 0;
    }
    if (op == SLU_LOAD) {
        core_user_load(k);
        ed_say("LOADED ", l);
        edit_changed();
        return 0;
    }
    if (op == SLU_ERASE)
        core_user_erase(k);
    else
        core_user_store(k);
    ed_say(op == SLU_ERASE ? "ERASED " : "SAVED ", l);
    edit_cfg_changed();
    return 0;
}

/* ported from ui.c:856 fav_toggle: key is ui.c fav_key of the selected track (sloop_engine_cmd.c, which has the bank
 * map); fav_at is the PRESETS list cursor of the FM-1 screen */
int edit_fav(uint32_t add, uint32_t key)
{
    int r;
    if (add > 1u)
        return -1;
    if (key == 0xFFFFu || is_drum(TSEL))
        return 0;
    r = core_fav_toggle(key, (int)add);
    if (add)
        edit_msg(r == 1 ? "FAV: ALREADY" : r == 2 ? "FAVS FULL (16)" : "FAV ADDED");
    else if (r == 0)
        edit_msg("FAV REMOVED");
    if (r == 0)
        edit_cfg_changed();
    return 0;
}

/* spec 10.15 (row 90): files only stopped (and no start asked: transport_req 1 or 3), with no REC armed, no count-in
 * or free take, no track recording. A stop asked while stopped (a detach, a load, NEW: transport_req 2) is no bar. */
int edit_busy(void)
{
    return song.playing || transport_req == 1u || transport_req == 3u || rec_wait || song.rec || ci_on || ft_on;
}

/* A take applied (sloop_files.c nxb_take or cfg_take): a load, so the counter moves and is saved, and fresh goes.
 * A song: the AGAINs and the section taps of the old song go, the held keys are let go. */
void edit_taken(int cfg)
{
    if (cfg) {
        fl.cfg_chg++;
        fl.cfg_saved = fl.cfg_chg;
    } else {
        fl.chg++;
        fl.chg_saved = fl.chg;
        ed_release();
        ed.sec_armed = 0;
        ed.chain_taps = 0;
        ed.song_store_armed = 0;
        ed.song_load_armed = 0;
        song_sane();
    }
    fl.fresh = 0;
}

/* --------------------------------------------------------------------------------------------------- fields --- */
int edit_field(uint32_t field, uint32_t mode, int32_t v)
{
    if (mode > SLC_MODE_ADD)
        return -1;
    switch (field) {
    case SLE_REC_MODE:
    case SLE_REC_LEN:
    case SLE_REC_START:
    case SLE_REC_QUANT:
        return ed_rec_field(field, mode, v);
    case SLE_PEN:
    case SLE_H_NOTE:
    case SLE_H_VEL:
    case SLE_H_RAT:
    case SLE_H_NUDGE:
    case SLE_H_LOCKPAR:
    case SLE_H_LOCKVAL:
    case SLE_H_FILL:
    case SLE_H_CLEAR:
        return ed_seq_field(field, mode, v);
    case SLE_N_CURSOR:
    case SLE_N_PITCH:
    case SLE_N_LEN:
    case SLE_N_FORCE:
    case SLE_N_SLIDE:
    case SLE_N_NUDGE:
    case SLE_N_FILL:
    case SLE_N_MOVE:
    case SLE_N_COPY:
    case SLE_N_DELETE:
        return ed_notes_field(field, mode, v);
    case SLE_D_SOUND:
    case SLE_D_STEP:
    case SLE_D_HIT:
    case SLE_D_LEVEL:
    case SLE_D_TUNE:
    case SLE_D_DECAY:
    case SLE_D_RAT:
    case SLE_D_NUDGE:
    case SLE_D_FILL:
    case SLE_D_MOVE:
    case SLE_D_COPY:
    case SLE_D_DELETE:
        return ed_drum_field(field, mode, v);
    case SLE_E_SHIFT:
    case SLE_E_LENGTH:
    case SLE_E_TRANSP:
        return ed_erase_field(field, v);
    case SLE_S_ENTRY:
    case SLE_S_SECTION:
    case SLE_S_BARS:
    case SLE_S_COUNT:
        return ed_song_field(field, mode, v);
    default:
        return -1;
    }
}

/* ---------------------------------------------------------------------------------------------------- state --- */
static void ed_put16(uint8_t *b, int32_t v)
{
    b[0] = (uint8_t)((uint32_t)v & 0xFFu);
    b[1] = (uint8_t)(((uint32_t)v >> 8) & 0xFFu);
}

/* a text of the open screen (SLS_TXT): in capitals, NUL padded */
static void ed_txt(uint8_t *b, uint32_t i, const char *s)
{
    char u[SLS_TXT_LEN];
    uint32_t n;
    memset(u, 0, sizeof u);
    for (n = 0; n < SLS_TXT_LEN && s[n]; n++)
        u[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 'a' + 'A') : s[n];
    memcpy(b + SLS_TXT(i), u, SLS_TXT_LEN);
}

/* ported from ui_layers.c:861-911 (layer_screen_draw, LY_STEP): the dials and the lock line of the SEQ layer, as
 * values; the counts at the right are the spec own (10.7) */
static void ed_vals_steps(uint8_t *b)
{
    const track_t *t = TSEL;
    char v[16];
    uint32_t i, n;
    if (ed.step_held) {                                 /* the first step held; the title: its lock */
        uint32_t id = ed.lock_par % P_COUNT, idx = ed_held_first() % NSTEP;
        int k = lock_find(t, idx, id, 0);
        if (is_drum(t)) {
            const dstep_t *d = &t->dstep[idx];
            int has = dstep_has(d, pen_lane);
            ed_put16(b + SLS_VAL(0), pen_lane);
            ed_put16(b + SLS_VAL(1), has ? (int32_t)lvl_rank(dstep_lvl(d, pen_lane)) : 0);
            ed_put16(b + SLS_VAL(2), has ? (int32_t)dstep_rat(d, pen_lane) : 0);
        } else {
            const step_t *st = &t->step[idx];
            ed_put16(b + SLS_VAL(0), st->note[0]);
            ed_put16(b + SLS_VAL(1), step_on(st) ? (int32_t)step_vel_shown(st) : 0);
            ed_put16(b + SLS_VAL(2), st->rat & 3u);
        }
        ed_put16(b + SLS_VAL(3), t->micro[idx]);
        ed_put16(b + SLS_VAL(4), (int32_t)id);
        ed_put16(b + SLS_VAL(5), k >= 0 ? t->lock[k].val : t->p[id]);
        ed_put16(b + SLS_VAL(6), (int32_t)step_fill(t, idx));
        for (i = n = 0; i < NLOCK; i++)
            n += t->lock[i].step == idx;
        ed_put16(b + SLS_VAL(7), (int32_t)n);
        ed_txt(b, 0, track_desc(t, id)->label);         /* (lock_label, ui_layers.c:689) */
        if (k >= 0) {
            const char *u;
            memset(v, 0, sizeof v);
            param_format(lock_desc(t, id), t->lock[k].val, v, &u);
            ed_txt(b, 1, v);
        } else {
            ed_txt(b, 1, "--");
        }
        return;
    }
    if (is_drum(t)) {
        ed_put16(b + SLS_VAL(0), pen_lane);
        ed_txt(b, 0, LANE_SHORT[pen_lane % DRUM_LANES]);
    } else {
        ed_put16(b + SLS_VAL(0), pen_note[0]);
        note_name(v, pen_note[0]);
        ed_txt(b, 0, v);
    }
    ed_put16(b + SLS_VAL(1), t->p[P_SDIV]);
    ed_put16(b + SLS_VAL(2), t->p[P_SSWING]);
    ed_put16(b + SLS_VAL(3), t->p[P_SLEN]);
    for (i = n = 0; i < NLOCK; i++)
        n += t->lock[i].step != LOCK_FREE;
    ed_put16(b + SLS_VAL(4), (int32_t)n);
    for (i = n = 0; i < NSTEP; i++)
        n += step_fill(t, i) == FC_FILL || step_fill(t, i) == FC_NOFILL;
    ed_put16(b + SLS_VAL(5), (int32_t)n);
    for (i = n = 0; i < NSTEP; i++)
        n += t->micro[i] != 0;
    ed_put16(b + SLS_VAL(6), (int32_t)n);
}

/* ported from ui_draw.c:976-1003 (the NOTES page's dials: NOTE n/LEN, PITCH with k/n, LEN in steps, FORCE), ui_draw.c:348
 * (the sheet's values) and ui_layers.c:909 (DIV by its name): SEQ > NOTES and PATTERN as values */
static void ed_vals_notes(uint8_t *b)
{
    const track_t *t = TSEL;
    const step_t *st;
    char v[16];
    int on;
    uint32_t k;
    cursor_fix();
    st = &t->step[ed.cursor % NSTEP];
    on = !is_drum(t) && step_on(st);
    k = on ? ed.note_k % st->n : 0u;
    ed_put16(b + SLS_VAL(0), ed.cursor);
    ed_put16(b + SLS_VAL(1), (int32_t)k);
    ed_put16(b + SLS_VAL(2), on ? st->n : 0);
    ed_put16(b + SLS_VAL(3), on ? st->note[k] : 0);
    ed_put16(b + SLS_VAL(4), on ? (int32_t)note_span(t, ed.cursor % NSTEP) : 0);
    ed_put16(b + SLS_VAL(5), on ? (int32_t)note_force(st, k) : 0);
    ed_put16(b + SLS_VAL(6), (st->flags & SF_SLIDE) ? 1 : 0);
    ed_put16(b + SLS_VAL(7), t->micro[ed.cursor % NSTEP]);
    ed_put16(b + SLS_VAL(8), (int32_t)step_fill(t, ed.cursor % NSTEP));
    ed_put16(b + SLS_VAL(9), t->p[P_SLEN]);
    ed_put16(b + SLS_VAL(10), t->p[P_SDIV]);
    ed_put16(b + SLS_VAL(11), t->p[P_SSWING]);
    ed_put16(b + SLS_VAL(12), t->p[P_SGATE]);
    if (on)
        note_name(v, st->note[k]);
    else
        str_cpy(v, "--", sizeof v);
    ed_txt(b, 0, v);
    ed_txt(b, 1, N_SDIV[(uint32_t)t->p[P_SDIV] % NDIV_STEP]);
}

/* ported from ui_studio.c:470-505 (the DRUMS dials: GRID sound step hit level, KIT kit level reverb pan, SOUND sound
 * tune decay level) and ui_studio.c:439-445 (the sheet: ratchet, nudge, fill), as values: every group at once */
static void ed_vals_drums(uint8_t *b)
{
    const track_t *t = TDRUM;
    const dstep_t *s;
    int has;
    dcursor_fix();
    s = &t->dstep[ed.dcursor];
    has = dstep_has(s, pen_lane);
    ed_put16(b + SLS_VAL(0), pen_lane);
    ed_put16(b + SLS_VAL(1), ed.dcursor);
    ed_put16(b + SLS_VAL(2), has);
    ed_put16(b + SLS_VAL(3), has ? (int32_t)lvl_rank(dstep_lvl(s, pen_lane)) : 0);
    ed_put16(b + SLS_VAL(4), drum_tune[pen_lane % DRUM_LANES]);
    ed_put16(b + SLS_VAL(5), drum_dec[pen_lane % DRUM_LANES]);
    ed_put16(b + SLS_VAL(6), (int32_t)drum_kit());
    ed_put16(b + SLS_VAL(7), song.g[G_DRLVL]);
    ed_put16(b + SLS_VAL(8), song.g[G_DRREV]);
    ed_put16(b + SLS_VAL(9), t->p[P_PAN]);
    ed_put16(b + SLS_VAL(10), has ? (int32_t)dstep_rat(s, pen_lane) : 0);
    ed_put16(b + SLS_VAL(11), t->micro[ed.dcursor]);
    ed_put16(b + SLS_VAL(12), (int32_t)step_fill(t, ed.dcursor));
    ed_txt(b, 0, LANE_SHORT[pen_lane % DRUM_LANES]);
    ed_txt(b, 1, has ? LV_NAME[dstep_lvl(s, pen_lane) & 3u] : "--");
}

/* SLS_VAL by screen (sloop_state.h) */
static void ed_vals(uint8_t *b)
{
    uint32_t i;
    switch (ed.view) {
    case SLV_DRUMS:
        ed_vals_drums(b);
        break;
    case SLV_ERASE:                             /* ui_layers.c:797-800, the dials: LENGTH (SHIFT and TRANSP show none) */
        ed_put16(b + SLS_VAL(0), TSEL->p[P_SLEN]);
        break;
    case SLV_STEPS:
        ed_vals_steps(b);
        break;
    case SLV_NOTES:
        ed_vals_notes(b);
        break;
    case SLV_REC:                               /* ui_studio.c:806 rec_screen_draw, the dials */
        ed_put16(b + SLS_VAL(0), rec_tempo);
        ed_put16(b + SLS_VAL(1), TSEL->p[P_SLEN]);
        ed_put16(b + SLS_VAL(2), rec_count);
        ed_put16(b + SLS_VAL(3), !rec_quant_off);
        break;
    case SLV_SONG:                              /* ui_song.c:71-77 song_screen_draw, the dials */
        ed_put16(b + SLS_VAL(0), ed.song_cursor);
        ed_put16(b + SLS_VAL(1), arrangement.entry[ed.song_cursor].scene);
        ed_put16(b + SLS_VAL(2), arrangement.entry[ed.song_cursor].bars);
        ed_put16(b + SLS_VAL(3), arrangement.count);
        break;
    case SLV_PUNCH:                             /* ui_layers.c:725-756 layer_screen_draw LY_FX: the dials, FADE, the
                                                 * effect held, the throws of its sub line */
        ed_put16(b + SLS_VAL(0), song.g[G_FILT]);
        ed_put16(b + SLS_VAL(1), song.g[G_DUST]);
        ed_put16(b + SLS_VAL(2), song.g[G_DUCK]);
        ed_put16(b + SLS_VAL(3), TSEL->p[P_TFLT]);
        ed_put16(b + SLS_VAL(4), song.g[G_FXFADE]);
        ed_put16(b + SLS_VAL(5), punch.req);
        ed_put16(b + SLS_VAL(6), thr_req);
        break;
    case SLV_ROLL:                              /* ui_layers.c:805-807, LY_ROLL: RATE */
        ed_put16(b + SLS_VAL(0), song.g[G_ROLL]);
        break;
    case SLV_KEY:                               /* ui_layers.c:946-950, LY_SCALE: the dials (SCALE and the root of
                                                 * track 0, as its tiles), the codes of the keys */
        ed_put16(b + SLS_VAL(0), TSEL->p[P_CHORD]);
        ed_put16(b + SLS_VAL(1), trk[0].p[P_SCALE]);
        ed_put16(b + SLS_VAL(2), TSEL->p[P_QUANT]);
        ed_put16(b + SLS_VAL(3), TSEL->p[P_TRANS]);
        ed_put16(b + SLS_VAL(4), trk[0].p[P_ROOT]);
        keys_codes(b + SLS_KEYC);
        break;
    case SLV_MIX:                               /* ui_layers.c:973-992, LY_MIX: the levels, FILL and BAR lit, TAP on
                                                 * the beat */
        for (i = 0; i < 4u; i++)
            ed_put16(b + SLS_VAL(i), (int32_t)ed_trk_level(i) * 100 / 127);
        ed_put16(b + SLS_VAL(4), (fill_now ? SLS_MF_NOW : 0) | (fill_bar_on ? SLS_MF_BAR : 0) |
                                 (fill_arm ? SLS_MF_ARM : 0));
        ed_put16(b + SLS_VAL(5), song.playing && clk_pos < BEAT_U / 4u);
        break;
    default:
        break;
    }
}

/* the version 3 fields: ported from ui_layers.c:995-1031 (layer_screen_draw, LY_SONG: the sections lit and framed,
 * the chain of its sub line, chain_sub ui_layers.c:468) and ui_song.c:20-79 (song_screen_draw: the entries, the entry
 * playing and its bar) */
static void ed_song_state(uint8_t *b)
{
    uint32_t i, run = arrangement_clock.running != 0, taps = ed.chain_taps >= 2u;
    uint32_t m = taps ? ed.chain_taps : chain_n;
    int32_t next = live_req >= 0 ? live_req
                   : chain_n && live_req < 0 ? (int32_t)(chain_sec[((chain_i + 1u) % chain_n) % CHAIN_MAX] & 3u) : -1;
    song_sane();
    b[SLS_SONG] = (uint8_t)((arrangement_enabled ? SLS_G_SONGMODE : 0) | (srec ? SLS_G_SREC : 0) |
                            (run ? SLS_G_SONGRUN : 0) | (fl.fresh ? SLS_G_FRESH : 0));
    b[SLS_SEC_USED] = (uint8_t)arrangement_ready();
    b[SLS_SEC_LIVE] = (uint8_t)(int8_t)(run ? -1 : live_sec);   /* (lit: playing, and the song does not play) */
    b[SLS_SEC_NEXT] = (uint8_t)(int8_t)next;
    m = m < CHAIN_MAX ? m : CHAIN_MAX;
    b[SLS_CHAIN_N] = (uint8_t)m;
    for (i = 0; i < m; i++)
        b[SLS_CHAIN + i] = (uint8_t)((taps ? ed.chain_tap[i] : chain_sec[i]) & 3u);
    b[SLS_SONG_N] = arrangement.count;
    b[SLS_SONG_POS] = (uint8_t)(run ? arrangement_clock.index : 0xFFu);
    b[SLS_SONG_BAR] = (uint8_t)(run ? arrangement_clock.bar : 0u);
    b[SLS_SONG_CUR] = ed.song_cursor;
    for (i = 0; i < ARR_STEPS; i++) {
        b[SLS_SONG_E + 2u * i] = arrangement.entry[i].scene;
        b[SLS_SONG_E + 2u * i + 1u] = arrangement.entry[i].bars;
    }
}

/* the end of a recording pass: a track recording went round (its pass moved), or stopped recording */
static void ed_rec_pass(void)
{
    uint32_t m = song.rec & ((1u << NTRK) - 1u), p = 0, k;
    for (k = 0; k < NTRK; k++)
        if ((m >> k) & 1u)
            p += trk[k].pass;
    if (fl.rec_mask && (m != fl.rec_mask || p != fl.rec_pass))
        edit_changed();
    fl.rec_mask = (uint8_t)m;
    fl.rec_pass = p;
}

void edit_state(uint8_t *b)
{
    uint32_t take = ft_on, bars = 0, bpm = 0, secs = 0;
    ed_oneshots();
    ed_rec_pass();
    if (take) {                                 /* as ui_studio.c:811 rec_screen_draw */
        bars = ft_fit(ft_t, &bpm);
        secs = ft_t * CTL / FS;
    }
    b[SLS_REC] = (uint8_t)((rec_wait ? SLS_R_ARMED : 0) | (song.rec ? SLS_R_REC : 0) | (ci_on ? SLS_R_COUNT : 0) |
                           (take ? SLS_R_FREE : 0) | (project_empty() ? SLS_R_EMPTY : 0));
    b[SLS_REC_TRK] = (uint8_t)(take ? ft_trk % NTRK : song.sel % NTRK);
    b[SLS_REC_BEAT] = (uint8_t)(ci_on ? 4u - (ci_beat > 3u ? 3u : ci_beat) : 0u);
    b[SLS_REC_MODE] = rec_tempo;
    b[SLS_REC_START] = rec_count;
    b[SLS_REC_QUANT] = (uint8_t)!rec_quant_off;
    b[SLS_FT_SECS] = (uint8_t)(secs > 255u ? 255u : secs);
    b[SLS_FT_BARS] = (uint8_t)bars;
    ed_put16(b + SLS_FT_BPM, bars ? (int32_t)bpm : 0);
    b[SLS_UNDO] = (uint8_t)((undo.valid && !undo.undone ? 1u : 0u) | (undo.valid && undo.undone ? 2u : 0u));
    b[SLS_VIEW] = ed.view;
    b[SLS_VGROUP] = ed.group;
    b[SLS_HELD_N] = (uint8_t)ed_held_n();
    b[SLS_HELD_STEP] = (uint8_t)(ed.step_held ? ed_held_first() : 0xFFu);
    b[SLS_MSG_SEQ] = ed.msg_seq;
    b[SLS_ER] = (uint8_t)((er_mute ? SLS_ER_MUTE : 0) | (erasing(&trk[er_trk % NTRK]) ? SLS_ER_NOW : 0));
    ed_put16(b + SLS_DMUTE, drum_mute);
    memcpy(b + SLS_MSG, ed.msg, SLS_MSG_LEN);
    ed_song_state(b);                           /* (song_sane first: the SONG values read the cursor entry) */
    ed_vals(b);
    ed_put16(b + SLS_CHG, fl.chg);
    ed_put16(b + SLS_CHG_SAVED, fl.chg_saved);
    ed_put16(b + SLS_CFG_CHG, fl.cfg_chg);
    ed_put16(b + SLS_CFG_SAVED, fl.cfg_saved);
}
