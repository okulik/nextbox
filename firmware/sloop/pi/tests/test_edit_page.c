/* SPDX-License-Identifier: GPL-3.0-only */
/* The page image on the link (bulk slot SLG_SLOT), SLC_PAGE (core_page_step, ported from SLOOP ui_input.c:495
 * edit_param), the page and HOME views, and state version 5 (SLS_THEME). Through sloop_command, sloop_state and the
 * bulk hooks, on the host core. Each test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "nbnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_page.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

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
#define VIEW(v, g)       slc(SLC_VIEW, (v), (g), 0, 0, 0)
#define PAGE(b, i, s)    slc(SLC_PAGE, (b), (i), (uint8_t)(int8_t)(s), 0, 0)
#define OK               NBNX_RS_OK
#define BAD              NBNX_RS_BADARG

static uint8_t g_s[SLS_LEN];
static const uint8_t *st(void)
{
    uint8_t ver = 0;
    memset(g_s, 0xEE, SLS_LEN);
    CHECK(sloop_state(g_s, SLS_LEN, &ver) == SLS_LEN);
    CHECK(ver == SLS_VER);
    return g_s;
}
static uint16_t u16(const uint8_t *b, int off) { return (uint16_t)(b[off] | b[off + 1] << 8); }
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
static void setup(void) { core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2); }

/* the page image of btn, built by sloop_page.c on its own */
static uint8_t img[SLG_MAX];
static uint16_t image(uint8_t btn)
{
    memset(img, 0xAA, sizeof img);
    return core_page_image(btn, img, sizeof img);
}
static int field_eq(const uint8_t *f, const char *s, size_t n)   /* s in capitals, NUL padded */
{
    char w[16] = {0};
    for (size_t i = 0; i < n && s[i]; i++) w[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 'a' + 'A' : s[i]);
    return memcmp(f, w, n) == 0;
}
static int card_of(uint8_t btn, const char *title)   /* the card with this title in the image of btn, -1 none */
{
    image(btn);
    for (uint32_t c = 0; c < img[SLG_H_NCARDS]; c++)
        if (field_eq(img + SLG_CARD(c) + SLG_C_TITLE, title, SLG_TITLE_LEN)) return (int)c;
    return -1;
}
static uint8_t idx_of(uint8_t btn, const char *title, uint32_t slot)   /* the SLC_PAGE value index */
{
    int c = card_of(btn, title);
    CHECK(c >= 0);
    return (uint8_t)(c * 4 + (int)slot);
}
static const uint8_t *text_of(uint8_t btn, uint8_t idx)   /* value idx of the image of btn: its text */
{
    image(btn);
    return img + SLG_CARD(idx / 4) + SLG_C_VAL(idx % 4) + SLG_V_TEXT;
}
static int page_index(const char *title)       /* the first page of SLOOP's table with this title */
{
    for (uint32_t i = 0; i < core_pages(); i++)
        if (strcmp(core_pg_title(i), title) == 0) return (int)i;
    return -1;
}
static uint32_t pg_id(const char *title, uint32_t slot) { return core_pg_id((uint32_t)page_index(title), slot); }
/* the text SLOOP's param_format gives slot s of page title on the selected track */
static void sloop_text(const char *title, uint32_t s, char t[16])
{
    char l[16], u[8];
    CHECK(core_pg_value((uint32_t)page_index(title), s, l, t, u) == 1);
}

/* --------------------------------------------------------------------------------------------- the views --- */
static uint64_t view_pages_keeps_button_body(void)
{
    setup();
    CHECK(VIEW(SLV_PAGES, SLG_B_FX) == OK);
    CHECK(st()[SLS_VIEW] == SLV_PAGES && g_s[SLS_VGROUP] == SLG_B_FX);
    CHECK(VIEW(SLV_PAGES, SLG_B_GLO) == OK);               /* another button alone */
    CHECK(st()[SLS_VIEW] == SLV_PAGES && g_s[SLS_VGROUP] == SLG_B_GLO);
    CHECK(VIEW(SLV_PAGES, SLG_B_HOME) == BAD);             /* HOME is its own view */
    CHECK(VIEW(SLV_PAGES, SLG_B_N) == BAD);
    CHECK(st()[SLS_VIEW] == SLV_PAGES && g_s[SLS_VGROUP] == SLG_B_GLO);
    CHECK(VIEW(SLV_HOME, 0) == OK);
    CHECK(st()[SLS_VIEW] == SLV_HOME && g_s[SLS_VGROUP] == 0);
    CHECK(VIEW(SLV_ABOUT, 0) == OK);
    CHECK(st()[SLS_VIEW] == SLV_ABOUT && g_s[SLS_VGROUP] == 0);
    CHECK(VIEW(SLV_TRACKS, SLG_B_SEL) == BAD);             /* a group past SLV_D_SOUND only on the pages */
    CHECK(VIEW(SLV_TRACKS, 0) == OK);
    CHECK(st()[SLS_VIEW] == SLV_TRACKS && g_s[SLS_VGROUP] == 0);
    return fresh_ok();
}
static void test_view_pages_keeps_button(void) { CHECK_FRESH(view_pages_keeps_button_body); }

