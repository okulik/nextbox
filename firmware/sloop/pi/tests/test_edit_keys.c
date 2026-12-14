/* SPDX-License-Identifier: GPL-3.0-only */
/* The key path (sloop_keys.c, spec 10.19, row 147): the Next key events through SLOOP's own seq.c key_down and key_up,
 * the pitch to key map (row 43), the scales, chords, CHORD+ and TRANSP, the pads and their hit levels, the NOTES entry,
 * the pen, the arp, the ERASE keys, and the odd timings (Review Focus 2-5). Through sloop_event, sloop_command,
 * sloop_state and the pattern image, on the host core. Each test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "nbnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

/* SLOOP firmware/host/preview.c: a step of a track, written from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

/* SLOOP core.h track parameters the tests set through core_set_param, by their place next to the ids sloop_ids.h
 * names (P_AMODE .. P_TRANS sit before P_SLEN, P_VOICE two before P_PAN, P_CHORD after the SLICER four): checked
 * against their ranges in test_param_ids */
#define P_AMODE (SL_P_SLEN - 12)
#define P_AHOLD (SL_P_SLEN - 6)
#define P_ROOT  (SL_P_SLEN - 4)
#define P_SCALE (SL_P_SLEN - 3)
#define P_QUANT (SL_P_SLEN - 2)
#define P_TRANS (SL_P_SLEN - 1)
#define P_VOICE (SL_P_PAN - 2)
#define P_CHORD (SL_P_PAN + 10)
#define V_MONO  1

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint8_t g_seq;
static uint8_t slc(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4)
{
    uint8_t c[NBNX_CMD_LEN] = { g_seq++, op, a0, a1, a2, a3, a4, 0 };
    unsigned sum = NBNX_CMD_SUM_SEED;
    for (int i = 0; i < NBNX_CMD_LEN - 1; i++) sum += c[i];
    c[NBNX_CMD_LEN - 1] = (uint8_t)sum;
    return sloop_command(c);
}
#define LO(v) ((uint8_t)((uint16_t)(int16_t)(v) & 0xFF))
#define HI(v) ((uint8_t)((uint16_t)(int16_t)(v) >> 8))
#define EDIT_SET(f, v) slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define VIEW(v)        slc(SLC_VIEW, (v), 0, 0, 0, 0)
#define SEL(k)         slc(SLC_SELECT, (k), 0, 0, 0, 0)
#define STEP(i, d)     slc(SLC_STEP, (i), (d), 0, 0, 0)
#define OK             NBNX_RS_OK

static uint8_t g_s[SLS_LEN];
static const uint8_t *st(void)
{
    uint8_t ver = 0;
    memset(g_s, 0xEE, SLS_LEN);
    CHECK(sloop_state(g_s, SLS_LEN, &ver) == SLS_LEN);
    CHECK(ver == SLS_VER);
    return g_s;
}
static int16_t i16(const uint8_t *b, int off) { return (int16_t)(uint16_t)(b[off] | b[off + 1] << 8); }
static int16_t val(int i) { return i16(st(), SLS_VAL(i)); }
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
/* the new project's stop (transport_req 2) is taken by the first block, as nextboxd's blocks run before any op;
 * track 0 polyphonic, held notes sustain, no arp, TRANSP 0: its power-on sound (ANALOG 808 BOOM) has TRANSP -24, which
 * the keys play as on the FM-1, two octaves down */
static void setup(void)
{
    core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2);
    CHECK(core_param(0, P_TRANS) == -24);
    core_poly_sustain(0);
    core_set_param(0, P_TRANS, 0);
}

/* ------------------------------------------------------------------------------------------- the key event --- */
/* the flags byte (sloop_cmd.h SLK_*): the layer, the hold keys, the Next octave */
static uint8_t flags(int layer, int oct, int holds) { return (uint8_t)(layer | holds | (oct + 3) << SLK_OCT_SHIFT); }
static void ev(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint8_t e[4] = { status, d1, d2, 0 };
    sloop_event(e);
}
/* a piano key: pitch p down (1) or up (0), on the play layer at octave oct with the hold bits, then a block (key()
 * and pad() events each come in a block of their own: an up in the block of its down waits for the block) */
static void key(uint8_t p, int down, int oct, int holds)
{
    ev(down ? NBNX_EV_ON : NBNX_EV_OFF, p, flags(SLK_L_PLAY, oct, holds));
    blocks(1);
}
static void down(uint8_t p) { key(p, 1, 0, 0); }
static void up(uint8_t p) { key(p, 0, 0, 0); }
/* ported from drums.c:132 key_of_lane: the white key of lane l (the Next pads send it, sloop_cmd.h SLK_KEY) */
static uint8_t key_of_lane(uint32_t l)
{
    static const uint8_t K[7] = {0, 2, 4, 6, 7, 9, 11};
    return (uint8_t)((l / 7u) * 12u + K[l % 7u]);
}
static void pad(uint32_t lane, int down_, int holds)
{
    ev(down_ ? NBNX_EV_ON | SLC_DRUMS : NBNX_EV_OFF | SLC_DRUMS, key_of_lane(lane) | SLK_KEY,
       flags(SLK_L_PLAY, 0, holds));
    blocks(1);
}

