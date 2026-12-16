/* SPDX-License-Identifier: GPL-3.0-only */
/* The page image (sloop_page.c, proto/sloop_page.h, spec 10.20): its cards against SLOOP's own page table (params.c
 * PAGES, page_shown, page_for_drum), its values against page_desc and param_format, and its graphs. Each test runs
 * in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "sloop_page.h"
#include "sloop_state.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint8_t img[SLG_MAX];
static uint16_t image(uint8_t btn)
{
    memset(img, 0xAA, sizeof img);
    return core_page_image(btn, img, sizeof img);
}
static const uint8_t *card(uint32_t c) { return img + SLG_CARD(c); }
static const uint8_t *val(uint32_t c, uint32_t i) { return card(c) + SLG_C_VAL(i); }
static const uint8_t *gdata(uint32_t c) { return card(c) + SLG_C_GDATA; }
/* a value: its kind (SLG_VF_EMPTY, SLG_VF_ACTION), its widest text and unit (SLG_VF_TMAX, SLG_VF_UMAX) */
static uint32_t kind(const uint8_t *v) { return v[SLG_V_FLAGS] & (SLG_VF_EMPTY | SLG_VF_ACTION); }
static uint32_t tmax(const uint8_t *v) { return (v[SLG_V_FLAGS] & SLG_VF_TMAX_MASK) >> SLG_VF_TMAX_SHIFT; }
static uint32_t umax(const uint8_t *v) { return (v[SLG_V_FLAGS] & SLG_VF_UMAX_MASK) >> SLG_VF_UMAX_SHIFT; }
static uint8_t wbits(uint32_t t, uint32_t u)
{
    return (uint8_t)(t << SLG_VF_TMAX_SHIFT | u << SLG_VF_UMAX_SHIFT);
}

/* field f (n bytes) holds s in capitals, NUL padded (no NUL when s fills it) */
static int field_eq(const uint8_t *f, const char *s, size_t n)
{
    char w[16] = {0};
    for (size_t i = 0; i < n && s[i]; i++) w[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 'a' + 'A' : s[i]);
    return memcmp(f, w, n) == 0;
}
static int zero(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (p[i]) return 0;
    return 1;
}

static int page_index(const char *title)       /* the first page of SLOOP's table with this title */
{
    for (uint32_t i = 0; i < core_pages(); i++)
        if (strcmp(core_pg_title(i), title) == 0) return (int)i;
    return -1;
}
/* each button's family, by the page that opens it (spec 10.20) */
static const char *const OPENS[SLG_B_HOME] = {"ENV", "LFO", "FX", "SEL", "EDIT 1", "ARP", "GLOBAL"};
static int hardware(uint32_t i)                 /* the pages GLO leaves out (rows 171, 172) */
{
    const char *t = core_pg_title(i);
    return !strcmp(t, "SYSTEM") || !strcmp(t, "MIDI") || !strcmp(t, "MIDI 2") || !strcmp(t, "MIDI 3");
}
/* the screen of button btn (owner, O2): ENV and LFO share one, SEL and ARP one; its first family, its second */
static const uint8_t SCREEN_OF[SLG_B_HOME] = {SLG_B_ENV, SLG_B_ENV, SLG_B_FX, SLG_B_SEL, SLG_B_EDIT, SLG_B_SEL,
                                              SLG_B_GLO};
static const uint8_t SECOND_OF[SLG_B_HOME] = {SLG_B_LFO, SLG_B_N, SLG_B_N, SLG_B_ARP, SLG_B_N, SLG_B_N, SLG_B_N};
/* the pages of family b on the selected track, in SLOOP's order, after the n in pg: the new count */
static uint32_t family(uint8_t b, uint32_t pg[16], uint32_t n, uint8_t fam_btn[16])
{
    uint32_t fam = core_pg_fam((uint32_t)page_index(OPENS[b]));
    for (uint32_t i = 0; i < core_pages(); i++) {
        if (core_pg_fam(i) != fam || !core_pg_shown(i)) continue;
        if (core_selected() == 3 && !core_pg_for_drum(i)) continue;
        if (b == SLG_B_GLO && hardware(i)) continue;
        fam_btn[n] = b;
        pg[n++] = i;
    }
    return n;
}
/* the pages of the screen of button btn on the selected track (its first family, then its second), their indices,
 * their count; fam_btn (may be 0) the button of the family of each */
static uint32_t expected_fam(uint8_t btn, uint32_t pg[16], uint8_t fam_btn[16])
{
    uint8_t fb[16];
    uint32_t n;
    if (btn >= SLG_B_HOME) return 0;
    if (!fam_btn) fam_btn = fb;
    n = family(SCREEN_OF[btn], pg, 0, fam_btn);
    if (SECOND_OF[SCREEN_OF[btn]] < SLG_B_HOME) n = family(SECOND_OF[SCREEN_OF[btn]], pg, n, fam_btn);
    return n;
}
static uint32_t expected(uint8_t btn, uint32_t pg[16]) { return expected_fam(btn, pg, 0); }
/* the pages a card continues (SLG_CF_JOIN, owner O2: drawn as the second row of the card before): their titles and
 * those of the pages before them */
static const char *const JOIN[][2] = {{"ENV", "ENV DEST"}, {"LFO", "LFO 2"}, {"INSERT", "INSERT 2"}, {"SEL", "SEL 2"},
                                      {"VOICE", "VOICE 2"}, {"TEXTURE", "TEXTURE 2"}, {"ARP", "ARP 2"}};
