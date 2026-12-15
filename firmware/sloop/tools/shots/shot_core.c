/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_core (shot_core.h): SLOOP's core behind the fm1 engine table, driven as nextboxd drives it (nextboxd.c
 * apply_commands, bulk_snapshot, file_service), with no mailbox, link or audio device: the images land in arrays.
 * `shot_core NXB BLOCKS OUT` writes the dump of NXB played for BLOCKS blocks to OUT; `shot_core --serve NXB BLOCKS`
 * answers the app of the screenshots on stdin and stdout from that moment (shot_core.h shot_core_serve). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "engine.h"
#include "sloop_cmd.h"
#include "sloop_core.h"
#include "sloop_files.h"
#include "sloop_page.h"
#include "sloop_pattern.h"
#include "sloop_state.h"
#include "shot_core.h"

extern const engine_t fm1_engine;

#define IMG_MAX 1024u   /* a state block or a bulk image (SLG_MAX, SLP_IMAGE_MAX) */
_Static_assert(SHOT_PERIOD_FRAMES == SHOT_PERIOD_BLOCKS * CORE_FRAMES && SHOT_RATE == CORE_RATE, "the period");
_Static_assert(SLS_LEN <= IMG_MAX && SLP_IMAGE_MAX <= IMG_MAX && SLG_MAX <= IMG_MAX, "the images fit");
_Static_assert(SHOT_CHUNK_HDR * 14u + SLS_LEN + 4u * SLP_IMAGE_LEN + SLG_B_N * SLG_MAX <= SHOT_DUMP_MAX, "a dump fits");

/* what the mailbox would hold: the state block and the bulk slots as last published, with their layout versions;
 * g_fresh: the slots published since the last reply of the server */
static uint8_t g_state[IMG_MAX], g_slot[NBNX_BULK_SLOTS][IMG_MAX];
static uint16_t g_state_len, g_slot_len[NBNX_BULK_SLOTS];
static uint8_t g_state_ver, g_slot_ver[NBNX_BULK_SLOTS], g_fresh;
static uint8_t g_seq;
/* the file area: the song image the app wrote, and a take the engine asked for, handed back at the next period */
static const uint8_t *g_area;
static uint16_t g_area_len;
static int g_take_out;

static void bulk_snapshot(unsigned mask)
{
    for (unsigned k = 0; k < NBNX_BULK_SLOTS; k++)
        if (mask >> k & 1u) g_slot_len[k] = fm1_engine.bulk((uint8_t)k, g_slot[k], IMG_MAX, &g_slot_ver[k]);
    g_fresh |= (uint8_t)mask;
}

/* One period's hooks, as apply_commands: the command (NULL: none), then the state, the dirty bulk images and the
 * file hooks. 0, or -1 if the command was not answered NBNX_RS_OK. */
static int period(const uint8_t *cmd)
{
    uint8_t st = NBNX_RS_OK;
    if (cmd) st = fm1_engine.command(cmd);
    g_state_len = fm1_engine.state(g_state, IMG_MAX, &g_state_ver);
    bulk_snapshot(fm1_engine.bulk_dirty());
    if (g_take_out) {                   /* (file_taken_check: the take ended, the image read whole) */
        g_take_out = 0;
        fm1_engine.file_taken(g_area, g_area_len, SLF_K_SONG, 1);
    }
    if (!g_take_out) {
        uint16_t len = 0;
        uint8_t kind = 0;
        static uint8_t send[NBNX_FILE_MAX];
        int r = fm1_engine.file_poll(send, NBNX_FILE_MAX, &len, &kind);
        if (r == NB_FILE_TAKE) g_take_out = 1;
    }
    if (st != NBNX_RS_OK) {
        fprintf(stderr, "shot_core: op 0x%02X answered %u\n", cmd[1], st);
        return -1;
    }
    return 0;
}

/* The command entry op a[0..4] as the app writes it: seq, op, the arguments, sum */
static void entry(uint8_t c[NBNX_CMD_LEN], uint8_t op, const uint8_t a[5])
{
    uint8_t sum = NBNX_CMD_SUM_SEED;
    c[0] = ++g_seq;
    c[1] = op;
    memcpy(c + 2, a, 5);
    for (unsigned i = 0; i + 1 < NBNX_CMD_LEN; i++) sum = (uint8_t)(sum + c[i]);
    c[NBNX_CMD_LEN - 1] = sum;
}

static int command(uint8_t op, uint8_t a0, uint8_t a1)
{
    const uint8_t a[5] = { a0, a1, 0, 0, 0 };
    uint8_t c[NBNX_CMD_LEN];
    entry(c, op, a);
    return period(c);
}

static void render_block(void)
{
    int16_t out[CORE_FRAMES * 2];
    fm1_engine.render(out);
}

