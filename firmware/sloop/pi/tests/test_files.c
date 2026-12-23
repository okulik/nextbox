/* SPDX-License-Identifier: GPL-3.0-only */
/* SLOOP's file images (sloop_files.c): the .nxb song image and the settings image, their layout, a round trip, every
 * bad image refused with nothing changed, and the milestone 4 acceptance test (spec 13): a song made by our core,
 * rendered by SLOOP's own host build (tools/nxb_render.c) and by our core, the same hash. Each test runs in a fresh
 * process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "crc32.h"
#include "sloop_ids.h"
#include "sloop_page.h"
#include "sloop_cmd.h"
#include "../src/sloop_core.h"
#include "../src/sloop_edit.h"
#include "../src/sloop_files.h"

#ifndef NXB_RENDER                                  /* (module.mk gives both, as absolute paths) */
#define NXB_RENDER "build/host/nxb_render"
#endif
#ifndef NXB_ACCEPT_FILE
#define NXB_ACCEPT_FILE "build/host/test_files_accept.nxb"
#endif

/* SLOOP firmware/host/preview.c: a step of a track, written from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static void put_note(uint32_t k, uint32_t i, uint8_t note)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[0] = note; b[4] = 1; b[5] = 0; b[7] = 100;   /* step_t: note[0], n 1, time ST_NOTE, vel 100 */
    preview_step(k, i);
}
static void put_hit(uint32_t i, uint32_t lane)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[lane / 8] = (uint8_t)(1u << (lane % 8));       /* dstep_t: on[lane / 8] bit lane % 8 */
    preview_step(3, i);
}
static void block(void)
{
    int16_t b[CORE_FRAMES * 2];
    core_render(b);
}
static void fresh_song(void)                        /* a new project at 120 BPM */
{
    core_init();
    core_new_project();
    block();
    core_set_global(SL_G_BPM, 120);
}
static void set_order(const uint8_t (*e)[2], uint32_t n)
{
    arr_config_t c;
    memset(&c, 0, sizeof c);
    c.count = (uint8_t)n;
    for (uint32_t i = 0; i < ARR_STEPS; i++) {
        c.entry[i].scene = (uint8_t)(i < n ? e[i][0] : i % ARR_SCENES);
        c.entry[i].bars = (uint8_t)(i < n ? e[i][1] : 4);
    }
    core_set_song(&c);
}

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
/* the offset of the chunk tagged tag, -1 if none */
static long chunk_at(const uint8_t *b, uint32_t len, const char *tag)
{
    uint32_t off = 0;
    while (off + 8 <= len) {
        if (!memcmp(b + off, tag, 4)) return (long)off;
        off += 8 + rd32(b + off + 4);
    }
    return -1;
}
static uint32_t crc_of(const uint8_t *b, uint32_t n) { return crc32_final(crc32_update(CRC32_INIT, b, (uint16_t)n)); }
static void recrc(uint8_t *b, uint32_t len) { wr32(b + len - 4, crc_of(b, len - 12)); }   /* CRC  is the last chunk */
static uint32_t put_chunk(uint8_t *b, const char *tag, const void *data, uint32_t n)
{
    memcpy(b, tag, 4);
    wr32(b + 4, n);
    memcpy(b + 8, data, n);
    return 8 + n;
}

static uint8_t img[NXB_MAX + 256], img2[NXB_MAX + 256];

/* the loop, sections A and C, the order A 1, C 2 */
static void song_ac(void)
{
    static const uint8_t order[2][2] = {{0, 1}, {2, 2}};
    fresh_song();
    put_note(0, 0, 48); put_hit(0, 0); put_note(1, 4, 60);
    core_section_store(0);
    put_note(0, 8, 55); core_set_param(1, SL_P_LEVEL, 80);
    core_section_store(2);
    put_note(2, 2, 72); core_set_global(SL_G_SWING, 20);
    set_order(order, 2);
}

