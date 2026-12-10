/* SPDX-License-Identifier: GPL-3.0-only */
/* The performance layers on the key path (sloop_keys.c, spec 10.19 rows 141-146): PUNCH (SLOOP FX: the punch-in
 * effects, the throws, FADE, the dials) and ROLL (SLOOP ARP: note repeat at RATE), the views SLV_PUNCH and SLV_ROLL,
 * and the odd timings of Review Focus 1, 2 and 5. Through sloop_event, sloop_command, sloop_state, the pattern image
 * and the notes the tracks start (core_hits), on the host core. Each test runs in a fresh process: SLOOP keeps global
 * state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "slnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

/* SLOOP core.h track parameters the tests set through core_set_param, by their place next to the ids sloop_ids.h
 * names (as test_edit_keys.c, which checks them against their ranges) */
#define P_SCALE (SL_P_SLEN - 3)
#define P_QUANT (SL_P_SLEN - 2)
#define P_TRANS (SL_P_SLEN - 1)

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint8_t g_seq;
static uint8_t slc(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4)
{
    uint8_t c[SLNX_CMD_LEN] = { g_seq++, op, a0, a1, a2, a3, a4, 0 };
    unsigned sum = SLNX_CMD_SUM_SEED;
    for (int i = 0; i < SLNX_CMD_LEN - 1; i++) sum += c[i];
    c[SLNX_CMD_LEN - 1] = (uint8_t)sum;
    return sloop_command(c);
}
#define LO(v) ((uint8_t)((uint16_t)(int16_t)(v) & 0xFF))
#define HI(v) ((uint8_t)((uint16_t)(int16_t)(v) >> 8))
#define VIEW(v)                slc(SLC_VIEW, (v), 0, 0, 0, 0)
#define SEL(k)                 slc(SLC_SELECT, (k), 0, 0, 0, 0)
#define GLOBAL(id, m, v)       slc(SLC_GLOBAL, (id), (m), LO(v), HI(v), 0)
#define PARAM(k, id, m, v)     slc(SLC_PARAM, (k), (id), (m), LO(v), HI(v))
#define EDIT_SET(f, v)         slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define TRANSPORT(op)          slc(SLC_TRANSPORT, (op), 0, 0, 0, 0)
#define SET                    SLC_MODE_SET
#define ADD                    SLC_MODE_ADD
#define OK                     SLNX_RS_OK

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
/* the new project's stop is taken by the first block; track 0 polyphonic, held notes sustain, no arp, TRANSP 0 (as
 * test_edit_keys.c) */
static void setup(void)
{
    core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2);
    core_poly_sustain(0);
    core_set_param(0, P_TRANS, 0);
}

/* ------------------------------------------------------------------------------------------- the key event --- */
static uint8_t flags(int layer, int oct, int holds) { return (uint8_t)(layer | holds | (oct + 3) << SLK_OCT_SHIFT); }
static void ev(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint8_t e[4] = { status, d1, d2, 0 };
    sloop_event(e);
}
/* a key by its number k (a pad or a tile) down or up in the layer with the hold bits, then a block */
static void knum(uint32_t k, int down, int layer, int holds)
{
    ev(down ? SLNX_EV_ON : SLNX_EV_OFF, (uint8_t)(k | SLK_KEY), flags(layer, 0, holds));
    blocks(1);
}
static void tile(uint32_t k, int down, int holds) { knum(k, down, SLK_L_FX, holds); }
/* a piano key: pitch p down or up in the layer at octave 0, then a block */
static void pkey(uint8_t p, int down, int layer)
{
    ev(down ? SLNX_EV_ON : SLNX_EV_OFF, p, flags(layer, 0, 0));
    blocks(1);
}
/* a hold key changed (SLNX_EV_CTL): the hold bits now, in the layer */
static void ctl(int layer, int holds) { ev(SLNX_EV_CTL, 0, flags(layer, 0, holds)); }
/* ported from drums.c:132 key_of_lane: the white key of lane l (the pads send it) */
static uint32_t key_of_lane(uint32_t l)
{
    static const uint8_t K[7] = {0, 2, 4, 6, 7, 9, 11};
    return (l / 7u) * 12u + K[l % 7u];
}
static void pad(uint32_t lane, int down, int layer, int holds) { knum(key_of_lane(lane), down, layer, holds); }

/* ported from punch.c:448 punch_key, :455 PUNCH_BLACK, :457 punch_fx_of_key: the effect of key k (-1 none) */
static const uint8_t PUNCH_BLACK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static int punch_fx_of_key(uint32_t k)
{
    static const int8_t W[12] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6};
    int w = W[k % 12u];
    if (w >= 0) return (int)(k / 12u) * 7 + w;
    for (int i = 0; i < 11; i++)
        if (PUNCH_BLACK[i] == k) return 16 + i;
    return -1;
}
/* the white key of tile i (0..15): the key whose punch_key is i, as the Next's tiles send it */
static uint32_t white_key(uint32_t i) { return key_of_lane(i); }