static uint64_t view_n_refused_body(void)
{
    setup();
    CHECK(SLV_PAGES == 15 && SLV_HOME == 16 && SLV_ABOUT == 17 && SLV_N == 18 && SLV_CARDS == 1);
    CHECK(VIEW(SLV_PAGES, SLG_B_ENV) == OK);
    CHECK(VIEW(SLV_N, 0) == BAD && VIEW(0xFF, 0) == BAD);
    CHECK(st()[SLS_VIEW] == SLV_PAGES && g_s[SLS_VGROUP] == SLG_B_ENV);
    return fresh_ok();
}
static void test_view_n_refused(void) { CHECK_FRESH(view_n_refused_body); }

/* ----------------------------------------------------------------------------------------- bulk slot 4 --- */
static uint64_t slot4_image_for_view_body(void)
{
    static uint8_t buf[2048];
    uint8_t ver = 0;
    uint16_t n;
    setup();
    CHECK(SLG_SLOT == 4);
    CHECK(VIEW(SLV_PAGES, SLG_B_FX) == OK);
    n = sloop_bulk(SLG_SLOT, buf, sizeof buf, &ver);
    CHECK(ver == SLG_VER && n > SLG_HDR && n == image(SLG_B_FX) && memcmp(buf, img, n) == 0);
    CHECK(buf[SLG_H_BTN] == SLG_B_FX);
    CHECK(slc(SLC_SELECT, 3, 0, 0, 0, 0) == OK);           /* the drum track: its six FX cards */
    n = sloop_bulk(SLG_SLOT, buf, sizeof buf, &ver);
    CHECK(n == image(SLG_B_FX) && memcmp(buf, img, n) == 0 && buf[SLG_H_TRACK] == 3);
    CHECK(VIEW(SLV_HOME, 0) == OK);
    ver = 0;
    n = sloop_bulk(SLG_SLOT, buf, sizeof buf, &ver);
    CHECK(ver == SLG_VER && n == image(SLG_B_HOME) && n >= SLG_HDR && memcmp(buf, img, n) == 0);
    CHECK(buf[SLG_H_BTN] == SLG_B_HOME);
    CHECK(VIEW(SLV_TRACKS, 0) == OK);
    CHECK(sloop_bulk(SLG_SLOT, buf, sizeof buf, &ver) == 0);
    CHECK(VIEW(SLV_ABOUT, 0) == OK);
    CHECK(sloop_bulk(SLG_SLOT, buf, sizeof buf, &ver) == 0);
    for (uint8_t s = 5; s < 8; s++) CHECK(sloop_bulk(s, buf, sizeof buf, &ver) == 0);
    return fresh_ok();
}
static void test_slot4_image_for_view(void) { CHECK_FRESH(slot4_image_for_view_body); }

static uint64_t dirty_bit4_on_change_only_body(void)
{
    setup();
    CHECK((sloop_bulk_dirty() & 0x0F) == 0x0F);            /* the first call: the four patterns */
    for (int i = 0; i < 20; i++) CHECK(sloop_bulk_dirty() == 0);   /* TRACKS: no image, no change */
    CHECK(VIEW(SLV_PAGES, SLG_B_ENV) == OK);
    CHECK(sloop_bulk_dirty() == 0x10);                     /* at once after SLC_VIEW */
    for (int i = 0; i < 20; i++) {                         /* no change: no bit 4 */
        blocks(1);
        CHECK(sloop_bulk_dirty() == 0);
    }
    CHECK(PAGE(SLG_B_ENV, idx_of(SLG_B_ENV, "ENV DEST", 0), 1) == OK);
    CHECK(sloop_bulk_dirty() == 0x10);                     /* at once after SLC_PAGE */
    CHECK(sloop_bulk_dirty() == 0);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK);           /* another track, another image */
    CHECK(sloop_bulk_dirty() == 0x10);
    /* a change by another op shows within 8 periods */
    core_set_param(1, pg_id("ENV", 0), core_param(1, pg_id("ENV", 0)) + 5);
    int seen = 0;
    for (int i = 0; i < 8; i++) seen += (sloop_bulk_dirty() & 0x10) != 0;
    CHECK(seen == 1);
    CHECK(VIEW(SLV_TRACKS, 0) == OK);                      /* the slot empties */
    CHECK(sloop_bulk_dirty() == 0x10);
    CHECK(sloop_bulk_dirty() == 0);
    return fresh_ok();
}
static void test_dirty_bit4_on_change_only(void) { CHECK_FRESH(dirty_bit4_on_change_only_body); }