/* ------------------------------------------------------------------------------------------- the layout --- */
static uint64_t make_layout_body(void)
{
    static const char *const TAG[6] = {"NXB1", "SONG", "LOOP", "SECA", "SECC", "CRC "};
    static const uint32_t LEN[6] = {NXB_HDR_LEN, NXB_SONG_LEN, NXB_PROJ_LEN, NXB_PROJ_LEN, NXB_PROJ_LEN, 4};
    uint32_t off = 0;
    song_ac();
    uint16_t n = nxb_make(img, sizeof img);
    CHECK(n == 8 + NXB_HDR_LEN + 8 + NXB_SONG_LEN + 3 * (8 + NXB_PROJ_LEN) + 12);
    CHECK(nxb_make(img2, (uint16_t)(n - 1)) == 0);
    for (int i = 0; i < 6; i++) {
        CHECK(off + 8 <= n && !memcmp(img + off, TAG[i], 4) && rd32(img + off + 4) == LEN[i]);
        if (off + 8 > n) break;
        off += 8 + rd32(img + off + 4);
    }
    CHECK(off == n);
    CHECK(img[8] == 1 && img[9] == 0x05);                        /* fmt 1, mask: A and C */
    CHECK(img[10] == (SLA_VERSION & 0xFF) && img[11] == SLA_VERSION >> 8);
    CHECK(!memcmp(img + 12, "fm1\0\0\0\0\0", 8) && rd32(img + 20) == 0);
    CHECK(!memcmp(img + 24 + 8, core_song(), NXB_SONG_LEN));
    CHECK(rd32(img + n - 4) == crc_of(img, n - 12u));
    return fresh_ok();
}
static void test_make_layout(void) { CHECK_FRESH(make_layout_body); }

/* LOOP is proj_capture of the working loop, SECx is proj_slot[s], byte for byte (FUN6 as SLOOP stores it) */
static uint64_t fun6_body(void)
{
    song_ac();
    uint16_t n = nxb_make(img, sizeof img);
    core_section_store(3);                           /* proj_capture of the same state into proj_slot[3] */
    long loop = chunk_at(img, n, "LOOP"), a = chunk_at(img, n, "SECA"), c = chunk_at(img, n, "SECC");
    CHECK(loop > 0 && a > 0 && c > 0);
    if (loop < 0 || a < 0 || c < 0) return fresh_ok();
    CHECK(rd32(img + loop + 8) == 0x46554E36u && rd32(img + loop + 12) == NXB_PROJ_LEN);   /* "FUN6", its size */
    CHECK(!memcmp(img + loop + 8, core_section_bytes(3), NXB_PROJ_LEN));
    CHECK(!memcmp(img + a + 8, core_section_bytes(0), NXB_PROJ_LEN));
    CHECK(!memcmp(img + c + 8, core_section_bytes(2), NXB_PROJ_LEN));
    return fresh_ok();
}
static void test_fun6_byte_identical(void) { CHECK_FRESH(fun6_body); }

/* ------------------------------------------------------------------------------------------- round trip --- */
/* everything the image holds, changed: the loop's notes, sound, tempo and pan, A changed, B and D used, the order */
static void change_everything(void)
{
    static const uint8_t order[3][2] = {{1, 3}, {3, 1}, {0, 2}};
    put_note(0, 0, 30); put_note(3, 5, 40);
    core_track(1, core_engine_id("ANALOG"), 3);
    core_set_global(SL_G_BPM, 150);
    core_set_param(0, SL_P_PAN, -20);
    core_section_store(1);
    put_note(0, 3, 31);
    core_section_store(0);
    core_section_store(3);
    put_note(2, 9, 90);
    set_order(order, 3);
}
static uint64_t round_trip_body(void)
{
    song_ac();
    block();
    uint32_t d1 = nxb_song_digest();
    uint16_t n = nxb_make(img, sizeof img);
    change_everything();
    CHECK(nxb_song_digest() != d1);
    CHECK(nxb_take(img, n) == NXB_OK);
    CHECK(nxb_song_digest() == d1);
    block();
    CHECK(nxb_song_digest() == d1);
    CHECK(core_section_used(0) && !core_section_used(1) && core_section_used(2) && !core_section_used(3));
    CHECK(core_live_sec() == -1 && !core_playing());
    CHECK(nxb_make(img2, sizeof img2) == n && !memcmp(img, img2, n));
    return fresh_ok();
}
static void test_round_trip(void) { CHECK_FRESH(round_trip_body); }

/* a song never edited (no section, the order as SLOOP boots with it, project.c persist_boot arr_defaults): it saves and
 * loads too */
static uint64_t fresh_round_trip_body(void)
{
    fresh_song();
    CHECK(core_song()->count == 4 && core_song()->entry[3].scene == 3 && core_song()->entry[3].bars == 4);
    uint32_t d = nxb_song_digest();
    uint16_t n = nxb_make(img, sizeof img);
    CHECK(n == 8 + NXB_HDR_LEN + 8 + NXB_SONG_LEN + 8 + NXB_PROJ_LEN + 12 && img[9] == 0);
    CHECK(nxb_take(img, n) == NXB_OK && nxb_song_digest() == d);
    return fresh_ok();
}
static void test_fresh_song_round_trip(void) { CHECK_FRESH(fresh_round_trip_body); }

