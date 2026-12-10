/* SPDX-License-Identifier: GPL-3.0-only */
/* The Next key event (spec 10.19, row 147; proto/sloop_cmd.h SLK_*): every Next key goes through SLOOP's own key code,
 * seq.c key_down / key_up, as the keys of the FM-1 keybed do: kb_map and kb_pitch (the song key, SCALE, KEYS SNAP and
 * WHITE, TRANSP), chord mode and CHORD+, the keys the arp latches, the drum lanes and their level (key_lvl), the
 * ERASE keys (a chord erased whole), the SEQ layer pen. Included by sloop_core.c after sloop_edit.c, so seq.c's
 * statics are in scope; never compiled alone, built with -w like the rest of sloop_core.c. Audio thread only:
 * nextboxd hands each event to sloop_event (the engine_t event hook) before the block it lands in, where the FM-1 runs
 * seq.c keyboard_block.
 *
 * What the FM-1 panel gives comes in the flags byte of each event: the layer (ly_lock, as a layer locked open), the
 * hold keys (fm1_in.buttons: dyn_bit[0] hold 0, dyn_bit[1] hold 1, SLOOP's OCT- and OCT+) and the octave (song.octave,
 * set for each key as it goes down). key_down and key_up are called at once, one per event in ring order, so a down
 * and its up in one block both happen (keyboard_block, reading fm1_in.notes once a block, would see neither).
 * fm1_in.notes and kb_prev are kept equal, so keyboard_block sees no change.
 *
 * Two Next keys can map to one SLOOP key. C3..E3 are keys 7..11 an octave down, the keys of C4..E4: a pitch whose key
 * another Next key holds takes key + 12 one octave down instead (the same pitch: 53 + (k + 12) + 12 (oct - 1) =
 * 53 + k + 12 oct, and 19..23 are keys), so Z and Q held together both sound. Not at the lowest octave, where the
 * alternate would play below -3 (KEYS_OCT_MIN): there the second retakes the key. With CHORD or a 7-note (heptatonic)
 * scale under WHITE the alternate key plays the same notes; for other scales (5, 6, 8 or 12 notes) the alternate may
 * walk from another white key and land on another degree (seq.c kb_pitch). A pad and its double send the same key: a key
 * down is counted, a second down on a key held releases it and presses it again (the double hits again; on one Next
 * key it means its up was lost, and the note it left ends), and it goes up when the count is back to 0; a key held by
 * its number also goes up at a change of track or a stop (keys_block). Each pitch remembers the key it went down on:
 * its up (the same d1, the octave of its own time) ends that key, not the one the pitch would be now (Review Focus 4),
 * whatever layer the up comes in, and its next down ends it if its up was lost. A key up in the block its down came in
 * (a very fast tap, or events bunched by a stall) waits for that block to render (keys_block), so the note sounds
 * (Review Focus 3). A key down on a key held in another layer takes it: a pitch that held it is let go (its up ends
 * nothing more); the presses of a key number cannot be told apart, so it goes up with the last of them.
 *
 * The layers (plan 5a task 4): PUNCH (SLOOP FX: the punch-in effects, seq.c key_down KS_FX, and the throws) and ROLL
 * (ARP: note repeat, KS_ROLL) are views (SLC_VIEW SLV_PUNCH, SLV_ROLL) that hold their layer open as ly_lock; leaving
 * one lets go of every key held in it (keys_view), as letting go of FX or ARP does on the FM-1. A punch or a roll goes
 * on over a stop, as there.
 *
 * KEY (SLOOP SCALE) and MIX (GLO) are the layers SLOOP's UI runs (seq.c key_down LY_SCALE / LY_MIX: lk_q, then
 * ui_layers.c layer_key): their keys never reach key_down; their downs go to sloop_edit.c, KEY with the pitch class of
 * the key (row 149: the piano rows, on every track), MIX with the key number of a tile (a pitch there does nothing).
 * Only the MIX tile A holds something, a fill: its up ends it whatever layer it comes in, and so does leaving MIX, the
 * app going and STOP (seq.c seq_stop); a change of track does not (the fill is the song's, and the tile is no pad).
 * The hold keys have no part in KEY or MIX. The codes of the KEY view are drawn at the octave of the last event. */