/* ------------------------------------------------------------------------------------------- SLC_PAGE --- */
static uint64_t step_changes_param_body(void)
{
    char t[16];
    setup();
    uint32_t atk = pg_id("ENV", 0);
    uint8_t i = idx_of(SLG_B_ENV, "ENV", 0);
    core_set_param(0, atk, 60);                            /* (the preset ATK may sit at the bottom) */
    int32_t v = core_param(0, atk), other = core_param(1, atk);
    uint16_t chg = u16(st(), SLS_CHG);
    CHECK(PAGE(SLG_B_ENV, i, 1) == OK);
    CHECK(core_param(0, atk) == v + 1);                    /* one step, no accel */
    CHECK(u16(st(), SLS_CHG) == (uint16_t)(chg + 1));
    sloop_text("ENV", 0, t);
    CHECK(field_eq(text_of(SLG_B_ENV, i), t, SLG_TEXT_LEN));
    CHECK(PAGE(SLG_B_ENV, i, -3) == OK);
    CHECK(core_param(0, atk) == v - 2);
    sloop_text("ENV", 0, t);
    CHECK(field_eq(text_of(SLG_B_ENV, i), t, SLG_TEXT_LEN));
    CHECK(core_param(1, atk) == other);                    /* the selected track only */
    return fresh_ok();
}
static void test_step_changes_param(void) { CHECK_FRESH(step_changes_param_body); }

static uint64_t step_clamps_body(void)
{
    int32_t min, max, def;
    setup();
    uint32_t atk = pg_id("ENV", 0);
    uint8_t i = idx_of(SLG_B_ENV, "ENV", 0);
    core_param_desc(atk, &min, &max, &def);
    CHECK(max > min);
    CHECK(PAGE(SLG_B_ENV, i, 127) == OK && core_param(0, atk) == max);
    CHECK(PAGE(SLG_B_ENV, i, 127) == OK && core_param(0, atk) == max);
    CHECK(PAGE(SLG_B_ENV, i, -127) == OK && core_param(0, atk) == min);
    CHECK(PAGE(SLG_B_ENV, i, -127) == OK && core_param(0, atk) == min);
    uint32_t dt = pg_id("DLY", 0);                         /* a global enum */
    uint8_t d = idx_of(SLG_B_FX, "DLY", 0);
    core_global_desc(dt, &min, &max, &def);
    CHECK(PAGE(SLG_B_FX, d, 127) == OK && core_global(dt) == max);
    CHECK(PAGE(SLG_B_FX, d, -127) == OK && core_global(dt) == min);
    return fresh_ok();
}
static void test_step_clamps(void) { CHECK_FRESH(step_clamps_body); }

/* ENV SYNC on: ATK DEC REL as 25 note values over 0..127, one name a step (params.c names_turn) */
static uint64_t step_names_turn_body(void)
{
    char t[16], before[16];
    setup();
    uint32_t atk = pg_id("ENV", 0), esync = pg_id("ENV DEST", 3);
    uint8_t i = idx_of(SLG_B_ENV, "ENV", 0);
    CHECK(PAGE(SLG_B_ENV, idx_of(SLG_B_ENV, "ENV DEST", 3), 1) == OK && core_param(0, esync) == 1);
    core_set_param(0, atk, 12);                            /* the middle of 1/64 (12 * 25 / 128 = 2) */
    sloop_text("ENV", 0, before);
    CHECK(strcmp(before, "1/64") == 0);
    CHECK(PAGE(SLG_B_ENV, i, 1) == OK);
    CHECK(core_param(0, atk) == 16);                       /* the first value of the next name, not 13 */
    sloop_text("ENV", 0, t);
    CHECK(strcmp(t, "1/32T") == 0 && field_eq(text_of(SLG_B_ENV, i), t, SLG_TEXT_LEN));
    CHECK(PAGE(SLG_B_ENV, i, -1) == OK);
    sloop_text("ENV", 0, t);
    CHECK(strcmp(t, "1/64") == 0 && core_param(0, atk) == 11);
    CHECK(PAGE(SLG_B_ENV, i, 3) == OK);                    /* three names */
    sloop_text("ENV", 0, t);
    CHECK(strcmp(t, "1/32") == 0);
    CHECK(PAGE(SLG_B_ENV, i, 127) == OK && core_param(0, atk) == 123);   /* the last name, 4BAR, from 123 */
    CHECK(PAGE(SLG_B_ENV, i, -127) == OK && core_param(0, atk) == 0);
    return fresh_ok();
}
static void test_step_names_turn(void) { CHECK_FRESH(step_names_turn_body); }