/* ------------------------------------------------------------------------------------------- bad images --- */
/* the image of song_ac, then the state changed: what a refused take must leave as it is */
static uint32_t bad_setup(uint16_t *n)
{
    song_ac();
    *n = nxb_make(img, sizeof img);
    change_everything();
    return nxb_song_digest();
}
static uint64_t truncated_body(void)
{
    uint16_t n;
    uint32_t d = bad_setup(&n), refused = 0, tried = 0;
    for (uint32_t len = 0; len < n; len += 97, tried++) refused += nxb_take(img, (uint16_t)len) == NXB_BAD;
    refused += nxb_take(img, (uint16_t)(n - 1)) == NXB_BAD;
    CHECK(refused == tried + 1);
    long loop = chunk_at(img, n, "LOOP");                /* a length past the end, the CRC right */
    CHECK(loop > 0);
    if (loop > 0) {
        wr32(img + loop + 4, 60000);
        recrc(img, n);
        CHECK(nxb_take(img, n) == NXB_BAD);
    }
    CHECK(nxb_song_digest() == d);
    return fresh_ok();
}
static void test_take_truncated(void) { CHECK_FRESH(truncated_body); }

static uint64_t bad_crc_body(void)
{
    uint16_t n;
    uint32_t d = bad_setup(&n);
    img[n - 1] ^= 1;
    CHECK(nxb_take(img, n) == NXB_BAD);
    img[n - 1] ^= 1;
    img[n / 2] ^= 0x40;                                  /* a byte inside, the CRC as it was */
    CHECK(nxb_take(img, n) == NXB_BAD);
    CHECK(nxb_song_digest() == d);
    return fresh_ok();
}
static void test_take_bad_crc(void) { CHECK_FRESH(bad_crc_body); }

static uint64_t newer_body(void)
{
    uint16_t n;
    uint32_t d = bad_setup(&n);
    img[8] = 2;                                          /* fmt 2 */
    recrc(img, n);
    CHECK(nxb_take(img, n) == NXB_NEWER);
    img[8] = 0;
    recrc(img, n);
    CHECK(nxb_take(img, n) == NXB_BAD);
    CHECK(nxb_song_digest() == d);
    return fresh_ok();
}
static void test_take_newer(void) { CHECK_FRESH(newer_body); }

static uint64_t bad_fun6_body(void)
{
    uint16_t n;
    uint32_t d = bad_setup(&n);
    long loop = chunk_at(img, n, "LOOP");
    CHECK(loop > 0);
    if (loop < 0) return fresh_ok();
    img[loop + 8 + 100] ^= 0x10;                         /* one byte of LOOP, the CRC recomputed */
    recrc(img, n);
    CHECK(nxb_take(img, n) == NXB_BAD);
    img[loop + 8 + 100] ^= 0x10;
    long c = chunk_at(img, n, "SECC");                   /* a section's too */
    img[c + 8 + 2000] ^= 0x01;
    recrc(img, n);
    CHECK(nxb_take(img, n) == NXB_BAD);
    CHECK(nxb_song_digest() == d);
    return fresh_ok();
}
static void test_take_bad_fun6(void) { CHECK_FRESH(bad_fun6_body); }

/* without the chunk tagged tag (CRC recomputed): the result of the take */
static int take_without(uint16_t n, const char *tag)
{
    memcpy(img2, img, n);
    long at = chunk_at(img2, n, tag);
    if (at < 0) return -1;
    uint32_t len = 8 + rd32(img2 + at + 4);
    memmove(img2 + at, img2 + at + len, n - (uint32_t)at - len);
    recrc(img2, n - len);
    return nxb_take(img2, (uint16_t)(n - len));
}
static uint64_t missing_loop_body(void)
{
    uint16_t n;
    uint32_t d = bad_setup(&n);
    CHECK(take_without(n, "LOOP") == NXB_BAD);
    CHECK(take_without(n, "SONG") == NXB_BAD);
    CHECK(take_without(n, "SECA") == NXB_BAD);           /* (mask says A is there) */
    CHECK(nxb_take(img + 24, (uint16_t)(n - 24)) == NXB_BAD);   /* no NXB1 first */
    CHECK(nxb_song_digest() == d);
    return fresh_ok();
}
static void test_take_missing_loop(void) { CHECK_FRESH(missing_loop_body); }

