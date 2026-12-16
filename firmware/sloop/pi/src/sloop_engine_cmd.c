/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP command set (proto/sloop_cmd.h) and state block (proto/sloop_state.h) on sloop_core, and the file job
 * (SLC_FILE through the engine file hooks). */
#include <string.h>
#include "nbnx.h"
#include "engine.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_page.h"
#include "sloop_ids.h"
#include "sloop_bank.h"
#include "sloop_core.h"
#include "sloop_engine_cmd.h"
#include "sloop_edit.h"
#include "sloop_files.h"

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
           id == SL_G_DRREV || id == SL_G_FILT || id == SL_G_DUST || id == SL_G_DUCK || id == SL_G_ROLL ||
           id == SL_G_FXFADE;
}
/* on the drum track not CHORD, KEYS (P_QUANT) and TRANSP: SLOOP blanks them there (ui_layers.c:951) */
static int param_ok(uint32_t k, uint32_t id)
{
    if (id == SL_P_CHORD || id == SL_P_QUANT || id == SL_P_TRANS) return k != SLC_DRUMS;
    return id == SL_P_LEVEL || id == SL_P_PAN || id == SL_P_SLEN || id == SL_P_MUTE || id == SL_P_SDIV ||
           id == SL_P_SSWING || id == SL_P_SGATE || id == SL_P_TFLT || id == SL_P_SCALE || id == SL_P_ROOT;
}

static uint8_t rs(int r) { return r < 0 ? NBNX_RS_BADARG : NBNX_RS_OK; }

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
        if (mode == SLC_MODE_SET && (v < 0 || v >= SL_NKITS)) return NBNX_RS_BADARG;
        core_drum_kit(mode == SLC_MODE_SET ? (uint32_t)v : wrap((int32_t)core_drum_kit_get(), v, SL_NKITS));
        return NBNX_RS_OK;
    }
    uint32_t row, e, p;
    if (mode == SLC_MODE_SET) {
        if (v < 0 || v >= SLB_N) return NBNX_RS_BADARG;
        row = (uint32_t)v;
    } else {
        uint16_t cur = sloop_bank_of(core_track_engine(k), core_track_preset(k));
        /* a sound in no row sits between the last row and the first: +1 gives row 0, -1 the last row */
        row = cur != SLS_SOUND_NONE ? wrap(cur, v, SLB_N) : wrap(v > 0 ? -1 : 0, v, SLB_N);
    }
    if (sloop_bank_resolve(row, &e, &p) < 0) return NBNX_RS_BADARG;
    core_track(k, e, p);
    return NBNX_RS_OK;
}

/* an op that changed the song when it was taken (sloop_state.h SLS_CHG) */
static uint8_t changed(int r)
{
    if (r >= 0) edit_changed();
    return rs(r);
}

/* ported from ui.c:836 fav_key: the selected track's sound as a favourite entry, a user sound 0x8000 | its slot, a
 * factory sound its BANK index (the bank row: sloop_bank.h is SLOOP's BANK), 0xFFFF none (the drum track too) */
static uint32_t fav_key(void)
{
    uint32_t k = core_selected(), u;
    if (k >= SLC_DRUMS) return 0xFFFF;
    u = core_user_of(k);
    if (u < 32) return 0x8000u | u;
    return sloop_bank_of(core_track_engine(k), core_track_preset(k));
}

static uint8_t cmd_file(const uint8_t *a);

/* the page image (bulk slot SLG_SLOT): built again at the next sloop_bulk_dirty, not at the eighth (below) */
static uint8_t g_page_now;