static int joins(const char *prev, const char *title)
{
    for (size_t j = 0; j < sizeof JOIN / sizeof JOIN[0]; j++)
        if (!strcmp(JOIN[j][0], prev) && !strcmp(JOIN[j][1], title)) return 1;
    return 0;
}
static uint32_t nvals_of(uint32_t i)            /* the places up to the last slot that is not 0xFF */
{
    uint32_t n = 0;
    for (uint32_t s = 0; s < 4; s++)
        if (core_pg_id(i, s) != 0xFF) n = s + 1;
    return n;
}
static int drum_ch(uint32_t i, uint32_t s)      /* GLO DRUMS CH4: an empty place (row 179) */
{
    char l[16], t[16], u[8];
    return !strcmp(core_pg_title(i), "DRUMS") && core_pg_value(i, s, l, t, u) && !strcmp(l, "CH4");
}
static int card_of(uint8_t btn, const char *title)   /* the card with this title in the image of btn, -1 none */
{
    image(btn);
    for (uint32_t c = 0; c < img[SLG_H_NCARDS]; c++)
        if (field_eq(card(c), title, SLG_TITLE_LEN)) return (int)c;
    return -1;
}
static int32_t enum_value(uint32_t id, const char *name)   /* the value of a track enum named name, -1 none */
{
    for (int32_t v = 0; v < 64; v++)
        if (!strcmp(core_param_name(id, v), name)) return v;
    return -1;
}
static void setup(void)
{
    core_init();
    core_select(0, 0);
}

/* every card, value place and header byte of button btn on the selected track, against SLOOP's tables */
static void check_cards(uint8_t btn)
{
    uint8_t fb[16];
    uint32_t pg[16], n = expected_fam(btn, pg, fb), k = core_selected();
    uint16_t len = image(btn);
    CHECK(len == SLG_HDR + SLG_CARD_LEN * n);
    CHECK(img[SLG_H_VER] == SLG_VER && img[SLG_H_BTN] == SCREEN_OF[btn] && img[SLG_H_TRACK] == k);
    CHECK(img[SLG_H_ENGINE] == (k == 3 ? SLS_ENGINE_DRUMS : core_track_engine(k)));
    CHECK(img[SLG_H_NCARDS] == n && img[SLG_H_FLAGS] == (k == 3 ? SLG_HF_DRUM : 0) && zero(img + 6, 2));
    if (img[SLG_H_NCARDS] != n) return;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t i = pg[c];
        const char *title = core_pg_title(i);
        if (!strcmp(title, "EDIT 1") || !strcmp(title, "EDIT 2")) {   /* draw_foot: the engine's page title */
            const char *pt = core_engine_page_title(core_track_engine(k), !strcmp(title, "EDIT 2"));
            if (pt) title = pt;
        }
        CHECK(field_eq(card(c) + SLG_C_TITLE, title, SLG_TITLE_LEN));
        CHECK(card(c)[SLG_C_NVALS] == nvals_of(i));
        CHECK(card(c)[SLG_C_FAM] == fb[c] && zero(card(c) + 14, 2));          /* the button of its family */
        CHECK((card(c)[SLG_C_FLAGS] & SLG_CF_JOIN) == (c && joins(core_pg_title(pg[c - 1]), core_pg_title(i)) ?
                                                         SLG_CF_JOIN : 0));
        for (uint32_t s = 0; s < SLG_NVALS_MAX; s++) {
            char l[16], t[16], u[8];
            const uint8_t *v = val(c, s);
            if (s >= nvals_of(i) || !core_pg_value(i, s, l, t, u) || drum_ch(i, s)) {
                CHECK(v[SLG_V_FLAGS] == SLG_VF_EMPTY && zero(v, SLG_VAL_LEN - 1));
                continue;
            }
            CHECK(field_eq(v + SLG_V_LABEL, l, SLG_LABEL_LEN));
            CHECK(kind(v) == 0 && v[SLG_V_FLAGS] == core_pg_widths(i, s, 1));   /* the widths of SLOOP's range */
        }
    }
}

static uint64_t cards_follow_pages_table_body(void)
{
    setup();
    CHECK(core_engines() == 12);
    for (uint32_t e = 0; e < core_engines(); e++) {
        core_track(0, e, 0);
        for (uint8_t b = 0; b < SLG_B_HOME; b++)   /* (HOME: test_edit_home.c) */
            check_cards(b);
        image(SLG_B_EDIT);
        CHECK(img[SLG_H_NCARDS] == (e == 0 ? 5 : 4));   /* EDIT > FILTER on ANALOG (engine 0) only */
    }
    return fresh_ok();
}
static void test_cards_follow_pages_table(void) { CHECK_FRESH(cards_follow_pages_table_body); }

static uint64_t values_are_param_format_body(void)
{
    int ms = 0, khz = 0;
    setup();
    for (uint32_t k = 0; k < 4; k++) {
        core_select(k, 0);
        for (uint32_t e = 0; e < (k == 3 ? 1 : core_engines()); e++) {
            if (k < 3) core_track(k, e, e);
            for (uint8_t b = 0; b < SLG_B_N; b++) {
                uint32_t pg[16], n = expected(b, pg);
                image(b);
                for (uint32_t c = 0; c < n; c++)
                    for (uint32_t s = 0; s < 4; s++) {
                        char l[16], t[16], u[8];
                        if (!core_pg_value(pg[c], s, l, t, u) || drum_ch(pg[c], s)) continue;
                        CHECK(field_eq(val(c, s) + SLG_V_TEXT, t, SLG_TEXT_LEN));
                        CHECK(field_eq(val(c, s) + SLG_V_UNIT, u, SLG_UNIT_LEN));
                        ms += !strcmp(u, "ms") && !memcmp(val(c, s) + SLG_V_UNIT, "MS\0\0", 4);
                        khz += !strcmp(u, "kHz") && !memcmp(val(c, s) + SLG_V_UNIT, "KHZ\0", 4);
                    }
            }
        }
    }
    CHECK(ms > 0 && khz > 0);                         /* SLOOP's lower case units came out in capitals */
    return fresh_ok();
}
static void test_values_are_param_format(void) { CHECK_FRESH(values_are_param_format_body); }