static uint64_t unknown_chunk_body(void)
{
    uint16_t n;
    song_ac();
    uint32_t d1 = nxb_song_digest();
    n = nxb_make(img, sizeof img);
    change_everything();
    memcpy(img2, img + n - 12, 12);                      /* XTRA before CRC  */
    uint32_t at = n - 12u;
    at += put_chunk(img + at, "XTRA", "hello", 5);
    memcpy(img + at, img2, 12);
    n = (uint16_t)(at + 12);
    recrc(img, n);
    CHECK(nxb_take(img, n) == NXB_OK);
    CHECK(nxb_song_digest() == d1);
    return fresh_ok();
}
static void test_take_unknown_chunk_skipped(void) { CHECK_FRESH(unknown_chunk_body); }

/* ------------------------------------------------------------------------------------- the take's mode --- */
/* the loop and all four sections A to D, the order as SLOOP boots with it (arr_defaults) */
static void song_abcd(arr_config_t *order)
{
    fresh_song();
    for (uint32_t s = 0; s < 4u; s++) {
        put_note(0, 4 * s, (uint8_t)(48 + s));
        core_section_store(s);
    }
    arr_defaults(order);
}
/* the image of the song so far, the mode set to was, then the take: the mode it leaves (2: the take refused) */
static uint32_t take_mode(uint8_t was)
{
    uint16_t n = nxb_make(img, sizeof img);
    core_set_song_mode(was);
    return n && nxb_take(img, n) == NXB_OK ? core_song_mode() : 2u;
}

/* a song with an order of its own opens in song mode; one with SLOOP's default order (it never made one) in loop
 * mode; the default order looping is one of its own */
static uint64_t take_sets_song_mode_body(void)
{
    arr_config_t c;
    song_ac();
    CHECK(take_mode(0) == 1);
    song_abcd(&c);
    core_set_song(&c);
    CHECK(take_mode(1) == 0);
    CHECK(take_mode(0) == 0);
    c.loop = 1;
    core_set_song(&c);
    CHECK(take_mode(0) == 1);
    c.loop = 0;
    c.entry[0].bars = 8;                                 /* the default sections, bars of its own */
    core_set_song(&c);
    CHECK(take_mode(0) == 1);
    return fresh_ok();
}
static void test_take_sets_song_mode(void) { CHECK_FRESH(take_sets_song_mode_body); }

/* an order that names an empty section (the take takes it: arr_valid(&order, 15)) opens in loop mode; so does the
 * default order with an entry past its count changed (only the entries up to the count are compared) */
static uint64_t take_odd_order_body(void)
{
    static const uint8_t ab[2][2] = {{0, 4}, {1, 4}};
    arr_config_t c;
    fresh_song();
    put_note(0, 0, 48);
    core_section_store(0);                               /* A only: B is empty */
    set_order(ab, 2);
    CHECK(take_mode(0) == 0);
    CHECK(take_mode(1) == 0);
    song_abcd(&c);
    c.entry[5].scene = 2;
    core_set_song(&c);
    CHECK(take_mode(1) == 0);
    return fresh_ok();
}
static void test_take_odd_order_stays_loop(void) { CHECK_FRESH(take_odd_order_body); }

/* a song opened while SONG REC is armed opens in loop mode (SLOOP never has both: SONG REC turns the mode off) */
static uint64_t take_with_song_rec_body(void)
{
    song_ac();
    CHECK(edit_song(SLG_SREC) == 0 && core_song_mode() == 0);
    uint16_t n = nxb_make(img, sizeof img);
    CHECK(n && nxb_take(img, n) == NXB_OK);
    CHECK(core_song_mode() == 0);
    return fresh_ok();
}
static void test_take_with_song_rec_stays_loop(void) { CHECK_FRESH(take_with_song_rec_body); }

