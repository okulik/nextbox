/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP command set (proto/sloop_cmd.h) and state block (proto/sloop_state.h) on sloop_core. */
#include <string.h>
#include "slnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "sloop_bank.h"
#include "sloop_core.h"
#include "sloop_engine_cmd.h"
#include "sloop_edit.h"

#define BANK_NONE 0xFFFF

static uint16_t g_bank_preset[SLB_N];   /* each bank row as a preset index of slb_engine[row], or BANK_NONE */

int sloop_cmd_init(void)
{
    int ok = 0;
    for (uint32_t i = 0; i < SLB_N; i++) {
        uint32_t e = slb_engine[i], n = core_presets(e), p;
        for (p = 0; p < n && strcmp(core_preset_name(e, p), slb_name[i]); p++) {}
        g_bank_preset[i] = p < n ? (uint16_t)p : BANK_NONE;
        if (p >= n) ok = -1;
    }
    return ok;
}

int sloop_bank_resolve(uint32_t idx, uint32_t *engine, uint32_t *preset)
{
    if (idx >= SLB_N || g_bank_preset[idx] == BANK_NONE) return -1;
    *engine = slb_engine[idx];
    *preset = g_bank_preset[idx];
    return 0;
}

uint16_t sloop_bank_of(uint32_t engine, uint32_t preset)
{
    for (uint16_t i = 0; i < SLB_N; i++)
        if (slb_engine[i] == engine && g_bank_preset[i] == preset) return i;
    return SLS_SOUND_NONE;
}

/* only the ids sloop_ids.h names */
static int global_ok(uint32_t id)
{
    return id == SL_G_BPM || id == SL_G_SWING || id == SL_G_CLOCK || id == SL_G_TUNE || id == SL_G_DRLVL ||
           id == SL_G_DRREV;
}
static int param_ok(uint32_t id)
{
    return id == SL_P_LEVEL || id == SL_P_PAN || id == SL_P_SLEN || id == SL_P_MUTE || id == SL_P_SDIV ||
           id == SL_P_SSWING || id == SL_P_SGATE;
}

static uint8_t rs(int r) { return r < 0 ? SLNX_RS_BADARG : SLNX_RS_OK; }

static int32_t arg16(const uint8_t *a) { return (int16_t)(uint16_t)(a[0] | a[1] << 8); }

/* (cur + d) modulo n, into 0..n-1 */
static uint32_t wrap(int32_t cur, int32_t d, int32_t n)
{
    int32_t v = (cur + d) % n;
    return (uint32_t)(v < 0 ? v + n : v);
}

static uint8_t cmd_sound(uint32_t k, uint32_t mode, int32_t v)
{
    if (k == SLC_DRUMS) {
        if (mode == SLC_MODE_SET && (v < 0 || v >= SL_NKITS)) return SLNX_RS_BADARG;
        core_drum_kit(mode == SLC_MODE_SET ? (uint32_t)v : wrap((int32_t)core_drum_kit_get(), v, SL_NKITS));
        return SLNX_RS_OK;
    }
    uint32_t row, e, p;
    if (mode == SLC_MODE_SET) {
        if (v < 0 || v >= SLB_N) return SLNX_RS_BADARG;
        row = (uint32_t)v;
    } else {
        uint16_t cur = sloop_bank_of(core_track_engine(k), core_track_preset(k));
        /* a sound in no row sits between the last row and the first: +1 gives row 0, -1 the last row */
        row = cur != SLS_SOUND_NONE ? wrap(cur, v, SLB_N) : wrap(v > 0 ? -1 : 0, v, SLB_N);
    }
    if (sloop_bank_resolve(row, &e, &p) < 0) return SLNX_RS_BADARG;
    core_track(k, e, p);
    return SLNX_RS_OK;
}

