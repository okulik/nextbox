/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_core (tools/shots/shot_core.c): the dump of what nextboxd would send with House One (SONG_NXB) playing for
 * SHOT_BLOCKS blocks, the count the build's core.dump is made with. Each dump runs in a fresh process: SLOOP keeps
 * global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_page.h"
#include "sloop_cmd.h"
#include "../src/sloop_core.h"
#include "../src/sloop_files.h"
#include "../../tools/shots/shot_core.h"

#ifndef SONG_NXB
#define SONG_NXB "build/songs/house-one.nxb"
#endif
#ifndef SHOT_BLOCKS
#error "SHOT_BLOCKS: the block count of the build's core.dump (module.mk)"
#endif

#define HOUSE_ONE_BPM 122u   /* (spec row 285: House One, 122 bpm) */

static uint8_t g_nxb[NXB_MAX + 1];
static uint16_t g_nxb_len;

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int load_song(void)
{
    FILE *f = fopen(SONG_NXB, "rb");
    if (!f) return -1;
    size_t n = fread(g_nxb, 1, sizeof g_nxb, f);
    fclose(f);
    if (n == 0 || n > NXB_MAX) return -1;
    g_nxb_len = (uint16_t)n;
    return 0;
}

/* The dump made in a fresh process into out: its length, 0 if the child failed */
static size_t dump_fresh(uint8_t *out, size_t max)
{
    int fd[2];
    fflush(stdout);
    if (pipe(fd) != 0) return 0;
    pid_t p = fork();
    if (p == 0) {
        static uint8_t b[SHOT_DUMP_MAX];
        close(fd[0]);
        size_t n = shot_core_dump(g_nxb, g_nxb_len, SHOT_BLOCKS, b, sizeof b);
        if (!n) _exit(1);
        const uint8_t *c = b;
        while (n) { ssize_t w = write(fd[1], c, n); if (w <= 0) _exit(1); c += w; n -= (size_t)w; }
        _exit(0);
    }
    close(fd[1]);
    size_t got = 0;
    for (;;) {
        ssize_t r = read(fd[0], out + got, max - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd[0]);
    int st = 0;
    waitpid(p, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0 ? got : 0;
}

static uint8_t g_a[SHOT_DUMP_MAX], g_b[SHOT_DUMP_MAX];
static size_t g_a_len, g_b_len;

/* The chunk of tag in the dump (its bytes and length), NULL if none */
static const uint8_t *chunk(const uint8_t *d, size_t n, const char *tag, uint32_t *len)
{
    for (size_t off = 0; off + SHOT_CHUNK_HDR <= n; off += SHOT_CHUNK_HDR + rd32(d + off + 4)) {
        if (!memcmp(d + off, tag, 4)) {
            *len = rd32(d + off + 4);
            return off + SHOT_CHUNK_HDR + *len <= n ? d + off + SHOT_CHUNK_HDR : NULL;
        }
    }
    return NULL;
}

static void test_dumps(void)
{
    CHECK(load_song() == 0);
    g_a_len = dump_fresh(g_a, sizeof g_a);
    g_b_len = dump_fresh(g_b, sizeof g_b);
    CHECK(g_a_len > 0);
}

/* STAT, PAT0..PAT3, PG00..PG07, END, back to back to the end, each of its protocol size */
static void test_layout(void)
{
    static const char *const tags[] = { "STAT", "PAT0", "PAT1", "PAT2", "PAT3", "PG00", "PG01", "PG02", "PG03",
                                        "PG04", "PG05", "PG06", "PG07", "END " };
    size_t off = 0, i;
    for (i = 0; i < sizeof tags / sizeof tags[0]; i++) {
        CHECK(off + SHOT_CHUNK_HDR <= g_a_len);
        if (off + SHOT_CHUNK_HDR > g_a_len) return;
        const uint8_t *c = g_a + off;
        uint32_t n = rd32(c + 4);
        CHECK(!memcmp(c, tags[i], 4));
        if (i == 0) CHECK(n == SLS_LEN);
        else if (i <= 4) CHECK(n == SLP_IMAGE_LEN && c[8 + SLP_TRACK] == i - 1);
        else if (i <= 12) CHECK(n == SLG_HDR + SLG_CARD_LEN * (uint32_t)c[8 + SLG_H_NCARDS] && n <= SLG_MAX);
        else CHECK(n == 0);
        off += SHOT_CHUNK_HDR + n;
    }
    CHECK(off == g_a_len);
}

static void test_tempo_and_playing(void)
{
    uint32_t n = 0;
    const uint8_t *s = chunk(g_a, g_a_len, "STAT", &n);
    CHECK(s && n == SLS_LEN);
    if (!s) return;
    CHECK((s[SLS_BPM] | s[SLS_BPM + 1] << 8) == HOUSE_ONE_BPM);
    CHECK(s[SLS_FLAGS] & SLS_F_PLAYING);
    CHECK(s[SLS_JOB] == SLS_J_TAKEN && s[SLS_JOB_RES] == SLF_R_OK);
    CHECK(!(s[SLS_SONG] & SLS_G_FRESH));
}

/* The entry and bar House One plays after SHOT_BLOCKS blocks, from its song order (the file's SONG chunk) and the
 * arranger's clock (SLOOP arranger.h: samples x BPM, a bar every CORE_RATE x 240), well inside the bar */
static void test_section_playing(void)
{
    const uint8_t *song = NULL;
    for (uint32_t off = 8 + rd32(g_nxb + 4); off + 8 <= g_nxb_len; off += 8 + rd32(g_nxb + off + 4))
        if (!memcmp(g_nxb + off, "SONG", 4)) song = g_nxb + off + 8;
    CHECK(song != NULL);
    if (!song) return;
    uint64_t units = (uint64_t)SHOT_BLOCKS * CORE_FRAMES * HOUSE_ONE_BPM, bar_units = (uint64_t)CORE_RATE * 240u;
    uint64_t bars = units / bar_units, in_bar = units % bar_units;
    CHECK(in_bar > bar_units / 4 && in_bar < bar_units * 3 / 4);   /* a period either way changes nothing */
    uint32_t entry = 0, count = song[0];
    while (entry < count && bars >= song[4 + 2 * entry + 1]) bars -= song[4 + 2 * entry + 1], entry++;
    CHECK(entry < count);                                         /* the song still plays */
    if (entry >= count) return;
    CHECK(bars > 0 && bars + 1 < song[4 + 2 * entry + 1]);        /* mid-section: neither its first nor last bar */
    uint32_t n = 0;
    const uint8_t *s = chunk(g_a, g_a_len, "STAT", &n);
    CHECK(s != NULL);
    if (!s) return;
    CHECK((s[SLS_SONG] & (SLS_G_SONGMODE | SLS_G_SONGRUN)) == (SLS_G_SONGMODE | SLS_G_SONGRUN));
    CHECK(s[SLS_SONG_POS] == entry && s[SLS_SONG_BAR] == bars);
    CHECK(s[SLS_SONG_E + 2 * entry] == song[4 + 2 * entry]);
    printf("  entry %u (section %c), bar %u of %u\n", (unsigned)entry, 'A' + s[SLS_SONG_E + 2 * entry],
           (unsigned)bars + 1, (unsigned)song[4 + 2 * entry + 1]);
}

/* every page button the app opens (SLG_B_ENV .. SLG_B_HOME): its image, for the selected track, cards not all zero */
static void test_pages(void)
{
    uint32_t sn = 0;
    const uint8_t *s = chunk(g_a, g_a_len, "STAT", &sn);
    CHECK(s != NULL);
    if (!s) return;
    for (uint8_t b = 0; b < SLG_B_N; b++) {
        char tag[5];
        uint32_t n = 0, nz = 0;
        snprintf(tag, sizeof tag, "PG%02X", b);
        const uint8_t *p = chunk(g_a, g_a_len, tag, &n);
        CHECK(p && n > SLG_HDR);
        if (!p) continue;
        for (uint32_t i = SLG_HDR; i < n; i++) nz |= p[i];
        CHECK(nz != 0);
        CHECK(p[SLG_H_VER] == SLG_VER && p[SLG_H_BTN] == SLG_SCREEN(b) && p[SLG_H_TRACK] == s[SLS_SEL]);
        CHECK(p[SLG_H_NCARDS] > 0);
    }
}

static void test_same_twice(void)
{
    CHECK(g_a_len > 0 && g_b_len == g_a_len && !memcmp(g_a, g_b, g_a_len));
}

/* ---- the server (shot_core_serve): a fork of this process serves, through two pipes ---- */

static int g_rq = -1, g_rp = -1;
static pid_t g_srv;

static int put_all(int fd, const uint8_t *b, size_t n)
{
    while (n) { ssize_t w = write(fd, b, n); if (w <= 0) return -1; b += w; n -= (size_t)w; }
    return 0;
}

static int get_all(int fd, uint8_t *b, size_t n)
{
    while (n) { ssize_t r = read(fd, b, n); if (r <= 0) return -1; b += r; n -= (size_t)r; }
    return 0;
}

static int serve_start(void)
{
    int rq[2], rp[2];
    fflush(stdout);
    if (pipe(rq) != 0 || pipe(rp) != 0) return -1;
    g_srv = fork();
    if (g_srv == 0) {
        close(rq[1]);
        close(rp[0]);
        _exit(shot_core_serve(g_nxb, g_nxb_len, SHOT_BLOCKS, rq[0], rp[1]));
    }
    close(rq[0]);
    close(rp[1]);
    g_rq = rq[1];
    g_rp = rp[0];
    return g_srv > 0 ? 0 : -1;
}

/* A reply: the state (its version and bytes) and the slots it carries (bit k of the result, -1 on an error) */
static uint8_t g_st[SLS_LEN + 1], g_sl[8][1 + 2048];
static uint32_t g_st_n, g_sl_n[8];

static int reply(void)
{
    int got = 0;
    for (;;) {
        uint8_t h[SHOT_CHUNK_HDR];
        if (get_all(g_rp, h, sizeof h) < 0) return -1;
        uint32_t n = rd32(h + 4);
        if (!memcmp(h, "END ", 4)) return n == 0 ? got : -1;
        if (!memcmp(h, "STAT", 4) && n <= sizeof g_st) {
            g_st_n = n;
            if (get_all(g_rp, g_st, n) < 0) return -1;
        } else if (!memcmp(h, "BLK", 3) && h[3] >= '0' && h[3] <= '7' && n <= sizeof g_sl[0]) {
            g_sl_n[h[3] - '0'] = n;
            if (get_all(g_rp, g_sl[h[3] - '0'], n) < 0) return -1;
            got |= 1 << (h[3] - '0');
        } else {
            return -1;
        }
    }
}

static int rq(const uint8_t *b, size_t n) { return put_all(g_rq, b, n); }

/* A session begins where the dump is: the state and the pattern images of the dump, every slot */
static void test_serve_starts_at_the_dump(void)
{
    uint32_t n = 0;
    const uint8_t *s = chunk(g_a, g_a_len, "STAT", &n);
    CHECK(serve_start() == 0);
    CHECK(rq((const uint8_t *)"S", 1) == 0 && reply() == 0xFF);
    CHECK(s && g_st_n == 1 + n && g_st[0] == SLS_VER && !memcmp(g_st + 1, s, n));
    for (unsigned k = 0; k < 4; k++) {
        char tag[5];
        snprintf(tag, sizeof tag, "PAT%u", k);
        const uint8_t *p = chunk(g_a, g_a_len, tag, &n);
        CHECK(p && g_sl_n[k] == 1 + n && g_sl[k][0] == SLP_VER && !memcmp(g_sl[k] + 1, p, n));
    }
}

/* The view of a page button: the period after it carries slot SLG_SLOT, the page image of the dump, its cards (two
 * blocks on: a graph, as SLICER, may have moved); a period with nothing new does not carry it again. A stop takes
 * effect in the next period. */
static void test_serve_view(void)
{
    static const uint8_t cmd[] = { SHOT_RQ_CMD, SLC_VIEW, SLV_PAGES, SLG_B_FX, 0, 0, 0, SHOT_RQ_PERIOD };
    static const uint8_t stop[] = { SHOT_RQ_CMD, SLC_TRANSPORT, SLC_TR_TOGGLE, 0, 0, 0, 0, SHOT_RQ_PERIOD };
    uint32_t n = 0;
    const uint8_t *p = chunk(g_a, g_a_len, "PG02", &n);
    int r = rq(cmd, sizeof cmd) == 0 ? reply() : -1;
    CHECK(r >= 0 && (r & 1 << SLG_SLOT));
    CHECK(p && g_sl_n[SLG_SLOT] == 1 + n && g_sl[SLG_SLOT][0] == SLG_VER && !memcmp(g_sl[SLG_SLOT] + 1, p, SLG_HDR));
    for (uint8_t c = 0; p && c < p[SLG_H_NCARDS]; c++)
        CHECK(!memcmp(g_sl[SLG_SLOT] + 1 + SLG_CARD(c), p + SLG_CARD(c), SLG_C_NVALS));
    CHECK(g_st[1 + SLS_VIEW] == SLV_PAGES && (g_st[1 + SLS_FLAGS] & SLS_F_PLAYING));
    r = rq((const uint8_t *)"P", 1) == 0 ? reply() : -1;
    CHECK(r >= 0 && !(r & 1 << SLG_SLOT));
    CHECK(rq(stop, sizeof stop) == 0 && reply() >= 0 && !(g_st[1 + SLS_FLAGS] & SLS_F_PLAYING));
}

/* The next session starts again where the dump is, whatever the last one did; the end of the requests ends the
 * server */
static void test_serve_sessions(void)
{
    uint32_t n = 0;
    const uint8_t *s = chunk(g_a, g_a_len, "STAT", &n);
    CHECK(rq((const uint8_t *)"QS", 2) == 0 && reply() == 0xFF);
    CHECK(s && g_st_n == 1 + n && !memcmp(g_st + 1, s, n) && g_st[1 + SLS_VIEW] == SLV_TRACKS);
    CHECK(rq((const uint8_t *)"Q", 1) == 0);
    close(g_rq);
    int st = 1;
    CHECK(waitpid(g_srv, &st, 0) == g_srv && WIFEXITED(st) && WEXITSTATUS(st) == 0);
    close(g_rp);
}

int main(void)
{
    RUN(test_dumps);
    RUN(test_layout);
    RUN(test_tempo_and_playing);
    RUN(test_section_playing);
    RUN(test_pages);
    RUN(test_same_twice);
    RUN(test_serve_starts_at_the_dump);
    RUN(test_serve_view);
    RUN(test_serve_sessions);
    T_DONE();
}