/* ------------------------------------------------------------------------------------------- settings --- */
static uint64_t cfg_body(void)
{
    static const char *const TAG[5] = {"NXC1", "UPB0", "UPB1", "FAVS", "HOME"};
    static const uint32_t LEN[5] = {NXB_HDR_LEN, NXC_UPB_LEN, NXC_UPB_LEN, NXC_FAVS_LEN, NXC_HOME_LEN};
    uint32_t off = 0;
    fresh_song();
    CHECK(!core_user_used(5) && core_fav(0) == 0xFFFF);
    CHECK(core_user_store(5) == 0 && core_user_used(5));
    CHECK(core_user_store(32) == 1);
    CHECK(core_fav_toggle(0x8005, 1) == 0 && core_fav_toggle(3, 1) == 0 && core_fav_toggle(3, 1) == 1);
    CHECK(core_fav(0) == 0x8005 && core_fav(1) == 3 && core_fav(2) == 0xFFFF);
    uint16_t n = cfg_make(img, sizeof img);
    CHECK(n == NXC_LEN && cfg_make(img2, (uint16_t)(n - 1)) == 0);
    for (int i = 0; i < 5; i++) {
        CHECK(off + 8 <= n && !memcmp(img + off, TAG[i], 4) && rd32(img + off + 4) == LEN[i]);
        if (off + 8 > n) break;
        off += 8 + rd32(img + off + 4);
    }
    CHECK(off == n);
    CHECK(img[8] == 1 && img[9] == 0 && img[10] == (SLA_VERSION & 0xFF) && img[11] == SLA_VERSION >> 8);
    CHECK(!memcmp(img + 12, "fm1\0\0\0\0\0", 8));

    cfg_clear();
    CHECK(!core_user_used(5) && core_fav(0) == 0xFFFF);
    CHECK(cfg_take(img, n) == NXB_OK);
    CHECK(core_user_used(5) && core_fav(0) == 0x8005 && core_fav(1) == 3 && core_fav(2) == 0xFFFF);
    CHECK(cfg_make(img2, sizeof img2) == n && !memcmp(img, img2, n));

    uint32_t m = n;                                      /* SETTINGS.CFG: the Next adds OPTS, NAME and CRC  */
    uint8_t opt = 2;
    m += put_chunk(img + m, "OPTS", &opt, 1);
    m += put_chunk(img + m, "NAME", "MY SONG", 7);
    uint32_t crc = crc_of(img, m);
    uint8_t c4[4];
    wr32(c4, crc);
    m += put_chunk(img + m, "CRC ", c4, 4);
    cfg_clear();
    CHECK(cfg_take(img, (uint16_t)m) == NXB_OK);
    CHECK(cfg_make(img2, sizeof img2) == n && !memcmp(img, img2, n));

    CHECK(cfg_take(img, (uint16_t)(n - (8 + NXC_HOME_LEN) - (8 + NXC_FAVS_LEN))) == NXB_OK);   /* no FAVS: none */
    CHECK(core_user_used(5) && core_fav(0) == 0xFFFF);
    CHECK(core_fav_toggle(7, 1) == 0);
    memcpy(img2, img, n);                                /* not a settings image, or a newer one: nothing changes */
    memcpy(img2, "NXB1", 4);
    CHECK(cfg_take(img2, n) == NXB_BAD);
    memcpy(img2, "NXC1", 4);
    img2[8] = 2;
    CHECK(cfg_take(img2, n) == NXB_NEWER);
    CHECK(cfg_take(img, (uint16_t)(n - 1)) == NXB_BAD);  /* HOME past the end */
    CHECK(core_user_used(5) && core_fav(0) == 7 && core_fav(1) == 0xFFFF);
    return fresh_ok();
}
static void test_cfg_round_trip(void) { CHECK_FRESH(cfg_body); }