static uint64_t insert_labels_follow_type_body(void)
{
    static const struct { const char *type, *abc[3]; } T[] = {
        {"SOFT", {"DRIVE", "TONE", "LEVEL"}}, {"CRUSH", {"BITS", "RATE", "LPF"}}, {"CHOR", {"RATE", "DEPTH", "FDBK"}},
    };
    setup();
    uint32_t ins = (uint32_t)page_index("INSERT"), itype = core_pg_id(ins, 0);
    for (size_t j = 0; j < sizeof T / sizeof T[0]; j++) {
        int32_t v = enum_value(itype, T[j].type);
        CHECK(v > 0);
        core_set_param(0, itype, v);
        int c = card_of(SLG_B_FX, "INSERT");
        CHECK(c >= 0);
        if (c < 0) continue;
        CHECK(field_eq(val((uint32_t)c, 0) + SLG_V_TEXT, T[j].type, SLG_TEXT_LEN));
        for (uint32_t s = 1; s < 4; s++) {
            char l[16], t[16], u[8];
            CHECK(core_pg_value(ins, s, l, t, u) && !strcmp(l, T[j].abc[s - 1]));   /* ins_desc */
            CHECK(field_eq(val((uint32_t)c, s) + SLG_V_LABEL, T[j].abc[s - 1], SLG_LABEL_LEN));
        }
    }
    return fresh_ok();
}
static void test_insert_labels_follow_type(void) { CHECK_FRESH(insert_labels_follow_type_body); }

static uint64_t drum_track_cards_body(void)
{
    static const char *const FX[] = {"FILTER", "SLICER", "INSERT", "INSERT 2", "DLY", "REV/CHO"};
    static const uint8_t NONE[] = {SLG_B_ENV, SLG_B_LFO, SLG_B_SEL, SLG_B_EDIT, SLG_B_ARP};
    setup();
    core_select(3, 0);
    CHECK(image(SLG_B_FX) == SLG_HDR + SLG_CARD_LEN * 6);
    CHECK(img[SLG_H_NCARDS] == 6 && img[SLG_H_TRACK] == 3);
    CHECK(img[SLG_H_FLAGS] == SLG_HF_DRUM && img[SLG_H_ENGINE] == SLS_ENGINE_DRUMS);
    for (uint32_t c = 0; c < 6; c++)
        CHECK(field_eq(card(c), FX[c], SLG_TITLE_LEN));
    for (size_t j = 0; j < sizeof NONE; j++) {
        CHECK(image(NONE[j]) == SLG_HDR);
        CHECK(img[SLG_H_NCARDS] == 0 && img[SLG_H_FLAGS] == SLG_HF_DRUM);
    }
    image(SLG_B_GLO);
    CHECK(img[SLG_H_NCARDS] == 5);
    for (uint8_t b = 0; b < SLG_B_HOME; b++)
        check_cards(b);
    return fresh_ok();
}
static void test_drum_track_cards(void) { CHECK_FRESH(drum_track_cards_body); }

/* ENV and LFO give one image, the ENV + LFO screen (owner, O2): ENV, ENV DEST, LFO, LFO 2, LFO DEST, its button ENV;
 * SEL and ARP the SEL + ARP screen: SEL, SEL 2, ARP, ARP 2, its button SEL. Byte for byte the same for either
 * button, on every engine; on the drum track both empty. */
static uint64_t merged_screens_identical_body(void)
{
    static const char *const EL[] = {"ENV", "ENV DEST", "LFO", "LFO 2", "LFO DEST"};
    static const char *const SA[] = {"SEL", "SEL 2", "ARP", "ARP 2"};
    static uint8_t a[SLG_MAX];
    uint16_t n;
    setup();
    for (uint32_t e = 0; e < core_engines(); e++) {
        core_track(0, e, 0);
        n = image(SLG_B_ENV);
        memcpy(a, img, sizeof a);
        CHECK(n == SLG_HDR + SLG_CARD_LEN * 5 && image(SLG_B_LFO) == n && !memcmp(a, img, n));
        CHECK(img[SLG_H_BTN] == SLG_B_ENV && img[SLG_H_NCARDS] == 5);
        for (uint32_t c = 0; c < 5; c++) {
            CHECK(field_eq(card(c), EL[c], SLG_TITLE_LEN));
            CHECK(card(c)[SLG_C_FAM] == (c < 2 ? SLG_B_ENV : SLG_B_LFO));
            CHECK((card(c)[SLG_C_FLAGS] & SLG_CF_JOIN) == (c == 1 || c == 3 ? SLG_CF_JOIN : 0));
        }
        n = image(SLG_B_SEL);
        memcpy(a, img, sizeof a);
        CHECK(n == SLG_HDR + SLG_CARD_LEN * 4 && image(SLG_B_ARP) == n && !memcmp(a, img, n));
        CHECK(img[SLG_H_BTN] == SLG_B_SEL && img[SLG_H_NCARDS] == 4);
        for (uint32_t c = 0; c < 4; c++) {
            CHECK(field_eq(card(c), SA[c], SLG_TITLE_LEN));
            CHECK(card(c)[SLG_C_FAM] == (c < 2 ? SLG_B_SEL : SLG_B_ARP));
            CHECK((card(c)[SLG_C_FLAGS] & SLG_CF_JOIN) == (c == 1 || c == 3 ? SLG_CF_JOIN : 0));
        }
    }
    CHECK(SLG_SCREEN(SLG_B_LFO) == SLG_B_ENV && SLG_SCREEN(SLG_B_ARP) == SLG_B_SEL && SLG_SCREEN(SLG_B_FX) == SLG_B_FX);
    CHECK(SLG_SECOND(SLG_B_ENV) == SLG_B_LFO && SLG_SECOND(SLG_B_SEL) == SLG_B_ARP && SLG_SECOND(SLG_B_GLO) == SLG_B_N);
    core_select(3, 0);
    for (uint8_t b = 0; b < SLG_B_HOME; b++)
        if (SCREEN_OF[b] == SLG_B_ENV || SCREEN_OF[b] == SLG_B_SEL)
            CHECK(image(b) == SLG_HDR && img[SLG_H_NCARDS] == 0 && img[SLG_H_BTN] == SCREEN_OF[b]);
    return fresh_ok();
}
static void test_merged_screens_identical(void) { CHECK_FRESH(merged_screens_identical_body); }

/* SLG_CF_JOIN on the continuations only (VOICE 2, LFO 2, SEL 2, ARP 2, INSERT 2, TEXTURE 2, ENV DEST), each right
 * after its first page; SLG_C_FAM the button of the family of every card; on the drum track INSERT 2 and TEXTURE 2;
 * HOME: no JOIN, its own button */