/* the notes track k holds by a key now (seq.c live_held) equal exactly the n notes given */
static int held_is(uint32_t k, int n, const uint8_t *notes)
{
    uint32_t h[4], want[4] = {0, 0, 0, 0};
    core_live_held(k, h);
    for (int i = 0; i < n; i++) want[notes[i] >> 5] |= 1u << (notes[i] & 31u);
    int ok = !memcmp(h, want, sizeof h);
    if (!ok) {
        printf("  held:");
        for (uint32_t i = 0; i < 128; i++)
            if ((h[i >> 5] >> (i & 31u)) & 1u) printf(" %u", (unsigned)i);
        printf(", expected");
        for (int i = 0; i < n; i++) printf(" %u", (unsigned)notes[i]);
        printf("\n");
    }
    return ok;
}
#define HELD(...) held_is(0, (int)sizeof((uint8_t[]){__VA_ARGS__}), (uint8_t[]){__VA_ARGS__})
static int none_held(uint32_t k) { return held_is(k, 0, NULL); }

/* the pattern image of track k (proto/sloop_pattern.h) */
static uint8_t g_img[SLP_IMAGE_LEN];
static const uint8_t *img(uint32_t k) { CHECK(core_pattern_image(k, g_img, sizeof g_img) == SLP_IMAGE_LEN); return g_img; }
static const uint8_t *stp(uint32_t k, uint32_t i) { return img(k) + SLP_STEPS + SLP_STEP_LEN * i; }
static int on(uint32_t k, uint32_t i) { const uint8_t *s = stp(k, i); return s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N]; }
static int nn(uint32_t k, uint32_t i) { return stp(k, i)[SLP_S_N]; }
static int note(uint32_t k, uint32_t i, int j) { return stp(k, i)[SLP_S_NOTE + j]; }
static int hit(uint32_t i, uint32_t l) { return (stp(SLC_DRUMS, i)[SLP_D_ON + l / 8] >> (l % 8)) & 1; }
static int hit_lvl(uint32_t i, uint32_t l) { return (stp(SLC_DRUMS, i)[SLP_D_LVL + l / 4] >> (2 * (l % 4))) & 3; }
/* the level of lane l where it was recorded (the first step holding it), -1 if no step does */
static int lane_lvl(uint32_t l)
{
    for (uint32_t i = 0; i < SLP_NSTEP; i++)
        if (hit(i, l)) return hit_lvl(i, l);
    return -1;
}
/* a NOTE step on synth track k: one note */
static void put_note(uint32_t k, uint32_t i, uint8_t n0)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[0] = n0; b[4] = 1; b[5] = SLP_ST_NOTE; b[7] = 100;
    preview_step(k, i);
}
/* the peak of n blocks rendered */
static int peak(int n)
{
    int16_t b[CORE_FRAMES * 2];
    int m = 0;
    while (n-- > 0) {
        core_render(b);
        for (int i = 0; i < CORE_FRAMES * 2; i++) m = b[i] > m ? b[i] : -b[i] > m ? -b[i] : m;
    }
    return m;
}
/* armed on the selected track at the tempo with START NOTE: the first key starts the loop and records */
static void arm_tempo(void)
{
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);
    CHECK(EDIT_SET(SLE_REC_MODE, 1) == OK);
    CHECK(EDIT_SET(SLE_REC_START, 0) == OK);
}

/* ------------------------------------------------------------------------------------------------------------ */
static void test_param_ids(void)
{
    int32_t mn, mx, df;
    core_param_desc(P_AMODE, &mn, &mx, &df); CHECK(mn == 0 && mx == 14 && df == 0);
    core_param_desc(P_AHOLD, &mn, &mx, &df); CHECK(mn == 0 && mx == 1 && df == 0);
    core_param_desc(P_ROOT, &mn, &mx, &df);  CHECK(mn == 0 && mx == 11 && df == 0);
    core_param_desc(P_SCALE, &mn, &mx, &df); CHECK(mn == 0 && mx == 15 && df == 0);
    core_param_desc(P_QUANT, &mn, &mx, &df); CHECK(mn == 0 && mx == 2 && df == 0);
    core_param_desc(P_TRANS, &mn, &mx, &df); CHECK(mn == -24 && mx == 24 && df == 0);
    core_param_desc(P_CHORD, &mn, &mx, &df); CHECK(mn == 0 && mx == 5 && df == 0);
    CHECK(SLK_LAYER == 0x07 && SLK_H0 == 0x08 && SLK_H1 == 0x10 && SLK_OCT == 0xE0 && SLK_OCT_SHIFT == 5);
}

/* row 43: with KEYS OFF, CHORD OFF and TRANSP 0 each of the 24 piano keys plays the pitch it plays as a note */
static uint64_t keys_off_plays_as_today_body(void)
{
    static const int OCT[3] = {0, -2, 3};
    setup();
    for (int o = 0; o < 3; o++)
        for (int i = 0; i < 24; i++) {
            uint8_t p = (uint8_t)(48 + 12 * OCT[o] + i);
            key(p, 1, OCT[o], 0);
            if (!HELD(p)) { CHECK(0); printf("  pitch %u at octave %d\n", (unsigned)p, OCT[o]); }
            key(p, 0, OCT[o], 0);
            CHECK(none_held(0) && core_keys_down() == 0);
        }
    return fresh_ok();
}
static void test_keys_off_plays_as_today(void) { CHECK_FRESH(keys_off_plays_as_today_body); }

