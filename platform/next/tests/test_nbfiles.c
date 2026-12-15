/* SPDX-License-Identifier: MIT */
/* Host test of next/common/nbfiles.c, the copy of the files part of a release payload to the card, through fakes of
 * its nbf_hw_ calls: a card of named files and folders, with every call logged, counted per frame, and failures to
 * order. The running file is on the card as the own handle (nbb.fd), built by pack(): some bytes before the payload,
 * the payload header (its S2LEN, ZLEN and FILES), the loader and the binary as filler, then the files part (left out
 * for the installed copy, which ends after the binary). nbb and nbf are defined here, as an app gives them. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../../proto/crc32.c"
#include "../common/nbboot.h"
#include "../common/nbfiles.h"

nbb_t nbb;
nbf_t nbf;
static uint8_t tbuf[NBF_CHUNK];
#define NBF_BUF tbuf
#include "../common/nbfiles.c"

#define DIR     "C:/NEXTBOX/STUFF"
#define DIRSL   DIR "/"
#define TMP     DIRSL "~NBF.TMP"
#define OWN_FD  2
#define PAY     (512 + 16384)
#define S2LEN   200
#define ZLEN    1000

/* ---- the card ---- */

#define NFILES 16
#define FCAP   (320 * 1024)
typedef struct { char name[80]; uint8_t *d; uint32_t len; uint8_t used; } ffile_t;
typedef struct { int f; uint32_t pos; uint8_t mode, used; } fhand_t;
static ffile_t files[NFILES];
static fhand_t hand[8];
static char dirs[4][64];
static int ndirs;
static char calls[4096][96];
static int ncalls, frame_calls, max_calls;
static int nwrites, fail_write_at, fail_rename, fail_create, fail_close, enotdir;
static const char *fail_open_name;
static uint8_t fail_open_code;

static void logc(const char *fmt, const char *a, const char *b)
{
    if (ncalls < 4096)
        snprintf(calls[ncalls++], 96, fmt, a, b);
    if (++frame_calls > max_calls)
        max_calls = frame_calls;
}

static int ffind(const char *name)
{
    int i;

    for (i = 0; i < NFILES; i++)
        if (files[i].used && !strcmp(files[i].name, name))
            return i;
    return -1;
}

static int fnew(const char *name)
{
    int i;

    for (i = 0; i < NFILES; i++)
        if (!files[i].used) {
            files[i].used = 1;
            snprintf(files[i].name, sizeof files[i].name, "%s", name);
            if (!files[i].d)
                files[i].d = malloc(FCAP);
            files[i].len = 0;
            return i;
        }
    return -1;
}

static void fput(const char *name, const void *d, uint32_t n)
{
    int f = ffind(name);

    if (f < 0)
        f = fnew(name);
    memcpy(files[f].d, d, n);
    files[f].len = n;
}

/* the folder of path is there: C: itself, or one made or put */
static int dir_ok(const char *path)
{
    const char *s = strrchr(path, '/');
    size_t n = s ? (size_t)(s - path) : 0;
    int i;

    if (n == 2 && !strncmp(path, "C:", 2))
        return 1;
    for (i = 0; i < ndirs; i++)
        if (strlen(dirs[i]) == n && !strncmp(dirs[i], path, n))
            return 1;
    return 0;
}

static int count_calls(const char *prefix)
{
    int i, n = 0;

    for (i = 0; i < ncalls; i++)
        if (!strncmp(calls[i], prefix, strlen(prefix)))
            n++;
    return n;
}

static int find_call(const char *prefix, int from)
{
    int i;

    for (i = from; i < ncalls; i++)
        if (!strncmp(calls[i], prefix, strlen(prefix)))
            return i;
    return -1;
}

static int any_call_names(const char *s)
{
    int i;

    for (i = 0; i < ncalls; i++)
        if (strstr(calls[i], s))
            return 1;
    return 0;
}

