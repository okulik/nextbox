/* SPDX-License-Identifier: GPL-3.0-only */
/* model: see model.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <string.h>
#include "model.h"

/* In a bank (screens.h SB_MODEL): main maps it before each call (read_state); the views stay resident */
#ifdef __SDCC
#pragma codeseg BANK_27
#pragma constseg BANK_27
#endif

static int16_t get16(const uint8_t *b)
{
    return (int16_t)(uint16_t)(b[0] | (uint16_t)b[1] << 8);
}

uint8_t sl_decode(const uint8_t *buf, uint16_t len, uint8_t ver, sl_view_t *v)
{
    const uint8_t *b;
    sl_track_t *t;
    uint8_t k;

    if (ver != SLS_VER || len < SLS_LEN)
        return 0;
    v->flags = buf[SLS_FLAGS];
    v->sel = buf[SLS_SEL];
    v->solo = buf[SLS_SOLO];
    v->click = buf[SLS_CLICK];
    v->bpm = get16(buf + SLS_BPM);
    v->swing = get16(buf + SLS_SWING);
    v->tune = get16(buf + SLS_TUNE);
    v->theme = buf[SLS_THEME];
    for (k = 0; k < SL_NTRACKS; k++) {
        b = buf + SLS_TRK(k);
        t = &v->trk[k];
        t->engine = b[SLS_T_ENGINE];
        t->flags = b[SLS_T_FLAGS];
        t->sound = (uint16_t)get16(b + SLS_T_SOUND);
        t->level = get16(b + SLS_T_LEVEL);
        t->pan = get16(b + SLS_T_PAN);
        t->slen = get16(b + SLS_T_SLEN);
        t->pos = (int8_t)b[SLS_T_POS];
        memcpy(t->occ, b + SLS_T_OCC, sizeof t->occ);
    }
    /* version 2. SLS_REC .. SLS_FT_BARS are 8 bytes in a row, and so are rec .. ft_bars (all uint8_t) */
    memcpy(&v->rec, buf + SLS_REC, 8);
    v->ft_bpm = get16(buf + SLS_FT_BPM);
    v->msg_seq = buf[SLS_MSG_SEQ];
    memcpy(v->msg, buf + SLS_MSG, SLS_MSG_LEN);
    v->msg[SLS_MSG_LEN] = 0;
    v->undo = buf[SLS_UNDO];
    v->view = buf[SLS_VIEW];
    v->vgroup = buf[SLS_VGROUP];
    v->held_n = buf[SLS_HELD_N];
    v->held_step = buf[SLS_HELD_STEP];
    v->er = buf[SLS_ER];
    v->dmute = (uint16_t)get16(buf + SLS_DMUTE);
    for (k = 0; k < SLS_NVALS; k++)
        v->vals[k] = get16(buf + SLS_VAL(k));
    for (k = 0; k < 2; k++) {
        memcpy(v->txt[k], buf + SLS_TXT(k), SLS_TXT_LEN);
        v->txt[k][SLS_TXT_LEN] = 0;
    }
    /* version 3. song_n .. song_e are 4 uint8_t then the entries, in the layout order */
    v->song = buf[SLS_SONG];
    v->sec_used = buf[SLS_SEC_USED];
    v->sec_live = (int8_t)buf[SLS_SEC_LIVE];
    v->sec_next = (int8_t)buf[SLS_SEC_NEXT];
    v->chain_n = buf[SLS_CHAIN_N];
    memcpy(v->chain, buf + SLS_CHAIN, sizeof v->chain);
    memcpy(&v->song_n, buf + SLS_SONG_N, 4 + sizeof v->song_e);   /* song_n, pos, bar, cur, then the entries */
    v->chg = (uint16_t)get16(buf + SLS_CHG);
    v->chg_saved = (uint16_t)get16(buf + SLS_CHG_SAVED);
    v->cfg_chg = (uint16_t)get16(buf + SLS_CFG_CHG);
    v->cfg_saved = (uint16_t)get16(buf + SLS_CFG_SAVED);
    v->job = buf[SLS_JOB];
    v->job_kind = buf[SLS_JOB_KIND];
    v->job_res = buf[SLS_JOB_RES];
    v->job_chg = (uint16_t)get16(buf + SLS_JOB_CHG);
    return 1;
}

sl_diff_t sl_diff(const sl_view_t *a, const sl_view_t *b)
{
    const sl_track_t *s, *t;
    sl_diff_t d = 0;
    uint8_t k;

    if (a->flags != b->flags || a->sel != b->sel || a->solo != b->solo || a->click != b->click ||
        a->bpm != b->bpm || a->swing != b->swing || a->tune != b->tune || a->theme != b->theme)
        d |= SLD_HEAD;
    for (k = 0; k < SL_NTRACKS; k++) {
        s = &a->trk[k];
        t = &b->trk[k];
        /* SLS_TF_STEPS follows the occupancy, so it counts as the steps, not the text */
        if (s->engine != t->engine || ((s->flags ^ t->flags) & (uint8_t)~SLS_TF_STEPS) || s->sound != t->sound ||
            s->level != t->level || s->pan != t->pan || s->slen != t->slen)
            d |= SLD_TRK(k);
        if (memcmp(s->occ, t->occ, sizeof s->occ) || ((s->flags ^ t->flags) & SLS_TF_STEPS))
            d |= SLD_STEPS(k);
        if (s->pos != t->pos)
            d |= SLD_POS;
    }
    /* rec .. ft_bars: 8 uint8_t in a row (sl_decode) */
    if (memcmp(&a->rec, &b->rec, 8) || a->ft_bpm != b->ft_bpm)
        d |= SLD_REC;
    if (a->msg_seq != b->msg_seq)
        d |= SLD_MSG;
    /* undo .. er: 6 uint8_t in a row */
    if (memcmp(&a->undo, &b->undo, 6) || a->dmute != b->dmute || memcmp(a->vals, b->vals, sizeof a->vals) ||
        memcmp(a->txt, b->txt, sizeof a->txt))
        d |= SLD_VALS;
    if (a->song != b->song || a->sec_used != b->sec_used || a->sec_live != b->sec_live ||
        a->sec_next != b->sec_next || a->chain_n != b->chain_n || memcmp(a->chain, b->chain, sizeof a->chain) ||
        memcmp(&a->song_n, &b->song_n, 4 + sizeof a->song_e))
        d |= SLD_SONG;
    if (a->chg != b->chg || a->chg_saved != b->chg_saved || a->cfg_chg != b->cfg_chg ||
        a->cfg_saved != b->cfg_saved || a->job != b->job || a->job_kind != b->job_kind ||
        a->job_res != b->job_res || a->job_chg != b->job_chg)
        d |= SLD_FILE;
    return d;
}