static void join_titles(char seen[8][SLG_TITLE_LEN + 1], uint32_t *n)
{
    for (uint8_t b = 0; b < SLG_B_HOME; b++) {
        uint8_t fb[16];
        uint32_t pg[16], k = expected_fam(b, pg, fb);
        image(b);
        CHECK(img[SLG_H_NCARDS] == k);
        for (uint32_t c = 0; c < k && c < img[SLG_H_NCARDS]; c++) {
            CHECK(card(c)[SLG_C_FAM] == fb[c]);
            if (!(card(c)[SLG_C_FLAGS] & SLG_CF_JOIN)) continue;
            CHECK(c > 0 && joins(core_pg_title(pg[c - 1]), core_pg_title(pg[c])));
            uint32_t j = 0;
            while (j < *n && memcmp(seen[j], card(c), SLG_TITLE_LEN)) j++;
            if (j == *n && *n < 8) {
                memcpy(seen[(*n)++], card(c), SLG_TITLE_LEN);
                seen[j][SLG_TITLE_LEN] = 0;
            }
        }
    }
}
static int has_title(char seen[8][SLG_TITLE_LEN + 1], uint32_t n, const char *t)
{
    for (uint32_t j = 0; j < n; j++)
        if (field_eq((const uint8_t *)seen[j], t, SLG_TITLE_LEN)) return 1;
    return 0;
}
static uint64_t join_and_family_body(void)
{
    static const char *const SYNTH[] = {"ENV DEST", "LFO 2", "INSERT 2", "SEL 2", "VOICE 2", "TEXTURE 2", "ARP 2"};
    char seen[8][SLG_TITLE_LEN + 1];
    uint32_t n = 0;
    setup();
    for (uint32_t e = 0; e < core_engines(); e++) {
        core_track(0, e, 0);
        join_titles(seen, &n);
    }
    CHECK(n == 7);
    for (size_t j = 0; j < 7; j++) CHECK(has_title(seen, n, SYNTH[j]));
    core_select(3, 0);
    n = 0;
    join_titles(seen, &n);
    CHECK(n == 2 && has_title(seen, n, "INSERT 2") && has_title(seen, n, "TEXTURE 2"));
    image(SLG_B_HOME);
    for (uint32_t c = 0; c < img[SLG_H_NCARDS]; c++)
        CHECK(card(c)[SLG_C_FAM] == SLG_B_HOME && !(card(c)[SLG_C_FLAGS] & SLG_CF_JOIN) && zero(card(c) + 14, 2));
    return fresh_ok();
}
static void test_join_and_family(void) { CHECK_FRESH(join_and_family_body); }

/* SLC_PAGE on a merged screen: the index is card x 4 + place of its image, so either button steps any of its values;
 * the BADARG rules stay (an empty place, a card the image has not, the drum track) */
static uint64_t step_merged_screen_body(void)
{
    setup();
    uint32_t env = (uint32_t)page_index("ENV"), lfo = (uint32_t)page_index("LFO"), arp = (uint32_t)page_index("ARP");
    uint32_t atk = core_pg_id(env, 0), rate = core_pg_id(lfo, 0), mode = core_pg_id(arp, 0);
    core_set_param(0, atk, 10);
    core_set_param(0, rate, 10);
    core_set_param(0, mode, 0);
    CHECK(core_page_step(SLG_B_LFO, 0, 1) == 0 && core_param(0, atk) == 11);
    CHECK(core_page_step(SLG_B_ENV, 8, 2) == 0 && core_param(0, rate) == 12);
    CHECK(core_page_step(SLG_B_LFO, 8, -1) == 0 && core_param(0, rate) == 11);
    CHECK(core_page_step(SLG_B_SEL, 8, 1) == 0 && core_param(0, mode) == 1);
    CHECK(core_page_step(SLG_B_ARP, 8, -1) == 0 && core_param(0, mode) == 0);
    CHECK(core_page_step(SLG_B_LFO, 15, 1) == -1);   /* LFO 2: its fourth place is empty */
    CHECK(core_page_step(SLG_B_ENV, 20, 1) == -1);   /* five cards */
    CHECK(core_page_step(SLG_B_ARP, 16, 1) == -1);   /* four cards */
    core_select(3, 0);
    CHECK(core_page_step(SLG_B_LFO, 0, 1) == -1 && core_page_step(SLG_B_ARP, 0, 1) == -1);
    return fresh_ok();
}
static void test_step_merged_screen(void) { CHECK_FRESH(step_merged_screen_body); }

static uint64_t glo_drops_hardware_pages_body(void)
{
    static const char *const GLO[] = {"GLOBAL", "MASTER", "DRUMS", "TEXTURE", "TEXTURE 2"};
    setup();
    for (uint32_t k = 0; k < 4; k += 3) {
        core_select(k, 0);
        image(SLG_B_GLO);
        CHECK(img[SLG_H_NCARDS] == 5);
        for (uint32_t c = 0; c < 5; c++)
            CHECK(field_eq(card(c), GLO[c], SLG_TITLE_LEN));
        CHECK(val(2, 0)[SLG_V_FLAGS] == SLG_VF_EMPTY && zero(val(2, 0), SLG_VAL_LEN - 1));   /* CH4 */
        CHECK(card(2)[SLG_C_NVALS] == 4);
        for (uint32_t s = 1; s < 4; s++)
            CHECK(kind(val(2, s)) == 0 && val(2, s)[SLG_V_LABEL] != 0);
    }
    return fresh_ok();
}
static void test_glo_drops_hardware_pages(void) { CHECK_FRESH(glo_drops_hardware_pages_body); }

static uint64_t global_flags_body(void)
{
    static const char *const GLOBAL[] = {"DLY", "REV/CHO", "GLOBAL", "MASTER", "DRUMS", "TEXTURE", "TEXTURE 2"};
    int seen = 0;
    setup();
    for (uint32_t k = 0; k < 4; k += 3) {
        core_select(k, 0);
        for (uint8_t b = 0; b < SLG_B_N; b++) {
            image(b);
            for (uint32_t c = 0; c < img[SLG_H_NCARDS]; c++) {
                int g = 0;
                for (size_t j = 0; j < sizeof GLOBAL / sizeof GLOBAL[0]; j++)
                    g |= field_eq(card(c), GLOBAL[j], SLG_TITLE_LEN);
                CHECK((card(c)[SLG_C_FLAGS] & SLG_CF_GLOBAL) == (g ? SLG_CF_GLOBAL : 0));
                seen += g;
            }
        }
    }
    CHECK(seen == 2 * 7);                             /* every one of them, on a synth track and on the drum track */
    return fresh_ok();
}
static void test_global_flags(void) { CHECK_FRESH(global_flags_body); }

