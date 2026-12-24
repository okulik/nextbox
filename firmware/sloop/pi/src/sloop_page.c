/* SPDX-License-Identifier: GPL-3.0-only */
/* The page image (proto/sloop_page.h, spec 10.20): the cards of a sound page button for the selected track, from
 * SLOOP's own page table (params.c PAGES, page_shown, page_for_drum), page_desc and param_format, with the graphs
 * of ui_draw.c as numbers, and HOME's settings (SLOOP's menu, ui_menu.c); and SLC_PAGE, a value of those cards
 * stepped (core_page_step). Included by sloop_core.c after sloop_edit.c and sloop_keys.c, so it reaches the statics
 * of params.c, voice.c, slicer.c, fx.c and seq.c, edit_changed and edit_cfg_changed; module.mk never compiles it
 * alone. */
#include "sloop_page.h"
#include "sloop_state.h"
#include "piusb.h"

/* the family of each button but HOME (HOME has its own rows, below) */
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
/* card c of the screen of button btn on the selected track, 0 if it has none: the pages of its first family, then
 * those of its second (SLG_SCREEN, SLG_SECOND: ENV + LFO, SEL + ARP), each in SLOOP page table order */
static const page_t *pg_nth(uint8_t btn, uint32_t c)
{
    uint8_t b = SLG_SCREEN(btn);
    uint32_t i, f;
    if (c >= SLG_NCARDS_MAX)
        return 0;
    for (f = 0; f < 2u && b < SLG_B_HOME; f++, b = SLG_SECOND(SLG_SCREEN(btn)))
        for (i = 0; i < NPAGES; i++)
            if (pg_card(b, &PAGES[i]) && c-- == 0u)
                return &PAGES[i];
    return 0;
}
/* the button of the family of page pg (SLG_C_FAM) */
static uint8_t pg_btn(const page_t *pg)
{
    uint8_t b = 0;
    while (b < SLG_B_HOME && PG_FAM[b] != pg->fam)
        b++;
    return b;
}
/* page pg continues page prev, the card before it (SLG_CF_JOIN, owner O2): the second page of a pair, X and X 2, or
 * ENV DEST after ENV */