#include "slnx.h"

#define KEYS_N    27u                   /* the FM-1 keys, key 0 = F3 */
#define KEYS_NONE KEYS_N

_Static_assert(SLK_L_PLAY == LY_PLAY && SLK_L_FX == LY_FX && SLK_L_ERASE == LY_ERASE && SLK_L_ROLL == LY_ROLL &&
               SLK_L_SCALE == LY_SCALE && SLK_L_MIX == LY_MIX, "SLK_L_* are SLOOP's LY_*");

static struct {
    uint8_t n[KEYS_N];                  /* the Next keys down on key k: at most 2 (a pad and its double) */
    uint8_t layer[KEYS_N];              /* the layer key k went down in */
    uint8_t pk[128];                    /* the key pitch p went down on, + 1 (0: up) */
    uint32_t fresh;                     /* bit k: key k went down since the last block */
    uint32_t late;                      /* bit k: key k is up (count 0), its key_up waits for the block (keys_block) */
    uint32_t bykey;                     /* bit k: key k went down by its number (a pad, a tile: SLK_KEY) */
    uint32_t mix;                       /* bit k: key k went down in MIX (seq.c KS_UI), its up goes there */
    int8_t oct;                         /* the Next octave of the last event (SLK_OCT - 3) */
    uint8_t sel, playing;               /* song.sel and song.playing at the last block */
} ks;

/* once, from core_init: each layer button and hold key as an fm1_in.buttons bit (on the FM-1 its UI sets them) */
static void keys_init(void)
{
    uint32_t l;
    for (l = LY_FX; l < LY_COUNT; l++)
        ly_bit[l] = 1u << l;
    dyn_bit[0] = 1u << 8;
    dyn_bit[1] = 1u << 9;
}

/* the octaves SLOOP plays keys in (ui_input.c:1249 clamps its octave buttons so): seq.c:1546 keeps a held key's
 * octave + 3 in 3 bits for the arp, so one below -3 would come back as +4 */
#define KEYS_OCT_MIN (-3)
#define KEYS_OCT_MAX 3

/* row 147, row 43: the SLOOP key of a pitch at the Next octave oct, *oct_out the octave it plays in (C3..E3: one
 * down). KEYS_NONE: no key plays the pitch at that octave, or only outside KEYS_OCT_MIN..KEYS_OCT_MAX (the Next sends
 * octaves -2..3: never) */
static uint32_t keys_pitch_to_k(uint32_t pitch, int32_t oct, int32_t *oct_out)
{
    int32_t k = (int32_t)pitch - 53 - 12 * oct;
    if (k < 0) {
        k += 12;
        oct--;
    }
    *oct_out = oct;
    return k >= 0 && k < (int32_t)KEYS_N && oct >= KEYS_OCT_MIN && oct <= KEYS_OCT_MAX ? (uint32_t)k : KEYS_NONE;
}

/* ported from seq.c:2406 keyboard_block: key k down or up, kb_prev after it (key_down sees the keys down before it) */
static void keys_key(uint32_t k, int down)
{
    uint32_t bit = 1u << k;
    if (down) {
        key_down(k);
        fm1_in.notes |= bit;
        kb_prev |= bit;
    } else {
        key_up(k);
        fm1_in.notes &= ~bit;
        kb_prev &= ~bit;
    }
}

