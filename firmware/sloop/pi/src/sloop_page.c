/* SPDX-License-Identifier: GPL-3.0-only */
/* The page image (proto/sloop_page.h, spec 10.20): the cards of a sound page button for the selected track, from
 * SLOOP's own page table (params.c PAGES, page_shown, page_for_drum), page_desc and param_format, with the graphs
 * of ui_draw.c as numbers; and SLC_PAGE, a value of those cards stepped (core_page_step). Included by sloop_core.c
 * after sloop_edit.c and sloop_keys.c, so it reaches the statics of params.c, voice.c, slicer.c and seq.c and
 * edit_changed; module.mk never compiles it alone. */
#include "sloop_page.h"
#include "sloop_state.h"

/* the family of each button but HOME (T3 fills HOME) */
static const uint8_t PG_FAM[SLG_B_HOME] = {FAM_ENV, FAM_LFO, FAM_FX, FAM_SCL, FAM_EDIT, FAM_ARP, FAM_GLO};

void core_page_text(char *dst, const char *src, uint8_t n)
{
    uint8_t i = 0;
    for (; i < n && src[i]; i++)
        dst[i] = (char)(src[i] >= 'a' && src[i] <= 'z' ? src[i] - 'a' + 'A' : src[i]);
    for (; i < n; i++)
        dst[i] = 0;
}

/* the pages GLO leaves out (spec rows 171 and 172: nothing only for the FM-1 hardware, MIDI last): SYSTEM, MIDI,
 * MIDI 2 and MIDI 3, by their first value */
static int pg_hardware(const page_t *pg)
{
    return pg->fam == FAM_GLO && (pg->id[0] == G_MIDI || pg->id[0] == G_CH1 || pg->id[0] == G_ROUTE ||
                                  pg->id[0] == G_FXCH);
}
/* a card of button btn on the selected track: the family, page_shown (EDIT > FILTER on ANALOG only), page_for_drum
 * on the drum track */
static int pg_card(uint8_t btn, const page_t *pg)
{
    return btn < SLG_B_HOME && pg->fam == PG_FAM[btn] && page_shown(pg) && (!is_drum(TSEL) || page_for_drum(pg)) &&
           !pg_hardware(pg);
}
/* card c of button btn on the selected track (SLOOP page table order), 0 if it has none */
static const page_t *pg_nth(uint8_t btn, uint32_t c)
{
    uint32_t i;
    if (c >= SLG_NCARDS_MAX)
        return 0;
    for (i = 0; i < NPAGES; i++)
        if (pg_card(btn, &PAGES[i]) && c-- == 0u)
            return &PAGES[i];
    return 0;
}
/* the places of page pg up to its last slot that is not 0xFF */
static uint32_t pg_nvals(const page_t *pg)
{
    uint32_t s, n = 0;
    for (s = 0; s < 4u; s++)
        if (pg->id[s] != 0xFFu)
            n = s + 1u;
    return n;
}
/* place s of page pg is empty: past nvals, a 0xFF slot, GLO DRUMS CH4 (spec row 179); else its descriptor and
 * value (page_desc) */
static const param_desc_t *pg_place(const page_t *pg, uint32_t s, int16_t **vp)
{
    const param_desc_t *d = s < pg_nvals(pg) ? page_desc(pg, s, vp) : 0;
    return d && *vp && !(pg->scope == SC_GLOBAL && pg->id[s] == G_DRCH) ? d : 0;
}

/* ported from ui_draw.c:182 graph_adsr: the same polyline (attack linear, decay and release exponential, the x axis
 * the parameter values), as the level 0..1000 of each pixel column x0..232 (the top of the line there); then 32
 * points from x0 to 232, each the highest level since the point before (so the peak shows), scaled to 0..63 */
static void pg_line(int16_t *lv, int32_t xa, int32_t ya, int32_t xb, int32_t yb)
{
    int32_t x;
    for (x = xa; x <= xb; x++) {
        int32_t y = xb == xa ? (ya > yb ? ya : yb) : ya + (yb - ya) * (x - xa) / (xb - xa);
        if (x >= 0 && x < 240 && y > lv[x])
            lv[x] = (int16_t)y;
    }
}
static void pg_adsr(const track_t *t, uint8_t *g)
{
    int32_t a = 4 + t->p[P_ATK] * 50 / 127, d = 6 + t->p[P_DEC] * 50 / 127, r = 6 + t->p[P_REL] * 60 / 127;
    int32_t sus = t->p[P_SUS] * 1000 / 127;                             /* 0..1000 */
    int32_t x0 = 6, x1 = x0 + a, x3 = 232 - r, i, px, py, j, from;
    int32_t e = 32768;                                                  /* exp(-4.6 u), Q15 */
    int16_t lv[240] = {0};
    pg_line(lv, x0, 0, x1, 1000);                                       /* attack: linear */
    px = x1;
    py = 1000;
    for (i = 1; i <= d; i++) {                                          /* decay: exponential to SUS */
        int32_t lvl;
        e = (e * (32768 - 150733 / d)) >> 15;                           /* k^d = exp(-4.6) */
        lvl = sus + ((1000 - sus) * e >> 15);
        pg_line(lv, px, py, x1 + i, lvl);
        px = x1 + i;
        py = lvl;
    }
    pg_line(lv, px, py, x3, sus);                                       /* sustain */
    px = x3;
    py = sus;
    e = 32768;
    for (i = 1; i <= r; i++) {                                          /* release: exponential to 0 */
        e = (e * (32768 - 150733 / r)) >> 15;
        pg_line(lv, px, py, x3 + i, sus * e >> 15);
        px = x3 + i;
        py = sus * e >> 15;
    }
    for (j = 0, from = x0; j < SLG_GDATA_LEN; j++) {
        int32_t x = x0 + j * (232 - x0) / (SLG_GDATA_LEN - 1), m = 0;
        for (; from <= x; from++)
            if (lv[from] > m)
                m = lv[from];
        g[j] = (uint8_t)(m * SLG_CURVE_TOP / 1000);
    }
}