static uint64_t empty_slot_body(void)
{
    setup();
    int c = card_of(SLG_B_LFO, "LFO 2");
    CHECK(c == 3);                                    /* after ENV, ENV DEST and LFO */
    if (c < 0) return fresh_ok();
    CHECK(card((uint32_t)c)[SLG_C_NVALS] == 3);
    CHECK(val((uint32_t)c, 3)[SLG_V_FLAGS] == SLG_VF_EMPTY && zero(val((uint32_t)c, 3), SLG_VAL_LEN - 1));
    for (uint32_t s = 0; s < 3; s++)
        CHECK(kind(val((uint32_t)c, s)) == 0);
    return fresh_ok();
}
static void test_empty_slot(void) { CHECK_FRESH(empty_slot_body); }

static uint64_t graph_adsr_shape_body(void)
{
    setup();
    uint32_t env = (uint32_t)page_index("ENV");
    uint32_t atk = core_pg_id(env, 0), dec = core_pg_id(env, 1), sus = core_pg_id(env, 2), rel = core_pg_id(env, 3);
    core_set_param(0, atk, 0); core_set_param(0, dec, 0); core_set_param(0, sus, 127); core_set_param(0, rel, 127);
    image(SLG_B_ENV);
    CHECK(card(0)[SLG_C_GRAPH] == SLG_GR_CURVE && card(1)[SLG_C_GRAPH] == SLG_GR_NONE);
    const uint8_t *g = gdata(0);
    CHECK(g[0] == 0);
    CHECK(g[1] == 63 || g[2] == 63);                  /* ATK 0: the peak within 2 points */
    for (uint32_t j = 0; j < 32; j++) CHECK(g[j] <= 63);
    for (uint32_t j = 2; j <= 20; j++) CHECK(g[j] == 63);   /* SUS 127 holds the top */
    CHECK(g[25] > 0 && g[25] < 63);                   /* REL 127: still falling late */
    CHECK(g[31] == 0);                                /* .. and down at the last point */
    CHECK(zero(gdata(1), SLG_GDATA_LEN));
    core_set_param(0, atk, 127);
    image(SLG_B_ENV);
    CHECK(gdata(0)[1] < 16);                          /* ATK 127: a slow climb */
    return fresh_ok();
}
static void test_graph_adsr_shape(void) { CHECK_FRESH(graph_adsr_shape_body); }

static uint64_t graph_lfo_and_bars_body(void)
{
    setup();
    uint32_t lfo = (uint32_t)page_index("LFO"), fx = (uint32_t)page_index("FX");
    core_set_param(0, core_pg_id(lfo, 1), 3);         /* WAVE square, PHASE 0: two cycles over the 32 points */
    core_set_param(0, core_pg_id(lfo, 2), 0);
    image(SLG_B_LFO);                                 /* the ENV + LFO screen: LFO is card 2 */
    CHECK(card(2)[SLG_C_GRAPH] == SLG_GR_CURVE && card(3)[SLG_C_GRAPH] == SLG_GR_CURVE);
    CHECK(card(4)[SLG_C_GRAPH] == SLG_GR_NONE);
    for (uint32_t j = 0; j < 32; j++) CHECK(gdata(2)[j] == (j % 16 < 8 ? 63 : 0));
    CHECK(!memcmp(gdata(2), gdata(3), SLG_GDATA_LEN));
    for (uint32_t s = 0; s < 4; s++) core_set_param(0, core_pg_id(fx, s), (int32_t)(s * 40 + 7));
    image(SLG_B_FX);
    CHECK(card(0)[SLG_C_GRAPH] == SLG_GR_BARS && gdata(0)[0] == 4);
    for (uint32_t s = 0; s < 4; s++) CHECK(gdata(0)[1 + s] == (s * 40 + 7) * 63 / 127);
    CHECK(zero(gdata(0) + 5, SLG_GDATA_LEN - 5));
    int ins = card_of(SLG_B_FX, "INSERT");
    CHECK(ins >= 0 && card((uint32_t)ins)[SLG_C_GRAPH] == SLG_GR_NONE);   /* INSERT: big values, no graph */
    return fresh_ok();
}
static void test_graph_lfo_and_bars(void) { CHECK_FRESH(graph_lfo_and_bars_body); }

static uint64_t graph_scale_rotated_body(void)
{
    setup();
    int32_t maj = enum_value(SL_P_SCALE, "MAJ");
    CHECK(maj > 0);
    core_set_param(0, SL_P_SCALE, maj);
    core_set_param(0, SL_P_ROOT, 0);
    image(SLG_B_SEL);
    CHECK(card(0)[SLG_C_GRAPH] == SLG_GR_SCALE && card(1)[SLG_C_GRAPH] == SLG_GR_SCALE);
    CHECK((gdata(0)[0] | gdata(0)[1] << 8) == 0xAB5 && gdata(0)[2] == 0);   /* C major: C D E F G A B */
    core_set_param(0, SL_P_ROOT, 2);
    image(SLG_B_SEL);
    CHECK((gdata(0)[0] | gdata(0)[1] << 8) == 0xAD6 && gdata(0)[2] == 2);   /* D major: D E F# G A B C# */
    CHECK(!memcmp(gdata(0), gdata(1), SLG_GDATA_LEN));
    return fresh_ok();
}
static void test_graph_scale_rotated(void) { CHECK_FRESH(graph_scale_rotated_body); }