/* a Next key down on key k in the layer; a note played goes to the NOTES entry (the pen: key_down writes it) */
static void keys_down(uint32_t k, uint32_t layer)
{
    uint32_t bit = 1u << k, p;
    if (ks.n[k] || (ks.late & bit))
        keys_key(k, 0);                 /* held: released first */
    if (ks.n[k] && ks.layer[k] != layer)
        for (p = 0; p < 128u; p++)      /* held in another layer: a pitch on it lets go (Review Focus 1) */
            if (ks.pk[p] == k + 1u) {
                ks.pk[p] = 0;
                if (ks.n[k])
                    ks.n[k]--;
            }
    ks.late &= ~bit;
    ks.fresh |= bit;
    keys_key(k, 1);
    ks.layer[k] = (uint8_t)layer;
    if (ks.n[k] < 2u)
        ks.n[k]++;
    if (layer == LY_PLAY)
        ed_entry_key(k);
}

/* a Next key on key k up: the key goes up with the last of them, after the block if it went down in this one */
static void keys_up(uint32_t k)
{
    if (!ks.n[k] || --ks.n[k])
        return;
    if (ks.fresh & 1u << k) {
        ks.late |= 1u << k;
        return;
    }
    keys_key(k, 0);
    ed_entry_let_go();
}

static void keys_let_go(uint32_t k);

/* a key held by its number (a pad, a tile) goes up when the selected track changes or the transport stops: a pad and
 * its double send one key, so a lost up of either leaves the count at 1 and no later press ends it (a pitch knows its
 * own down: its next press does). Not at a stop a punch or a roll, which go on over a stop as on the FM-1 (closing the
 * layer lets go of them). Seen after each block and before each event. */
static void keys_watch(void)
{
    uint32_t k, sel = song.sel != ks.sel;
    if (ks.bykey && (sel || (ks.playing && !song.playing)))
        for (k = 0; k < KEYS_N; k++)
            if (((ks.bykey >> k) & 1u) && (sel || (kb_kind[k] != KS_FX && kb_kind[k] != KS_ROLL)))
                keys_let_go(k);
    ks.sel = song.sel;
    ks.playing = song.playing != 0;
}

/* after each block (core_render): the key ups that waited for it, and keys_watch */
static void keys_block(void)
{
    uint32_t k, late = ks.late;
    ks.fresh = ks.late = 0;
    if (late) {
        for (k = 0; k < KEYS_N; k++)
            if ((late >> k) & 1u)
                keys_key(k, 0);
        ed_entry_let_go();
    }
    keys_watch();
}

/* key k up whatever its count (no up will come for it): a late up of a pitch on it does nothing */
static void keys_let_go(uint32_t k)
{
    uint32_t p;
    ks.n[k] = 0;
    ks.late &= ~(1u << k);
    ks.bykey &= ~(1u << k);
    keys_key(k, 0);
    for (p = 0; p < 128u; p++)
        if (ks.pk[p] == k + 1u)
            ks.pk[p] = 0;
}

/* the view left the layer: every key held in it goes up, as letting go of the layer button does */
static void keys_view_left(uint32_t old_layer)
{
    uint32_t k;
    for (k = 0; k < KEYS_N; k++)
        if ((ks.n[k] || ((ks.late >> k) & 1u)) && ks.layer[k] == old_layer)
            keys_let_go(k);
}

/* ported from ui_input.c:938 (FX + OCT- / OCT+, held: REV THROW / ECHO THROW): the throws of the hold keys down */
static uint8_t keys_throws(void)
{
    return (uint8_t)((fm1_in.buttons & dyn_bit[0] ? 1u : 0u) | (fm1_in.buttons & dyn_bit[1] ? 2u : 0u));
}

/* ported from ui_layers.c:918-957 (layer_screen_draw LY_SCALE: the white keys, their notes or in chord mode their
 * chords, in the scale, the root lit): the code of each Next piano key (sloop_state.h SLS_KEYC), key i the pitch
 * kbd_base + i at the octave of the last event, as SLOOP key k (the one its down would press, keys_pitch_to_k). A key
 * that plays nothing (seq.c kb_pitch: a black key in WHITE or chord mode) is SLS_KC_SILENT; SLOOP draws only its 16
 * white keys, and leaves the label of a silent one empty */