static int punch_now(void) { return val(5); }         /* SLV_PUNCH: the effect held, -1 none */
static int throws_now(void) { return val(6); }        /* SLV_PUNCH: the throws, bit 0 REV, bit 1 ECHO */

/* the notes track k holds by a key now (seq.c live_held): none */
static int none_held(uint32_t k)
{
    uint32_t h[4];
    core_live_held(k, h);
    return !(h[0] | h[1] | h[2] | h[3]);
}
static int held_one(uint32_t k, uint32_t n)
{
    uint32_t h[4], want[4] = {0, 0, 0, 0};
    core_live_held(k, h);
    want[n >> 5] = 1u << (n & 31u);
    return !memcmp(h, want, sizeof h);
}
/* the one note track k holds by a key, -1 if not exactly one */
static int held_note(uint32_t k)
{
    uint32_t h[4];
    int n = -1, c = 0;
    core_live_held(k, h);
    for (uint32_t i = 0; i < 128u; i++)
        if ((h[i >> 5] >> (i & 31u)) & 1u) { n = (int)i; c++; }
    return c == 1 ? n : -1;
}
static uint32_t hits(void) { uint8_t n[4]; return core_hits(n); }
/* the FNV-1a hash of n blocks rendered */
static uint64_t hash_blocks(int n)
{
    int16_t b[CORE_FRAMES * 2];
    uint64_t h = 1469598103934665603ULL;
    while (n-- > 0) {
        core_render(b);
        const uint8_t *p = (const uint8_t *)b;
        for (size_t i = 0; i < sizeof b; i++) { h ^= p[i]; h *= 1099511628211ULL; }
    }
    return h;
}

/* the pattern image of the drum track (proto/sloop_pattern.h) */
static uint8_t g_img[SLP_IMAGE_LEN];
static const uint8_t *dstp(uint32_t i)
{
    CHECK(core_pattern_image(SLC_DRUMS, g_img, sizeof g_img) == SLP_IMAGE_LEN);
    return g_img + SLP_STEPS + SLP_STEP_LEN * i;
}
static int hit(uint32_t i, uint32_t l) { return (dstp(i)[SLP_D_ON + l / 8] >> (l % 8)) & 1; }
static int hit_lvl(uint32_t i, uint32_t l) { return (dstp(i)[SLP_D_LVL + l / 4] >> (2 * (l % 4))) & 3; }
static int hit_rat(uint32_t i, uint32_t l) { return (dstp(i)[SLP_D_RAT + l / 4] >> (2 * (l % 4))) & 3; }

/* armed on the selected track at the tempo with START NOTE: the first key starts the loop and records */
static void arm_tempo(void)
{
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);
    CHECK(EDIT_SET(SLE_REC_MODE, 1) == OK);
    CHECK(EDIT_SET(SLE_REC_START, 0) == OK);
}

/* seq.c:1985 ROLL_DEN: the hits a beat of each RATE; a hit every BEAT_U / den clock units, CORE_FRAMES x BPM units a
 * block */
static const uint32_t ROLL_DEN[5] = {2, 4, 8, 12, 16};
static uint32_t roll_units(uint32_t rate) { return (uint32_t)CORE_RATE * 60u / ROLL_DEN[rate]; }
static uint32_t block_units(void) { return (uint32_t)CORE_FRAMES * (uint32_t)core_global(SL_G_BPM); }
/* the hits of track k over n blocks: each gap between two hits is u / adv blocks, rounded down or up; *count the
 * hits. Returns 1 when every gap is so */
static int hits_every(uint32_t k, uint32_t u, int n, int *count)
{
    uint32_t adv = block_units(), lo = u / adv, hi = (u + adv - 1u) / adv;
    int last = -1, ok = 1;
    *count = 0;
    for (int i = 1; i <= n; i++) {
        blocks(1);
        if (!((hits() >> k) & 1u)) continue;
        if (last >= 0 && ((uint32_t)(i - last) < lo || (uint32_t)(i - last) > hi)) {
            printf("  gap %d blocks, expected %u..%u\n", i - last, (unsigned)lo, (unsigned)hi);
            ok = 0;
        }
        last = i;
        (*count)++;
    }
    return ok;
}
/* the blocks m hits of RATE r take, and a few more */
static int roll_window(uint32_t r, uint32_t m) { return (int)(m * roll_units(r) / block_units()) + 3; }
/* no note started on track k over n blocks */
static int quiet(uint32_t k, int n)
{
    hits();
    blocks(n);
    return !((hits() >> k) & 1u);
}