uint8_t sloop_command(const uint8_t cmd[8])
{
    const uint8_t *a = cmd + 2;
    switch (cmd[1]) {
    case SLC_TRANSPORT:
        if (a[0] > SLC_TR_TOGGLE) return SLNX_RS_BADARG;
        /* toggle reads song.playing, which the next block sets from the request */
        core_play(a[0] == SLC_TR_TOGGLE ? !core_playing() : a[0]);
        return SLNX_RS_OK;
    case SLC_SELECT:   /* a1 ignored: the solos stay (Deviation 4) */
        return rs(edit_select(a[0]));
    case SLC_GLOBAL:
        if (!global_ok(a[0]) || a[1] > SLC_MODE_ADD) return SLNX_RS_BADARG;
        core_set_global(a[0], arg16(a + 2) + (a[1] == SLC_MODE_ADD ? core_global(a[0]) : 0));
        return SLNX_RS_OK;
    case SLC_PARAM:
        if (a[0] >= SLC_NTRACKS || !param_ok(a[1]) || a[2] > SLC_MODE_ADD) return SLNX_RS_BADARG;
        core_set_param(a[0], a[1], arg16(a + 3) + (a[2] == SLC_MODE_ADD ? core_param(a[0], a[1]) : 0));
        return SLNX_RS_OK;
    case SLC_SOUND:
        if (a[0] >= SLC_NTRACKS || a[1] > SLC_MODE_ADD) return SLNX_RS_BADARG;
        return cmd_sound(a[0], a[1], arg16(a + 2));
    case SLC_NEW:
        core_new_project();
        return SLNX_RS_OK;
    case SLC_SOLO:
        return rs(edit_solo(a[0]));
    case SLC_VIEW:
        return rs(edit_view(a[0], a[1]));
    case SLC_REC:
        return rs(edit_rec(a[0]));
    case SLC_EDIT:
        return rs(edit_field(a[0], a[1], arg16(a + 2)));
    case SLC_UNDO:
        return rs(edit_undo(a[0]));
    case SLC_CLEAR:
        return rs(edit_clear(a[0]));
    case SLC_STEP:
        return rs(edit_step(a[0], a[1]));
    case SLC_GRID:
        return rs(edit_grid(a[0]));
    case SLC_ERASE:
        return rs(edit_erase(a[0], a[1], a[2]));
    default:
        return SLNX_RS_BADOP;
    }
}

static void put16(uint8_t *b, int32_t v)
{
    b[0] = (uint8_t)((uint32_t)v & 0xFF);
    b[1] = (uint8_t)(((uint32_t)v >> 8) & 0xFF);
}

uint16_t sloop_state(uint8_t *buf, uint16_t max, uint8_t *ver)
{
    if (max < SLS_LEN) return 0;
    memset(buf, 0, SLS_LEN);
    buf[SLS_FLAGS] = core_playing() ? SLS_F_PLAYING : 0;
    buf[SLS_SEL] = (uint8_t)core_selected();
    buf[SLS_SOLO] = (uint8_t)core_solo();
    buf[SLS_CLICK] = (uint8_t)core_global(SL_G_CLOCK);
    put16(buf + SLS_BPM, core_global(SL_G_BPM));
    put16(buf + SLS_SWING, core_global(SL_G_SWING));
    put16(buf + SLS_TUNE, core_global(SL_G_TUNE));
    for (uint32_t k = 0; k < SLC_NTRACKS; k++) {
        uint8_t *t = buf + SLS_TRK(k), steps = 0;
        if (k == SLC_DRUMS) {
            t[SLS_T_ENGINE] = SLS_ENGINE_DRUMS;
            put16(t + SLS_T_SOUND, (int32_t)core_drum_kit_get());
        } else {
            t[SLS_T_ENGINE] = (uint8_t)core_track_engine(k);
            put16(t + SLS_T_SOUND, sloop_bank_of(core_track_engine(k), core_track_preset(k)));
        }
        core_steps(k, t + SLS_T_OCC);
        for (int i = 0; i < 8; i++) steps |= t[SLS_T_OCC + i];
        t[SLS_T_FLAGS] = (uint8_t)((core_param(k, SL_P_MUTE) ? SLS_TF_MUTE : 0) | (steps ? SLS_TF_STEPS : 0));
        put16(t + SLS_T_LEVEL, core_param(k, SL_P_LEVEL));
        put16(t + SLS_T_PAN, core_param(k, SL_P_PAN));
        put16(t + SLS_T_SLEN, core_param(k, SL_P_SLEN));
        t[SLS_T_POS] = (uint8_t)(int8_t)core_pos(k);
    }
    edit_state(buf);
    *ver = SLS_VER;
    return SLS_LEN;
}

/* The digests of the images last reported dirty. A first call has none: every track is dirty. */
static uint32_t g_digest[SLC_NTRACKS];
static int g_digest_valid;

uint8_t sloop_bulk_dirty(void)
{
    uint8_t dirty = 0;
    for (uint32_t k = 0; k < SLC_NTRACKS; k++) {
        uint32_t d = core_track_digest(k);
        if (!g_digest_valid || d != g_digest[k]) dirty |= (uint8_t)(1u << k);
        g_digest[k] = d;
    }
    g_digest_valid = 1;
    return dirty;
}

uint16_t sloop_bulk(uint8_t slot, uint8_t *buf, uint16_t max, uint8_t *ver)
{
    if (slot >= SLC_NTRACKS) return 0;
    *ver = SLP_VER;
    return core_pattern_image(slot, buf, max);
}

void sloop_detached(void)
{
    core_play(0);
    edit_detached();   /* (no held step or erase key outlives the app) */
}