uint8_t nbf_hw_open(const char *path, uint8_t mode, uint8_t *fd)
{
    int f = ffind(path), h;

    logc((mode & ESX_MODE_WRITE) ? "create %s%s" : "open %s%s", path, "");
    if (fail_open_name && !strcmp(path, fail_open_name))
        return fail_open_code;
    if (!dir_ok(path))
        return enotdir ? ESX_ENOTDIR : ESX_ENOENT;
    if (mode & ESX_MODE_WRITE) {
        if (fail_create)
            return 9;
        if (f < 0)
            f = fnew(path);
        files[f].len = 0;               /* ESX_MODE_CREAT_TRUNC */
    } else if (f < 0) {
        return ESX_ENOENT;
    }
    for (h = 3; h < 8; h++)
        if (!hand[h].used) {
            hand[h].used = 1;
            hand[h].f = f;
            hand[h].pos = 0;
            hand[h].mode = mode;
            *fd = (uint8_t)h;
            return 0;
        }
    return 4;
}

uint8_t nbf_hw_close(uint8_t fd)
{
    logc("close%s%s", "", "");
    if (fd >= 8 || !hand[fd].used)
        return 11;
    hand[fd].used = 0;
    return fail_close && (hand[fd].mode & ESX_MODE_WRITE) ? 0xFF : 0;   /* the last bytes not flushed */
}

uint8_t nbf_hw_seek(uint8_t fd, uint32_t pos)
{
    char s[16];

    snprintf(s, sizeof s, "%lu", (unsigned long)pos);
    logc("seek %s%s", s, "");
    if (fd >= 8 || !hand[fd].used)
        return 11;
    hand[fd].pos = pos;
    return 0;
}

uint16_t nbf_hw_read(uint8_t fd, void *dst, uint16_t n)
{
    ffile_t *f;
    uint32_t k;

    logc("read%s%s", "", "");
    CHECK(dst == tbuf);                 /* the reads go into the buffer the app gives */
    CHECK(n <= NBF_CHUNK);
    if (fd >= 8 || !hand[fd].used)
        return NBF_HW_ERR;
    f = &files[hand[fd].f];
    k = hand[fd].pos < f->len ? f->len - hand[fd].pos : 0;
    if (k > n)
        k = n;
    memcpy(dst, f->d + hand[fd].pos, k);
    hand[fd].pos += k;
    return (uint16_t)k;
}

uint8_t nbf_hw_write(uint8_t fd, const void *src, uint16_t n)
{
    ffile_t *f;

    logc("write%s%s", "", "");
    CHECK(n <= NBF_CHUNK);
    if (fd >= 8 || !hand[fd].used || !(hand[fd].mode & ESX_MODE_WRITE))
        return 11;
    if (++nwrites == fail_write_at)
        return 0xFF;                    /* the card full: F_WRITE names no code */
    f = &files[hand[fd].f];
    memcpy(f->d + hand[fd].pos, src, n);
    hand[fd].pos += n;
    if (hand[fd].pos > f->len)
        f->len = hand[fd].pos;
    return 0;
}

uint8_t nbf_hw_mkdir(const char *path)
{
    int i;

    logc("mkdir %s%s", path, "");
    for (i = 0; i < ndirs; i++)
        if (!strcmp(dirs[i], path))
            return ESX_EEXIST;
    snprintf(dirs[ndirs++], 64, "%s", path);
    return 0;
}

uint8_t nbf_hw_unlink(const char *path)
{
    int f = ffind(path);

    logc("unlink %s%s", path, "");
    if (f < 0)
        return ESX_ENOENT;
    files[f].used = 0;
    return 0;
}

uint8_t nbf_hw_rename(const char *from, const char *to)
{
    int f = ffind(from);

    logc("rename %s > %s", from, to);
    if (fail_rename)
        return 8;
    if (f < 0)
        return ESX_ENOENT;
    if (ffind(to) >= 0)
        return ESX_EEXIST;
    snprintf(files[f].name, sizeof files[f].name, "%s", to);
    return 0;
}

/* ---- the running file ---- */

