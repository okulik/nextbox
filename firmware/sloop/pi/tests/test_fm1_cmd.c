/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP command set (proto/sloop_cmd.h) and state block (proto/sloop_state.h) through the engine hooks
 * sloop_command and sloop_state, on the host core. Each test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "nbnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_ids.h"
#include "sloop_bank.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

/* SLOOP firmware/host/preview.c: the step a preview_step writes is read from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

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

static void read_state(uint8_t b[SLS_LEN])
{
    uint8_t ver = 0;
    memset(b, 0xEE, SLS_LEN);
    CHECK(sloop_state(b, SLS_LEN, &ver) == SLS_LEN);
    CHECK(ver == SLS_VER);
}
static int16_t i16(const uint8_t *b, int off) { return (int16_t)(uint16_t)(b[off] | b[off + 1] << 8); }
static uint16_t u16(const uint8_t *b, int off) { return (uint16_t)(b[off] | b[off + 1] << 8); }
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
static void setup(void) { core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); }

static int bank_row(uint32_t engine, const char *name)
{
    for (int i = 0; i < SLB_N; i++)
        if (slb_engine[i] == engine && !strcmp(slb_name[i], name)) return i;
    return -1;
}

static uint64_t bank_all_resolve_body(void)
{
    uint32_t e = 99, p = 99;
    setup();
    for (uint32_t i = 0; i < SLB_N; i++) {
        CHECK(sloop_bank_resolve(i, &e, &p) == 0);
        CHECK(e == slb_engine[i]);
        CHECK(!strcmp(core_preset_name(e, p), slb_name[i]));
        CHECK(sloop_bank_of(e, p) == i);
    }
    CHECK(sloop_bank_resolve(SLB_N, &e, &p) == -1);
    CHECK(sloop_bank_of(SL_NENGINES, 0) == SLS_SOUND_NONE);
    return fresh_ok();
}
static void test_bank_all_resolve(void) { CHECK_FRESH(bank_all_resolve_body); }

static uint64_t sound_set_and_add_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_SOUND, 1, SLC_MODE_SET, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(u16(s, SLS_TRK(1) + SLS_T_SOUND) == 0);
    CHECK(s[SLS_TRK(1) + SLS_T_ENGINE] == 0);
    CHECK(!strcmp(core_preset_name(core_track_engine(1), core_track_preset(1)), "808 BOOM"));
    CHECK(slc(SLC_SOUND, 1, SLC_MODE_ADD, LO(-1), HI(-1), 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(u16(s, SLS_TRK(1) + SLS_T_SOUND) == SLB_N - 1);
    CHECK(s[SLS_TRK(1) + SLS_T_ENGINE] == slb_engine[SLB_N - 1]);
    CHECK(!strcmp(core_preset_name(core_track_engine(1), core_track_preset(1)), slb_name[SLB_N - 1]));
    CHECK(slc(SLC_SOUND, 1, SLC_MODE_ADD, 2, 0, 0) == NBNX_RS_OK);   /* wraps forward too */
    read_state(s);
    CHECK(u16(s, SLS_TRK(1) + SLS_T_SOUND) == 1);
    return fresh_ok();
}
static void test_sound_set_and_add(void) { CHECK_FRESH(sound_set_and_add_body); }