uint8_t sloop_command(const uint8_t cmd[8])
{
    const uint8_t *a = cmd + 2;
    if (cmd[1] == SLC_PAGE || cmd[1] == SLC_SELECT || cmd[1] == SLC_SOUND || cmd[1] == SLC_VIEW)
        g_page_now = 1;   /* (an op that changes what the image shows: it follows at once) */
    switch (cmd[1]) {
    case SLC_TRANSPORT:
        return rs(edit_transport(a[0]));
    case SLC_SELECT:   /* a1 ignored: the solos stay (Deviation 4) */
        return rs(edit_select(a[0]));
    case SLC_GLOBAL:
        if (!global_ok(a[0]) || a[1] > SLC_MODE_ADD) return NBNX_RS_BADARG;
        core_set_global(a[0], arg16(a + 2) + (a[1] == SLC_MODE_ADD ? core_global(a[0]) : 0));
        return changed(0);
    case SLC_PARAM:
        if (a[0] >= SLC_NTRACKS || !param_ok(a[0], a[1]) || a[2] > SLC_MODE_ADD) return NBNX_RS_BADARG;
        if (a[1] == SL_P_SCALE) {
            /* ported from ui_layers.c:552-556 (the SCALE knob of the scale layer): every synth part, ADD from track
             * 0's, whatever track is named (the drum track keeps its own) */
            int32_t v = arg16(a + 3) + (a[2] == SLC_MODE_ADD ? core_param(0, SL_P_SCALE) : 0);
            for (uint32_t k = 0; k < SLC_DRUMS; k++) core_set_param(k, SL_P_SCALE, v);
            return changed(0);
        }
        if (a[0] == SLC_DRUMS && a[1] == SL_P_LEVEL) {
            /* ported from ui_input.c:306-307 tracks_edit: the drum track's LVL is the drum level G_DRLVL (GLO >
             * DRUMS), whose range clamps; the track's own P_LEVEL stays */
            core_set_global(SL_G_DRLVL, arg16(a + 3) + (a[2] == SLC_MODE_ADD ? core_global(SL_G_DRLVL) : 0));
            return changed(0);
        }
        core_set_param(a[0], a[1], arg16(a + 3) + (a[2] == SLC_MODE_ADD ? core_param(a[0], a[1]) : 0));
        return changed(0);
    case SLC_SOUND:
        if (a[0] >= SLC_NTRACKS || a[1] > SLC_MODE_ADD) return NBNX_RS_BADARG;
        return changed(cmd_sound(a[0], a[1], arg16(a + 2)) == NBNX_RS_OK ? 0 : -1);
    case SLC_NEW:
        core_new_project();
        return changed(0);
    case SLC_SOLO:
        return rs(edit_solo(a[0]));
    case SLC_VIEW:
        return rs(edit_view(a[0], a[1]));
    case SLC_REC:
        return rs(edit_rec(a[0]));
    case SLC_EDIT:                     /* (the view only fields change nothing of the song) */
        if (a[0] == SLE_PEN || a[0] == SLE_N_CURSOR || a[0] == SLE_S_ENTRY)
            return rs(edit_field(a[0], a[1], arg16(a + 2)));
        return changed(edit_field(a[0], a[1], arg16(a + 2)));
    case SLC_UNDO:
        return rs(edit_undo(a[0]));
    case SLC_CLEAR:
        return changed(edit_clear(a[0]));
    case SLC_STEP:
        return changed(edit_step(a[0], a[1]));
    case SLC_GRID:
        return changed(edit_grid(a[0]));
    case SLC_SECTION:
        return rs(edit_section(a[0], a[1], a[2]));
    case SLC_SONG:
        return rs(edit_song(a[0]));
    case SLC_TOOL:
        return rs(edit_tool(a[0]));
    case SLC_USER:
        return rs(edit_user(a[0], a[1]));
    case SLC_FAV:
        return rs(edit_fav(a[0], fav_key()));
    case SLC_FILE:
        return cmd_file(a);
    case SLC_PAGE:                     /* (core_page_step moves SLS_CHG) */
        return rs(core_page_step(a[0], a[1], (int8_t)a[2]));
    default:                           /* (SLC_ERASE too: retired, the ERASE keys are key events) */
        return NBNX_RS_BADOP;
    }
}

/* ------------------------------------------------------------------------------------------- the file job --- */
/* One job at a time (SLS_JOB). A MAKE makes the image at once, on the audio thread with the transport stopped, and
 * keeps it for the next file_poll, which hands it to the daemon (NB_FILE_SEND); the file_poll after that one means
 * the send has ended, and the job is MADE. A TAKE asks the daemon at the next file_poll (NB_FILE_TAKE); file_taken
 * applies the image and the job is TAKEN with the result.
 * The hook timing (engine.h): a detach ends what is asked or in flight (sloop_detached: a job MAKING or TAKING goes
 * IDLE, so a cut send never turns MADE at the next attach); a file_taken with no take in flight (a take a detach cut,
 * its result coming after the detached hook) is ignored. A send the mailbox drops while attached (a file page it needs
 * is none) ends as one that landed, the only end the hooks tell: the job turns MADE, not stuck at MAKING, and the Next
 * (which then has no image in its file area) can ask again. */