static int pg_join(const page_t *prev, const page_t *pg)
{
    size_t n = strlen(prev->title);
    return (!strcmp(prev->title, "ENV") && !strcmp(pg->title, "ENV DEST")) ||
           (!strncmp(prev->title, pg->title, n) && !strcmp(pg->title + n, " 2"));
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

/* The widths of a value (SLG_VF_TMAX, SLG_VF_UMAX: owner, O2 of plan 5b): the widest param_format text and unit
 * over the whole range of its descriptor, min..max (a name list, the ones names_turn steps too, name by name; a unit
 * that changes over the range, MS and S, HZ and KHZ, at its widest). So the Next gives the place one size for good. */
static uint8_t pg_wbits(uint32_t t, uint32_t u)
{
    return (uint8_t)((t < SLG_TEXT_LEN ? t : SLG_TEXT_LEN) << SLG_VF_TMAX_SHIFT |
                     (u < SLG_UNIT_LEN ? u : SLG_UNIT_LEN) << SLG_VF_UMAX_SHIFT);
}
/* param_format, but SLOOP shows the drum level (GLO DRUMS LVL, 0..127) as a percentage on its other screens
 * (ui_studio.c: song.g[G_DRLVL] * 100 / 127), so here too: the text in decimal, no unit */
static void pg_format(const param_desc_t *d, int32_t v, char text[16], const char **unit)
{
    if (d != &GP[G_DRLVL]) {
        param_format(d, v, text, unit);
        return;
    }
    snprintf(text, 16, "%d", (int)(v * 100 / 127));
    *unit = "";
}
static uint8_t pg_widths_fresh(const param_desc_t *d)
{
    uint32_t t = 0, u = 0;
    int32_t v;
    char text[16];
    const char *unit;
    for (v = d->min; v <= d->max; v++) {
        pg_format(d, v, text, &unit);
        if (strlen(text) > t)
            t = (uint32_t)strlen(text);
        if (strlen(unit) > u)
            u = (uint32_t)strlen(unit);
    }
    return pg_wbits(t, u);
}
/* .. worked out once per descriptor: the image is built on the audio thread, core_page_warm fills the cache before
 * that thread starts, and the tests read it (core_pg_widths), never two threads at once. SLOOP's descriptors
 * are static const, so a pointer names one range and format for good: EDIT's change with the engine (and its desc
 * hook with the mode), INSERT's with TYPE (ins_desc), ATK DEC REL with ENV SYNC, each to another pointer. An open
 * table keyed by the pointer. It cannot fill: SLOOP has 240 descriptors (core_page_warm takes them all, test_page.c
 * test_widths_warm counts them) and the table twice as many places, so the probe always ends on the pointer or a free
 * place; the fresh widths after the loop only keep a pinned SLOOP with many more descriptors correct, if slower. */
#define PG_WCACHE 512u
static struct {
    const param_desc_t *d;
    uint8_t w;
} pg_wc[PG_WCACHE];
static uint8_t pg_widths(const param_desc_t *d)
{
    uint32_t h = (uint32_t)(((uintptr_t)d >> 3) * 2654435761u) % PG_WCACHE, k;
    for (k = 0; k < PG_WCACHE; k++, h = (h + 1u) % PG_WCACHE) {
        if (pg_wc[h].d == d)
            return pg_wc[h].w;
        if (!pg_wc[h].d) {
            pg_wc[h].w = pg_widths_fresh(d);
            pg_wc[h].d = d;
            return pg_wc[h].w;
        }
    }
    return pg_widths_fresh(d);
}

/* The cache filled before the audio starts (sloop_init, on the main thread before the audio thread exists): every
 * descriptor of SLOOP. The static table entries, TP, GP, the INSERT's (ins_desc), ENV SYNC's, the drum kit's and each
 * engine's edit[]; then those an engine desc hook gives for a mode (eng_lofi.c, eng_noise.c, eng_phys.c: ten), from
 * a track of zeros with its first or second engine value over its range, the only values the hooks read. So the
 * audio thread never formats a range (a mode change could have shown three new ones in one period, PHYS SYMP). */
void core_page_warm(void)
{
    static track_t t;                                   /* (static: a track is too large for the stack) */
    const engine_t *e;
    uint32_t i, k, j;
    int32_t v;
    nb_usbrole_get();   /* PI USB: the boot config read here, so the image never reads a file (piusb.c keeps it) */
    for (i = 0; i < P_COUNT; i++)
        pg_widths(&TP[i]);
    for (i = 0; i < G_COUNT; i++)
        pg_widths(&GP[i]);
    for (i = 0; i < 9u; i++)
        pg_widths(&INS_DESC[i / 3u][i % 3u]);
    for (i = 0; i < 3u; i++)
        pg_widths(&ESYNC_DESC[i]);
    pg_widths(&DRUM_KIT_DESC);
    for (i = 0; i < NENGINES; i++) {
        e = ENGINES[i];
        for (k = 0; k < 8u; k++)
            pg_widths(&e->edit[k]);
        for (k = 0; e->desc && k < 2u; k++)
            for (v = e->edit[k].min; v <= e->edit[k].max; v++) {
                memset(&t, 0, sizeof t);
                t.p[P_E0 + k] = (int16_t)v;
                for (j = 0; j < 8u; j++)
                    if (e->desc(&t, j))
                        pg_widths(e->desc(&t, j));
            }
    }
}
uint32_t core_page_wcount(void)
{
    uint32_t h, n = 0;
    for (h = 0; h < PG_WCACHE; h++)
        n += pg_wc[h].d != 0;
    return n;
}

/* value place s of page pg into v (zeroed): label, param_format text and unit, the widths; an empty place (a 0xFF
 * slot, past nvals, GLO DRUMS CH4: spec row 179) only its flag */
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
    pg_format(d, *vp, text, &unit);
    core_page_text((char *)v + SLG_V_LABEL, d->label, SLG_LABEL_LEN);
    core_page_text((char *)v + SLG_V_TEXT, text, SLG_TEXT_LEN);
    core_page_text((char *)v + SLG_V_UNIT, unit, SLG_UNIT_LEN);
    v[SLG_V_FLAGS] = pg_widths(d);
}