/* ------------------------------------------------------------------------------------------------- PUNCH --- */
/* every key of the 27 holds its own effect while down (punch.c punch_fx_of_key), and plays and records nothing */
static uint64_t punch_key_starts_effect_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK && st()[SLS_VIEW] == SLV_PUNCH);
    CHECK(punch_now() == -1);
    hits();
    for (uint32_t k = 0; k < 27; k++) {
        tile(k, 1, 0);
        if (punch_now() != punch_fx_of_key(k)) { CHECK(0); printf("  key %u: %d\n", (unsigned)k, punch_now()); }
        CHECK(core_keys_down() == 1u << k);
        tile(k, 0, 0);
        CHECK(punch_now() == -1 && core_keys_down() == 0);
    }
    for (uint32_t i = 0; i < 16; i++) {               /* the white tiles: the effects 0..15 in SLOOP's order */
        tile(white_key(i), 1, 0);
        CHECK(punch_now() == (int)i);
        tile(white_key(i), 0, 0);
    }
    CHECK(none_held(0) && hits() == 0);               /* nothing played */
    return fresh_ok();
}
/* the punch is in the mix (fx.c mix_block, punch_process): a held note, then LOW (key 14) or not */
static int g_with_punch;
static uint64_t punch_render(void)
{
    setup();
    pkey(60, 1, SLK_L_PLAY);
    blocks(100);
    CHECK(VIEW(SLV_PUNCH) == OK);
    if (g_with_punch) tile(14, 1, 0);
    CHECK(punch_now() == (g_with_punch ? 8 : -1));
    return hash_blocks(300);
}
static void test_punch_key_starts_effect(void)
{
    CHECK_FRESH(punch_key_starts_effect_body);
    g_with_punch = 0;
    uint64_t dry = in_fresh_process(punch_render);
    g_with_punch = 1;
    uint64_t wet = in_fresh_process(punch_render);
    CHECK(dry != 0 && wet != 0 && dry != wet);
}

/* row 146, one at a time: a new key takes over at once */
static uint64_t new_punch_takes_over_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK);
    tile(white_key(2), 1, 0);
    CHECK(punch_now() == 2);
    tile(white_key(9), 1, 0);
    CHECK(punch_now() == 9);
    tile(PUNCH_BLACK[4], 1, 0);
    CHECK(punch_now() == 20);
    tile(PUNCH_BLACK[4], 0, 0);                       /* the new one let go: the mix comes back (the others held) */
    CHECK(punch_now() == -1);
    tile(white_key(9), 0, 0);
    tile(white_key(2), 0, 0);
    CHECK(punch_now() == -1 && core_keys_down() == 0);
    return fresh_ok();
}
static void test_new_punch_takes_over(void) { CHECK_FRESH(new_punch_takes_over_body); }

/* the key taken over from is let go: the new effect stays (seq.c key_up KS_FX: only the key that started it) */
static uint64_t release_of_old_key_keeps_new_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK);
    tile(white_key(0), 1, 0);
    tile(white_key(15), 1, 0);
    tile(white_key(0), 0, 0);
    CHECK(punch_now() == 15);
    tile(white_key(15), 0, 0);
    CHECK(punch_now() == -1);
    return fresh_ok();
}
static void test_release_of_old_key_keeps_new(void) { CHECK_FRESH(release_of_old_key_keeps_new_body); }

/* the black tiles 5 6 7 / T Y U / G H J / B N send PUNCH_BLACK: the effects 16..26, KILL LOW .. FADE OUT */
static uint64_t black_tile_effects_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK);
    for (int i = 0; i < 11; i++) {
        tile(PUNCH_BLACK[i], 1, 0);
        CHECK(punch_now() == 16 + i);
        tile(PUNCH_BLACK[i], 0, 0);
        CHECK(punch_now() == -1);
    }
    return fresh_ok();
}
static void test_black_tile_effects(void) { CHECK_FRESH(black_tile_effects_body); }

/* ----------------------------------------------------------------------------------------------- throws --- */
/* ported from ui_input.c:938: in PUNCH the throws are the hold keys, live, at each key or hold key event */
static uint64_t throw_follows_hold_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK && throws_now() == 0);
    ctl(SLK_L_FX, SLK_H0);
    CHECK(throws_now() == 1);
    ctl(SLK_L_FX, SLK_H0 | SLK_H1);
    CHECK(throws_now() == 3);
    ctl(SLK_L_FX, SLK_H1);
    CHECK(throws_now() == 2);
    ctl(SLK_L_FX, 0);
    CHECK(throws_now() == 0);
    tile(white_key(3), 1, SLK_H1);                    /* the flags of a key event too */
    CHECK(throws_now() == 2);
    tile(white_key(3), 0, 0);
    CHECK(throws_now() == 0);
    return fresh_ok();
}
/* the throw is in the mix (fx.c:1184, every send to full): a held note with hold 0 down or not */
static int g_throw;
static uint64_t throw_render(void)
{
    setup();
    pkey(60, 1, SLK_L_PLAY);
    blocks(20);
    CHECK(VIEW(SLV_PUNCH) == OK);
    ctl(SLK_L_FX, g_throw ? SLK_H0 : 0);
    return hash_blocks(400);
}
static void test_throw_follows_hold(void)
{
    CHECK_FRESH(throw_follows_hold_body);
    g_throw = 0;
    uint64_t dry = in_fresh_process(throw_render);
    g_throw = 1;
    uint64_t thrown = in_fresh_process(throw_render);
    CHECK(dry != 0 && thrown != 0 && dry != thrown);
}