static uint64_t step_global_card_body(void)
{
    int32_t before[4][256];
    char t[16];
    setup();
    uint32_t dt = pg_id("DLY", 0);
    uint8_t i = idx_of(SLG_B_FX, "DLY", 0);
    CHECK(img[SLG_CARD(i / 4) + SLG_C_FLAGS] == SLG_CF_GLOBAL);
    int32_t g = core_global(dt);
    for (uint32_t k = 0; k < 4; k++)
        for (uint32_t id = 0; id < 256; id++) before[k][id] = core_param(k, id);
    CHECK(PAGE(SLG_B_FX, i, 1) == OK);
    CHECK(core_global(dt) == g + 1);
    for (uint32_t k = 0; k < 4; k++)
        for (uint32_t id = 0; id < 256; id++) CHECK(core_param(k, id) == before[k][id]);
    sloop_text("DLY", 0, t);
    CHECK(field_eq(text_of(SLG_B_FX, i), t, SLG_TEXT_LEN));
    CHECK(slc(SLC_SELECT, 3, 0, 0, 0, 0) == OK);           /* the drum track has DLY too: the same value */
    CHECK(PAGE(SLG_B_FX, idx_of(SLG_B_FX, "DLY", 0), -1) == OK && core_global(dt) == g);
    return fresh_ok();
}
static void test_step_global_card(void) { CHECK_FRESH(step_global_card_body); }

static uint64_t step_badarg_body(void)
{
    setup();
    uint32_t d = core_state_digest();
    uint16_t chg = u16(st(), SLS_CHG);
    CHECK(PAGE(SLG_B_N, 0, 1) == BAD && PAGE(0xFF, 0, 1) == BAD);
    CHECK(PAGE(SLG_B_HOME, 1, 1) == BAD && PAGE(SLG_B_HOME, 12, 1) == BAD);   /* HOME: empty, ABOUT */
    CHECK(PAGE(SLG_B_FX, idx_of(SLG_B_FX, "FILTER", 1), 1) == BAD);    /* past nvals (1) */
    CHECK(PAGE(SLG_B_LFO, idx_of(SLG_B_LFO, "LFO 2", 3), 1) == BAD);   /* SLOOP 0xFF slot */
    CHECK(PAGE(SLG_B_GLO, idx_of(SLG_B_GLO, "DRUMS", 0), 1) == BAD);   /* CH4: an empty place */
    image(SLG_B_FX);
    CHECK(img[SLG_H_NCARDS] == 7 && PAGE(SLG_B_FX, 7 * 4, 1) == BAD);   /* past the cards */
    CHECK(PAGE(SLG_B_ENV, 0xFF, 1) == BAD);
    CHECK(PAGE(SLG_B_ENV, 0, 0) == BAD && PAGE(SLG_B_ENV, 0, -128) == BAD);   /* steps +-1..127 */
    CHECK(slc(SLC_SELECT, 3, 0, 0, 0, 0) == OK);
    CHECK(PAGE(SLG_B_ENV, 0, 1) == BAD);                   /* ENV on the drum track */
    CHECK(PAGE(SLG_B_EDIT, 0, 1) == BAD && PAGE(SLG_B_ARP, 0, 1) == BAD);
    CHECK(core_state_digest() == d && u16(st(), SLS_CHG) == chg);
    CHECK(PAGE(SLG_B_FX, idx_of(SLG_B_FX, "FILTER", 0), 1) == OK);     /* the drum track filter is shown */
    return fresh_ok();
}
static void test_step_badarg(void) { CHECK_FRESH(step_badarg_body); }

/* ------------------------------------------------------------------------------------------- state v5 --- */
static uint64_t state_v5_theme_default_body(void)
{
    setup();
    CHECK(SLS_VER == 5 && SLS_THEME == 10 && SLS_THEME < SLS_HDR_LEN);
    CHECK(st()[SLS_THEME] == 4);                           /* SLOOP default, MONO */
    for (int i = SLS_THEME + 1; i < SLS_HDR_LEN; i++) CHECK(g_s[i] == 0);
    return fresh_ok();
}
static void test_state_v5_theme_default(void) { CHECK_FRESH(state_v5_theme_default_body); }

int main(void)
{
    RUN(test_view_pages_keeps_button);
    RUN(test_view_n_refused);
    RUN(test_slot4_image_for_view);
    RUN(test_dirty_bit4_on_change_only);
    RUN(test_step_changes_param);
    RUN(test_step_clamps);
    RUN(test_step_names_turn);
    RUN(test_step_global_card);
    RUN(test_step_badarg);
    RUN(test_state_v5_theme_default);
    T_DONE();
}