static uint64_t kit_add_wraps_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_SOUND, SLC_DRUMS, SLC_MODE_SET, LO(SL_NKITS - 1), HI(SL_NKITS - 1), 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(u16(s, SLS_TRK(3) + SLS_T_SOUND) == SL_NKITS - 1);
    CHECK(core_drum_kit_get() == SL_NKITS - 1);
    CHECK(slc(SLC_SOUND, SLC_DRUMS, SLC_MODE_ADD, 1, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(u16(s, SLS_TRK(3) + SLS_T_SOUND) == 0);
    CHECK(core_drum_kit_get() == 0);
    CHECK(s[SLS_TRK(3) + SLS_T_ENGINE] == SLS_ENGINE_DRUMS);
    return fresh_ok();
}
static void test_kit_add_wraps(void) { CHECK_FRESH(kit_add_wraps_body); }

static uint64_t global_bpm_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_GLOBAL, SL_G_BPM, SLC_MODE_ADD, 5, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(i16(s, SLS_BPM) == 95);
    CHECK(slc(SLC_GLOBAL, SL_G_BPM, SLC_MODE_SET, LO(9999), HI(9999), 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(i16(s, SLS_BPM) == SL_G_BPM_MAX);
    CHECK(slc(SLC_GLOBAL, SL_G_TUNE, SLC_MODE_SET, LO(-20), HI(-20), 0) == NBNX_RS_OK);   /* a negative i16 */
    read_state(s);
    CHECK(i16(s, SLS_TUNE) == -20);
    return fresh_ok();
}
static void test_global_bpm(void) { CHECK_FRESH(global_bpm_body); }

static uint64_t param_level_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_PARAM, 2, SL_P_LEVEL, SLC_MODE_SET, 64, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(i16(s, SLS_TRK(2) + SLS_T_LEVEL) == 64);
    CHECK(core_param(2, SL_P_LEVEL) == 64);
    CHECK(slc(SLC_PARAM, 2, SL_P_LEVEL, SLC_MODE_ADD, LO(-4), HI(-4)) == NBNX_RS_OK);
    read_state(s);
    CHECK(i16(s, SLS_TRK(2) + SLS_T_LEVEL) == 60);
    CHECK(slc(SLC_PARAM, 0, SL_P_MUTE, SLC_MODE_SET, 1, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_TRK(0) + SLS_T_FLAGS] == SLS_TF_MUTE);
    return fresh_ok();
}
static void test_param_level(void) { CHECK_FRESH(param_level_body); }

/* track 4 (the drums): its LVL on TRACKS is the drum level SL_G_DRLVL, as SLOOP ui_input.c:306-307 tracks_edit */
static uint64_t drum_track_level_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_PARAM, 3, SL_P_LEVEL, SLC_MODE_SET, 64, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(core_global(SL_G_DRLVL) == 64 && i16(s, SLS_TRK(3) + SLS_T_LEVEL) == 64);
    CHECK(core_param(3, SL_P_LEVEL) == SL_P_LEVEL_DEF);          /* 104: untouched */
    CHECK(slc(SLC_PARAM, 3, SL_P_LEVEL, SLC_MODE_ADD, LO(-4), HI(-4)) == NBNX_RS_OK);
    CHECK(core_global(SL_G_DRLVL) == 60);
    return fresh_ok();
}
static void test_drum_track_level(void) { CHECK_FRESH(drum_track_level_body); }

