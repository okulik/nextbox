/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of shot_draw (shot_draw.h): the shot list (SHOTS_TSV) and its steps, and the TRACKS shot drawn by the
 * app with House One from the core (SHOT_CORE_BIN --serve SONG_NXB SHOT_BLOCKS, from the dump SHOT_DUMP_FILE). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "t.h"
#include "scr_host.h"
#include "shot_draw.h"

#if !defined(SHOTS_TSV) || !defined(SHOT_DUMP_FILE) || !defined(SHOT_CORE_BIN) || !defined(SONG_NXB) || \
    !defined(SHOT_BLOCKS)
#error "SHOTS_TSV, SHOT_DUMP_FILE, SHOT_CORE_BIN, SONG_NXB and SHOT_BLOCKS (module.mk)"
#endif
#define STR_(x) #x
#define STR(x) STR_(x)

static shot_t list[SHOT_MAX];
static int n;

static void test_list_loads(void)
{
    n = shot_load(SHOTS_TSV, list, SHOT_MAX);
    CHECK(n > 0);
}

/* Every name is [a-z0-9-]+ and no two are the same */
static void test_names(void)
{
    int i, j;

    for (i = 0; i < n; i++) {
        CHECK(list[i].name[0] != 0);
        CHECK(strspn(list[i].name, "abcdefghijklmnopqrstuvwxyz0123456789-") == strlen(list[i].name));
        for (j = 0; j < i; j++)
            CHECK(strcmp(list[i].name, list[j].name) != 0);
    }
}

static void test_captions(void)
{
    int i;

    for (i = 0; i < n; i++)
        CHECK(list[i].caption[0] != 0);
}

/* A key keys.h does not name: the step, as written, and the shot fails on it */
static void test_unknown_key(void)
{
    static const shot_t bad = { "bad", "A key that is none", "SS+KC_F KC_NOPE KC_SPACE" };
    const char *e;
    FILE *f;
    char path[] = "/tmp/test_shots_XXXXXX";
    int fd, st = 0;
    pid_t p;

    CHECK(shot_check("KC_SPACE SS+KC_F CS+KC_P @frames:3 @down:KC_DELETE @up:KC_DELETE @enter:song") == 0);
    e = shot_check(bad.script);
    CHECK(e && !strcmp(e, "KC_NOPE"));
    e = shot_check("CS+KC_P SS+KC_ZZ");
    CHECK(e && !strcmp(e, "SS+KC_ZZ"));
    e = shot_check("@frames:0");
    CHECK(e && !strcmp(e, "@frames:0"));
    e = shot_check("@enter:nowhere");
    CHECK(e && !strcmp(e, "@enter:nowhere"));
    e = shot_check("KC_SPACE @launch:start");      /* first only */
    CHECK(e && !strcmp(e, "@launch:start"));
    fd = mkstemp(path);
    f = fd >= 0 ? fdopen(fd, "w") : 0;
    CHECK(f != 0);
    if (!f)
        return;
    fprintf(f, "bad\tA key that is none\tSS+KC_F KC_NOPE KC_SPACE\n");
    fclose(f);
    CHECK(shot_load(path, list + n, 1) == -1);
    unlink(path);
    fflush(stdout);
    p = fork();
    if (p == 0)
        _exit(shot_run(&bad) == -1 ? 0 : 1);
    CHECK(p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

/* shot_load of the lines text from a file: its result */
static int load_text(const char *text)
{
    static shot_t s[4];
    char path[] = "/tmp/test_shots_XXXXXX";
    int fd = mkstemp(path), r;
    FILE *f = fd >= 0 ? fdopen(fd, "w") : 0;

    if (!f)
        return -2;
    fputs(text, f);
    fclose(f);
    r = shot_load(path, s, 4);
    unlink(path);
    return r;
}

/* A list with a name twice, a name not [a-z0-9-]+, an empty caption or not three fields is refused */
static void test_bad_lists(void)
{
    CHECK(load_text("a\tA\t\nb-2\tB\tKC_SPACE\n") == 2);
    CHECK(load_text("a\tA\t\nb\tB\t\na\tC\t\n") == -1);
    CHECK(load_text("Bad\tA\t\n") == -1);
    CHECK(load_text("a_b\tA\t\n") == -1);
    CHECK(load_text("a b\tA\t\n") == -1);
    CHECK(load_text("\tA\t\n") == -1);
    CHECK(load_text("a\t\t\n") == -1);
    CHECK(load_text("a\tA\n") == -1);
    CHECK(load_text("a\tA\tKC_SPACE\tx\n") == -1);
}

/* Row y as text (host_row), with the glyphs the app drew into tiles (scr_glyph_art, scr_glyph_big: host_glyph) as
 * their character, once a glyph: the top left and top right tiles of a big one (tile t, then t + 1) are one */
static const char *text_row(uint8_t y)
{
    static char b[SCR_W + 1];
    uint8_t x, t, n = 0;

    for (x = 0; x < SCR_W; x++) {
        t = host_ch[y][x];
        if (t < TL_FIRST) {
            b[n++] = (char)(t + 32);
        } else if (host_glyph[t]) {
            b[n++] = (char)host_glyph[t];
            if (x + 1 < SCR_W && host_ch[y][x + 1] == t + 1 && host_glyph[t + 1] == host_glyph[t])
                x++;
        } else {
            b[n++] = HOST_ART;
        }
    }
    b[n] = 0;
    return b;
}

/* The TRACKS shot shows House One as the core plays it: its tempo, 122 (in the big digits of the header) */
static void test_tracks_shows_song(void)
{
    int i, y, found = 0;

    CHECK(shot_begin(SHOT_DUMP_FILE, SHOT_CORE_BIN, SONG_NXB, STR(SHOT_BLOCKS)) == 0);
    for (i = 0; i < n && strcmp(list[i].name, "tracks"); i++)
        ;
    CHECK(i < n);
    if (i == n)
        return;
    CHECK(shot_run(&list[i]) == 0);
    for (y = 0; y < SCR_H; y++)
        found |= strstr(text_row((uint8_t)y), "122") != 0;
    CHECK(found);
}

int main(void)
{
    RUN(test_list_loads);
    RUN(test_names);
    RUN(test_captions);
    RUN(test_unknown_key);
    RUN(test_bad_lists);
    RUN(test_tracks_shows_song);
    T_DONE();
}