/* C3..E3 below SLOOP key 0 (F3): the key an octave up, one octave down */
static uint64_t c3_to_e3_map_one_octave_down_body(void)
{
    setup();
    down(48);
    CHECK(core_keys_down() == 1u << 7 && core_octave() == -1 && HELD(48));
    down(52);
    CHECK(core_keys_down() == (1u << 7 | 1u << 11) && core_octave() == -1 && HELD(48, 52));
    down(53);                                         /* F3: key 0, the octave as the Next has it */
    CHECK(core_keys_down() == (1u << 0 | 1u << 7 | 1u << 11) && core_octave() == 0 && HELD(48, 52, 53));
    up(48); up(52); up(53);
    CHECK(core_keys_down() == 0 && none_held(0));
    key(36, 1, -1, 0);                                /* the same at octave -1: key 7, octave -2 */
    CHECK(core_keys_down() == 1u << 7 && core_octave() == -2 && HELD(36));
    return fresh_ok();
}
static void test_c3_to_e3_map_one_octave_down(void) { CHECK_FRESH(c3_to_e3_map_one_octave_down_body); }

/* KEYS SNAP (seq.c kb_pitch, QNT 1): every key, rounded down into the scale (C minor) */
static uint64_t snap_rounds_into_scale_body(void)
{
    static const uint8_t IN[6] = {60, 61, 63, 64, 65, 71}, OUT[6] = {60, 60, 63, 63, 65, 70};
    setup();
    core_set_param(0, P_QUANT, 1);
    core_set_param(0, P_SCALE, 2);                    /* minor: C D D# F G G# A# */
    for (int i = 0; i < 6; i++) {
        down(IN[i]);
        CHECK(held_is(0, 1, &OUT[i]));
        up(IN[i]);
        CHECK(none_held(0));
    }
    return fresh_ok();
}
static void test_snap_rounds_into_scale(void) { CHECK_FRESH(snap_rounds_into_scale_body); }

/* KEYS WHITE (QNT 2): the white keys walk the scale from C4 = the root, the black keys are silent */
static uint64_t white_walks_scale_from_c4_root_body(void)
{
    static const uint8_t WHITE[7] = {60, 62, 64, 65, 67, 69, 71}, PENTA[7] = {60, 62, 64, 67, 69, 72, 74};
    setup();
    core_set_param(0, P_QUANT, 2);
    core_set_param(0, P_SCALE, 5);                    /* major pentatonic: C D E G A */
    for (int i = 0; i < 7; i++) {
        down(WHITE[i]);
        CHECK(held_is(0, 1, &PENTA[i]));
        up(WHITE[i]);
    }
    down(61);                                         /* C#4: silent */
    CHECK(none_held(0) && core_keys_down() == 1u << 8);
    up(61);
    down(48);                                         /* C3: the root an octave down */
    CHECK(HELD(48));
    up(48);
    core_set_param(0, P_ROOT, 2);                     /* KEY D: C4 plays D4 */
    down(60);
    CHECK(HELD(62));
    up(60);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_white_walks_scale_from_c4_root(void) { CHECK_FRESH(white_walks_scale_from_c4_root_body); }

/* chord mode (seq.c chord_notes): one key plays the triad of the scale built on its note */
static uint64_t chord_mode_plays_triad_body(void)
{
    setup();
    core_set_param(0, P_CHORD, 1);                    /* TRIAD; SCL off: the chords of the minor scale */
    down(60);
    CHECK(HELD(60, 63, 67));
    up(60);
    CHECK(none_held(0));
    core_set_param(0, P_SCALE, 1);                    /* major: C4 C E G, D4 D F A */
    down(60);
    CHECK(HELD(60, 64, 67));
    down(62);
    CHECK(HELD(60, 64, 67, 62, 65, 69));
    up(60); up(62);
    CHECK(none_held(0));
    down(61);                                         /* a black key in chord mode: silent (WHITE) */
    CHECK(none_held(0));
    up(61);
    return fresh_ok();
}
static void test_chord_mode_plays_triad(void) { CHECK_FRESH(chord_mode_plays_triad_body); }

/* CHORD+ (seq.c chord_revoice): F# held flips the third of the chord held, and back when let go */
static uint64_t chord_plus_modifier_revoices_body(void)
{
    setup();
    core_set_param(0, P_CHORD, 1);
    core_set_param(0, P_SCALE, 1);
    down(60);
    CHECK(HELD(60, 64, 67));
    down(66);                                         /* F#4 (key 13): minor */
    CHECK(HELD(60, 63, 67));
    up(66);
    CHECK(HELD(60, 64, 67));
    down(66);                                         /* held before the chord key: it plays minor at once */
    up(60);
    CHECK(none_held(0));
    down(62);
    CHECK(HELD(62, 66, 69));                          /* D minor -> D major */
    up(62); up(66);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_chord_plus_modifier_revoices(void) { CHECK_FRESH(chord_plus_modifier_revoices_body); }

static uint64_t transpose_applies_body(void)
{
    setup();
    core_set_param(0, P_TRANS, 2);
    down(60);
    CHECK(HELD(62));
    up(60);
    core_set_param(0, P_TRANS, -13);
    key(84, 1, 3, 0);                                 /* at octave 3 too */
    CHECK(HELD(71));
    key(84, 0, 3, 0);
    CHECK(none_held(0));
    return fresh_ok();
}
static void test_transpose_applies(void) { CHECK_FRESH(transpose_applies_body); }

/* the pads send SLOOP's key of their lane (drums.c key_of_lane | SLK_KEY): the hit is that lane (the pen lane) */
static uint64_t drum_pad_hits_lane_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_STEPS) == OK);
    for (uint32_t l = 0; l < 16; l++) {
        pad(l, 1, 0);
        CHECK(core_keys_down() == 1u << key_of_lane(l));
        CHECK(val(0) == (int)l);                      /* the hit set the pen lane (seq.c drum_input) */
        pad(l, 0, 0);
        CHECK(core_keys_down() == 0);
    }
    pad(2, 1, 0);
    CHECK(peak(40) > 0);                              /* and it sounds */
    pad(2, 0, 0);
    return fresh_ok();
}
static void test_drum_pad_hits_lane(void) { CHECK_FRESH(drum_pad_hits_lane_body); }