static void keys_codes(uint8_t c[SLS_KEYC_N])
{
    const track_t *t = TSEL;
    uint32_t root = (uint32_t)trk[0].p[P_ROOT] % 12u, mask = SCALE_MASK[clamp(trk[0].p[P_SCALE], 0, NSCALES - 1)];
    uint32_t i, k, pc, n, m, in, kind;
    int32_t o;
    uint8_t ch[4];
    for (i = 0; i < SLS_KEYC_N; i++) {
        k = keys_pitch_to_k((uint32_t)(48 + 12 * ks.oct + (int32_t)i), ks.oct, &o);
        n = k == KEYS_NONE ? KB_SILENT : kb_scaled(t) ? kb_pitch(t, k, o) : kb_map(t, k);
        c[i] = SLS_KC_SILENT;
        if (n == KB_SILENT)
            continue;
        pc = (53u + k) % 12u;
        kind = 0;
        if (!is_drum(t) && t->p[P_CHORD]) {           /* chord mode: the chord this key plays */
            m = chord_notes(t, n, ch);
            if (!m)
                continue;
            kind = t->p[P_CHORD] == 5 ? SLS_KC_5 : m > 1u && ch[1] - ch[0] == 3 ? SLS_KC_M : 0u;
            pc = ch[0] % 12u;
            in = 1;
        } else {
            in = (mask >> ((pc + 12u - root) % 12u)) & 1u;
        }
        c[i] = (uint8_t)(pc | kind | (in ? SLS_KC_SCALE : 0u) | (pc == root ? SLS_KC_ROOT : 0u));
    }
}

/* the MIX keys held go up: no up will come for them (the fill ends) */
static void keys_mix_let_go(void)
{
    ks.mix = 0;
    fill_held = 0;
}

/* the layer a view holds open: PUNCH FX, ROLL ARP, the others none (KEY and MIX hold none: their keys never reach
 * key_down) */
static uint32_t keys_view_layer(uint32_t view)
{
    return view == SLV_PUNCH ? LY_FX : view == SLV_ROLL ? LY_ROLL : LY_PLAY;
}

/* SLC_VIEW, another view (edit_view): a layer view left lets go of every key held in it and of the layer, so the punch,
 * the rolls and a fill held end (seq.c key_up, :2412 ARP up: the rolls end); a layer view opened holds its layer open
 * (ly_lock, as SLOOP's layer locked open). The throws are the hold keys down while the view is PUNCH, the ones already
 * down as it opens too, and none off it (ported from ui_input.c:907 and :938) */
static void keys_view(uint32_t old_view, uint32_t view)
{
    uint32_t old_layer = keys_view_layer(old_view), layer = keys_view_layer(view);
    if (old_layer != LY_PLAY) {
        keys_view_left(old_layer);
        ly_lock = LY_PLAY;
    }
    if (layer != LY_PLAY)
        ly_lock = (uint8_t)layer;
    thr_req = view == SLV_PUNCH ? keys_throws() : 0u;
    if (old_view == SLV_MIX)
        keys_mix_let_go();              /* (SLOOP: GLO let go, the fill ends with its key) */
}

/* the app detached (edit_detached): every key it held goes up, and its hold keys (the throws end) */
static void keys_release_all(void)
{
    uint32_t k;
    for (k = 0; k < KEYS_N; k++)
        if (ks.n[k] || ((ks.late >> k) & 1u))
            keys_let_go(k);
    keys_mix_let_go();
    fm1_in.buttons = 0;
    thr_req = 0;
}

/* a key down in KEY or MIX (ui_layers.c layer_key, the down): KEY the key of the song, the pitch class of a pitch or
 * of a key number (SLOOP: (53 + k) % 12); MIX a tile, by its key number. A pitch held already lets go of what its
 * down started (its up was lost); it then holds nothing */
