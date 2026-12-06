/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.h): SLOOP's UI logic for the ops of proto/sloop_cmd.h. Included by sloop_core.c after
 * SLOOP's preview.c, so seq.c's statics (song, trk[], undo, rec_wait, ft_on, ...) are in scope; never compiled alone,
 * and built with -w like the rest of sloop_core.c. Each SLOOP function brought here keeps a comment naming its
 * source. What the FM-1's panel gave (buttons, knobs, its ms timers, the screen) comes as the ops and goes out as
 * the state block; SLOOP's ui struct is the part of it in ed below.
 *
 * One section per area; Tasks 8-9 add theirs (notes, drums and erase) before "fields":
 *   messages     edit_msg, and the one-shot flags that become messages (ui_draw)
 *   helpers      SLOOP UI helpers the sections share (step_on, step_clear, step_vel_shown, LV_UP, lvl_rank,
 *                accel, layer_undo_mark, note_name)
 *   the view     edit_view, ed_release (the hook every change of context calls), edit_select, edit_solo
 *   REC          rec_toggle, the free take close and drop, the REC screen fields (rec_knobs)
 *   undo, clear  undo_swap, the clear of holds_input
 *   steps        the SEQ layer: step keys, held steps and their edits, locks, fill (ui_layers.c), the pen
 *   fields       edit_field: the SLC_EDIT dispatch
 *   state        edit_state: the version 2 fields of the state block */
#include <stdio.h>
#include "sloop_edit.h"
#include "sloop_cmd.h"
#include "sloop_state.h"

/* ui.c's ui struct: the part the port keeps */
enum { ED_EN_VEL, ED_EN_LOCK, ED_EN_N };    /* the knobs accel times: VEL (EN_K2), the lock value (EN_PRESET) */
static struct {
    uint8_t view, group;        /* SLC_VIEW: the screen shown (SLV_*), its DRUMS group (SLV_D_*) */
    uint32_t step_sess;         /* ui.step_sess: the undo session of the layer edits, 0 = a new one at the next */
    uint8_t msg_seq;            /* moves with each message */
    char msg[SLS_MSG_LEN];      /* ui.msg, NUL padded (no NUL at full length) */
    uint64_t step_held;         /* ui.step_held, by step 0..63 (the FM-1: by key of the page shown) */
    uint64_t step_pend_off;     /* ui_layers.c step_pend_off: the held steps that clear when let go */
    uint8_t lock_par;           /* ui.lock_par: the parameter a lock sets */
    uint32_t enc_t[ED_EN_N];    /* ui.enc_t of those knobs (accel) */
    uint32_t blocks;            /* blocks rendered (core_render): the time accel reads, as fm1_ms on the FM-1 */
} ed = {.lock_par = P_ED_FLT};  /* (ui_layers.c:48 layers_init: the lock parameter until a sound knob is turned) */

/* ------------------------------------------------------------------------------------------------- messages --- */
/* spec 10.6: SLOOP's words for an FM-1 button, and the Next key that does the same; every other word stays */
static const char *const ED_KEYS[][2] = {
    {"OCT- UNDO", "EDIT: UNDO"}, {"OCT+ REDO", "C+EDIT: REDO"},
    {"PRESS REC", "PRESS ENTER"}, {"PRESS PLAY", "PRESS SPACE"},
    {"REC:", "ENTER:"}, {"PLAY:", "SPACE:"},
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
}

/* ported from ui_draw.c:1055 ui_draw: SLOOP's one-shot flags (rec_go, ft_bars) said once, then cleared */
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
        }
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
/* The hook every change of context calls (another screen, another track): the held steps and the erase keys (Task
 * 9) are let go here, their edits kept. A held step goes up as its key would, but never clears: a tap clears only
 * when its own key goes up on the screen and track it went down on (spec Review Focus 3). */
static void ed_release(void)
{
    ed.step_held = 0;
    ed.step_pend_off = 0;
}

int edit_view(uint32_t view, uint32_t group)
{
    if (view >= SLV_N || group > SLV_D_SOUND)
        return -1;
    if (view != ed.view) {
        ed_release();
        ed.step_sess = 0;                       /* ported from ui_input.c:920: a layer let go, a new undo session */
        ed.view = (uint8_t)view;
        /* opening a screen: NOTES opens its note entry (Task 8) */
    }
    ed.group = (uint8_t)(view == SLV_DRUMS ? group : 0u);
    /* DRUMS with GRID: the keys are the grid's (kb_grid, Task 9) */
    return 0;
}

/* ported from ui.c:1035 track_select: recording follows (seq.c rec_follow). The NOTES cursor reset is Task 8's;
 * sync_reload and ui.force are the FM-1 editor's and screen's. */
int edit_select(uint32_t k)
{
    if (k >= NTRK)
        return -1;
    if (k == song.sel)
        return 0;
    ed_release();
    song.sel = (uint8_t)k;
    rec_follow(k);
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
 * out. The song mode branch (STOP THE SONG FIRST) is not in the headless build (no FELUCCA_ARRANGER). */
static void ed_rec_toggle(void)
{
    if (ft_on)
        return;
    if (song.rec || rec_wait) {
        song.rec = 0;
        rec_wait = 0;
        edit_msg("REC OFF");
        return;
    }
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
    if (redo > 1u)
        return -1;
    if (redo)
        edit_msg(ed_undo_swap(1) ? "REDO" : "NOTHING TO REDO");
    else
        edit_msg(ed_undo_swap(0) ? "UNDO" : "NOTHING TO UNDO");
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
 * or the notes held together (a chord), as the FM-1 keys (seq.c:2314 key_down) and a MIDI keyboard make it. The
 * Next keys come as notes (core_note), so they write the pen the same way; mi_pen is SLOOP's own (cleared on a
 * panic). The drum track writes pen_lane itself (seq.c drum_input). */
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

/* ported from ui_layers.c:121 step_down (the song mode check, STOP THE SONG FIRST, is not in the headless build;
 * sync_reload is the FM-1 editor's) */
static void step_down(uint32_t idx)
{
    track_t *t = TSEL;
    if (idx >= trk_len(t))
        return;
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

/* ported from ui_layers.c:177 pen_lane_move: the drum sound the SEQ layer sets. drum_hear (heard when it changes)
 * needs the FM-1 menu DRUM PREVIEW, not in the headless build; the Next plays its own pads. SET: the lane. */
static void pen_lane_move(int set, int32_t s)
{
    pen_lane = (uint8_t)clamp(set ? s : pen_lane + s, 0, DRUM_LANES - 1);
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
        } else {
            int32_t n = v < 0 ? -v : v;
            while (n-- > 0)
                lock_par_step(v);
        }
        break;
    case SLE_H_FILL:  steps_held_fill(set, v); break;
    }
    return 0;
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

/* SLS_VAL by screen (sloop_state.h); the screens of Tasks 8-9 add theirs here */
static void ed_vals(uint8_t *b)
{
    switch (ed.view) {
    case SLV_STEPS:
        ed_vals_steps(b);
        break;
    case SLV_REC:                               /* ui_studio.c:806 rec_screen_draw, the dials */
        ed_put16(b + SLS_VAL(0), rec_tempo);
        ed_put16(b + SLS_VAL(1), TSEL->p[P_SLEN]);
        ed_put16(b + SLS_VAL(2), rec_count);
        ed_put16(b + SLS_VAL(3), !rec_quant_off);
        break;
    default:
        break;
    }
}

void edit_state(uint8_t *b)
{
    uint32_t take = ft_on, bars = 0, bpm = 0, secs = 0;
    ed_oneshots();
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
    ed_vals(b);
}