/* HOME's five settings (sloop_page.c), the chunk HOME: COLOR, FILTER RESO, STEP ADVANCE OFF, DRUM PREVIEW, VOL */
static int home_is(uint8_t theme, uint8_t reso, uint8_t adv_off, uint8_t dprev, uint8_t vol)
{
    int ok = core_home(0) == theme && core_home(1) == reso && core_home(2) == adv_off && core_home(3) == dprev &&
             core_home(4) == vol && core_master_q12() == ((uint32_t)vol * vol * 4096u + 5000u) / 10000u;
    if (!ok) printf("  home: %u %u %u %u %u (master %u), expected %u %u %u %u %u\n", core_home(0), core_home(1),
                    core_home(2), core_home(3), core_home(4), (unsigned)core_master_q12(), theme, reso, adv_off,
                    dprev, vol);
    return ok;
}
static void home_off_defaults(void)                 /* RED, 3, OFF, ON, 85 (SLC_PAGE on HOME, as the Next steps them) */
{
    CHECK(home_is(4, 0, 0, 0, 100));                 /* SLOOP's defaults: MONO, OFF, ON, OFF; VOL 100 */
    CHECK(core_page_step(SLG_B_HOME, 0, -1) == 0);
    for (int i = 0; i < 3; i++) CHECK(core_page_step(SLG_B_HOME, 4, 1) == 0);
    for (int i = 0; i < 3; i++) CHECK(core_page_step(SLG_B_HOME, 5, -1) == 0);
    CHECK(core_page_step(SLG_B_HOME, 8, -1) == 0 && core_page_step(SLG_B_HOME, 9, 1) == 0);
    CHECK(home_is(3, 3, 1, 1, 85));
}
/* the settings image made in a fresh process (render_fresh carries its bytes back) */
static int16_t home_img[(NXC_LEN + 1) / 2];       /* (the bytes in samples: NXC_LEN rounded up) */
static void home_make(int16_t *out, size_t n)
{
    fresh_song();
    home_off_defaults();
    if (cfg_make((uint8_t *)out, (uint16_t)(n * 2)) != NXC_LEN) memset(out, 0, n * 2);
}
static uint64_t cfg_home_take_body(void)
{
    const uint8_t *h = (const uint8_t *)home_img;
    long at = chunk_at(h, NXC_LEN, "HOME");
    fresh_song();
    CHECK(at == NXC_LEN - 8 - NXC_HOME_LEN && rd32(h + at + 4) == NXC_HOME_LEN);
    CHECK(at >= 0 && h[at + 8] == 3 && h[at + 9] == 3 && h[at + 10] == 1 && h[at + 11] == 1 && h[at + 12] == 85);
    CHECK(home_is(4, 0, 0, 0, 100) && core_tflt_reso() == 40);
    CHECK(cfg_take(h, NXC_LEN) == NXB_OK);
    CHECK(home_is(3, 3, 1, 1, 85) && core_tflt_reso() == 40 + 3 * 7);
    CHECK(cfg_make(img, sizeof img) == NXC_LEN && !memcmp(img, h, NXC_LEN));
    return fresh_ok();
}
static void test_cfg_home_round_trip(void)
{
    CHECK(render_fresh(home_make, home_img, (NXC_LEN + 1) / 2) == 0);
    CHECK_FRESH(cfg_home_take_body);
}

/* an older settings file (no HOME, the Next's OPTS NAME CRC  after FAVS): SLOOP's defaults */
static uint64_t cfg_without_home_body(void)
{
    fresh_song();
    CHECK(core_fav_toggle(3, 1) == 0);
    home_off_defaults();
    uint32_t n = cfg_make(img, sizeof img) - (8 + NXC_HOME_LEN), m = n;
    uint8_t opt = 2, c4[4];
    CHECK(chunk_at(img, n, "HOME") < 0 && chunk_at(img, n, "FAVS") >= 0);
    m += put_chunk(img + m, "OPTS", &opt, 1);
    m += put_chunk(img + m, "NAME", "MY SONG", 7);
    wr32(c4, crc_of(img, m));
    m += put_chunk(img + m, "CRC ", c4, 4);
    CHECK(cfg_take(img, (uint16_t)m) == NXB_OK);
    CHECK(home_is(4, 0, 0, 0, 100) && core_fav(0) == 3);
    home_off_defaults();
    CHECK(cfg_take(img, (uint16_t)n) == NXB_OK && home_is(4, 0, 0, 0, 100));
    return fresh_ok();
}
static void test_cfg_without_home_defaults(void) { CHECK_FRESH(cfg_without_home_body); }

/* each value out of its range gives its default, the others are taken; HOME of 4 bytes (a file from before VOL):
 * VOL 100; a chunk of another length, all defaults; a second HOME chunk, a bad image (nothing changes) */
static uint64_t cfg_home_out_of_range_body(void)
{
    static const uint8_t BAD5[5] = {5, 11, 2, 2, 101}, MIX[5] = {9, 7, 1, 255, 40}, EDGE[5] = {0, 10, 1, 1, 0};
    fresh_song();
    home_off_defaults();
    uint32_t n = cfg_make(img, sizeof img);
    long at = chunk_at(img, n, "HOME");
    CHECK(at >= 0);
    if (at < 0) return fresh_ok();
    memcpy(img + at + 8, BAD5, 5);
    CHECK(cfg_take(img, (uint16_t)n) == NXB_OK && home_is(4, 0, 0, 0, 100));
    memcpy(img + at + 8, MIX, 5);
    CHECK(cfg_take(img, (uint16_t)n) == NXB_OK && home_is(4, 7, 1, 0, 40));
    memcpy(img + at + 8, EDGE, 5);                   /* the ends of the ranges are taken */
    CHECK(cfg_take(img, (uint16_t)n) == NXB_OK && home_is(0, 10, 1, 1, 0));
    uint32_t m = (uint32_t)at;                       /* HOME of 4 bytes, from before VOL: VOL 100 */
    m += put_chunk(img + m, "HOME", "\x01\x02\x01\x01", 4);
    CHECK(cfg_take(img, (uint16_t)m) == NXB_OK && home_is(1, 2, 1, 1, 100));
    m = (uint32_t)at;                                /* HOME of 6 bytes: all defaults */
    m += put_chunk(img + m, "HOME", "\x01\x02\x01\x01\x32\x00", 6);
    CHECK(cfg_take(img, (uint16_t)m) == NXB_OK && home_is(4, 0, 0, 0, 100));
    home_off_defaults();
    m = (uint32_t)at;                                /* two HOME chunks */
    m += put_chunk(img + m, "HOME", EDGE, 5);
    m += put_chunk(img + m, "HOME", EDGE, 5);
    CHECK(cfg_take(img, (uint16_t)m) == NXB_BAD && home_is(3, 3, 1, 1, 85));
    return fresh_ok();
}
static void test_cfg_home_out_of_range_defaults(void) { CHECK_FRESH(cfg_home_out_of_range_body); }