/* a pad and its double send one key: the double hits again, the key is up once both are */
static uint64_t double_same_lane_released_once_body(void)
{
    uint32_t k = key_of_lane(4);
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    arm_tempo();
    pad(4, 1, 0);                                     /* the pad: starts the loop, records */
    blocks(400);
    pad(4, 1, SLK_H1);                                /* its double, hard: a second hit, recorded */
    blocks(4);
    pad(4, 0, 0);                                     /* the pad up: the double still holds the key */
    CHECK(core_keys_down() == 1u << k);
    blocks(4);                                        /* (keyboard_block sees no change: nothing more) */
    CHECK(core_keys_down() == 1u << k);
    pad(4, 0, 0);
    CHECK(core_keys_down() == 0);
    blocks(4);
    int norm = 0, hard = 0;
    for (uint32_t i = 0; i < SLP_NSTEP; i++)
        if (hit(i, 4)) { norm += hit_lvl(i, 4) == SLP_LV_NORM; hard += hit_lvl(i, 4) == SLP_LV_HARD; }
    CHECK(norm == 1 && hard == 1);
    return fresh_ok();
}
static void test_double_same_lane_released_once(void) { CHECK_FRESH(double_same_lane_released_once_body); }

/* Review Focus 5 (row 144): hold 0 hits GHOST, hold 1 HARD, none NORM; the level is the hold state at the hit's own
 * event (a note pressed in the same scan as a hold key comes first, without it), a hold changed after the hit
 * leaves it */
static uint64_t level_from_hold_at_hit_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    arm_tempo();
    pad(5, 1, 0); pad(5, 0, 0);                       /* starts the loop */
    blocks(4);
    pad(0, 1, SLK_H0); blocks(2); pad(0, 0, SLK_H0);
    pad(1, 1, SLK_H1); blocks(2); pad(1, 0, SLK_H1);
    pad(2, 1, 0);                                     /* NORM, then hold 1 goes down while the pad is held */
    ev(NBNX_EV_CTL | SLC_DRUMS, 0, flags(SLK_L_PLAY, 0, SLK_H1));
    blocks(2);
    pad(2, 0, SLK_H1);
    pad(3, 1, SLK_H1);                                /* hold 1 still down: HARD; it goes up under the pad */
    ev(NBNX_EV_CTL | SLC_DRUMS, 0, flags(SLK_L_PLAY, 0, 0));
    pad(3, 0, 0);
    pad(6, 1, 0); pad(6, 0, 0);                       /* the CTL left no hold behind */
    pad(7, 1, SLK_H0 | SLK_H1); pad(7, 0, 0);         /* both: GHOST, as seq.c key_lvl reads OCT- first */
    blocks(4);
    CHECK(lane_lvl(5) == SLP_LV_NORM && lane_lvl(0) == SLP_LV_GHOST && lane_lvl(1) == SLP_LV_HARD);
    CHECK(lane_lvl(2) == SLP_LV_NORM && lane_lvl(3) == SLP_LV_HARD && lane_lvl(6) == SLP_LV_NORM);
    CHECK(lane_lvl(7) == SLP_LV_GHOST);
    return fresh_ok();
}
static void test_level_from_hold_at_hit(void) { CHECK_FRESH(level_from_hold_at_hit_body); }

/* row 147: recording moved to the key path; a note lands where core_note put it (REC_LAT unchanged) */
static int g_by_key;
static uint64_t record_one(void)
{
    setup();
    put_note(0, 12, 72);                              /* not empty: REC records at the tempo */
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == OK);
    blocks(2);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);   /* playing: records at once */
    blocks(1000);
    uint32_t before = core_track_digest(0);
    if (g_by_key) down(64); else core_note(0, 64, 1);
    blocks(300);
    if (g_by_key) up(64); else core_note(0, 64, 0);
    blocks(10);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_STOP, 0, 0, 0, 0) == OK);
    blocks(2);
    uint32_t after = core_track_digest(0);
    CHECK(after != before);
    return t_fail != fresh_base ? 0 : after;
}
static void test_records_like_before(void)
{
    fresh_base = t_fail;
    g_by_key = 0;
    uint64_t by_note = in_fresh_process(record_one);
    g_by_key = 1;
    uint64_t by_key = in_fresh_process(record_one);
    CHECK(by_note != 0 && by_key == by_note);
}