static uint64_t drum_level_add_clamps_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_PARAM, 3, SL_P_LEVEL, SLC_MODE_SET, 3, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_PARAM, 3, SL_P_LEVEL, SLC_MODE_ADD, LO(-10), HI(-10)) == NBNX_RS_OK);
    read_state(s);
    CHECK(core_global(SL_G_DRLVL) == 0 && i16(s, SLS_TRK(3) + SLS_T_LEVEL) == 0);
    CHECK(core_param(3, SL_P_LEVEL) == SL_P_LEVEL_DEF);
    CHECK(slc(SLC_PARAM, 3, SL_P_LEVEL, SLC_MODE_SET, 120, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_PARAM, 3, SL_P_LEVEL, SLC_MODE_ADD, 20, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(core_global(SL_G_DRLVL) == 127 && i16(s, SLS_TRK(3) + SLS_T_LEVEL) == 127);
    CHECK(core_param(3, SL_P_LEVEL) == SL_P_LEVEL_DEF);
    return fresh_ok();
}
static void test_drum_level_add_clamps(void) { CHECK_FRESH(drum_level_add_clamps_body); }

static uint64_t badargs_body(void)
{
    static const uint8_t bad[][6] = {
        { SLC_TRANSPORT, 3, 0, 0, 0, 0 },
        { SLC_SELECT, 4, 0, 0, 0, 0 },
        { SLC_SOLO, 0x10, 0, 0, 0, 0 },
        { SLC_VIEW, SLV_N, 0, 0, 0, 0 },
        { SLC_VIEW, SLV_DRUMS, SLV_D_SOUND + 1, 0, 0, 0 },
        { SLC_REC, SLR_DROP + 1, 0, 0, 0, 0 },
        { SLC_EDIT, 0xFF, SLC_MODE_SET, 0, 0, 0 },               /* no such field */
        { SLC_EDIT, SLE_REC_LEN, 2, 1, 0, 0 },                   /* mode 2 */
        { SLC_EDIT, SLE_REC_LEN, SLC_MODE_SET, 20, 0, 0 },       /* 16, 32 or 64 only */
        { SLC_EDIT, SLE_REC_MODE, SLC_MODE_SET, 2, 0, 0 },
        { SLC_UNDO, 2, 0, 0, 0, 0 },
        { SLC_CLEAR, 4, 0, 0, 0, 0 },
        { SLC_GLOBAL, SL_G_BPM, 2, 5, 0, 0 },                    /* mode 2 */
        { SLC_GLOBAL, 4, SLC_MODE_SET, 5, 0, 0 },                /* a SLOOP global not in the whitelist */
        { SLC_GLOBAL, 0xFF, SLC_MODE_SET, 5, 0, 0 },
        { SLC_PARAM, 4, SL_P_LEVEL, SLC_MODE_SET, 5, 0 },        /* track 4 */
        { SLC_PARAM, 0, SL_P_LEVEL, 2, 5, 0 },
        { SLC_PARAM, 0, 1, SLC_MODE_SET, 5, 0 },                 /* a SLOOP param not in the whitelist */
        { SLC_PARAM, 0, 0xFF, SLC_MODE_SET, 5, 0 },
        { SLC_SOUND, 4, SLC_MODE_SET, 0, 0, 0 },
        { SLC_SOUND, 0, 2, 0, 0, 0 },
        { SLC_SOUND, 0, SLC_MODE_SET, LO(SLB_N), HI(SLB_N), 0 },  /* past the bank */
        { SLC_SOUND, 0, SLC_MODE_SET, 0xFF, 0xFF, 0 },           /* -1 */
        { SLC_SOUND, SLC_DRUMS, SLC_MODE_SET, LO(SL_NKITS), HI(SL_NKITS), 0 },
    };
    uint8_t before[SLS_LEN], after[SLS_LEN];
    uint32_t digest;
    setup();
    read_state(before);
    digest = core_state_digest();
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        uint8_t r = slc(bad[i][0], bad[i][1], bad[i][2], bad[i][3], bad[i][4], bad[i][5]);
        if (r != NBNX_RS_BADARG) printf("  bad[%zu] gave %u\n", i, r);
        CHECK(r == NBNX_RS_BADARG);
    }
    CHECK(slc(0x7F, 0, 0, 0, 0, 0) == NBNX_RS_BADOP);
    CHECK(slc(0x0F, 0, 0, 0, 0, 0) == NBNX_RS_BADOP);
    blocks(2);
    read_state(after);
    CHECK(!memcmp(before, after, SLS_LEN));
    CHECK(core_state_digest() == digest);
    CHECK(sloop_state(after, SLS_LEN - 1, &(uint8_t){0}) == 0);
    return fresh_ok();
}
static void test_badargs(void) { CHECK_FRESH(badargs_body); }

static uint64_t transport_toggle_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_TRANSPORT, SLC_TR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    read_state(s);
    CHECK(s[SLS_FLAGS] == SLS_F_PLAYING);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    read_state(s);
    CHECK(s[SLS_FLAGS] == 0);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    read_state(s);
    CHECK(s[SLS_FLAGS] == SLS_F_PLAYING);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_STOP, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    read_state(s);
    CHECK(s[SLS_FLAGS] == 0);
    return fresh_ok();
}
static void test_transport_toggle(void) { CHECK_FRESH(transport_toggle_body); }

