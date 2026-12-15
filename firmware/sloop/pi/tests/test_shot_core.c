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

/* every page button the app opens (SLG_B_ENV .. SLG_B_HOME): its image, for the selected track, not all zero */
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
        for (uint32_t i = 0; i < n; i++) nz |= p[i];
        CHECK(nz != 0);
        CHECK(p[SLG_H_VER] == SLG_VER && p[SLG_H_BTN] == SLG_SCREEN(b) && p[SLG_H_TRACK] == s[SLS_SEL]);
        CHECK(p[SLG_H_NCARDS] > 0);
    }
}

static void test_same_twice(void)
{
    CHECK(g_a_len > 0 && g_b_len == g_a_len && !memcmp(g_a, g_b, g_a_len));
}

int main(void)
{
    RUN(test_dumps);
    RUN(test_layout);
    RUN(test_tempo_and_playing);
    RUN(test_section_playing);
    RUN(test_pages);
    RUN(test_same_twice);
    T_DONE();
}