typedef struct { const char *name; uint32_t n; uint8_t seed; } tfile_t;
static uint8_t own[FCAP];
static uint32_t own_len, part_at;

static void le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* the bytes of a test file */
static void fill(uint8_t *d, uint32_t n, uint8_t seed)
{
    uint32_t i;

    for (i = 0; i < n; i++)
        d[i] = (uint8_t)(i * 7 + seed + (i >> 8));
}

/* the offset in own of the bytes of file i, after pack */
static uint32_t data_at[NBPL_FILES_MAX + 2];

/* The running file: the bytes before the payload, the payload header, the loader and the binary, then the files part
 * of folder dir (raw: no check, a name of exactly 32 characters has no NUL) unless installed; onto the card as
 * the own handle, nbb set as nbb_probe leaves it, and nbf begun. count: the part count byte (nf when 0) */
static void pack_raw(const char *dir, const tfile_t *f, int nf, int installed, int count)
{
    uint8_t *h = own + PAY, *p;
    uint32_t files_len, at;
    int i;

    memset(own, 0x5A, sizeof own);
    memset(h, 0, NBPL_HDR);
    memcpy(h, NBPL_MAGIC, 4);
    h[NBPL_H_FMT] = NBPL_FMT;
    h[NBPL_H_S2LEN] = (uint8_t)S2LEN;
    h[NBPL_H_S2LEN + 1] = (uint8_t)(S2LEN >> 8);
    le32(h + NBPL_H_ZLEN, ZLEN);
    part_at = PAY + NBPL_HDR + S2LEN + ZLEN;
    p = own + part_at;
    memset(p, 0, NBPL_FDIR_LEN);
    memcpy(p, dir, strlen(dir) < NBPL_FDIR_LEN ? strlen(dir) : NBPL_FDIR_LEN);
    p[NBPL_FDIR_LEN] = (uint8_t)(count ? count : nf);
    at = part_at + NBPL_FDIR_LEN + 1;
    for (i = 0; i < nf; i++) {
        p = own + at;
        memset(p, 0, NBPL_FNAME_LEN);
        memcpy(p, f[i].name, strlen(f[i].name) < NBPL_FNAME_LEN ? strlen(f[i].name) : NBPL_FNAME_LEN);
        le32(p + NBPL_FNAME_LEN, f[i].n);
        data_at[i] = at + NBPL_FNAME_LEN + 8;
        fill(own + data_at[i], f[i].n, f[i].seed);
        le32(p + NBPL_FNAME_LEN + 4, crc32_final(crc32_update(CRC32_INIT, own + data_at[i], (uint16_t)f[i].n)));
        at = data_at[i] + f[i].n;
    }
    files_len = at - part_at;
    le32(h + NBPL_H_FILES, nf || count ? files_len : 0);
    own_len = installed ? part_at : at;

    fput("C:/DEV/OWN.NEX", own, own_len);
    hand[OWN_FD].used = 1;
    hand[OWN_FD].f = ffind("C:/DEV/OWN.NEX");
    hand[OWN_FD].pos = 12345;           /* where the launch left it */
    hand[OWN_FD].mode = ESX_MODE_READ;
    memset(&nbb, 0, sizeof nbb);
    nbb.fd = OWN_FD;
    nbb.tfd = 0xFF;
    nbb.nb = 1;
    nbb.pay = PAY;
    memcpy(nbb.hdr, h, NBPL_HDR);
}

static void pack(const char *dir, const tfile_t *f, int nf, int installed)
{
    pack_raw(dir, f, nf, installed, 0);
}

static void reset(void)
{
    int i;

    for (i = 0; i < NFILES; i++)
        files[i].used = 0;
    memset(hand, 0, sizeof hand);
    ndirs = 0;
    ncalls = frame_calls = max_calls = 0;
    nwrites = 0;
    fail_write_at = fail_rename = fail_create = fail_close = enotdir = 0;
    fail_open_name = 0;
    fail_open_code = 0;
    memset(&nbf, 0xA5, sizeof nbf);     /* not zero at the start, as on the Next */
}