/* ported from ui_draw.c:214 graph_lfo: lfo_wave over two cycles from LPHASE, at 32 points of its 240 px (x = 7.5 j:
 * SLOOP's phase x * (0xFFFFFFFF / 120) is j * 2^28, here without the truncation); S&H as graph_lfo draws it, a
 * random level each 20 px. -32768..32767 scaled to 0..63. */
static void pg_lfo(track_t *t, uint8_t *g)
{
    uint32_t ph = (uint32_t)t->p[P_LPHASE] << 25, j;
    for (j = 0; j < SLG_GDATA_LEN; j++) {
        int32_t x = (int32_t)j * 15 / 2, w = lfo_wave(t, ph + (j << 28));
        if (t->p[P_LWAVE] == 4)
            w = (int32_t)((x / 20 * 2654435761u) >> 16) - 32768;
        g[j] = (uint8_t)clamp((w + 32768) * SLG_CURVE_TOP / 65535, 0, SLG_CURVE_TOP);
    }
}

/* the graph of page pg on track t into the card's gdata: its SLG_GR_* (ui_draw.c graph_fx :367, graph_slicer :380,
 * graph_scale :354 as numbers) */
static uint8_t pg_graph(const page_t *pg, track_t *t, uint8_t *g)
{
    uint32_t i, m = 0, root;
    switch (pg->graph) {
    case GR_ADSR:
        pg_adsr(t, g);
        return SLG_GR_CURVE;
    case GR_LFO:
        pg_lfo(t, g);
        return SLG_GR_CURVE;
    case GR_FX:                                       /* the four sends, DIST CHOR DLY REV */
        g[0] = 4;
        for (i = 0; i < 4u; i++)
            g[1 + i] = (uint8_t)(clamp(t->p[P_DIST + i], 0, 127) * SLG_CURVE_TOP / 127);
        return SLG_GR_BARS;
    case GR_SLCR:                                     /* the pattern, the step playing, the mode, DEPTH */
        m = sl_pattern(t);
        g[0] = (uint8_t)m;
        g[1] = (uint8_t)(m >> 8);
        g[2] = song.playing ? (uint8_t)sl[t - trk].idx : 0xFF;
        g[3] = (uint8_t)t->p[P_SLCR];
        g[4] = (uint8_t)t->p[P_SLDEPTH];
        return SLG_GR_PATTERN;
    case GR_SCALE:                                    /* key i (semitones above C) lit as graph_scale lights it */
        root = (uint32_t)clamp(t->p[P_ROOT], 0, 11);
        for (i = 0; i < 12u; i++)
            if ((scale_mask(t) >> ((i + 12u - root) % 12u)) & 1u)
                m |= 1u << i;
        g[0] = (uint8_t)m;
        g[1] = (uint8_t)(m >> 8);
        g[2] = (uint8_t)root;
        return SLG_GR_SCALE;
    default:                                          /* INSERT and INSERT 2 too: SLOOP draws them as big values */
        return SLG_GR_NONE;
    }
}

/* value place s of page pg into v (zeroed): label, param_format text and unit; an empty place (a 0xFF slot, past
 * nvals, GLO DRUMS CH4: spec row 179) only its flag */
static void pg_value(const page_t *pg, uint32_t s, uint8_t *v)
{
    int16_t *vp;
    char text[16];
    const char *unit;
    const param_desc_t *d = pg_place(pg, s, &vp);
    if (!d) {
        v[SLG_V_FLAGS] = SLG_VF_EMPTY;
        return;
    }
    param_format(d, *vp, text, &unit);
    core_page_text((char *)v + SLG_V_LABEL, d->label, SLG_LABEL_LEN);
    core_page_text((char *)v + SLG_V_TEXT, text, SLG_TEXT_LEN);
    core_page_text((char *)v + SLG_V_UNIT, unit, SLG_UNIT_LEN);
}