/* The chunk tag (n bytes of b) at *at: 0, or -1 if it does not fit max */
static int put(uint8_t *out, size_t max, size_t *at, const char *tag, const uint8_t *b, uint32_t n)
{
    if (*at + SHOT_CHUNK_HDR + n > max) return -1;
    memcpy(out + *at, tag, 4);
    for (unsigned i = 0; i < 4; i++) out[*at + 4 + i] = (uint8_t)(n >> 8 * i);
    if (n) memcpy(out + *at + SHOT_CHUNK_HDR, b, n);
    *at += SHOT_CHUNK_HDR + n;
    return 0;
}

/* The song taken, song mode on, PLAY, the blocks, and one period more: what the dump and the server start from.
 * 0, or -1 (with a message on stderr) */
static int prepare(const uint8_t *nxb, uint16_t len, uint32_t blocks)
{
    if (fm1_engine.init() != 0 || (fm1_engine.attach_setup && fm1_engine.attach_setup() != 0)) {
        fprintf(stderr, "shot_core: the engine did not start\n");
        return -1;
    }
    bulk_snapshot(0xFFu);               /* every slot once per attach */
    g_area = nxb;
    g_area_len = len;
    /* OPEN: the app writes the image into the file area and asks for the take (file_poll: NB_FILE_TAKE); the period
     * after, file_taken hands the engine the image (nxb_take); the state block of the next one says TAKEN */
    if (command(SLC_FILE, SLF_TAKE_SONG, 0) < 0 || period(NULL) < 0 || period(NULL) < 0) return -1;
    if (g_state[SLS_JOB] != SLS_J_TAKEN || g_state[SLS_JOB_RES] != SLF_R_OK) {
        fprintf(stderr, "shot_core: the song was not taken (job %u, result %u)\n", g_state[SLS_JOB],
                g_state[SLS_JOB_RES]);
        return -1;
    }
    if (command(SLC_SONG, SLG_MODE, 0) < 0) return -1;   /* SONG MODE: PLAY plays the song order */
    if (!(g_state[SLS_SONG] & SLS_G_SONGMODE)) {
        fprintf(stderr, "shot_core: song mode did not go on\n");
        return -1;
    }
    /* PLAY, then the blocks, a period's hooks every SHOT_PERIOD_BLOCKS blocks (the first: PLAY's) */
    if (command(SLC_TRANSPORT, SLC_TR_PLAY, 0) < 0) return -1;
    for (uint32_t b = 0; b < blocks; b++) {
        if (b && b % SHOT_PERIOD_BLOCKS == 0) period(NULL);
        render_block();
    }
    period(NULL);                       /* what the next period publishes */
    return 0;
}

size_t shot_core_dump(const uint8_t *nxb, uint16_t len, uint32_t blocks, uint8_t *out, size_t max)
{
    size_t at = 0;
    if (prepare(nxb, len, blocks) < 0) return 0;
    int bad = put(out, max, &at, "STAT", g_state, g_state_len);
    for (unsigned k = 0; k < 4; k++) {
        char tag[5];
        snprintf(tag, sizeof tag, "PAT%u", k);
        bad |= put(out, max, &at, tag, g_slot[k], g_slot_len[k]);
    }
    /* each page button's view, its image in slot SLG_SLOT, with no block between: the same moment of the song */
    for (uint8_t b = 0; b < SLG_B_N; b++) {
        char tag[5];
        if ((b == SLG_B_HOME ? command(SLC_VIEW, SLV_HOME, 0) : command(SLC_VIEW, SLV_PAGES, b)) < 0) return 0;
        snprintf(tag, sizeof tag, "PG%02X", b);
        bad |= put(out, max, &at, tag, g_slot[SLG_SLOT], g_slot_len[SLG_SLOT]);
    }
    bad |= put(out, max, &at, "END ", NULL, 0);
    if (bad) {
        fprintf(stderr, "shot_core: the dump does not fit %zu bytes\n", max);
        return 0;
    }
    return at;
}

/* ---- the server ---- */

static int wr(int fd, const void *b, size_t n)
{
    const uint8_t *p = b;
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w <= 0) return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

/* n bytes from fd: 1, 0 at the end of the stream before the first byte, -1 at an end inside them */
static int rd(int fd, uint8_t *b, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, b + got, n - got);
        if (r <= 0) return got ? -1 : 0;
        got += (size_t)r;
    }
    return 1;
}