/* NOTES (ui_input.c seq_entry): a chord mode key enters the chord as it sounds, CHORD+ included */
static uint64_t notes_entry_takes_chord_body(void)
{
    setup();
    core_set_param(0, P_CHORD, 1);
    core_set_param(0, P_SCALE, 1);
    CHECK(VIEW(SLV_NOTES) == OK && val(0) == 0);
    down(60);
    CHECK(on(0, 0) && nn(0, 0) == 3 && note(0, 0, 0) == 60 && note(0, 0, 1) == 64 && note(0, 0, 2) == 67);
    up(60);
    CHECK(val(0) == 1);                               /* all up: the cursor moves on */
    down(66);                                         /* a CHORD+ modifier: writes nothing, the cursor stays */
    CHECK(!on(0, 1) && val(0) == 1);
    down(62);                                         /* D minor -> D major, as it sounds */
    CHECK(nn(0, 1) == 3 && note(0, 1, 0) == 62 && note(0, 1, 1) == 66 && note(0, 1, 2) == 69);
    up(62);
    CHECK(val(0) == 1);                               /* the modifier still down */
    up(66);
    CHECK(val(0) == 2);
    core_set_param(0, P_CHORD, 0);                    /* two keys together: both notes, through SNAP */
    core_set_param(0, P_QUANT, 1);
    down(60); down(64);
    up(60); up(64);
    CHECK(nn(0, 2) == 2 && note(0, 2, 0) == 60 && note(0, 2, 1) == 64 && val(0) == 3);
    core_set_param(0, P_SCALE, 2);
    down(64); up(64);                                 /* minor: E4 is entered as it plays, D#4 */
    CHECK(nn(0, 3) == 1 && note(0, 3, 0) == 63 && val(0) == 4);
    core_set_param(0, P_VOICE, V_MONO);               /* MONO: the last one */
    down(60); down(67); up(60); up(67);
    CHECK(nn(0, 4) == 1 && note(0, 4, 0) == 67 && val(0) == 5);
    return fresh_ok();
}
static void test_notes_entry_takes_chord(void) { CHECK_FRESH(notes_entry_takes_chord_body); }

/* the SEQ layer pen (seq.c key_down): the notes the keys play, a chord of the keys down together */
static uint64_t pen_follows_key_body(void)
{
    setup();
    core_set_param(0, P_QUANT, 1);
    core_set_param(0, P_SCALE, 2);
    down(64); up(64);                                 /* E4 plays D#4 (SNAP, minor) */
    CHECK(VIEW(SLV_STEPS) == OK && val(0) == 63);
    CHECK(VIEW(SLV_TRACKS) == OK);
    down(60); down(67); up(60); up(67);               /* together: the pen is the chord */
    CHECK(VIEW(SLV_STEPS) == OK && val(0) == 60);
    CHECK(STEP(2, 1) == OK && STEP(2, 0) == OK);
    CHECK(on(0, 2) && nn(0, 2) == 2 && note(0, 2, 0) == 60 && note(0, 2, 1) == 67);
    CHECK(VIEW(SLV_TRACKS) == OK);
    down(62); up(62);                                 /* alone again: one note */
    CHECK(VIEW(SLV_STEPS) == OK && STEP(4, 1) == OK && STEP(4, 0) == OK);
    CHECK(on(0, 4) && nn(0, 4) == 1 && note(0, 4, 0) == 62);
    return fresh_ok();
}
static void test_pen_follows_key(void) { CHECK_FRESH(pen_follows_key_body); }

/* the arp latches the keys (seq.c arp_add, held_key #191): a latched chord follows TRANSP as the keys would */
static uint64_t arp_latches_keys_body(void)
{
    uint32_t l[65];
    setup();
    core_set_param(0, P_AMODE, 1);                    /* UP */
    core_set_param(0, P_AHOLD, 1);
    down(60); down(64);
    up(60); up(64);
    CHECK(core_arp_notes(0, l) == 2 && l[0] == 60 && l[1] == 64);   /* latched */
    core_set_param(0, P_TRANS, 2);
    CHECK(core_arp_notes(0, l) == 2 && l[0] == 62 && l[1] == 66);   /* it follows the keys */
    down(67); up(67);                                 /* a new chord replaces it */
    CHECK(core_arp_notes(0, l) == 1 && l[0] == 69);
    return fresh_ok();
}
static void test_arp_latches_keys(void) { CHECK_FRESH(arp_latches_keys_body); }

/* row 147: ERASE on the key path; a chord mode key erases every note of its chord */
static uint64_t erase_chord_erases_all_notes_body(void)
{
    setup();
    core_set_param(0, P_CHORD, 1);                    /* TRIAD, SCL off: C4 is C D# G */
    put_note(0, 0, 60); put_note(0, 1, 63); put_note(0, 2, 67); put_note(0, 3, 64);
    CHECK(VIEW(SLV_ERASE) == OK);
    ev(NBNX_EV_ON, 60, flags(SLK_L_ERASE, 0, 0));
    CHECK(!on(0, 0) && !on(0, 1) && !on(0, 2) && on(0, 3) && note(0, 3, 0) == 64);
    CHECK(none_held(0));                              /* nothing played */
    CHECK(st()[SLS_ER] & SLS_ER_NOW);
    ev(NBNX_EV_OFF, 60, flags(SLK_L_ERASE, 0, 0));
    blocks(1);
    CHECK(!(st()[SLS_ER] & SLS_ER_NOW));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK && on(0, 0) && on(0, 1) && on(0, 2));   /* one erase, one undo */
    return fresh_ok();
}
static void test_erase_chord_erases_all_notes(void) { CHECK_FRESH(erase_chord_erases_all_notes_body); }