/* Review Focus 5: hold 0 already down as PUNCH opens (its CTL came on another screen): the throw starts with it */
static uint64_t throw_held_before_open_body(void)
{
    setup();
    ctl(SLK_L_PLAY, SLK_H0);
    blocks(2);
    CHECK(VIEW(SLV_PUNCH) == OK && throws_now() == 1);
    ctl(SLK_L_FX, 0);
    CHECK(throws_now() == 0);
    CHECK(VIEW(SLV_TRACKS) == OK);
    ctl(SLK_L_PLAY, SLK_H0 | SLK_H1);
    CHECK(VIEW(SLV_PUNCH) == OK && throws_now() == 3);
    return fresh_ok();
}
static void test_throw_held_before_open(void) { CHECK_FRESH(throw_held_before_open_body); }

/* Review Focus 5: closing PUNCH ends the throws there and then, as letting the hold key go would (ui_input.c:907); a
 * hold key event late from PUNCH does not start them again */
static int g_close;
static uint64_t throw_close_render(void)
{
    setup();
    pkey(60, 1, SLK_L_PLAY);
    blocks(20);
    CHECK(VIEW(SLV_PUNCH) == OK);
    ctl(SLK_L_FX, SLK_H0 | SLK_H1);
    CHECK(throws_now() == 3);
    blocks(100);
    if (g_close == 0) CHECK(VIEW(SLV_TRACKS) == OK);  /* closed, the hold keys still down */
    if (g_close == 1) ctl(SLK_L_FX, 0);               /* the hold keys let go instead */
    if (g_close == 3) {                               /* closed, then a hold key event late from PUNCH */
        CHECK(VIEW(SLV_TRACKS) == OK);
        ctl(SLK_L_FX, SLK_H0 | SLK_H1);
    }
    return hash_blocks(400);                          /* (2: neither, the throws go on) */
}
static uint64_t throw_ends_on_close_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK);
    ctl(SLK_L_FX, SLK_H1);
    CHECK(throws_now() == 2);
    CHECK(VIEW(SLV_TRACKS) == OK);
    ctl(SLK_L_PLAY, 0);                               /* let go off PUNCH: none when it opens again */
    CHECK(VIEW(SLV_PUNCH) == OK && throws_now() == 0);
    ctl(SLK_L_FX, SLK_H0);
    CHECK(throws_now() == 1);
    sloop_detached();                                 /* the app gone: no hold key is down, the throws end */
    CHECK(throws_now() == 0);
    CHECK(VIEW(SLV_TRACKS) == OK && VIEW(SLV_PUNCH) == OK && throws_now() == 0);
    return fresh_ok();
}
static void test_throw_ends_on_close(void)
{
    uint64_t h[4];
    CHECK_FRESH(throw_ends_on_close_body);
    for (g_close = 0; g_close < 4; g_close++) h[g_close] = in_fresh_process(throw_close_render);
    CHECK(h[0] != 0 && h[0] == h[1] && h[0] != h[2] && h[3] == h[0]);
}

/* the throws with a punch (row 142): both at once; a key down in the scan before its hold key leaves the punch on */
static uint64_t throw_with_punch_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK);
    ctl(SLK_L_FX, SLK_H0);
    tile(white_key(5), 1, SLK_H0);
    CHECK(punch_now() == 5 && throws_now() == 1);
    ev(SLNX_EV_ON, (uint8_t)(white_key(6) | SLK_KEY), flags(SLK_L_FX, 0, SLK_H0));   /* the same scan as hold 1 */
    ctl(SLK_L_FX, SLK_H0 | SLK_H1);
    blocks(1);
    CHECK(punch_now() == 6 && throws_now() == 3);
    tile(white_key(6), 0, SLK_H0 | SLK_H1);
    tile(white_key(5), 0, SLK_H0 | SLK_H1);
    CHECK(punch_now() == -1 && throws_now() == 3);    /* the punch out, the throws on */
    ctl(SLK_L_FX, 0);
    CHECK(throws_now() == 0);
    return fresh_ok();
}
static void test_throw_with_punch(void) { CHECK_FRESH(throw_with_punch_body); }

/* --------------------------------------------------------------------------------------------- FADE, dials --- */
/* ported from ui_layers.c:573: FADE 0..15 (SLOOP's SELECT in FX), through SLC_GLOBAL */
static uint64_t fade_global_range_body(void)
{
    setup();
    CHECK(SL_G_FXFADE_MIN == 0 && SL_G_FXFADE_MAX == 15 && SL_G_FXFADE_DEF == 0);
    CHECK(VIEW(SLV_PUNCH) == OK && val(4) == 0);
    CHECK(GLOBAL(SL_G_FXFADE, SET, 7) == OK && val(4) == 7 && core_global(SL_G_FXFADE) == 7);
    CHECK(GLOBAL(SL_G_FXFADE, SET, 20) == OK && val(4) == 15);
    CHECK(GLOBAL(SL_G_FXFADE, SET, -3) == OK && val(4) == 0);
    CHECK(GLOBAL(SL_G_FXFADE, ADD, 3) == OK && val(4) == 3);
    CHECK(GLOBAL(SL_G_FXFADE, ADD, 100) == OK && val(4) == 15);
    CHECK(GLOBAL(SL_G_FXFADE, ADD, -1) == OK && val(4) == 14);
    return fresh_ok();
}
static void test_fade_global_range(void) { CHECK_FRESH(fade_global_range_body); }