static uint64_t state_layout_body(void)
{
    static const uint8_t engine[4] = { 0, 1, 4, SLS_ENGINE_DRUMS };
    uint8_t s[SLS_LEN], *step = preview_buffer();
    setup();
    read_state(s);
    CHECK(s[SLS_FLAGS] == 0 && s[SLS_SEL] == 0 && s[SLS_SOLO] == 0);
    CHECK(s[SLS_CLICK] == SL_G_CLOCK_DEF);
    CHECK(i16(s, SLS_BPM) == 90 && i16(s, SLS_SWING) == SL_G_SWING_DEF && i16(s, SLS_TUNE) == SL_G_TUNE_DEF);
    CHECK(s[SLS_THEME] == 4);
    for (int i = SLS_THEME + 1; i < SLS_HDR_LEN; i++) CHECK(s[i] == 0);
    for (int k = 0; k < 4; k++) {
        const uint8_t *t = s + SLS_TRK(k);
        CHECK(t[SLS_T_ENGINE] == engine[k]);
        CHECK(t[SLS_T_FLAGS] == 0);
        CHECK(i16(t, SLS_T_LEVEL) == (k == 3 ? SL_G_DRLVL_DEF : SL_P_LEVEL_DEF) && i16(t, SLS_T_PAN) == SL_P_PAN_DEF);
        CHECK(i16(t, SLS_T_SLEN) == SL_P_SLEN_DEF);
        CHECK((int8_t)t[SLS_T_POS] == -1);
        for (int i = 11; i < SLS_T_OCC + 8; i++) CHECK(t[i] == 0);
    }
    CHECK(u16(s, SLS_TRK(0) + SLS_T_SOUND) == bank_row(0, "808 BOOM"));
    CHECK(u16(s, SLS_TRK(1) + SLS_T_SOUND) == bank_row(1, "RHODES"));
    CHECK(u16(s, SLS_TRK(2) + SLS_T_SOUND) == bank_row(4, "LOFI FLUTE"));
    CHECK(bank_row(1, "RHODES") >= 0);
    CHECK(u16(s, SLS_TRK(3) + SLS_T_SOUND) == core_drum_kit_get());
    /* select and solo; a step on track 0 (step_t: note[0] 60, n 1, time ST_NOTE, vel 100) sets occ and the flag */
    CHECK(slc(SLC_SELECT, 2, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_SOLO, 1u << 2, 0, 0, 0, 0) == NBNX_RS_OK);
    memset(step, 0, 12); step[0] = 60; step[4] = 1; step[7] = 100;
    preview_step(0, 13);
    read_state(s);
    CHECK(s[SLS_SEL] == 2 && s[SLS_SOLO] == 1u << 2);
    CHECK(s[SLS_TRK(0) + SLS_T_FLAGS] == SLS_TF_STEPS);
    CHECK(s[SLS_TRK(0) + SLS_T_OCC + 1] == 1u << 5);
    CHECK(slc(SLC_SOLO, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_SEL] == 2 && s[SLS_SOLO] == 0);
    return fresh_ok();
}
static void test_state_layout(void) { CHECK_FRESH(state_layout_body); }

static uint64_t new_resets_body(void)
{
    uint8_t fresh[SLS_LEN], s[SLS_LEN];
    setup();
    read_state(fresh);
    CHECK(slc(SLC_GLOBAL, SL_G_BPM, SLC_MODE_SET, 140, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_GLOBAL, SL_G_SWING, SLC_MODE_SET, 30, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_PARAM, 1, SL_P_LEVEL, SLC_MODE_SET, 10, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_PARAM, 3, SL_P_MUTE, SLC_MODE_SET, 1, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_SOUND, 2, SLC_MODE_SET, 40, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_SOUND, SLC_DRUMS, SLC_MODE_SET, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_SOLO, 1, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == NBNX_RS_OK);   /* the selection itself stays over NEW, as on the FM-1 */
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(8);
    read_state(s);
    CHECK(memcmp(fresh, s, SLS_LEN) != 0);
    CHECK(slc(SLC_NEW, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    read_state(s);
    CHECK(!(s[SLS_SONG] & SLS_G_FRESH) && s[SLS_CHG] != 0);   /* (the changes counted: those stay, as they are no song) */
    s[SLS_SONG] |= SLS_G_FRESH;
    memset(s + SLS_CHG, 0, 2);
    CHECK(!memcmp(fresh, s, SLS_LEN));
    return fresh_ok();
}
static void test_new_resets(void) { CHECK_FRESH(new_resets_body); }

static uint64_t select_keeps_solo_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_SOLO, 0x05, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_SELECT, 2, 1, 0, 0, 0) == NBNX_RS_OK);   /* a1 is ignored: no solo of its own */
    read_state(s);
    CHECK(s[SLS_SEL] == 2 && s[SLS_SOLO] == 0x05);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == NBNX_RS_OK);   /* nor a clear */
    read_state(s);
    CHECK(s[SLS_SEL] == 1 && s[SLS_SOLO] == 0x05);
    CHECK(slc(SLC_SELECT, 3, 0xFF, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_SEL] == 3 && s[SLS_SOLO] == 0x05);
    return fresh_ok();
}
static void test_select_keeps_solo(void) { CHECK_FRESH(select_keeps_solo_body); }