static void put_dir(const char *d)
{
    snprintf(dirs[ndirs++], 64, "%s", d);
}

/* frames until NBF_DONE (-1 when not within max), each with at most one call; then one more frame: still NBF_DONE,
 * with no call */
static int run(int max)
{
    int n = 0, before;
    uint8_t r;

    nbf_begin();
    while (n < max) {
        frame_calls = 0;
        n++;
        r = nbf_frame();
        CHECK(frame_calls <= 1);
        if (r == NBF_DONE) {
            before = ncalls;
            frame_calls = 0;
            CHECK(nbf_frame() == NBF_DONE);
            CHECK(ncalls == before);
            return n;
        }
    }
    return -1;
}

/* the card file name holds exactly the n bytes of test file seed */
static int holds(const char *name, uint32_t n, uint8_t seed)
{
    static uint8_t want[FCAP];
    int f = ffind(name);

    if (f < 0 || files[f].len != n)
        return 0;
    fill(want, n, seed);
    return !memcmp(files[f].d, want, n);
}

static int open_handles(void)
{
    int h, n = 0;

    for (h = 3; h < 8; h++)
        n += hand[h].used;
    return n;
}

/* ---- the tests ---- */

static void test_none(void)
{
    reset();
    pack(DIR, 0, 0, 0);
    CHECK(nbb.hdr[NBPL_H_FILES] == 0);
    CHECK(run(10) == 1);
    CHECK(ncalls == 0);
    CHECK(nbf_copied() == 0);
}

static void test_short_read_done(void)
{
    tfile_t f[1] = { { "ONE TUNE.nxb", 700, 1 } };
    int cut;

    /* the installed copy: its header names the part, its file ends before it; then a file cut inside the head (a valid
     * folder, the count missing): a read that is short but not empty */
    for (cut = 0; cut < 2; cut++) {
        reset();
        put_dir(DIR);
        pack(DIR, f, 1, !cut);
        if (cut) {
            files[ffind("C:/DEV/OWN.NEX")].len = part_at + NBPL_FDIR_LEN;
            memset(tbuf, 1, sizeof tbuf);   /* a count of 1 left in the buffer: not to be taken */
        }
        CHECK(run(10) > 0);
        /* one read, short; the only other call is the seek to the part (F_READ has no position) */
        CHECK(count_calls("read") == 1);
        CHECK(ncalls == 2);
        CHECK(find_call("seek", 0) == 0);
        CHECK(atol(calls[0] + 5) == (long)part_at);
        CHECK(nbf_copied() == 0);
        CHECK(max_calls <= 1);
    }
}

static void test_copy_one(void)
{
    tfile_t f[1] = { { "ONE TUNE.nxb", 700, 1 } };
    uint8_t mine[50];

    reset();
    put_dir(DIR);
    fill(mine, sizeof mine, 77);
    fput(DIRSL "ONE TUNE.TMP", mine, sizeof mine);   /* a file of the user: never touched */
    pack(DIR, f, 1, 0);
    CHECK(run(200) > 0);
    CHECK(holds(DIRSL "ONE TUNE.nxb", 700, 1));
    CHECK(ffind(TMP) < 0);
    CHECK(holds(DIRSL "ONE TUNE.TMP", sizeof mine, 77));
    CHECK(!any_call_names("ONE TUNE.TMP"));
    CHECK(nbf_copied() == 1);
    CHECK(max_calls <= 1);
    CHECK(count_calls("mkdir") == 1);   /* at the first missing file: already there (ESX_EEXIST) is fine */
    CHECK(find_call("create " TMP, 0) >= 0);
    CHECK(find_call("rename " TMP " > " DIRSL "ONE TUNE.nxb", 0) >= 0);
    CHECK(open_handles() == 0);
}