/* ported from ui_layers.c:503: FILTER -64..63, DUST and DUCK 0..127, TRK FLT (the selected track's) -64..63 */
static uint64_t fx_dials_ranges_body(void)
{
    setup();
    CHECK(SL_G_FILT_MIN == -64 && SL_G_FILT_MAX == 63 && SL_G_DUST_MIN == 0 && SL_G_DUST_MAX == 127);
    CHECK(SL_G_DUCK_MIN == 0 && SL_G_DUCK_MAX == 127 && SL_P_TFLT_MIN == -64 && SL_P_TFLT_MAX == 63);
    CHECK(VIEW(SLV_PUNCH) == OK);
    CHECK(GLOBAL(SL_G_FILT, SET, -100) == OK && val(0) == -64);
    CHECK(GLOBAL(SL_G_FILT, ADD, 200) == OK && val(0) == 63);
    CHECK(GLOBAL(SL_G_DUST, SET, 200) == OK && val(1) == 127);
    CHECK(GLOBAL(SL_G_DUST, SET, -5) == OK && val(1) == 0);
    CHECK(GLOBAL(SL_G_DUCK, ADD, 300) == OK && val(2) == 127);
    CHECK(GLOBAL(SL_G_DUCK, ADD, -1) == OK && val(2) == 126);
    CHECK(PARAM(0, SL_P_TFLT, SET, 99) == OK && val(3) == 63);
    CHECK(PARAM(0, SL_P_TFLT, ADD, -200) == OK && val(3) == -64);
    CHECK(PARAM(1, SL_P_TFLT, SET, 12) == OK && val(3) == -64);   /* the selected track's */
    CHECK(SEL(1) == OK && val(3) == 12);
    return fresh_ok();
}
static void test_fx_dials_ranges(void) { CHECK_FRESH(fx_dials_ranges_body); }

/* -------------------------------------------------------------------------------------------------- ROLL --- */
/* ported from seq.c:2043 roll_start, :2079 roll_block: a key held in ROLL hits at once, then every BEAT_U / ROLL_DEN
 * of RATE, stopped (from the press) or playing (on the grid); its up ends it */
static uint64_t roll_repeats_at_rate_body(void)
{
    int n;
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ROLL) == OK && val(0) == SL_G_ROLL_DEF);
    for (int playing = 0; playing < 2; playing++) {
        if (playing) { CHECK(TRANSPORT(SLC_TR_PLAY) == OK); blocks(2); }
        for (uint32_t r = 0; r < 5; r++) {
            uint32_t u = roll_units(r);
            CHECK(GLOBAL(SL_G_ROLL, SET, r) == OK && val(0) == (int)r);
            hits();
            ev(SLNX_EV_ON | SLC_DRUMS, (uint8_t)(key_of_lane(2) | SLK_KEY), flags(SLK_L_ROLL, 0, 0));
            uint32_t h = hits();                      /* (playing: at once, or at the grid just ahead) */
            if (!playing) CHECK(h == 1u << SLC_DRUMS);        /* stopped: at once */
            CHECK(hits_every(SLC_DRUMS, u, roll_window(r, 4), &n));
            if (n < 4) { CHECK(0); printf("  rate %u playing %d: %d hits\n", (unsigned)r, playing, n); }
            pad(2, 0, SLK_L_ROLL, 0);
            CHECK(quiet(SLC_DRUMS, roll_window(r, 2)));
        }
    }
    return fresh_ok();
}
static void test_roll_repeats_at_rate(void) { CHECK_FRESH(roll_repeats_at_rate_body); }

/* seq.c roll_hit: armed and playing, a roll records one hit a step, at the level of its hold key; faster than the
 * steps it is a ratchet (1/32 on 1/16 steps: x2), slower it leaves steps out (1/8: every other one) */