/* ------------------------------------------------------------------------------------------- acceptance --- */
/* Milestone 4 (spec 13): a scripted song (the loop, A to D, the order A 2, B 1, C 1, D 1, song mode) made by our core
 * into a .nxb; SLOOP's own host build (nxb_render) renders the file for 6 s, our core takes the same file and renders
 * it in song mode for 6 s: the same hash. 240 BPM: a bar is 1 s, so the 6 s hold the whole song, its end at 5 s and
 * the loop back. The hash: FNV-1a 64 over the samples as u16, L R interleaved (as nxb_render's).
 * Both start from power-on: nxb_render from SLOOP's, our core from core_init in a fresh process, taking the file at
 * once.
 * SLOOP's state runs on every block, sounding or not (each part's free-running LFO, voice.c lfo_ph; its random
 * generator), so the same song rendered after other blocks (the core that made it, a Pi that ran for a while) sounds
 * a little different, as it would on the FM-1. T16 takes the card's file the same way. */
#define ACCEPT_S 6u
static void accept_song(void)
{
    static const uint8_t order[4][2] = {{0, 2}, {1, 1}, {2, 1}, {3, 1}};
    fresh_song();
    core_set_global(SL_G_BPM, 240);
    for (uint32_t i = 0; i < 16; i += 4) put_note(0, i, (uint8_t)(36 + i / 2));       /* A: bass, drums, a chord */
    for (uint32_t i = 0; i < 16; i += 2) put_hit(i, i % 8 ? 2 : 0);
    put_note(1, 0, 60); put_note(1, 8, 67);
    core_section_store(0);
    core_track(1, core_engine_id("DIGITAL"), 3);                                   /* B: another pad, quieter drums */
    put_note(1, 4, 63); put_note(0, 2, 43);
    core_set_global(SL_G_DRLVL, 70);
    core_section_store(1);
    core_track(0, core_engine_id("ANALOG"), 5);                                        /* C: another bass, a lead */
    put_note(2, 4, 72); put_note(2, 12, 76);
    core_set_param(2, SL_P_LEVEL, 90);
    core_section_store(2);
    core_drum_kit(4);                                                                  /* D: another kit, half a bar */
    core_set_param(0, SL_P_SLEN, 8);
    put_hit(1, 5);
    core_section_store(3);
    put_note(0, 0, 40); put_note(2, 6, 79);                                            /* the loop: none of them */
    core_set_global(SL_G_SWING, 10);
    set_order(order, 4);
}
static uint64_t render_secs(uint32_t secs)           /* song mode, PLAY, secs s: the hash */
{
    uint64_t h = 1469598103934665603ULL;
    int16_t b[CORE_FRAMES * 2];
    core_set_song_mode(1);
    core_play(1);
    for (uint32_t n = 0; n < CORE_RATE * secs; n += CORE_FRAMES) {
        core_render(b);
        for (int j = 0; j < CORE_FRAMES * 2; j++) { h ^= (uint16_t)b[j]; h *= 1099511628211ULL; }
    }
    return h;
}
static uint64_t render_song(void) { return render_secs(ACCEPT_S); }
static uint64_t accept_make(void)                    /* the song into NXB_ACCEPT_FILE: its length, 0 failed */
{
    accept_song();
    uint16_t n = nxb_make(img, sizeof img);
    FILE *f = fopen(NXB_ACCEPT_FILE, "wb");
    if (!n || !f) return 0;
    size_t w = fwrite(img, 1, n, f);
    return fclose(f) == 0 && w == n ? n : 0;
}
static uint64_t accept_take_render(void)             /* a fresh core takes the file, renders it: the hash, 0 failed */
{
    FILE *f = fopen(NXB_ACCEPT_FILE, "rb");
    if (!f) return 0;
    size_t n = fread(img, 1, sizeof img, f);
    fclose(f);
    core_init();
    if (nxb_take(img, (uint16_t)n) != NXB_OK) return 0;
    return render_song();
}
static void test_accept_host_build(void)
{
    char line[128];
    unsigned long long theirs = 0;
    uint64_t n = in_fresh_process(accept_make);
    CHECK(n == NXB_MAX);                                 /* the loop and all four sections */
    uint64_t ours = in_fresh_process(accept_take_render), silence = 1469598103934665603ULL;
    for (uint32_t i = 0; i < CORE_RATE * ACCEPT_S; i += CORE_FRAMES)   /* the hash of 6 s of silence (h ^= 0) */
        for (int j = 0; j < CORE_FRAMES * 2; j++) silence *= 1099511628211ULL;
    FILE *p = popen(NXB_RENDER " " NXB_ACCEPT_FILE " 6", "r");
    CHECK(p != NULL);
    if (!p) return;
    int got = fgets(line, sizeof line, p) && sscanf(line, "hash=%llx", &theirs) == 1;
    CHECK(pclose(p) == 0 && got);
    printf("accept: nxb_render %016llx, our core %016llx\n", theirs, (unsigned long long)ours);
    CHECK(ours != 0 && ours == theirs);
    CHECK(ours != silence);
}