/* ERASE on the drum track: a black key (every double sends key 1, F#3) toggles MUTE mode; then a pad mutes its lane */
static uint64_t erase_drum_black_toggles_mute_body(void)
{
    uint8_t e = flags(SLK_L_ERASE, 0, 0);
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ERASE) == OK);
    ev(NBNX_EV_ON | SLC_DRUMS, 1 | SLK_KEY, e);
    CHECK(st()[SLS_ER] & SLS_ER_MUTE);
    ev(NBNX_EV_OFF | SLC_DRUMS, 1 | SLK_KEY, e);
    CHECK(st()[SLS_ER] & SLS_ER_MUTE);                /* (the key up: nothing) */
    ev(NBNX_EV_ON | SLC_DRUMS, key_of_lane(2) | SLK_KEY, e);
    CHECK(i16(st(), SLS_DMUTE) == 1 << 2);
    ev(NBNX_EV_OFF | SLC_DRUMS, key_of_lane(2) | SLK_KEY, e);
    CHECK(i16(st(), SLS_DMUTE) == 1 << 2);
    ev(NBNX_EV_ON | SLC_DRUMS, 1 | SLK_KEY, e);       /* back to erasing */
    ev(NBNX_EV_OFF | SLC_DRUMS, 1 | SLK_KEY, e);
    CHECK(!(st()[SLS_ER] & SLS_ER_MUTE) && i16(st(), SLS_DMUTE) == 1 << 2);
    return fresh_ok();
}
static void test_erase_drum_black_toggles_mute(void) { CHECK_FRESH(erase_drum_black_toggles_mute_body); }

/* Review Focus 3: a down and an up applied before the same block (a very fast tap): the hit sounds and records */
static uint64_t down_up_same_block_hits_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    arm_tempo();
    pad(3, 1, 0); pad(3, 0, 0);                       /* starts the loop */
    CHECK(peak(40) > 0);
    blocks(400);
    ev(NBNX_EV_ON | SLC_DRUMS, key_of_lane(9) | SLK_KEY, flags(SLK_L_PLAY, 0, SLK_H1));   /* the same block */
    ev(NBNX_EV_OFF | SLC_DRUMS, key_of_lane(9) | SLK_KEY, flags(SLK_L_PLAY, 0, 0));
    CHECK(peak(40) > 0);
    blocks(4);
    CHECK(lane_lvl(3) == SLP_LV_NORM && lane_lvl(9) == SLP_LV_HARD);
    CHECK(core_keys_down() == 0);
    CHECK(SEL(0) == OK);                              /* a synth key: it records and sounds too (recording follows) */
    blocks(200);
    CHECK((st()[SLS_REC] & SLS_R_REC) && st()[SLS_REC_TRK] == 0);
    uint32_t before = core_track_digest(0);
    ev(NBNX_EV_ON, 67, flags(SLK_L_PLAY, 0, 0));      /* the same block */
    ev(NBNX_EV_OFF, 67, flags(SLK_L_PLAY, 0, 0));
    CHECK(HELD(67) && core_keys_down() == 1u << 14);  /* its up waits for the block */
    blocks(1);
    CHECK(none_held(0) && core_keys_down() == 0);
    blocks(4);
    CHECK(core_track_digest(0) != before);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_STOP, 0, 0, 0, 0) == OK);
    blocks(4000);                                     /* (every tail gone) */
    CHECK(peak(20) == 0);
    ev(NBNX_EV_ON, 67, flags(SLK_L_PLAY, 0, 0));
    ev(NBNX_EV_OFF, 67, flags(SLK_L_PLAY, 0, 0));
    CHECK(peak(40) > 0);
    return fresh_ok();
}
static void test_down_up_same_block_hits(void) { CHECK_FRESH(down_up_same_block_hits_body); }