static uint64_t solo_mask_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    CHECK(slc(SLC_SOLO, 0x0F, 0, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_SOLO] == 0x0F && core_solo() == 0x0F);
    CHECK(slc(SLC_SOLO, 0x0A, 0, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_SOLO] == 0x0A && s[SLS_SEL] == 0);
    CHECK(slc(SLC_SOLO, 0x11, 0, 0, 0, 0) == NBNX_RS_BADARG);
    read_state(s);
    CHECK(s[SLS_SOLO] == 0x0A);
    CHECK(slc(SLC_SOLO, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_SOLO] == 0);
    return fresh_ok();
}
static void test_solo_mask(void) { CHECK_FRESH(solo_mask_body); }

static uint64_t view_echo_body(void)
{
    uint8_t s[SLS_LEN];
    setup();
    read_state(s);
    CHECK(s[SLS_VIEW] == SLV_TRACKS && s[SLS_VGROUP] == 0);
    for (uint8_t v = 0; v < SLV_N; v++) {
        CHECK(slc(SLC_VIEW, v, 0, 0, 0, 0) == NBNX_RS_OK);
        read_state(s);
        CHECK(s[SLS_VIEW] == v);
    }
    CHECK(slc(SLC_VIEW, SLV_DRUMS, SLV_D_KIT, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_VIEW] == SLV_DRUMS && s[SLS_VGROUP] == SLV_D_KIT);
    CHECK(slc(SLC_VIEW, SLV_N, 0, 0, 0, 0) == NBNX_RS_BADARG);
    read_state(s);
    CHECK(s[SLS_VIEW] == SLV_DRUMS && s[SLS_VGROUP] == SLV_D_KIT);
    CHECK(slc(SLC_VIEW, SLV_TRACKS, 0, 0, 0, 0) == NBNX_RS_OK);
    read_state(s);
    CHECK(s[SLS_VIEW] == SLV_TRACKS && s[SLS_VGROUP] == 0);
    return fresh_ok();
}
static void test_view_echo(void) { CHECK_FRESH(view_echo_body); }

static uint64_t new_whitelist_body(void)
{
    setup();
    CHECK(slc(SLC_PARAM, 1, SL_P_SDIV, SLC_MODE_SET, 3, 0) == NBNX_RS_OK);
    CHECK(core_param(1, SL_P_SDIV) == 3);
    CHECK(slc(SLC_PARAM, 1, SL_P_SDIV, SLC_MODE_ADD, LO(-1), HI(-1)) == NBNX_RS_OK);
    CHECK(core_param(1, SL_P_SDIV) == 2);
    CHECK(slc(SLC_PARAM, 2, SL_P_SSWING, SLC_MODE_SET, 40, 0) == NBNX_RS_OK);
    CHECK(core_param(2, SL_P_SSWING) == 40);
    CHECK(slc(SLC_PARAM, 0, SL_P_SGATE, SLC_MODE_SET, 77, 0) == NBNX_RS_OK);
    CHECK(core_param(0, SL_P_SGATE) == 77);
    CHECK(slc(SLC_PARAM, 0, SL_P_SGATE, SLC_MODE_SET, LO(9999), HI(9999)) == NBNX_RS_OK);   /* clamped */
    CHECK(core_param(0, SL_P_SGATE) == SL_P_SGATE_MAX);
    CHECK(slc(SLC_PARAM, 3, SL_P_PAN, SLC_MODE_SET, LO(-20), HI(-20)) == NBNX_RS_OK);       /* the drum track too */
    CHECK(core_param(3, SL_P_PAN) == -20);
    CHECK(slc(SLC_GLOBAL, SL_G_DRLVL, SLC_MODE_SET, 50, 0, 0) == NBNX_RS_OK);
    CHECK(core_global(SL_G_DRLVL) == 50);
    CHECK(slc(SLC_GLOBAL, SL_G_DRLVL, SLC_MODE_ADD, 5, 0, 0) == NBNX_RS_OK);
    CHECK(core_global(SL_G_DRLVL) == 55);
    CHECK(slc(SLC_GLOBAL, SL_G_DRREV, SLC_MODE_SET, 33, 0, 0) == NBNX_RS_OK);
    CHECK(core_global(SL_G_DRREV) == 33);
    return fresh_ok();
}
static void test_new_whitelist(void) { CHECK_FRESH(new_whitelist_body); }