enum { FJ_NONE, FJ_SEND, FJ_TAKE };
static struct {
    uint8_t state, kind, res;   /* SLS_J_*, SLF_K_*, SLF_R_* */
    uint16_t chg;               /* SLS_JOB_CHG */
    uint8_t pending;            /* FJ_SEND: an image made, for the next file_poll; FJ_TAKE: a take to ask */
    uint8_t out;                /* FJ_SEND or FJ_TAKE: handed to the daemon by file_poll, not ended yet */
    uint16_t len;               /* the image made, in g_img */
} g_job;
static uint8_t g_img[NXB_MAX];  /* (NXB_MAX >= NXC_LEN) */
_Static_assert(NXB_MAX >= NXC_LEN && NXB_MAX <= NBNX_FILE_MAX, "an image fits g_img and the file area");
_Static_assert(SLF_R_OK == NXB_OK && SLF_R_BAD == NXB_BAD && SLF_R_NEWER == NXB_NEWER, "the take results");

static uint8_t cmd_file(const uint8_t *a)
{
    uint32_t op = a[0], song = op == SLF_MAKE_SONG || op == SLF_TAKE_SONG;
    uint16_t n;
    if (op == SLF_SAVED || op == SLF_CFG_SAVED) {
        uint16_t c = (uint16_t)(a[1] | a[2] << 8);
        if (op == SLF_SAVED) edit_saved(c);
        else edit_cfg_saved(c);
        return NBNX_RS_OK;
    }
    if (op > SLF_CFG_SAVED || edit_busy() || g_job.state == SLS_J_MAKING || g_job.state == SLS_J_TAKING)
        return NBNX_RS_BADARG;
    /* A fresh engine has nothing to save: a make that reaches it (sent in the frames after a quick nextboxd restart,
     * before the Next has seen it fresh) is refused, so its empty song or settings never reach a file */
    if (edit_fresh() && (op == SLF_MAKE_SONG || op == SLF_MAKE_CFG))
        return NBNX_RS_BADARG;
    g_job.kind = song ? SLF_K_SONG : SLF_K_CFG;
    g_job.res = SLF_R_OK;
    if (op == SLF_TAKE_SONG || op == SLF_TAKE_CFG) {
        g_job.state = SLS_J_TAKING;
        g_job.pending = FJ_TAKE;
        return NBNX_RS_OK;
    }
    n = song ? nxb_make(g_img, sizeof g_img) : cfg_make(g_img, sizeof g_img);
    g_job.chg = song ? edit_chg() : edit_cfg_chg();
    g_job.len = n;
    g_job.state = n ? SLS_J_MAKING : SLS_J_MADE;
    g_job.res = n ? SLF_R_OK : SLF_R_NOROOM;
    g_job.pending = n ? FJ_SEND : FJ_NONE;
    return NBNX_RS_OK;
}

int sloop_file_poll(uint8_t *buf, uint16_t max, uint16_t *len, uint8_t *kind)
{
    if (g_job.out == FJ_SEND) {         /* called again: the send has ended, the area holds the image */
        g_job.out = FJ_NONE;
        if (g_job.state == SLS_J_MAKING) g_job.state = SLS_J_MADE;
    }
    if (g_job.out == FJ_TAKE) return NB_FILE_NONE;   /* (a take in flight: its file_taken ends it) */
    switch (g_job.pending) {
    case FJ_SEND:
        g_job.pending = FJ_NONE;
        if (g_job.len > max) {
            g_job.state = SLS_J_MADE;
            g_job.res = SLF_R_NOROOM;
            return NB_FILE_NONE;
        }
        memcpy(buf, g_img, g_job.len);
        *len = g_job.len;
        *kind = g_job.kind;
        g_job.out = FJ_SEND;
        return NB_FILE_SEND;
    case FJ_TAKE:
        g_job.pending = FJ_NONE;
        g_job.out = FJ_TAKE;
        return NB_FILE_TAKE;
    default:
        return NB_FILE_NONE;
    }
}