static uint64_t graph_pattern_playing_body(void)
{
    setup();
    uint32_t slp = (uint32_t)page_index("SLICER");
    core_set_param(0, core_pg_id(slp, 0), 1);         /* GATE */
    core_set_param(0, core_pg_id(slp, 3), 100);       /* DEPTH */
    int c = card_of(SLG_B_FX, "SLICER");
    CHECK(c >= 0);
    if (c < 0) return fresh_ok();
    const uint8_t *g = gdata((uint32_t)c);
    CHECK(card((uint32_t)c)[SLG_C_GRAPH] == SLG_GR_PATTERN);
    CHECK(g[2] == 0xFF && g[3] == 1 && g[4] == 100);  /* stopped */
    CHECK((g[0] | g[1]) != 0 && zero(g + 5, SLG_GDATA_LEN - 5));
    core_set_param(0, core_pg_id(slp, 1), 1);         /* PAT 1, then 2: another mask */
    image(SLG_B_FX);
    uint16_t mask = (uint16_t)(g[0] | g[1] << 8);
    core_set_param(0, core_pg_id(slp, 1), 2);
    image(SLG_B_FX);
    CHECK((uint16_t)(g[0] | g[1] << 8) != mask);
    core_play(1);
    for (int i = 0; i < 400; i++) { int16_t b[CORE_FRAMES * 2]; core_render(b); }
    image(SLG_B_FX);
    CHECK(g[2] < 16);                                 /* playing: the step */
    return fresh_ok();
}
static void test_graph_pattern_playing(void) { CHECK_FRESH(graph_pattern_playing_body); }

static uint64_t image_length_and_max_body(void)
{
    uint8_t b[SLG_MAX];
    setup();
    uint16_t len = image(SLG_B_FX);
    CHECK(len == SLG_HDR + SLG_CARD_LEN * 7 && len <= SLG_MAX && img[SLG_H_NCARDS] == SLG_NCARDS_MAX);
    CHECK(img[len] == 0xAA);                          /* nothing past the image */
    memset(b, 0xAA, sizeof b);
    CHECK(core_page_image(SLG_B_FX, b, (uint16_t)(len - 1)) == 0);
    CHECK(core_page_image(SLG_B_FX, b, len) == len && !memcmp(b, img, len));
    CHECK(core_page_image(SLG_B_N, b, sizeof b) == 0);
    len = image(SLG_B_HOME);                          /* HOME: its four tabs (test_edit_home.c) */
    CHECK(len == SLG_HDR + SLG_CARD_LEN * 4 && img[SLG_H_BTN] == SLG_B_HOME && img[SLG_H_NCARDS] == 4);
    CHECK(core_page_image(SLG_B_HOME, b, (uint16_t)(len - 1)) == 0);
    return fresh_ok();
}
static void test_image_length_and_max(void) { CHECK_FRESH(image_length_and_max_body); }

static void test_page_text(void)
{
    char d[8];
    memset(d, 'x', sizeof d);
    core_page_text(d, "kHz", 4);
    CHECK(!memcmp(d, "KHZ\0xxxx", 8));
    core_page_text(d, "STEP", 4);
    CHECK(!memcmp(d, "STEPxxxx", 8));                 /* a text that fills its field: no NUL */
    core_page_text(d, "rev/cho", 5);
    CHECK(!memcmp(d, "REV/Cxxx", 8));
    core_page_text(d, "", 3);
    CHECK(!memcmp(d, "\0\0\0/Cxxx", 8));
}

/* ------------------------------------------------------------------- the widest text and unit (O2) --- */
/* a value set by SLOOP id on the selected track (or the song), read back (the sets clamp to the descriptor) */
static int32_t put(int global, uint32_t id, int32_t v)
{
    uint32_t k = core_selected();
    if (global) {
        core_set_global(id, v);
        return core_global(id);
    }
    core_set_param(k, id, v);
    return core_param(k, id);
}
/* the widths by hand: slot s of page i set to every value of its range, each through param_format (core_pg_value),
 * then put back; the longest text and unit as the image carries them (at most SLG_TEXT_LEN and SLG_UNIT_LEN) */
static uint8_t widths_by_hand(uint32_t i, uint32_t s, int global)
{
    uint32_t id = core_pg_id(i, s), t = 0, u = 0;
    int32_t was = global ? core_global(id) : core_param(core_selected(), id);
    int32_t lo = put(global, id, -32768), hi = put(global, id, 32767);
    char l[16], tx[16], un[8];
    for (int32_t v = lo; v <= hi; v++) {
        put(global, id, v);
        if (!core_pg_value(i, s, l, tx, un)) continue;
        if (strlen(tx) > t) t = (uint32_t)strlen(tx);
        if (strlen(un) > u) u = (uint32_t)strlen(un);
    }
    put(global, id, was);
    return wbits(t < SLG_TEXT_LEN ? t : SLG_TEXT_LEN, u < SLG_UNIT_LEN ? u : SLG_UNIT_LEN);
}
/* value s of the card titled title in the image of btn, 0 when there is none */
static const uint8_t *value_of(uint8_t btn, const char *title, uint32_t s)
{
    int c = card_of(btn, title);
    CHECK(c >= 0);
    return c < 0 ? 0 : val((uint32_t)c, s);
}

/* numbers: GLO GLOBAL BPM 40..240 (3, BPM 3) and TUNE -50..50 (3, no unit), as SLOOP formats its whole range */
static uint64_t widths_numeric_body(void)
{
    setup();
    uint32_t glob = (uint32_t)page_index("GLOBAL");
    const uint8_t *v = value_of(SLG_B_GLO, "GLOBAL", 0);
    CHECK(v && tmax(v) == 3 && umax(v) == 3 && kind(v) == 0);
    CHECK(v && v[SLG_V_FLAGS] == widths_by_hand(glob, 0, 1));
    v = value_of(SLG_B_GLO, "GLOBAL", 3);
    CHECK(v && field_eq(v + SLG_V_LABEL, "TUNE", SLG_LABEL_LEN) && tmax(v) == 3 && umax(v) == 0);
    CHECK(v && v[SLG_V_FLAGS] == widths_by_hand(glob, 3, 1));
    return fresh_ok();
}
static void test_widths_numeric(void) { CHECK_FRESH(widths_numeric_body); }

