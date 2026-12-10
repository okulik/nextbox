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
 * alternate would play below -3 (KEYS_OCT_MIN): there the second retakes the key. With CHORD or a 7-note scale under
 * WHITE the alternate key plays the same notes; for scales of 5, 6, 8 or 12 notes under WHITE it walks the scale from
 * another white key and may land on another degree (seq.c kb_pitch). A pad and its double send the same key: a key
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
 * on over a stop, as there. The layers SCALE and MIX come with task 5: their downs are ignored until then. */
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

/* the layer a view holds open: PUNCH FX, ROLL ARP, the others none */
static uint32_t keys_view_layer(uint32_t view)
{
    return view == SLV_PUNCH ? LY_FX : view == SLV_ROLL ? LY_ROLL : LY_PLAY;
}

/* SLC_VIEW, another view (edit_view): a layer view left lets go of every key held in it and of the layer, so the punch
 * and the rolls end (seq.c key_up, :2412 ARP up: the rolls end); a layer view opened holds its layer open (ly_lock,
 * as SLOOP's layer locked open). The throws are the hold keys down while the view is PUNCH, the ones already down as
 * it opens too, and none off it (ported from ui_input.c:907 and :938) */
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
}

/* the app detached (edit_detached): every key it held goes up, and its hold keys (the throws end) */
static void keys_release_all(void)
{
    uint32_t k;
    for (k = 0; k < KEYS_N; k++)
        if (ks.n[k] || ((ks.late >> k) & 1u))
            keys_let_go(k);
    fm1_in.buttons = 0;
    thr_req = 0;
}

void sloop_event(const uint8_t ev[4])
{
    uint32_t st = ev[0] & 0xF0u, d1 = ev[1], f = ev[2], layer = f & SLK_LAYER, k;
    int32_t oct;
    if (st != SLNX_EV_ON && st != SLNX_EV_OFF && st != SLNX_EV_CTL)
        return;
    keys_watch();                       /* (a track selected or a stop since the last block: before this key) */
    if (layer <= LY_ROLL) {             /* PLAY, FX, ERASE, ROLL */
        fm1_in.buttons = (f & SLK_H0 ? dyn_bit[0] : 0u) | (f & SLK_H1 ? dyn_bit[1] : 0u);
        ly_lock = (uint8_t)layer;
        thr_req = layer == LY_FX && ed.view == SLV_PUNCH ? keys_throws() : 0u;   /* (an event late from PUNCH: none) */
    } else if (st != SLNX_EV_OFF) {
        return;                         /* (SCALE and MIX: task 5; 4 and 7 are never sent) */
    }                                   /* (an up in another layer still ends what its down started) */
    if (st == SLNX_EV_CTL)
        return;                         /* a hold key changed: no key */
    if (d1 & SLK_KEY) {                 /* a pad or a tile: the key itself */
        k = d1 & 0x7Fu;
        if (k >= KEYS_N)
            return;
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