static uint64_t roll_records_hits_body(void)
{
    static const struct { uint32_t lane, rate; int holds, lvl, rat, every, min; } R[3] = {
        {2, 1, 0, SLP_LV_NORM, 0, 1, 3}, {3, 2, SLK_H1, SLP_LV_HARD, 1, 1, 3}, {4, 0, SLK_H0, SLP_LV_GHOST, 0, 2, 2},
    };
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    arm_tempo();
    pad(5, 1, SLK_L_PLAY, 0); pad(5, 0, SLK_L_PLAY, 0);   /* starts the loop */
    blocks(10);
    CHECK(VIEW(SLV_ROLL) == OK);
    uint32_t step = (uint32_t)CORE_RATE * 60u / 4u / block_units();   /* blocks a 1/16 step */
    for (int i = 0; i < 3; i++) {
        CHECK(GLOBAL(SL_G_ROLL, SET, R[i].rate) == OK);
        pad(R[i].lane, 1, SLK_L_ROLL, R[i].holds);
        blocks((int)(4u * step));                     /* (4 steps each: the three in one pass of 16) */
        pad(R[i].lane, 0, SLK_L_ROLL, R[i].holds);
        blocks(10);
    }
    CHECK(slc(SLC_TRANSPORT, SLC_TR_STOP, 0, 0, 0, 0) == OK);
    blocks(2);
    for (int i = 0; i < 3; i++) {
        int n = 0, gap = 1, last = -1;
        for (uint32_t s = 0; s < 16; s++) {
            if (!hit(s, R[i].lane)) continue;
            if (hit_lvl(s, R[i].lane) != R[i].lvl || hit_rat(s, R[i].lane) != R[i].rat) {
                CHECK(0);
                printf("  lane %u step %u: level %d ratchet %d\n", (unsigned)R[i].lane, (unsigned)s,
                       hit_lvl(s, R[i].lane), hit_rat(s, R[i].lane));
            }
            if (last >= 0 && (int)s - last != R[i].every) gap = 0;
            last = (int)s;
            n++;
        }
        if (n < R[i].min || !gap) { CHECK(0); printf("  lane %u: %d hits\n", (unsigned)R[i].lane, n); }
    }
    return fresh_ok();
}
static void test_roll_records_hits(void) { CHECK_FRESH(roll_records_hits_body); }

/* leaving ROLL ends every roll (as letting go of ARP, seq.c:2412), the pads' and the piano keys'; their ups come late
 * and change nothing; the keys play again */
static uint64_t roll_ends_on_view_leave_body(void)
{
    int n;
    uint32_t u = roll_units(1);
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ROLL) == OK);
    pad(4, 1, SLK_L_ROLL, 0);
    hits();
    CHECK(hits_every(SLC_DRUMS, u, roll_window(1, 3), &n) && n >= 3);
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(core_keys_down() == 0 && quiet(SLC_DRUMS, roll_window(1, 3)));
    pad(4, 0, SLK_L_PLAY, 0);                         /* its up, late */
    hits();
    pad(4, 1, SLK_L_PLAY, 0);                         /* a hit, once */
    CHECK(hits() == 1u << SLC_DRUMS && quiet(SLC_DRUMS, roll_window(1, 3)));
    pad(4, 0, SLK_L_PLAY, 0);
    CHECK(SEL(0) == OK && VIEW(SLV_ROLL) == OK);       /* a piano key's roll on a synth track */
    pkey(60, 1, SLK_L_ROLL);
    hits();
    CHECK(hits_every(0, u, roll_window(1, 3), &n) && n >= 3);
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(core_keys_down() == 0 && quiet(0, roll_window(1, 3)));
    pkey(60, 0, SLK_L_PLAY);
    pkey(60, 1, SLK_L_PLAY);
    CHECK(held_one(0, 60));
    pkey(60, 0, SLK_L_PLAY);
    CHECK(none_held(0));
    return fresh_ok();
}
static void test_roll_ends_on_view_leave(void) { CHECK_FRESH(roll_ends_on_view_leave_body); }

/* spec 10.19: a rolled key sounds the pitch it plays outside the layer (seq.c kb_map: TRANSP, SNAP, the octave) */
static uint64_t roll_synth_pitch_same_as_play_body(void)
{
    static const uint8_t P[5] = {60, 64, 48, 71, 76};
    uint8_t notes[4];
    setup();
    core_set_param(0, P_TRANS, 2);
    core_set_param(0, P_QUANT, 1);                    /* SNAP into C minor */
    core_set_param(0, P_SCALE, 2);
    for (int i = 0; i < 5; i++) {
        CHECK(VIEW(SLV_TRACKS) == OK);
        pkey(P[i], 1, SLK_L_PLAY);
        int n = held_note(0);
        pkey(P[i], 0, SLK_L_PLAY);
        CHECK(n >= 0 && n != P[i] && none_held(0));
        CHECK(VIEW(SLV_ROLL) == OK);
        core_hits(notes);
        pkey(P[i], 1, SLK_L_ROLL);
        CHECK((core_hits(notes) & 1u) && notes[0] == n && none_held(0));
        pkey(P[i], 0, SLK_L_ROLL);
    }
    return fresh_ok();
}
static void test_roll_synth_pitch_same_as_play(void) { CHECK_FRESH(roll_synth_pitch_same_as_play_body); }

/* the owner's ruling: a roll goes on when the transport stops, as on the FM-1 (seq.c roll_block, stopped: from its
 * last hit); a punch too. Only their key's up or leaving the layer ends them */