static uint64_t state_v3_len_body(void)
{
    uint8_t s[SLS_LEN];
    CHECK(SLS_VER == 5);   /* (version 5: the layout of 4 with SLS_THEME, the page views new) */
    CHECK(SLS_LEN <= NBNX_STATE_MAX);
    /* version 1, where it was */
    CHECK(SLS_FLAGS == 0 && SLS_SEL == 1 && SLS_SOLO == 2 && SLS_CLICK == 3 && SLS_BPM == 4 && SLS_SWING == 6 &&
          SLS_TUNE == 8 && SLS_HDR_LEN == 16);
    CHECK(SLS_TRK_LEN == 24 && SLS_TRK(0) == 16 && SLS_TRK(3) == 88);
    CHECK(SLS_T_ENGINE == 0 && SLS_T_FLAGS == 1 && SLS_T_SOUND == 2 && SLS_T_LEVEL == 4 && SLS_T_PAN == 6 &&
          SLS_T_SLEN == 8 && SLS_T_POS == 10 && SLS_T_OCC == 16);
    CHECK(SLS_TRK(3) + SLS_TRK_LEN == SLS_V2 && SLS_V2 == 112);
    /* version 2 after it, in order, inside SLS_LEN */
    CHECK(SLS_REC == SLS_V2 && SLS_REC_TRK > SLS_REC && SLS_FT_BPM + 2 <= SLS_UNDO && SLS_DMUTE + 2 <= SLS_MSG);
    CHECK(SLS_MSG + SLS_MSG_LEN <= SLS_VALS && SLS_VAL(SLS_NVALS) <= SLS_TXT(0) && SLS_TXT(2) == SLS_V3);
    /* version 3 after it, in order, inside SLS_LEN (277..291: the counters and the file job) */
    CHECK(SLS_V3 == 228 && SLS_SONG == SLS_V3 && SLS_SEC_USED == 229 && SLS_SEC_LIVE == 230 && SLS_SEC_NEXT == 231);
    CHECK(SLS_CHAIN_N == 232 && SLS_CHAIN == 233 && SLS_SONG_N == SLS_CHAIN + 8 && SLS_SONG_POS == 242);
    CHECK(SLS_SONG_BAR == 243 && SLS_SONG_CUR == 244 && SLS_SONG_E == 245 && SLS_SONG_E + 32 == 277 && SLS_LEN == 292);
    /* a fresh state: no message, nothing held, no undo */
    setup();
    read_state(s);
    CHECK(s[SLS_HELD_N] == 0 && s[SLS_HELD_STEP] == 0xFF && s[SLS_UNDO] == 0 && s[SLS_MSG] == 0);
    CHECK(s[SLS_REC] == SLS_R_EMPTY);
    /* and no song yet: loop mode, no section, the default order (4 entries A B C D of 4 bars); fresh */
    CHECK(s[SLS_SONG] == SLS_G_FRESH && s[SLS_SEC_USED] == 0 && s[SLS_SEC_LIVE] == 0xFF && s[SLS_SEC_NEXT] == 0xFF);
    CHECK(s[SLS_CHAIN_N] == 0 && s[SLS_SONG_N] == 4 && s[SLS_SONG_POS] == 0xFF && s[SLS_SONG_CUR] == 0);
    CHECK(s[SLS_SONG_E + 6] == 3 && s[SLS_SONG_E + 7] == 4);
    for (int i = 277; i < SLS_LEN; i++) CHECK(s[i] == 0);   /* (no change counted, no file job) */
    return fresh_ok();
}
static void test_state_v3_len(void) { CHECK_FRESH(state_v3_len_body); }

int main(void)
{
    RUN(test_bank_all_resolve);
    RUN(test_sound_set_and_add);
    RUN(test_kit_add_wraps);
    RUN(test_global_bpm);
    RUN(test_param_level);
    RUN(test_drum_track_level);
    RUN(test_drum_level_add_clamps);
    RUN(test_badargs);
    RUN(test_transport_toggle);
    RUN(test_state_layout);
    RUN(test_new_resets);
    RUN(test_select_keeps_solo);
    RUN(test_solo_mask);
    RUN(test_view_echo);
    RUN(test_new_whitelist);
    RUN(test_state_v3_len);
    T_DONE();
}