/* Review Focus 4: the key up comes with the octave of its time; it ends the note its down started */
static uint64_t octave_change_while_held_body(void)
{
    setup();
    key(65, 1, 0, 0);                                 /* F4: key 12 */
    CHECK(HELD(65));
    key(65, 0, 1, 0);                                 /* the octave went up meanwhile (65 there is key 0) */
    CHECK(none_held(0) && core_keys_down() == 0);
    key(48, 1, 0, 0);                                 /* C3: key 7, an octave down */
    key(60, 1, 0, 0);                                 /* C4: key 7 is held, so key 19 an octave down */
    CHECK(HELD(48, 60) && core_keys_down() == (1u << 7 | 1u << 19));
    key(48, 0, 1, 0);                                 /* the ups at other octaves: each ends its own key */
    CHECK(HELD(60) && core_keys_down() == 1u << 19);
    key(60, 0, -1, 0);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_octave_change_while_held(void) { CHECK_FRESH(octave_change_while_held_body); }

/* C3..E3 and C4..E4 share keys 7..11: the second of a pair held takes key + 12 an octave down (the same pitch), so
 * both sound; each up ends its own key, in either order */
static uint64_t octave_pair_held_together_body(void)
{
    setup();
    for (int order = 0; order < 2; order++) {
        uint8_t first = order ? 60 : 48, second = order ? 48 : 60;
        down(first); down(second);
        CHECK(HELD(48, 60) && core_keys_down() == (1u << 7 | 1u << 19));
        up(48);
        CHECK(HELD(60));
        up(60);
        CHECK(none_held(0) && core_keys_down() == 0);
    }
    down(52); down(64);                               /* E3 and E4: keys 11 and 23 */
    CHECK(HELD(52, 64) && core_keys_down() == (1u << 11 | 1u << 23));
    up(64); up(52);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_octave_pair_held_together(void) { CHECK_FRESH(octave_pair_held_together_body); }

/* the alternate key plays the same chord in chord mode (a 7-note scale: WHITE walks a whole octave of degrees from
 * key 19; for scales of 5, 6, 8 or 12 notes under WHITE or SNAP it may land on another degree, seq.c kb_pitch) */
static uint64_t octave_pair_same_chord_body(void)
{
    setup();
    core_set_param(0, P_CHORD, 1);
    core_set_param(0, P_SCALE, 1);                    /* major: C E G */
    down(60); down(48);                               /* C4 on key 7, C3 on key 19 two octaves down */
    CHECK(core_keys_down() == (1u << 7 | 1u << 19));
    CHECK(HELD(60, 64, 67, 48, 52, 55));
    up(60); up(48);
    down(48); down(60);                               /* the other order: C4 on key 19 */
    CHECK(core_keys_down() == (1u << 7 | 1u << 19));
    CHECK(HELD(60, 64, 67, 48, 52, 55));
    up(48); up(60);
    down(50); down(62);                               /* D3 and D4: D minor in C major, D F A */
    CHECK(HELD(50, 53, 57, 62, 65, 69));
    up(50); up(62);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_octave_pair_same_chord(void) { CHECK_FRESH(octave_pair_same_chord_body); }

/* at the lowest Next octave (-2) C3 is key 7 at octave -3: the alternate would be -4, which SLOOP has not (the arp
 * keeps a key's octave + 3 in 3 bits, seq.c:1546): C3 pressed under C4 retakes key 7 instead; C4 under C3 still takes
 * key 19 (octave -3) */
static uint64_t octave_pair_floor_arp_body(void)
{
    uint32_t l[65];
    setup();
    core_set_param(0, P_AMODE, 1);                    /* UP, not latched */
    key(36, 1, -2, 0);                                /* C4 at octave -2: key 7, octave -2 */
    key(24, 1, -2, 0);                                /* C3: key 7 held, no octave -4: retaken */
    CHECK(core_keys_down() == 1u << 7 && core_octave() == -3);
    CHECK(core_arp_notes(0, l) == 1 && l[0] == 24);
    key(36, 0, -2, 0);                                /* (its key was retaken: the count goes to 1) */
    key(24, 0, -2, 0);
    CHECK(core_keys_down() == 0 && core_arp_notes(0, l) == 0);
    key(24, 1, -2, 0);                                /* the other order: C4 takes key 19 at octave -3 */
    key(36, 1, -2, 0);
    CHECK(core_keys_down() == (1u << 7 | 1u << 19) && core_octave() == -3);
    CHECK(core_arp_notes(0, l) == 2 && l[0] == 24 && l[1] == 36);
    key(24, 0, -2, 0);
    key(36, 0, -2, 0);
    CHECK(core_keys_down() == 0 && core_arp_notes(0, l) == 0);
    return fresh_ok();
}
static void test_octave_pair_floor_arp(void) { CHECK_FRESH(octave_pair_floor_arp_body); }

/* Review Focus 2: a key up lost; the next press of the key ends the stuck note first */
static uint64_t repress_ends_stuck_note_body(void)
{
    setup();
    down(60);
    CHECK(HELD(60));
    core_set_param(0, P_TRANS, 2);                    /* (its up never came) */
    down(60);
    CHECK(HELD(62) && core_keys_down() == 1u << 7);
    up(60);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_repress_ends_stuck_note(void) { CHECK_FRESH(repress_ends_stuck_note_body); }

/* Review Focus 2 for the pads: a pad and its double send one key, so a lost up leaves it counted; a change of track
 * or a stop lets it go (no NOTES entry or pen chord waits on it) */
static uint64_t lost_pad_up_cleared_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    pad(4, 1, 0);                                     /* (its up never comes) */
    pad(4, 1, 0);                                     /* pressed again: a hit, still counted */
    pad(4, 0, 0);
    CHECK(core_keys_down() == 1u << key_of_lane(4));
    CHECK(SEL(0) == OK);
    blocks(1);
    CHECK(core_keys_down() == 0);
    pad(4, 0, 0);                                     /* a late up: nothing */
    CHECK(core_keys_down() == 0);
    CHECK(VIEW(SLV_NOTES) == OK && val(0) == 0);
    down(60); up(60);                                 /* the NOTES entry moves on again */
    CHECK(on(0, 0) && note(0, 0, 0) == 60 && val(0) == 1);
    CHECK(VIEW(SLV_TRACKS) == OK && SEL(SLC_DRUMS) == OK);   /* a stop does it too */
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == OK);
    blocks(4);
    pad(6, 1, 0);
    CHECK(core_keys_down() == 1u << key_of_lane(6));
    blocks(100);
    CHECK(core_keys_down() == 1u << key_of_lane(6));  /* (playing on: held) */
    CHECK(slc(SLC_TRANSPORT, SLC_TR_STOP, 0, 0, 0, 0) == OK);
    blocks(2);
    CHECK(core_keys_down() == 0);
    return fresh_ok();
}
static void test_lost_pad_up_cleared(void) { CHECK_FRESH(lost_pad_up_cleared_body); }

/* the two layers never sent (4, 7) and a piano key in MIX (its keys are the tiles: test_edit_perf.c): nothing, but an
 * up; events that are no key */
static uint64_t other_layers_ignored_body(void)
{
    static const int L[3] = {4, SLK_L_MIX, 7};
    setup();
    uint32_t d = core_state_digest();
    for (int i = 0; i < 3; i++) {
        ev(NBNX_EV_ON, 60, flags(L[i], 0, 0));
        CHECK(none_held(0) && core_keys_down() == 0 && core_octave() == 0);
        ev(NBNX_EV_OFF, 60, flags(L[i], 0, 0));
    }
    down(60);                                         /* its up in another layer still ends it */
    ev(NBNX_EV_OFF, 60, flags(SLK_L_FX, 0, 0));
    blocks(1);
    CHECK(none_held(0) && core_keys_down() == 0);
    ev(0xA0, 60, flags(SLK_L_PLAY, 0, 0));            /* not a key event */
    ev(NBNX_EV_ON, 12 | SLK_KEY, flags(SLK_L_PLAY, 0, 0));
    CHECK(HELD(65));                                  /* (a key number is a key on a synth track too) */
    ev(NBNX_EV_OFF, 12 | SLK_KEY, flags(SLK_L_PLAY, 0, 0));
    blocks(1);
    ev(NBNX_EV_ON, 27 | SLK_KEY, flags(SLK_L_PLAY, 0, 0));    /* no such key */
    ev(NBNX_EV_ON, 100, flags(SLK_L_PLAY, 0, 0));     /* out of the 27 keys at octave 0 */
    ev(NBNX_EV_OFF, 30, flags(SLK_L_PLAY, 0, 0));     /* an up with no down */
    ev(NBNX_EV_ON, 101, flags(SLK_L_PLAY, 4, 0));     /* octave 4 (SLK_OCT 7, never sent): SLOOP stops at 3 */
    ev(NBNX_EV_ON, 12, flags(SLK_L_PLAY, -3, 0));     /* C3 at octave -3 (SLK_OCT 0, never sent): would be -4 */
    CHECK(none_held(0) && core_keys_down() == 0 && core_state_digest() == d);
    return fresh_ok();
}
static void test_other_layers_ignored(void) { CHECK_FRESH(other_layers_ignored_body); }

/* the app detached: the keys it held are let go (no NOTES entry waits for them) */
static uint64_t detach_releases_held_keys_body(void)
{
    setup();
    CHECK(VIEW(SLV_NOTES) == OK);
    down(60);
    CHECK(HELD(60) && on(0, 0) && core_keys_down() == 1u << 7);
    sloop_detached();
    CHECK(none_held(0) && core_keys_down() == 0);
    up(60);                                           /* its late up: nothing */
    CHECK(VIEW(SLV_NOTES) == OK && val(0) == 0);
    down(62); up(62);                                 /* the entry writes and moves on again */
    CHECK(note(0, 0, 0) == 62 && val(0) == 1);
    return fresh_ok();
}
static void test_detach_releases_held_keys(void) { CHECK_FRESH(detach_releases_held_keys_body); }

static uint64_t erase_op_retired_body(void)
{
    setup();
    put_note(0, 0, 60);
    CHECK(VIEW(SLV_ERASE) == OK);
    CHECK(slc(SLC_ERASE, 0, 60, 1, 0, 0) == NBNX_RS_BADOP && on(0, 0));
    return fresh_ok();
}
static void test_erase_op_retired(void) { CHECK_FRESH(erase_op_retired_body); }

/* The names of an enum (core_param_name, core_global_name: gen_ids writes the KEY and ROLL names of the Next app
 * from them); "" for another kind of parameter or a value out of range */
static void test_enum_names(void)
{
    CHECK(strcmp(core_param_name(SL_P_CHORD, 1), "TRIAD") == 0 && strcmp(core_param_name(SL_P_CHORD, 5), "POWER") == 0);
    CHECK(strcmp(core_param_name(SL_P_SCALE, 2), "MIN") == 0 && strcmp(core_param_name(SL_P_SCALE, 15), "DIMWH") == 0);
    CHECK(strcmp(core_param_name(SL_P_QUANT, 2), "WHITE") == 0 && strcmp(core_global_name(SL_G_ROLL, 3), "32T") == 0);
    CHECK(core_param_name(SL_P_CHORD, 6)[0] == 0 && core_param_name(SL_P_CHORD, -1)[0] == 0);
    CHECK(core_param_name(SL_P_LEVEL, 0)[0] == 0 && core_global_name(1000, 0)[0] == 0);
}

int main(void)
{
    RUN(test_param_ids);
    RUN(test_keys_off_plays_as_today);
    RUN(test_c3_to_e3_map_one_octave_down);
    RUN(test_snap_rounds_into_scale);
    RUN(test_white_walks_scale_from_c4_root);
    RUN(test_chord_mode_plays_triad);
    RUN(test_chord_plus_modifier_revoices);
    RUN(test_transpose_applies);
    RUN(test_drum_pad_hits_lane);
    RUN(test_double_same_lane_released_once);
    RUN(test_level_from_hold_at_hit);
    RUN(test_records_like_before);
    RUN(test_notes_entry_takes_chord);
    RUN(test_pen_follows_key);
    RUN(test_arp_latches_keys);
    RUN(test_erase_chord_erases_all_notes);
    RUN(test_erase_drum_black_toggles_mute);
    RUN(test_down_up_same_block_hits);
    RUN(test_octave_change_while_held);
    RUN(test_octave_pair_held_together);
    RUN(test_octave_pair_same_chord);
    RUN(test_octave_pair_floor_arp);
    RUN(test_repress_ends_stuck_note);
    RUN(test_lost_pad_up_cleared);
    RUN(test_other_layers_ignored);
    RUN(test_detach_releases_held_keys);
    RUN(test_erase_op_retired);
    RUN(test_enum_names);
    T_DONE();
}