static void pg_card_image(const page_t *pg, const page_t *prev, uint8_t *c)
{
    const engine_t *e = ENGINES[TSEL->eng_req % NENGINES];
    const char *pt = pg->scope == SC_ENGINE ? e->page_title[pg->id[0] != P_E0] : 0;   /* ui_draw.c:858 draw_foot */
    uint32_t s, n = pg_nvals(pg);
    core_page_text((char *)c + SLG_C_TITLE, pt ? pt : pg->title, SLG_TITLE_LEN);
    c[SLG_C_NVALS] = (uint8_t)n;
    c[SLG_C_FLAGS] = (uint8_t)((pg->scope == SC_GLOBAL ? SLG_CF_GLOBAL : 0) |
                               (prev && pg_join(prev, pg) ? SLG_CF_JOIN : 0));
    c[SLG_C_GRAPH] = pg_graph(pg, TSEL, c + SLG_C_GDATA);
    c[SLG_C_FAM] = pg_btn(pg);
    for (s = 0; s < SLG_NVALS_MAX; s++)
        pg_value(pg, s, c + SLG_C_VAL(s));
}

/* ---------------------------------------------------------------------------------------------------- HOME --- */
/* HOME (SLOOP's menu, ui_menu.c, held HOME on the FM-1): the rows the Next keeps (spec row 171), one card a tab, as
 * the global constraints lay them out: SCREEN (COLOR), AUDIO (FILTER RESO, VOL), SEQ (STEP ADVANCE, DRUM PREVIEW),
 * SYSTEM (ABOUT, an action). Its five settings, SLOOP's defaults at start (MONO, OFF, ON, OFF) and VOL 100, kept in
 * SETTINGS.CFG (sloop_files.c, the chunk HOME):
 *   ed_theme         COLOR, settings.palette (0 GREEN .. 4 MONO): the Next draws with it (SLS_THEME). There is no
 *                    user theme on the Pi (gfx.c theme_valid): the five built-in palettes.
 *   flt_reso         FILTER RESO, fx.c own static (0 OFF .. 10): the track filter (fx.c tflt_reso) reads it.
 *   ed_step_adv_off  STEP ADVANCE, panel.c:100 step_adv_off (1 OFF): the NOTES step entry (sloop_edit.c).
 *   ed_drum_preview  DRUM PREVIEW, panel.c:102 drum_preview (1 ON): DRUMS and the SEQ layer (sloop_edit.c).
 *   ed_vol           VOL, 0 .. 100 in steps of 5: the master level of the mix (fx.c song.master_q12), the FM-1's
 *                    MASTER knob, which the Next does not have. vol_apply sets it.
 * sloop_edit.c, included before this file, declares STEP ADVANCE's and DRUM PREVIEW's too (tentative definitions of
 * the same statics). */
static uint8_t ed_theme = 4;
static uint8_t ed_step_adv_off, ed_drum_preview;
static uint8_t ed_vol = 100;

/* VOL as the master level: the square law of SLOOP's MASTER knob (main.c:283, (k10 * k10) >> 8), 4096 at 100 (as
 * preview.c sets it), 1024 (-12 dB) at 50, 0 at 0. fx.c glides to it over a block. */
static void vol_apply(void)
{
    uint32_t v = ed_vol > 100u ? 100u : ed_vol;
    song.master_q12 = (v * v * 4096u + 5000u) / 10000u;
}

enum { HM_COLOR, HM_FRESO, HM_VOL, HM_ADV, HM_DPREV, HM_USB, HM_ABOUT, HM_N };
#define HM_CARDS 4u
static const struct {
    uint8_t card, slot;
    const char *name;                                   /* ui_menu.c:15 MI_NAME */
} HM[HM_N] = {{0, 0, "COLOR"}, {1, 0, "FILTER RESO"}, {1, 1, "VOL"}, {2, 0, "STEP ADVANCE"},
              {2, 1, "DRUM PREVIEW"}, {3, 1, "PI USB"}, {3, 0, "ABOUT"}};
static const char *const HM_TAB[HM_CARDS] = {"SCREEN", "AUDIO", "SEQ", "SYSTEM"};   /* ui_menu.c:21 MS_NAME */
static const char *const HM_PALETTE[5] = {"GREEN", "AMBER", "CYAN", "RED", "MONO"}; /* gfx.c:46 PALETTES names */

/* 1 when row r is in the image: PI USB only on a Pi with a dwc2 line (piusb.c knows its role). A stock Pi runs its
 * port as a host already, so a card plays there with nothing to flip */
static int hm_shown(uint32_t r)
{
    return r != HM_USB || nb_usbrole_get() != NB_USBROLE_UNKNOWN;
}