void sloop_file_taken(const uint8_t *buf, uint16_t len, uint8_t kind, int ok)
{
    int r = NXB_BAD;
    if (g_job.out != FJ_TAKE) return;   /* no take in flight: a late result of one a detach cut */
    g_job.out = FJ_NONE;
    if (g_job.state != SLS_J_TAKING) return;
    if (ok && buf && kind == g_job.kind) r = kind == SLF_K_SONG ? nxb_take(buf, len) : cfg_take(buf, len);
    g_job.res = (uint8_t)r;
    g_job.state = SLS_J_TAKEN;
    if (r == NXB_OK) edit_taken(kind == SLF_K_CFG);
}

/* a detach ends the job asked or in flight (a job already MADE or TAKEN keeps its result) */
static void file_detached(void)
{
    g_job.pending = FJ_NONE;
    g_job.out = FJ_NONE;
    if (g_job.state == SLS_J_MAKING || g_job.state == SLS_J_TAKING) {
        g_job.state = SLS_J_IDLE;
        g_job.kind = 0;
        g_job.res = SLF_R_OK;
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
    buf[SLS_THEME] = core_home(0);   /* HOME COLOR (ed_theme, sloop_page.c) */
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
        put16(t + SLS_T_LEVEL, k == SLC_DRUMS ? core_global(SL_G_DRLVL) : core_param(k, SL_P_LEVEL));
        put16(t + SLS_T_PAN, core_param(k, SL_P_PAN));
        put16(t + SLS_T_SLEN, core_param(k, SL_P_SLEN));
        t[SLS_T_POS] = (uint8_t)(int8_t)core_pos(k);
    }
    edit_state(buf);
    buf[SLS_JOB] = g_job.state;
    buf[SLS_JOB_KIND] = g_job.state == SLS_J_IDLE ? 0 : g_job.kind;
    buf[SLS_JOB_RES] = g_job.res;
    put16(buf + SLS_JOB_CHG, g_job.chg);
    *ver = SLS_VER;
    return SLS_LEN;
}

/* The digests of the images last reported dirty. A first call has none: every track is dirty. The page image
 * (slot SLG_SLOT) is built at most every PAGE_PERIODS periods, or at the next call after an op that changes what it
 * shows (g_page_now); its first digest is that of an empty image (0), as the slot is at start. */
#define PAGE_PERIODS 8
static uint32_t g_digest[SLC_NTRACKS], g_page_digest;
static int g_digest_valid;
static uint8_t g_page_age;

/* the page image the view shows: its digest, 0 on a view with none */
static uint32_t page_digest(void)
{
    int btn = edit_page();
    return btn < 0 ? 0 : core_page_digest((uint8_t)btn);
}

uint8_t sloop_bulk_dirty(void)
{
    uint8_t dirty = 0;
    for (uint32_t k = 0; k < SLC_NTRACKS; k++) {
        uint32_t d = core_track_digest(k);
        if (!g_digest_valid || d != g_digest[k]) dirty |= (uint8_t)(1u << k);
        g_digest[k] = d;
    }
    g_digest_valid = 1;
    if (g_page_now || ++g_page_age >= PAGE_PERIODS) {
        uint32_t d = page_digest();
        if (d != g_page_digest) dirty |= 1u << SLG_SLOT;
        g_page_digest = d;
        g_page_now = 0;
        g_page_age = 0;
    }
    return dirty;
}

uint16_t sloop_bulk(uint8_t slot, uint8_t *buf, uint16_t max, uint8_t *ver)
{
    int btn;
    if (slot == SLG_SLOT) {
        btn = edit_page();
        *ver = SLG_VER;
        return btn < 0 ? 0 : core_page_image((uint8_t)btn, buf, max);
    }
    if (slot >= SLC_NTRACKS) return 0;
    *ver = SLP_VER;
    return core_pattern_image(slot, buf, max);
}

void sloop_detached(void)
{
    core_play(0);
    edit_detached();   /* (no held step or erase key outlives the app) */
    file_detached();
}