/* A chunk of the reply: the tag, the length (the version byte and n bytes), the version, the bytes */
static int reply_chunk(int out, const char *tag, uint8_t ver, const uint8_t *b, uint16_t n)
{
    uint8_t h[SHOT_CHUNK_HDR + 1];
    memcpy(h, tag, 4);
    for (unsigned i = 0; i < 4; i++) h[4 + i] = (uint8_t)((n + 1u) >> 8 * i);
    h[SHOT_CHUNK_HDR] = ver;
    return wr(out, h, sizeof h) < 0 || wr(out, b, n) < 0 ? -1 : 0;
}

/* The state, the slots published since the last reply, END */
static int reply(int out)
{
    static const uint8_t end[SHOT_CHUNK_HDR] = { 'E', 'N', 'D', ' ', 0, 0, 0, 0 };
    char tag[5];
    if (reply_chunk(out, "STAT", g_state_ver, g_state, g_state_len) < 0) return -1;
    for (unsigned k = 0; k < NBNX_BULK_SLOTS; k++) {
        if (!(g_fresh >> k & 1u)) continue;
        snprintf(tag, sizeof tag, "BLK%u", k);
        if (reply_chunk(out, tag, g_slot_ver[k], g_slot[k], g_slot_len[k]) < 0) return -1;
    }
    g_fresh = 0;
    return wr(out, end, sizeof end);
}

/* A session, in the fork: the requests until SHOT_RQ_END. 0, or 1 */
static int session(int in, int out)
{
    uint8_t q, a[6], c[NBNX_CMD_LEN];
    g_fresh = 0xFFu;                    /* every slot, as at an attach */
    if (reply(out) < 0) return 1;
    for (;;) {
        if (rd(in, &q, 1) != 1) return 1;
        if (q == SHOT_RQ_END) return 0;
        if (q == SHOT_RQ_CMD) {
            if (rd(in, a, 6) != 1) return 1;
            entry(c, a[0], a + 1);
            fm1_engine.command(c);      /* the app may send what the engine refuses, as on the Next */
        } else if (q == SHOT_RQ_EVENT) {
            if (rd(in, a, 4) != 1) return 1;
            fm1_engine.event(a);
        } else if (q == SHOT_RQ_PERIOD) {
            for (unsigned b = 0; b < SHOT_PERIOD_BLOCKS; b++) render_block();
            period(NULL);
            if (reply(out) < 0) return 1;
        } else {
            fprintf(stderr, "shot_core: request %u unknown\n", q);
            return 1;
        }
    }
}

int shot_core_serve(const uint8_t *nxb, uint16_t len, uint32_t blocks, int in, int out)
{
    uint8_t q;
    int r;
    if (prepare(nxb, len, blocks) < 0) return 1;
    while ((r = rd(in, &q, 1)) == 1) {
        if (q != SHOT_RQ_SESSION) {
            fprintf(stderr, "shot_core: request %u outside a session\n", q);
            return 1;
        }
        pid_t p = fork();
        if (p == 0) _exit(session(in, out));
        int st = 1;
        if (p < 0 || waitpid(p, &st, 0) != p || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
            fprintf(stderr, "shot_core: a session failed\n");
            return 1;
        }
    }
    return r < 0;
}

#ifndef SHOT_CORE_NO_MAIN
int main(int argc, char **argv)
{
    static uint8_t nxb[NXB_MAX + 1], dump[SHOT_DUMP_MAX];
    char *end = NULL, tmp[4096];
    int serve = argc == 4 && !strcmp(argv[1], "--serve");
    if (argc != 4) {
        fprintf(stderr, "usage: shot_core NXB BLOCKS OUT\n       shot_core --serve NXB BLOCKS\n");
        return 2;
    }
    argv += serve;
    unsigned long blocks = strtoul(argv[2], &end, 10);
    if (!*argv[2] || *end || blocks > 0xFFFFFFFFul) {
        fprintf(stderr, "shot_core: BLOCKS is a count of blocks: %s\n", argv[2]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    size_t n = f ? fread(nxb, 1, sizeof nxb, f) : 0;
    if (f) fclose(f);
    if (n == 0 || n > NXB_MAX) {
        fprintf(stderr, "shot_core: %s is not a song image\n", argv[1]);
        return 1;
    }
    if (serve) return shot_core_serve(nxb, (uint16_t)n, (uint32_t)blocks, 0, 1);
    size_t len = shot_core_dump(nxb, (uint16_t)n, (uint32_t)blocks, dump, sizeof dump);
    if (!len) return 1;
    snprintf(tmp, sizeof tmp, "%s.tmp", argv[3]);
    f = fopen(tmp, "wb");
    int ok = f && fwrite(dump, 1, len, f) == len;
    if (f && fclose(f) != 0) ok = 0;
    if (!ok || rename(tmp, argv[3]) != 0) {
        fprintf(stderr, "shot_core: %s not written\n", argv[3]);
        remove(tmp);
        return 1;
    }
    return 0;
}
#endif