/* the row at value idx (card x 4 + place), HM_N for none */
static uint32_t hm_row(uint32_t idx)
{
    uint32_t r = 0;
    while (r < HM_N && (HM[r].card != idx / 4u || HM[r].slot != idx % 4u))
        r++;
    return r;
}

/* ported from ui_menu.c:47 mi_value, the rows the Next keeps (no user theme: COLOR is the palette name) */
static const char *hm_value(uint32_t r, char b[4])
{
    switch (r) {
    case HM_COLOR: return HM_PALETTE[ed_theme % 5u];
    case HM_FRESO:                                      /* (2.7.2) the track filter resonance, 0 (clean) .. 10 */
        if (!flt_reso)
            return "OFF";
        fmt_int(b, flt_reso > 10u ? 10 : flt_reso);
        return b;
    case HM_VOL:
        fmt_int(b, ed_vol > 100u ? 100 : ed_vol);
        return b;
    case HM_ADV: return ed_step_adv_off ? "OFF" : "ON";
    case HM_DPREV: return ed_drum_preview ? "ON" : "OFF";
    case HM_USB: {                                     /* the boot config, as piusb.c keeps it */
        int role = nb_usbrole_get();
        return role == NB_USBROLE_CARD ? "CARD" : role == NB_USBROLE_LINK ? "LINK" : "?";
    }
    default: return "";                                 /* (an action: ABOUT) */
    }
}

/* ported from ui_menu.c:233 mi_set, a knob turned s (SLOOP calls it once a frame with the turn of that frame: the
 * sign moves the value, one value a call). COLOR round both ways over the five palettes (palette_set is the Next
 * drawing with SLS_THEME), FILTER RESO and VOL (5 a step) stop at the ends, STEP ADVANCE and DRUM PREVIEW right ON,
 * left OFF. PI USB is not a SLOOP value: right sets the card role (host), left the link role (peripheral), through
 * piusb, which writes the boot config and schedules the reboot; its result is the command status. */
static int hm_set(uint32_t r, int32_t s)
{
    switch (r) {
    case HM_COLOR:
        ed_theme = (uint8_t)((ed_theme % 5u + (s < 0 ? 5u - 1u : 1u)) % 5u);
        break;
    case HM_FRESO:
        if (s > 0 && flt_reso < 10u)
            flt_reso++;
        else if (s < 0 && flt_reso > 0u)
            flt_reso--;
        break;
    case HM_VOL:
        if (s > 0 && ed_vol < 100u)
            ed_vol = (uint8_t)(ed_vol / 5u * 5u + 5u);
        else if (s < 0 && ed_vol > 0u)
            ed_vol = (uint8_t)((ed_vol + 4u) / 5u * 5u - 5u);
        vol_apply();
        break;
    case HM_ADV:
        ed_step_adv_off = (uint8_t)(s > 0 ? 0u : 1u);
        break;
    case HM_DPREV:
        ed_drum_preview = (uint8_t)(s > 0 ? 1u : 0u);
        break;
    case HM_USB:
        return nb_usbrole_set(s > 0 ? NB_USBROLE_CARD : NB_USBROLE_LINK);
    default:
        break;
    }
    return 0;
}

/* the widths of a row (as pg_widths): the widest of the texts hm_value gives it; no unit. COLOR the palette names,
 * FILTER RESO OFF and 1..10, VOL 0..100, STEP ADVANCE and DRUM PREVIEW ON and OFF, PI USB LINK and CARD, ABOUT
 * none. */
static uint8_t hm_widths(uint32_t r)
{
    uint32_t t = 0, i;
    if (r == HM_COLOR)
        for (i = 0; i < 5u; i++)
            t = strlen(HM_PALETTE[i]) > t ? (uint32_t)strlen(HM_PALETTE[i]) : t;
    else if (r == HM_USB)
        t = (uint32_t)strlen("LINK");
    else if (r < HM_ABOUT)
        t = (uint32_t)strlen("OFF");                    /* the widest of OFF and 1..10, of 0..100, of ON and OFF */
    return pg_wbits(t, 0);
}