/* GLO DRUMS LVL is SL_G_DRLVL as a percentage (v * 100 / 127), as the other screens show it; no unit */
static uint64_t glo_drum_level_percent_body(void)
{
    static const struct { int32_t v; const char *text; } T[] = {{31, "24"}, {127, "100"}, {0, "0"}};
    setup();
    uint32_t pg = (uint32_t)page_index("DRUMS");
    CHECK(page_index("DRUMS") >= 0);
    uint32_t slot = 0;
    char l[16], tx[16], un[8];
    for (slot = 0; slot < 4; slot++)
        if (core_pg_value(pg, slot, l, tx, un) && strcmp(l, "LVL") == 0) break;
    CHECK(slot < 4);
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        core_set_global(SL_G_DRLVL, T[i].v);
        int c = card_of(SLG_B_GLO, "DRUMS");
        CHECK(c >= 0);
        const uint8_t *v = 0;
        for (uint32_t s = 0; c >= 0 && s < 4 && !v; s++)
            if (field_eq(val((uint32_t)c, s) + SLG_V_LABEL, "LVL", SLG_LABEL_LEN)) v = val((uint32_t)c, s);
        CHECK(v && field_eq(v + SLG_V_TEXT, T[i].text, SLG_TEXT_LEN) && field_eq(v + SLG_V_UNIT, "", SLG_UNIT_LEN));
        CHECK(v && v[SLG_V_FLAGS] == core_pg_widths(pg, slot, 0) && tmax(v) == 3 && umax(v) == 0);
        CHECK(core_pg_value(pg, slot, l, tx, un) && strcmp(tx, T[i].text) == 0 && un[0] == 0);
    }
    return fresh_ok();
}
static void test_glo_drum_level_percent(void) { CHECK_FRESH(glo_drum_level_percent_body); }

/* name lists names_turn steps: ENV SYNC's note values (widest 1/64T, 5), CRUSH BITS 1..16 (2) and RATE (1.1K, 4, HZ);
 * ATK in ms and s again once ENV SYNC is off (another descriptor: its own widths) */
static uint64_t widths_names_turn_body(void)
{
    setup();
    uint32_t env = (uint32_t)page_index("ENV"), ins = (uint32_t)page_index("INSERT"), itype = core_pg_id(ins, 0);
    const uint8_t *v = value_of(SLG_B_ENV, "ENV", 0);
    uint8_t ms = v ? v[SLG_V_FLAGS] : 0;
    CHECK(umax(v) == 2 && ms == widths_by_hand(env, 0, 0));
    core_set_param(0, core_pg_id((uint32_t)page_index("ENV DEST"), 3), 1);   /* ESYNC ON */
    v = value_of(SLG_B_ENV, "ENV", 0);
    CHECK(v && tmax(v) == 5 && umax(v) == 0 && v[SLG_V_FLAGS] == widths_by_hand(env, 0, 0));
    core_set_param(0, core_pg_id((uint32_t)page_index("ENV DEST"), 3), 0);
    v = value_of(SLG_B_ENV, "ENV", 0);
    CHECK(v && v[SLG_V_FLAGS] == ms);
    core_set_param(0, itype, enum_value(itype, "CRUSH"));
    v = value_of(SLG_B_FX, "INSERT", 1);
    CHECK(v && field_eq(v + SLG_V_LABEL, "BITS", SLG_LABEL_LEN) && tmax(v) == 2 && umax(v) == 0);
    CHECK(v && v[SLG_V_FLAGS] == widths_by_hand(ins, 1, 0));
    v = value_of(SLG_B_FX, "INSERT", 2);
    CHECK(v && field_eq(v + SLG_V_LABEL, "RATE", SLG_LABEL_LEN) && tmax(v) == 4 && umax(v) == 2);
    CHECK(v && v[SLG_V_FLAGS] == widths_by_hand(ins, 2, 0));
    return fresh_ok();
}
static void test_widths_names_turn(void) { CHECK_FRESH(widths_names_turn_body); }

/* a unit that changes over the range: ATK MS .. S (the widest MS, 2) and the SOFT INSERT TONE HZ .. KHZ (3), the
 * same widths at either end */
static uint64_t widths_unit_changes_body(void)
{
    setup();
    uint32_t env = (uint32_t)page_index("ENV"), atk = core_pg_id(env, 0);
    uint32_t ins = (uint32_t)page_index("INSERT"), itype = core_pg_id(ins, 0), tone = core_pg_id(ins, 2);
    core_set_param(0, atk, 0);
    const uint8_t *v = value_of(SLG_B_ENV, "ENV", 0);
    uint8_t f = v ? v[SLG_V_FLAGS] : 0;
    CHECK(v && field_eq(v + SLG_V_UNIT, "MS", SLG_UNIT_LEN) && umax(v) == 2 && tmax(v) >= 3);
    core_set_param(0, atk, 127);
    v = value_of(SLG_B_ENV, "ENV", 0);
    CHECK(v && field_eq(v + SLG_V_UNIT, "S", SLG_UNIT_LEN) && v[SLG_V_FLAGS] == f);
    CHECK(f == widths_by_hand(env, 0, 0));
    core_set_param(0, itype, enum_value(itype, "SOFT"));
    core_set_param(0, tone, 0);
    v = value_of(SLG_B_FX, "INSERT", 2);
    f = v ? v[SLG_V_FLAGS] : 0;
    CHECK(v && field_eq(v + SLG_V_LABEL, "TONE", SLG_LABEL_LEN) && field_eq(v + SLG_V_UNIT, "HZ", SLG_UNIT_LEN));
    CHECK(umax(v) == 3 && f == widths_by_hand(ins, 2, 0));
    core_set_param(0, tone, 127);
    v = value_of(SLG_B_FX, "INSERT", 2);
    CHECK(v && field_eq(v + SLG_V_UNIT, "KHZ", SLG_UNIT_LEN) && v[SLG_V_FLAGS] == f);
    return fresh_ok();
}
static void test_widths_unit_changes(void) { CHECK_FRESH(widths_unit_changes_body); }

/* every value of every button, on every engine, every INSERT type and the drum track: the image (the cache) gives
 * what a fresh computation gives, and what SLOOP shows over the range by hand; an empty place no widths */