static void keys_ui_down(uint32_t layer, uint32_t d1)
{
    uint32_t k = d1 & 0x7Fu;
    if (!(d1 & SLK_KEY)) {
        if (ks.pk[d1]) {
            keys_up(ks.pk[d1] - 1u);
            ks.pk[d1] = 0;
        }
        if (layer == LY_SCALE)
            ed_scale_key(d1 % 12u);
        return;
    }
    if (k >= KEYS_N)
        return;
    if (layer == LY_SCALE) {
        ed_scale_key((53u + k) % 12u);
    } else {
        ks.mix |= 1u << k;
        ed_mix_key(k, 1);
    }
}

void sloop_event(const uint8_t ev[4])
{
    uint32_t st = ev[0] & 0xF0u, d1 = ev[1], f = ev[2], layer = f & SLK_LAYER, k;
    int32_t oct;
    if (st != SLNX_EV_ON && st != SLNX_EV_OFF && st != SLNX_EV_CTL)
        return;
    keys_watch();                       /* (a track selected or a stop since the last block: before this key) */
    ks.oct = (int8_t)((int32_t)(f >> SLK_OCT_SHIFT) - 3);
    if (layer <= LY_ROLL) {             /* PLAY, FX, ERASE, ROLL */
        fm1_in.buttons = (f & SLK_H0 ? dyn_bit[0] : 0u) | (f & SLK_H1 ? dyn_bit[1] : 0u);
        ly_lock = (uint8_t)layer;
        thr_req = layer == LY_FX && ed.view == SLV_PUNCH ? keys_throws() : 0u;   /* (an event late from PUNCH: none) */
    } else if (st == SLNX_EV_ON && (layer == LY_SCALE || layer == LY_MIX)) {
        keys_ui_down(layer, d1);
        return;
    } else if (st != SLNX_EV_OFF) {
        return;                         /* (a hold key in KEY or MIX: no part there; 4 and 7 are never sent) */
    }                                   /* (an up in another layer still ends what its down started) */
    if (st == SLNX_EV_CTL)
        return;                         /* a hold key changed: no key */
    if (d1 & SLK_KEY) {                 /* a pad or a tile: the key itself */
        k = d1 & 0x7Fu;
        if (k >= KEYS_N)
            return;
        if (st == SLNX_EV_OFF && ((ks.mix >> k) & 1u)) {
            ks.mix &= ~(1u << k);       /* a MIX key up (seq.c key_up KS_UI) */
            ed_mix_key(k, 0);
        }
    } else if (st == SLNX_EV_ON) {
        if (ks.pk[d1]) {                /* down already: its up was lost */
            keys_up(ks.pk[d1] - 1u);
            ks.pk[d1] = 0;
        }
        k = keys_pitch_to_k(d1, (int32_t)(f >> SLK_OCT_SHIFT) - 3, &oct);
        if (k == KEYS_NONE)
            return;
        if (ks.n[k] && k + 12u < KEYS_N && !ks.n[k + 12u] && oct > KEYS_OCT_MIN) {   /* another Next key holds */
            k += 12u;                   /* it: the same pitch an octave of keys up, one octave down */
            oct--;
        }
        song.octave = (int8_t)oct;
    } else {                            /* the key its down went to */
        k = ks.pk[d1];
        if (!k)
            return;
        k--;
        ks.pk[d1] = 0;
    }
    if (st == SLNX_EV_ON) {
        keys_down(k, layer);
        if (d1 & SLK_KEY) {
            ks.bykey |= 1u << k;
        } else {
            ks.bykey &= ~(1u << k);
            ks.pk[d1] = (uint8_t)(k + 1u);   /* (after keys_down: a press of another layer let go of its pitches) */
        }
    } else {
        keys_up(k);
    }
}