static void test_exists_untouched(void)
{
    tfile_t f[1] = { { "ONE TUNE.nxb", 700, 1 } };
    uint8_t mine[300];

    reset();
    put_dir(DIR);
    fill(mine, sizeof mine, 99);
    fput(DIRSL "ONE TUNE.nxb", mine, sizeof mine);   /* the user changed it */
    pack(DIR, f, 1, 0);
    CHECK(run(200) > 0);
    CHECK(holds(DIRSL "ONE TUNE.nxb", sizeof mine, 99));
    CHECK(count_calls("create") == 0);
    CHECK(count_calls("write") == 0);
    CHECK(count_calls("unlink") == 0);
    CHECK(count_calls("rename") == 0);
    CHECK(count_calls("mkdir") == 0);
    CHECK(find_call("open " DIRSL "ONE TUNE.nxb", 0) >= 0);   /* opened to read only, then closed */
    CHECK(nbf_copied() == 0);
    CHECK(open_handles() == 0);
    CHECK(max_calls <= 1);
}

static void folder_made(int nd)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 700, 1 }, { "TWO.nxb", 40, 2 } };

    reset();
    enotdir = nd;
    pack(DIR, f, 2, 0);
    CHECK(run(300) > 0);
    CHECK(count_calls("mkdir") == 1);   /* once, at the first missing file */
    CHECK(find_call("mkdir " DIR, 0) >= 0);
    CHECK(find_call("mkdir", 0) < find_call("create", 0));
    CHECK(holds(DIRSL "ONE TUNE.nxb", 700, 1));
    CHECK(holds(DIRSL "TWO.nxb", 40, 2));
    CHECK(nbf_copied() == 2);
    CHECK(max_calls <= 1);
}

static void test_folder_made(void)
{
    folder_made(0);
}

/* NextZXOS answers ESX_ENOTDIR for a folder that is not there (esx.h): the file counts as missing too */
static void test_folder_made_enotdir(void)
{
    folder_made(1);
}

static void test_write_fails(void)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 1500, 1 }, { "TWO.nxb", 600, 2 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    fail_write_at = 3;                  /* the third write: the card is full */
    CHECK(run(300) > 0);
    CHECK(ffind(DIRSL "ONE TUNE.nxb") < 0);
    CHECK(ffind(TMP) < 0);
    CHECK(find_call("unlink " TMP, 0) >= 0);
    CHECK(find_call("rename " TMP " > " DIRSL "ONE TUNE.nxb", 0) < 0);
    CHECK(holds(DIRSL "TWO.nxb", 600, 2));
    CHECK(nbf_copied() == 1);
    CHECK(open_handles() == 0);
    CHECK(max_calls <= 1);
}

static void test_crc_mismatch(void)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 1200, 1 }, { "TWO.nxb", 600, 2 } };
    int o;

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    o = ffind("C:/DEV/OWN.NEX");
    files[o].d[data_at[0] + 1100] ^= 0x01;   /* altered after packing */
    CHECK(run(300) > 0);
    CHECK(ffind(DIRSL "ONE TUNE.nxb") < 0);
    CHECK(ffind(TMP) < 0);
    CHECK(find_call("unlink " TMP, 0) >= 0);
    CHECK(count_calls("rename") == 1);
    CHECK(holds(DIRSL "TWO.nxb", 600, 2));
    CHECK(nbf_copied() == 1);
    CHECK(open_handles() == 0);
    CHECK(max_calls <= 1);
}

static void test_stale_tmp(void)
{
    tfile_t f[1] = { { "ONE TUNE.nxb", 700, 1 } };

    reset();
    put_dir(DIR);
    fput(TMP, "stale", 5);
    pack(DIR, f, 1, 0);
    CHECK(run(200) > 0);
    CHECK(holds(DIRSL "ONE TUNE.nxb", 700, 1));
    CHECK(ffind(TMP) < 0);
    CHECK(nbf_copied() == 1);
    CHECK(max_calls <= 1);
}

