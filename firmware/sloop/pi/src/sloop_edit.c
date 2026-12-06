/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.h): SLOOP's UI logic for the ops of proto/sloop_cmd.h. Included by sloop_core.c after
 * SLOOP's preview.c, so seq.c's statics (song, trk[], undo, rec_wait, ft_on, ...) are in scope; never compiled alone,
 * and built with -w like the rest of sloop_core.c. Each SLOOP function brought here keeps a comment naming its
 * source. What the FM-1's panel gave (buttons, knobs, its ms timers, the screen) comes as the ops and goes out as
 * the state block; SLOOP's ui struct is the part of it in ed below.
 *
 * One section per area; Tasks 7-9 add theirs (steps, notes, drums and erase) before "fields":
 *   messages     edit_msg, and the one-shot flags that become messages (ui_draw)
 *   the view     edit_view, ed_release (the hook every change of context calls), edit_select, edit_solo
 *   REC          rec_toggle, the free take close and drop, the REC screen fields (rec_knobs)
 *   undo, clear  undo_swap, the clear of holds_input
 *   fields       edit_field: the SLC_EDIT dispatch
 *   state        edit_state: the version 2 fields of the state block */
#include <stdio.h>
#include "sloop_edit.h"
#include "sloop_cmd.h"
#include "sloop_state.h"

/* ui.c's ui struct: the part the port keeps */
static struct {
    uint8_t view, group;        /* SLC_VIEW: the screen shown (SLV_*), its DRUMS group (SLV_D_*) */
    uint32_t step_sess;         /* ui.step_sess: the undo session of the layer edits, 0 = a new one at the next */
    uint8_t msg_seq;            /* moves with each message */
    char msg[SLS_MSG_LEN];      /* ui.msg, NUL padded (no NUL at full length) */
} ed;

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

/* ------------------------------------------------------------------------------------------------- the view --- */
/* The hook every change of context calls (another screen, another track): the held steps (Task 7) and the erase
 * keys (Task 9) are let go here, their edits kept. Nothing is held yet. */
static void ed_release(void)
{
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

/* SLS_VAL by screen (sloop_state.h); the screens of Tasks 7-9 add theirs here */
static void ed_vals(uint8_t *b)
{
    switch (ed.view) {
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
    b[SLS_HELD_N] = 0;                          /* (Task 7) */
    b[SLS_HELD_STEP] = 0xFF;
    b[SLS_MSG_SEQ] = ed.msg_seq;
    b[SLS_ER] = (uint8_t)((er_mute ? SLS_ER_MUTE : 0) | (erasing(&trk[er_trk % NTRK]) ? SLS_ER_NOW : 0));
    ed_put16(b + SLS_DMUTE, drum_mute);
    memcpy(b + SLS_MSG, ed.msg, SLS_MSG_LEN);
    ed_vals(b);
}