/* test_fm1_files --accept FILE SECONDS (make filesmoke): the acceptance test on a song from the card. A fresh core
 * takes FILE and renders it in song mode for SECONDS, SLOOP's own host build (nxb_render) renders FILE for SECONDS:
 * the same hash, and not silence. Both from power-on, as test_accept_host_build. */
static const char *card_file;
static uint32_t card_secs;
static uint64_t card_take_render(void)               /* the hash, 0 failed */
{
    static uint8_t buf[NXB_MAX + 1];
    FILE *f = fopen(card_file, "rb");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    core_init();
    if (n > NXB_MAX || nxb_take(buf, (uint16_t)n) != NXB_OK) return 0;
    return render_secs(card_secs);
}
static int accept_card(const char *file, const char *secs)
{
    char cmd[1024], line[128];
    unsigned long long theirs = 0;
    card_file = file;
    card_secs = (uint32_t)atoi(secs);
    if (card_secs < 1 || card_secs > 600 || snprintf(cmd, sizeof cmd, "%s '%s' %u", NXB_RENDER, file,
                                                     (unsigned)card_secs) >= (int)sizeof cmd) {
        fprintf(stderr, "usage: test_fm1_files --accept FILE SECONDS (1..600)\n");
        return 2;
    }
    uint64_t ours = in_fresh_process(card_take_render), silence = 1469598103934665603ULL;
    for (uint32_t i = 0; i < CORE_RATE * card_secs; i += CORE_FRAMES)
        for (int j = 0; j < CORE_FRAMES * 2; j++) silence *= 1099511628211ULL;
    FILE *p = popen(cmd, "r");
    int got = p && fgets(line, sizeof line, p) && sscanf(line, "hash=%llx", &theirs) == 1;
    int rc = p ? pclose(p) : -1;
    printf("accept %s, %u s: nxb_render %016llx, our core %016llx\n", file, (unsigned)card_secs, theirs,
           (unsigned long long)ours);
    if (rc != 0 || !got || !ours || ours != theirs || ours == silence) {
        printf("accept FAILED: %s\n", rc != 0 || !got ? "nxb_render refused the file" : !ours ?
               "our core refused the file" : ours == silence ? "silence" : "the hashes differ");
        return 1;
    }
    printf("accept OK\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "--accept"))
        return accept_card(argv[2], argv[3]);
    RUN(test_make_layout);
    RUN(test_fun6_byte_identical);
    RUN(test_round_trip);
    RUN(test_fresh_song_round_trip);
    RUN(test_take_truncated);
    RUN(test_take_bad_crc);
    RUN(test_take_newer);
    RUN(test_take_bad_fun6);
    RUN(test_take_missing_loop);
    RUN(test_take_unknown_chunk_skipped);
    RUN(test_take_sets_song_mode);
    RUN(test_take_odd_order_stays_loop);
    RUN(test_take_with_song_rec_stays_loop);
    RUN(test_cfg_round_trip);
    RUN(test_cfg_home_round_trip);
    RUN(test_cfg_without_home_defaults);
    RUN(test_cfg_home_out_of_range_defaults);
    RUN(test_accept_host_build);
    T_DONE();
}