static uint64_t roll_survives_stop_body(void)
{
    int n;
    uint32_t u = roll_units(1);
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ROLL) == OK);
    CHECK(TRANSPORT(SLC_TR_PLAY) == OK);
    blocks(2);
    pad(6, 1, SLK_L_ROLL, 0);
    hits();
    CHECK(hits_every(SLC_DRUMS, u, roll_window(1, 3), &n) && n >= 2);
    CHECK(TRANSPORT(SLC_TR_STOP) == OK);
    blocks(1);
    CHECK(!core_playing() && core_keys_down() == 1u << key_of_lane(6));
    hits_every(SLC_DRUMS, u, roll_window(1, 1), &n);  /* (the first gap: from the grid to the stop) */
    CHECK(hits_every(SLC_DRUMS, u, roll_window(1, 4), &n) && n >= 3);
    pad(6, 0, SLK_L_ROLL, 0);
    CHECK(core_keys_down() == 0 && quiet(SLC_DRUMS, roll_window(1, 3)));
    CHECK(VIEW(SLV_PUNCH) == OK && TRANSPORT(SLC_TR_PLAY) == OK);   /* a punch held over the stop */
    blocks(2);
    tile(white_key(1), 1, 0);
    CHECK(TRANSPORT(SLC_TR_STOP) == OK);
    blocks(2);
    CHECK(punch_now() == 1);
    tile(white_key(1), 0, 0);
    CHECK(punch_now() == -1);
    return fresh_ok();
}
static void test_roll_survives_stop(void) { CHECK_FRESH(roll_survives_stop_body); }

/* --------------------------------------------------------------------------------------- Review Focus 1, 2 --- */
/* Review Focus 1: a key let go after its layer changed (the up comes in another layer) ends what its own down
 * started (seq.c kb_kind), and only that */
static uint64_t release_after_layer_change_body(void)
{
    setup();
    CHECK(VIEW(SLV_PUNCH) == OK);                     /* a punch, let go as PLAY: it ends */
    tile(white_key(7), 1, 0);
    CHECK(punch_now() == 7);
    pad(7, 0, SLK_L_PLAY, 0);
    CHECK(punch_now() == -1 && core_keys_down() == 0);
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ROLL) == OK);   /* a roll, let go as PLAY: it ends */
    pad(3, 1, SLK_L_ROLL, 0);
    pad(3, 0, SLK_L_PLAY, 0);
    CHECK(core_keys_down() == 0 && quiet(SLC_DRUMS, roll_window(1, 2)));
    CHECK(SEL(0) == OK && VIEW(SLV_TRACKS) == OK);     /* a note, let go in PUNCH: it ends, the punch stays */
    pkey(62, 1, SLK_L_PLAY);
    CHECK(held_one(0, 62));
    CHECK(VIEW(SLV_PUNCH) == OK);
    tile(white_key(10), 1, 0);
    pkey(62, 0, SLK_L_FX);
    CHECK(none_held(0) && punch_now() == 10);
    tile(white_key(10), 0, 0);
    CHECK(punch_now() == -1 && core_keys_down() == 0);
    CHECK(VIEW(SLV_TRACKS) == OK);                    /* a note on key 0 (F3), then a tile on key 0 in PUNCH: */
    pkey(53, 1, SLK_L_PLAY);
    CHECK(VIEW(SLV_PUNCH) == OK);
    tile(0, 1, 0);                                    /* the tile takes the key: the note ends */
    CHECK(punch_now() == 0 && none_held(0));
    tile(0, 0, 0);                                    /* the tile up ends its punch, the note held or not */
    CHECK(punch_now() == -1 && core_keys_down() == 0);
    tile(2, 1, 0);
    pkey(53, 0, SLK_L_FX);                            /* the note up ends nothing of the new punch */
    CHECK(punch_now() == 1);
    tile(2, 0, 0);
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_TRACKS) == OK);   /* a pad and a tile on one key number */
    pad(1, 1, SLK_L_PLAY, 0);
    CHECK(VIEW(SLV_PUNCH) == OK);
    tile(white_key(1), 1, 0);
    CHECK(punch_now() == 1);
    pad(1, 0, SLK_L_FX, 0);                           /* the pad up: the punch held on */
    CHECK(punch_now() == 1);
    tile(white_key(1), 0, 0);
    CHECK(punch_now() == -1 && core_keys_down() == 0);
    return fresh_ok();
}
static void test_release_after_layer_change(void) { CHECK_FRESH(release_after_layer_change_body); }

/* Review Focus 2: a key up that never comes; closing its layer lets go of every key held in it (the punch, the rolls,
 * the throws end), and only those; one layer straight to another replaces it */