static void hm_card_image(uint32_t c, uint8_t *cd)
{
    uint32_t r, s;
    char b[4];
    core_page_text((char *)cd + SLG_C_TITLE, HM_TAB[c], SLG_TITLE_LEN);
    cd[SLG_C_FAM] = SLG_B_HOME;
    for (s = 0; s < SLG_NVALS_MAX; s++)
        cd[SLG_C_VAL(s) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    for (r = 0; r < HM_N; r++) {
        uint8_t *v = cd + SLG_C_VAL(HM[r].slot);
        if (HM[r].card != c || !hm_shown(r))
            continue;
        if (HM[r].slot >= cd[SLG_C_NVALS])
            cd[SLG_C_NVALS] = (uint8_t)(HM[r].slot + 1u);
        core_page_text((char *)v + SLG_V_LABEL, HM[r].name, SLG_LABEL_LEN);
        core_page_text((char *)v + SLG_V_TEXT, hm_value(r, b), SLG_TEXT_LEN);
        v[SLG_V_FLAGS] = r == HM_ABOUT ? SLG_VF_ACTION : hm_widths(r);
    }
}

/* SLC_PAGE on HOME: ABOUT is an action (SLG_VF_ACTION), refused as an empty place is, and so is PI USB where it is
 * not shown. PI USB is not a SETTINGS.CFG value (the boot config holds it), so it never marks the cfg changed; its
 * status is piusb's. */
static int hm_step(uint8_t idx, int8_t steps)
{
    uint32_t r = hm_row(idx);
    uint8_t was[5] = {ed_theme, flt_reso, ed_step_adv_off, ed_drum_preview, ed_vol};
    if (r >= HM_ABOUT || !hm_shown(r))
        return -1;
    int st = hm_set(r, steps);
    if (was[0] != ed_theme || was[1] != flt_reso || was[2] != ed_step_adv_off || was[3] != ed_drum_preview ||
        was[4] != ed_vol)
        edit_cfg_changed();
    return st;
}

uint8_t core_home(uint32_t i)
{
    return i == 0 ? ed_theme : i == 1 ? flt_reso : i == 2 ? ed_step_adv_off : i == 3 ? ed_drum_preview :
           i == 4 ? ed_vol : 0;
}

uint16_t core_page_image(uint8_t btn, uint8_t *buf, uint16_t max)
{
    uint32_t c, n = 0;
    uint16_t len;
    if (btn >= SLG_B_N)
        return 0;
    if (btn == SLG_B_HOME)
        n = HM_CARDS;
    else
        while (pg_nth(btn, n))
            n++;
    len = (uint16_t)(SLG_HDR + SLG_CARD_LEN * n);
    if (max < len)
        return 0;
    memset(buf, 0, len);
    buf[SLG_H_VER] = SLG_VER;
    buf[SLG_H_BTN] = btn == SLG_B_HOME ? btn : SLG_SCREEN(btn);
    buf[SLG_H_TRACK] = (uint8_t)song.sel;
    buf[SLG_H_ENGINE] = is_drum(TSEL) ? SLS_ENGINE_DRUMS : (uint8_t)TSEL->eng_req;
    buf[SLG_H_NCARDS] = (uint8_t)n;
    buf[SLG_H_FLAGS] = is_drum(TSEL) ? SLG_HF_DRUM : 0;
    for (c = 0; c < n; c++)
        if (btn == SLG_B_HOME)
            hm_card_image(c, buf + SLG_CARD(c));
        else
            pg_card_image(pg_nth(btn, c), c ? pg_nth(btn, c - 1u) : 0, buf + SLG_CARD(c));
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
 * browser or step editor. A value that cannot move (min = max) is left, as SLOOP leaves it. HOME: hm_step. */
int core_page_step(uint8_t btn, uint8_t idx, int8_t steps)
{
    const page_t *pg = pg_nth(btn, idx / 4u);
    const param_desc_t *d;
    int16_t *vp;
    int32_t v;
    if (btn == SLG_B_HOME && steps && steps != -128)
        return hm_step(idx, steps);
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
    pg_format(d, *vp, text, &u);
    str_cpy(label, d->label, 16);
    str_cpy(unit, u, 8);
    return 1;
}
uint8_t core_pg_widths(uint32_t i, uint32_t slot, int fresh)
{
    int16_t *vp;
    const param_desc_t *d = i < NPAGES && slot < 4u ? page_desc(&PAGES[i], slot, &vp) : 0;
    return !d ? 0 : fresh ? pg_widths_fresh(d) : pg_widths(d);
}
const char *core_engine_page_title(uint32_t e, uint32_t n)
{
    return e < NENGINES && n < 2u ? ENGINES[e]->page_title[n] : 0;
}