static void pg_card_image(const page_t *pg, uint8_t *c)
{
    const engine_t *e = ENGINES[TSEL->eng_req % NENGINES];
    const char *pt = pg->scope == SC_ENGINE ? e->page_title[pg->id[0] != P_E0] : 0;   /* ui_draw.c:858 draw_foot */
    uint32_t s, n = pg_nvals(pg);
    core_page_text((char *)c + SLG_C_TITLE, pt ? pt : pg->title, SLG_TITLE_LEN);
    c[SLG_C_NVALS] = (uint8_t)n;
    c[SLG_C_FLAGS] = pg->scope == SC_GLOBAL ? SLG_CF_GLOBAL : 0;
    c[SLG_C_GRAPH] = pg_graph(pg, TSEL, c + SLG_C_GDATA);
    for (s = 0; s < SLG_NVALS_MAX; s++)
        pg_value(pg, s, c + SLG_C_VAL(s));
}

uint16_t core_page_image(uint8_t btn, uint8_t *buf, uint16_t max)
{
    uint32_t c, n = 0;
    uint16_t len;
    if (btn >= SLG_B_N)
        return 0;
    while (pg_nth(btn, n))
        n++;
    len = (uint16_t)(SLG_HDR + SLG_CARD_LEN * n);
    if (max < len)
        return 0;
    memset(buf, 0, len);
    buf[SLG_H_VER] = SLG_VER;
    buf[SLG_H_BTN] = btn;
    buf[SLG_H_TRACK] = (uint8_t)song.sel;
    buf[SLG_H_ENGINE] = is_drum(TSEL) ? SLS_ENGINE_DRUMS : (uint8_t)TSEL->eng_req;
    buf[SLG_H_NCARDS] = (uint8_t)n;
    buf[SLG_H_FLAGS] = is_drum(TSEL) ? SLG_HF_DRUM : 0;
    for (c = 0; c < n; c++)
        pg_card_image(pg_nth(btn, c), buf + SLG_CARD(c));
    return len;
}

static uint32_t fnv1a(uint32_t h, const void *p, size_t n);   /* (sloop_core.c, below the includes) */
uint32_t core_page_digest(uint8_t btn)
{
    static uint8_t img[SLG_MAX];
    uint16_t n = core_page_image(btn, img, sizeof img);
    return n ? fnv1a(2166136261u, img, n) : 0;
}

/* ported from ui_input.c:495 edit_param, for the cards of the page image: without MIDI LEARN (ml_knob), the lock
 * parameter of the SEQ layer (ui.lock_par) and accel (one step is one unit); the pages it reaches have no GO value,
 * browser or step editor. A value that cannot move (min = max) is left, as SLOOP leaves it. */
int core_page_step(uint8_t btn, uint8_t idx, int8_t steps)
{
    const page_t *pg = pg_nth(btn, idx / 4u);
    const param_desc_t *d;
    int16_t *vp;
    int32_t v;
    if (!pg || !steps || steps == -128 || !(d = pg_place(pg, idx % 4u, &vp)))
        return -1;
    if (d->max == d->min)
        return 0;
    v = d->names == ESYNC_NAMES || d->names == N_IBITS || d->names == N_IRATE ? names_turn(d, *vp, steps)
                                                                               : clamp(*vp + steps, d->min, d->max);
    *vp = (int16_t)v;
    edit_changed();
    return 0;
}

/* SLOOP's page table as it is (sloop_core.h, the tests of the page image) */
uint32_t core_pages(void) { return NPAGES; }
const char *core_pg_title(uint32_t i) { return i < NPAGES ? PAGES[i].title : ""; }
uint32_t core_pg_fam(uint32_t i) { return i < NPAGES ? PAGES[i].fam : 0xFFu; }
uint32_t core_pg_id(uint32_t i, uint32_t slot) { return i < NPAGES && slot < 4u ? PAGES[i].id[slot] : 0xFFu; }
int core_pg_shown(uint32_t i) { return i < NPAGES && page_shown(&PAGES[i]); }
int core_pg_for_drum(uint32_t i) { return i < NPAGES && page_for_drum(&PAGES[i]); }
int core_pg_value(uint32_t i, uint32_t slot, char label[16], char text[16], char unit[8])
{
    int16_t *vp;
    const char *u;
    const param_desc_t *d = i < NPAGES && slot < 4u ? page_desc(&PAGES[i], slot, &vp) : 0;
    label[0] = text[0] = unit[0] = 0;
    if (!d) return 0;
    param_format(d, *vp, text, &u);
    str_cpy(label, d->label, 16);
    str_cpy(unit, u, 8);
    return 1;
}
const char *core_engine_page_title(uint32_t e, uint32_t n)
{
    return e < NENGINES && n < 2u ? ENGINES[e]->page_title[n] : 0;
}