static uint64_t view_change_releases_layer_keys_body(void)
{
    setup();
    pkey(60, 1, SLK_L_PLAY);                          /* a note of the play layer, held through PUNCH */
    CHECK(VIEW(SLV_PUNCH) == OK);
    tile(white_key(12), 1, 0);
    tile(PUNCH_BLACK[0], 1, 0);                       /* (their ups never come) */
    CHECK(punch_now() == 16 && core_keys_down() == (1u << 7 | 1u << white_key(12) | 1u << PUNCH_BLACK[0]));
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(core_keys_down() == 1u << 7 && held_one(0, 60));
    CHECK(VIEW(SLV_PUNCH) == OK && punch_now() == -1);
    tile(white_key(12), 0, 0);                        /* late ups: nothing */
    CHECK(core_keys_down() == 1u << 7 && held_one(0, 60) && punch_now() == -1);
    tile(white_key(13), 1, 0);                        /* PUNCH straight to ROLL: the punch ends, ROLL rolls */
    CHECK(punch_now() == 13);
    CHECK(VIEW(SLV_ROLL) == OK && core_keys_down() == 1u << 7);
    CHECK(VIEW(SLV_PUNCH) == OK && punch_now() == -1 && VIEW(SLV_ROLL) == OK);
    CHECK(SEL(SLC_DRUMS) == OK);
    ev(SLNX_EV_ON | SLC_DRUMS, (uint8_t)(key_of_lane(8) | SLK_KEY), flags(SLK_L_ROLL, 0, 0));   /* two at once */
    ev(SLNX_EV_ON | SLC_DRUMS, (uint8_t)(key_of_lane(9) | SLK_KEY), flags(SLK_L_ROLL, 0, 0));
    hits();
    int n;
    CHECK(hits_every(SLC_DRUMS, roll_units(1), roll_window(1, 3), &n) && n >= 3);
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(core_keys_down() == 1u << 7 && quiet(SLC_DRUMS, roll_window(1, 3)));
    CHECK(SEL(0) == OK);
    pkey(60, 0, SLK_L_PLAY);
    CHECK(none_held(0) && core_keys_down() == 0);
    return fresh_ok();
}
static void test_view_change_releases_layer_keys(void) { CHECK_FRESH(view_change_releases_layer_keys_body); }

/* -------------------------------------------------------------------------------------------------- views --- */
/* SLV_PUNCH: FILTER DUST DUCK TRK FLT, FADE, the effect held, the throws; SLV_ROLL: RATE; the others zero */
static uint64_t punch_view_values_body(void)
{
    setup();
    CHECK(GLOBAL(SL_G_FILT, SET, -20) == OK && GLOBAL(SL_G_DUST, SET, 50) == OK && GLOBAL(SL_G_DUCK, SET, 60) == OK);
    CHECK(PARAM(0, SL_P_TFLT, SET, 10) == OK && GLOBAL(SL_G_FXFADE, SET, 5) == OK);
    CHECK(VIEW(SLV_PUNCH) == OK);
    ctl(SLK_L_FX, SLK_H1);
    tile(PUNCH_BLACK[10], 1, SLK_H1);
    const uint8_t *s = st();
    CHECK(i16(s, SLS_VAL(0)) == -20 && i16(s, SLS_VAL(1)) == 50 && i16(s, SLS_VAL(2)) == 60);
    CHECK(i16(s, SLS_VAL(3)) == 10 && i16(s, SLS_VAL(4)) == 5 && i16(s, SLS_VAL(5)) == 26 && i16(s, SLS_VAL(6)) == 2);
    for (int i = 7; i < SLS_NVALS; i++) CHECK(i16(s, SLS_VAL(i)) == 0);
    for (int i = 0; i < 2 * SLS_TXT_LEN; i++) CHECK(s[SLS_TXT0 + i] == 0);
    tile(PUNCH_BLACK[10], 0, SLK_H1);
    CHECK(VIEW(SLV_ROLL) == OK);
    s = st();
    CHECK(i16(s, SLS_VAL(0)) == SL_G_ROLL_DEF && SL_G_ROLL_MIN == 0 && SL_G_ROLL_MAX == 4);
    for (int i = 1; i < SLS_NVALS; i++) CHECK(i16(s, SLS_VAL(i)) == 0);
    CHECK(GLOBAL(SL_G_ROLL, SET, 9) == OK && val(0) == 4);
    CHECK(GLOBAL(SL_G_ROLL, ADD, -1) == OK && val(0) == 3);
    return fresh_ok();
}
static void test_punch_view_values(void) { CHECK_FRESH(punch_view_values_body); }

int main(void)
{
    RUN(test_punch_key_starts_effect);
    RUN(test_new_punch_takes_over);
    RUN(test_release_of_old_key_keeps_new);
    RUN(test_black_tile_effects);
    RUN(test_throw_follows_hold);
    RUN(test_throw_held_before_open);
    RUN(test_throw_ends_on_close);
    RUN(test_throw_with_punch);
    RUN(test_fade_global_range);
    RUN(test_fx_dials_ranges);
    RUN(test_roll_repeats_at_rate);
    RUN(test_roll_records_hits);
    RUN(test_roll_ends_on_view_leave);
    RUN(test_roll_synth_pitch_same_as_play);
    RUN(test_roll_survives_stop);
    RUN(test_release_after_layer_change);
    RUN(test_view_change_releases_layer_keys);
    RUN(test_punch_view_values);
    T_DONE();
}