static void check_widths(void)
{
    for (uint8_t b = 0; b < SLG_B_HOME; b++) {
        uint32_t pg[16], n = expected(b, pg);
        image(b);
        for (uint32_t c = 0; c < n; c++)
            for (uint32_t s = 0; s < SLG_NVALS_MAX; s++) {
                const uint8_t *v = val(c, s);
                uint8_t w = v[SLG_V_FLAGS] & (SLG_VF_TMAX_MASK | SLG_VF_UMAX_MASK);
                if (kind(v)) {
                    CHECK(w == 0);
                    continue;
                }
                CHECK(w == core_pg_widths(pg[c], s, 1) && w == core_pg_widths(pg[c], s, 0));
                CHECK(w == widths_by_hand(pg[c], s, (card(c)[SLG_C_FLAGS] & SLG_CF_GLOBAL) != 0));
                CHECK(tmax(v) > 0);
            }
    }
}
static uint64_t widths_cache_matches_fresh_body(void)
{
    setup();
    uint32_t itype = core_pg_id((uint32_t)page_index("INSERT"), 0);
    for (uint32_t e = 0; e < core_engines(); e++) {
        core_track(0, e, 0);
        check_widths();
    }
    for (int32_t t = 0; *core_param_name(itype, t); t++) {
        core_set_param(0, itype, t);
        check_widths();
    }
    core_select(3, 0);
    check_widths();
    return fresh_ok();
}
static void test_widths_cache_matches_fresh(void) { CHECK_FRESH(widths_cache_matches_fresh_body); }

/* a value stepped over its whole range (SLC_PAGE) keeps its widths while its text changes: ARP MODE (names, the
 * widest 5), ENV ATK (MS and S), GLO BPM */
static uint64_t widths_kept_while_stepped_body(void)
{
    static const struct { uint8_t btn; const char *title; uint32_t s; } V[] = {
        {SLG_B_ARP, "ARP", 0}, {SLG_B_ENV, "ENV", 0}, {SLG_B_GLO, "GLOBAL", 0},
    };
    setup();
    for (size_t j = 0; j < sizeof V / sizeof V[0]; j++) {
        int c = card_of(V[j].btn, V[j].title);
        CHECK(c >= 0);
        if (c < 0) continue;
        uint8_t idx = (uint8_t)(4 * c + (int)V[j].s), f, first[SLG_TEXT_LEN];
        core_page_step(V[j].btn, idx, -127);
        core_page_step(V[j].btn, idx, -127);
        image(V[j].btn);
        f = val((uint32_t)c, V[j].s)[SLG_V_FLAGS];
        memcpy(first, val((uint32_t)c, V[j].s) + SLG_V_TEXT, SLG_TEXT_LEN);
        CHECK(tmax(val((uint32_t)c, V[j].s)) > 0);
        int moved = 0;
        for (int k = 0; k < 260; k++) {
            core_page_step(V[j].btn, idx, 1);
            image(V[j].btn);
            CHECK(val((uint32_t)c, V[j].s)[SLG_V_FLAGS] == f);
            moved |= memcmp(first, val((uint32_t)c, V[j].s) + SLG_V_TEXT, SLG_TEXT_LEN) != 0;
        }
        CHECK(moved);
    }
    image(SLG_B_ARP);                                 /* the SEL + ARP screen: ARP is card 2 */
    CHECK(tmax(val(2, 0)) == 5);                      /* ARP MODE: REPEA, PINKY, THUMB .. */
    return fresh_ok();
}
static void test_widths_kept_while_stepped(void) { CHECK_FRESH(widths_kept_while_stepped_body); }

/* core_page_warm (sloop_init, before the audio starts) works out the widths of every descriptor SLOOP has, the ones
 * an engine desc hook gives for a mode too (LOFI by WAVE and CHIP, NOISE and PHYS by their mode): the images of every
 * button on every engine, with its first two values (the ones the hooks read) over their whole ranges, add none, so
 * the audio thread never formats a range */
static uint64_t widths_warm_body(void)
{
    setup();
    uint32_t e1 = (uint32_t)page_index("EDIT 1"), c0 = core_page_wcount();
    core_page_warm();
    uint32_t c1 = core_page_wcount();
    core_page_warm();
    CHECK(c1 > c0 + 150 && core_page_wcount() == c1);
    CHECK(c1 <= 256);                                 /* at most half the cache (512): it cannot fill */
    for (uint32_t e = 0; e < core_engines(); e++) {
        core_track(0, e, 0);
        for (uint8_t b = 0; b < SLG_B_N; b++)
            image(b);
        for (uint32_t k = 0; k < 2; k++) {
            uint32_t id = core_pg_id(e1, k);
            int32_t was = core_param(0, id), lo = put(0, id, -32768), hi = put(0, id, 32767);
            for (int32_t v = lo; v <= hi; v++) {
                put(0, id, v);
                image(SLG_B_EDIT);
            }
            put(0, id, was);
        }
    }
    CHECK(core_page_wcount() == c1);
    return fresh_ok();
}
static void test_widths_warm(void) { CHECK_FRESH(widths_warm_body); }

int main(void)
{
    RUN(test_cards_follow_pages_table);
    RUN(test_values_are_param_format);
    RUN(test_insert_labels_follow_type);
    RUN(test_drum_track_cards);
    RUN(test_merged_screens_identical);
    RUN(test_join_and_family);
    RUN(test_step_merged_screen);
    RUN(test_glo_drops_hardware_pages);
    RUN(test_global_flags);
    RUN(test_empty_slot);
    RUN(test_graph_adsr_shape);
    RUN(test_graph_lfo_and_bars);
    RUN(test_graph_scale_rotated);
    RUN(test_graph_pattern_playing);
    RUN(test_image_length_and_max);
    RUN(test_page_text);
    RUN(test_widths_numeric);
    RUN(test_glo_drum_level_percent);
    RUN(test_widths_names_turn);
    RUN(test_widths_unit_changes);
    RUN(test_widths_cache_matches_fresh);
    RUN(test_widths_kept_while_stepped);
    RUN(test_widths_warm);
    T_DONE();
}