static void test_two_files(void)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 700, 1 }, { "two", 32768, 2 } };
    int a, b;

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    CHECK(run(1000) > 0);
    CHECK(holds(DIRSL "ONE TUNE.nxb", 700, 1));
    CHECK(holds(DIRSL "two", 32768, 2));   /* NBPL_FILE_MAX; no extension */
    CHECK(ffind(TMP) < 0);
    a = find_call("rename " TMP " > " DIRSL "ONE TUNE.nxb", 0);
    b = find_call("rename " TMP " > " DIRSL "two", 0);
    CHECK(a >= 0 && b > a);
    CHECK(nbf_copied() == 2);
    CHECK(max_calls <= 1);
}

/* names that would leave the folder, hide, or that FAT would change (a space or a dot at the end): skipped, never
 * named in a call. A name with the extension TMP is a name like any other. */
static void test_bad_names_skipped(void)
{
    tfile_t f[8] = { { "..", 10, 1 }, { ".", 10, 2 }, { ".hid", 10, 3 }, { "a/b", 10, 4 }, { "tail.", 10, 5 },
                     { "tail ", 10, 6 }, { "a*b", 10, 7 }, { "GOOD.tmp", 10, 8 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 8, 0);
    CHECK(run(200) > 0);
    CHECK(!any_call_names("/."));
    CHECK(!any_call_names("a/b"));
    CHECK(!any_call_names("tail"));
    CHECK(!any_call_names("a*b"));
    CHECK(holds(DIRSL "GOOD.tmp", 10, 8));
    CHECK(nbf_copied() == 1);
    CHECK(count_calls("open") + count_calls("create") == 2);
    CHECK(max_calls <= 1);
}

/* a name of 32 characters has no NUL in its field: skipped */
static void test_name_without_nul_skipped(void)
{
    tfile_t f[2] = { { "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345", 10, 1 }, { "GOOD.nxb", 10, 6 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    CHECK(run(200) > 0);
    CHECK(!any_call_names("ABCDEF"));
    CHECK(holds(DIRSL "GOOD.nxb", 10, 6));
    CHECK(nbf_copied() == 1);
}

/* a folder outside the rules of nbpl.h: done after the head, nothing made */
static void test_bad_folder_done(void)
{
    static const char *const bad[] = { "C:/A*B", "C:/..", "C:/A/..", "C:/.X", "C:/A.", "C:/A ", "C:/A./B",
                                       "C:/A /B", "C:." };
    tfile_t f[1] = { { "GOOD.nxb", 10, 6 } };
    unsigned i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        reset();
        pack(bad[i], f, 1, 0);
        CHECK(run(50) > 0);
        CHECK(ncalls == 2);             /* the seek, the read of the head */
        CHECK(nbf_copied() == 0);
    }
    reset();                            /* the folder with its slash, and a dot inside a part: fine */
    put_dir("C:/A.B");
    pack("C:/A.B/", f, 1, 0);
    CHECK(run(50) > 0);
    CHECK(holds("C:/A.B/GOOD.nxb", 10, 6));
}

/* a count of 0 or over NBPL_FILES_MAX, or a length out of its range or past the part: done, no more file calls */
static void test_bad_lengths_done(void)
{
    tfile_t f0[1] = { { "GOOD.nxb", 0, 6 } };
    tfile_t f1[2] = { { "GOOD.nxb", 10, 6 }, { "MORE.nxb", 10, 7 } };
    int o;

    reset();
    put_dir(DIR);
    pack(DIR, f0, 1, 0);                /* a length of 0 */
    CHECK(run(50) > 0);
    CHECK(count_calls("open") + count_calls("create") == 0);

    reset();
    put_dir(DIR);
    pack_raw(DIR, f1, 1, 0, NBPL_FILES_MAX + 1);
    CHECK(run(50) > 0);
    CHECK(count_calls("open") + count_calls("create") == 0);

    reset();
    put_dir(DIR);
    pack(DIR, f1, 2, 0);
    le32(nbb.hdr + NBPL_H_FILES, (uint32_t)(data_at[1] + 9 - part_at));   /* the part ends inside the second */
    CHECK(run(200) > 0);
    CHECK(holds(DIRSL "GOOD.nxb", 10, 6));
    CHECK(!any_call_names("MORE"));
    CHECK(nbf_copied() == 1);

    reset();
    put_dir(DIR);
    pack(DIR, f1, 2, 0);
    o = ffind("C:/DEV/OWN.NEX");
    le32(files[o].d + data_at[1] - 8, NBPL_FILE_MAX + 1);   /* the second says more than NBPL_FILE_MAX */
    CHECK(run(200) > 0);
    CHECK(holds(DIRSL "GOOD.nxb", 10, 6));
    CHECK(!any_call_names("MORE"));
}

static void test_open_error_skips(void)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 70, 1 }, { "TWO.nxb", 60, 2 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    fail_open_name = DIRSL "ONE TUNE.nxb";
    fail_open_code = 7;                 /* not ESX_ENOENT: the file is not known to be missing */
    CHECK(run(200) > 0);
    CHECK(find_call("create " DIRSL "ONE TUNE", 0) < 0);
    CHECK(ffind(DIRSL "ONE TUNE.nxb") < 0);
    CHECK(holds(DIRSL "TWO.nxb", 60, 2));
    CHECK(nbf_copied() == 1);
}

static void test_rename_fails(void)
{
    tfile_t f[1] = { { "ONE TUNE.nxb", 700, 1 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 1, 0);
    fail_rename = 1;
    CHECK(run(200) > 0);
    CHECK(ffind(DIRSL "ONE TUNE.nxb") < 0);
    CHECK(ffind(TMP) < 0);
    CHECK(nbf_copied() == 0);
    CHECK(open_handles() == 0);
}

/* the close of the temporary file fails (its last bytes not on the card): removed, never renamed; the next file goes
 * on */
static void test_close_fails(void)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 700, 1 }, { "TWO.nxb", 60, 2 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    fail_close = 1;
    CHECK(run(200) > 0);
    CHECK(count_calls("rename") == 0);
    CHECK(count_calls("unlink " TMP) == 2);
    CHECK(find_call("close", 0) < find_call("unlink", 0));
    CHECK(ffind(TMP) < 0);
    CHECK(ffind(DIRSL "ONE TUNE.nxb") < 0);
    CHECK(ffind(DIRSL "TWO.nxb") < 0);
    CHECK(nbf_copied() == 0);
    CHECK(open_handles() == 0);
}

static void test_create_fails(void)
{
    tfile_t f[2] = { { "ONE TUNE.nxb", 70, 1 }, { "TWO.nxb", 60, 2 } };

    reset();
    put_dir(DIR);
    pack(DIR, f, 2, 0);
    fail_create = 1;
    CHECK(run(200) > 0);
    CHECK(count_calls("create") == 2);  /* each file tried, nothing written */
    CHECK(count_calls("write") == 0);
    CHECK(nbf_copied() == 0);
    CHECK(open_handles() == 0);
}

/* the CRC of nbfiles.c is crc32.h CRC-32 */
static void test_crc_is_crc32(void)
{
    static uint8_t d[3000];
    uint32_t a, b;
    int i;

    for (i = 0; i < (int)sizeof d; i++)
        d[i] = (uint8_t)(rand() & 0xFF);
    a = crc32_update(CRC32_INIT, d, sizeof d);
    b = nbf_crc(nbf_crc(CRC32_INIT, d, 1000), d + 1000, 2000);
    CHECK(a == b);
}

int main(void)
{
    RUN(test_none);
    RUN(test_short_read_done);
    RUN(test_copy_one);
    RUN(test_exists_untouched);
    RUN(test_folder_made);
    RUN(test_folder_made_enotdir);
    RUN(test_write_fails);
    RUN(test_crc_mismatch);
    RUN(test_stale_tmp);
    RUN(test_two_files);
    RUN(test_bad_names_skipped);
    RUN(test_name_without_nul_skipped);
    RUN(test_bad_folder_done);
    RUN(test_bad_lengths_done);
    RUN(test_open_error_skips);
    RUN(test_rename_fails);
    RUN(test_close_fails);
    RUN(test_create_fails);
    RUN(test_crc_is_crc32);
    T_DONE();
}
