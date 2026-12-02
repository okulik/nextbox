/* SPDX-License-Identifier: GPL-3.0-only */
/* nb_parse_args: the daemon's own options, --engine, an engine's options and the checks, with testeng. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "t.h"
#include "capture.h"
#include "../src/nbopts.h"

extern const engine_t testeng_engine;
extern int testeng_level;                       /* testeng.c */

static const engine_t *const engines[] = { &testeng_engine, NULL };

/* other: a second engine for the --engine tests; it knows no options */
static int other_init(void) { return 0; }
static void other_render(int16_t *out) { (void)out; }
static void other_note(uint32_t k, uint32_t note, uint32_t on) { (void)k; (void)note; (void)on; }
static void other_panic(void) { }
static int other_check(int demo) { (void)demo; return 0; }
static const engine_t other_engine = {
    .name = "other", .rate = 44100, .block_frames = 32, .init = other_init, .render = other_render,
    .note = other_note, .panic = other_panic, .check_options = other_check,
};
static const engine_t *const two_engines[] = { &other_engine, &testeng_engine, NULL };

/* parse "a b c" (split on spaces) with `table`; the args are copied, so each call gets a fresh argv */
static char g_buf[512];
static nb_opts_t g_o;
static int parse_with(const engine_t *const *table, const char *args)
{
    static char *argv[32];
    int argc = 0;
    argv[argc++] = "sloopd";
    snprintf(g_buf, sizeof g_buf, "%s", args);
    for (char *p = strtok(g_buf, " "); p && argc < 31; p = strtok(NULL, " ")) argv[argc++] = p;
    argv[argc] = NULL;
    memset(&g_o, 0, sizeof g_o);
    return nb_parse_args(argc, argv, table, &g_o);
}
static int parse(const char *args) { return parse_with(engines, args); }

/* parse, capturing stderr (or stdout) into *text */
static int parse_cap(int fd, const char *args, const char **text)
{
    cap_begin(fd);
    int r = parse(args);
    *text = cap_end();
    return r;
}

static void test_defaults(void)
{
    CHECK(parse("") == 0);
    CHECK(!strcmp(g_o.dev, "hw:0"));
    CHECK(!strcmp(g_o.link, "spi"));
    CHECK(!strcmp(g_o.sock, NB_STATS_SOCK));
    CHECK(g_o.period == 64);
    CHECK(g_o.periods == 4);
    CHECK(g_o.seconds == 0);
    CHECK(g_o.spi_hz == 2000000);
    CHECK(g_o.demo == 0);
    CHECK(g_o.eng == &testeng_engine);
}

static void test_daemon_options(void)
{
    CHECK(parse("--period 128 --periods 3 --device null --sock /tmp/s --seconds 5 --link loopback "
                "--spi-hz 1000000") == 0);
    CHECK(g_o.period == 128);
    CHECK(g_o.periods == 3);
    CHECK(!strcmp(g_o.dev, "null"));
    CHECK(!strcmp(g_o.sock, "/tmp/s"));
    CHECK(g_o.seconds == 5);
    CHECK(!strcmp(g_o.link, "loopback"));
    CHECK(g_o.spi_hz == 1000000);
}

static void test_engine_option(void)
{
    testeng_level = 0;
    CHECK(parse("--level 7") == 0);
    CHECK(testeng_level == 7);
}

static void test_engine_resolved_first(void)
{
    testeng_level = 0;
    CHECK(parse("--level 3 --engine testeng") == 0);
    CHECK(testeng_level == 3);
    CHECK(g_o.eng == &testeng_engine);
}

static void test_engine_twice_last_wins(void)
{
    CHECK(parse_with(two_engines, "") == 0);
    CHECK(g_o.eng == &other_engine);             /* [0] is the default */
    CHECK(parse_with(two_engines, "--engine other --engine testeng") == 0);
    CHECK(g_o.eng == &testeng_engine);
}

static void test_unknown_engine(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--engine nosuch", &err) == 2);
    CHECK(strstr(err, "nosuch") != NULL);
    CHECK(strstr(err, "testeng") != NULL);
}

static void test_unknown_option(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--bogus", &err) == 2);
    CHECK(strstr(err, "bad argument '--bogus'") != NULL);
}

static void test_bad_engine_value(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--level 300", &err) == 2);
    CHECK(strstr(err, "--level") != NULL);       /* testeng says why */
}

static void test_demo_without_demo_load(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--demo", &err) == 2);
    CHECK(strstr(err, "has no demo") != NULL);
}

static void test_period_rules(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--period 48", &err) == 2);   /* not a multiple of 32 */
    CHECK(strstr(err, "--period must be a multiple of 32, --periods at least 2") != NULL);
    CHECK(parse_cap(STDERR_FILENO, "--periods 1", &err) == 2);
    CHECK(parse_cap(STDERR_FILENO, "--link usb", &err) == 2);
    CHECK(strstr(err, "--link must be spi or loopback") != NULL);
    CHECK(parse_cap(STDERR_FILENO, "--spi-hz 0", &err) == 2);
    CHECK(strstr(err, "--spi-hz must be > 0") != NULL);
}

static void test_spi_warning(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--spi-hz 4000000", &err) == 0);
    CHECK(strstr(err, "corrupts SPI reads above 2000000") != NULL);
}

static void test_version(void)
{
    const char *out;
    CHECK(parse_cap(STDOUT_FILENO, "--version", &out) == 1);
    CHECK(!strcmp(out, "sloopd " SLOOPD_VERSION "\n"));
}

static void test_help(void)
{
    const char *out;
    CHECK(parse_cap(STDOUT_FILENO, "--help", &out) == 1);
    CHECK(strstr(out, "--period") != NULL);
    CHECK(strstr(out, "--level") != NULL);
}

int main(void)
{
    RUN(test_defaults);
    RUN(test_daemon_options);
    RUN(test_engine_option);
    RUN(test_engine_resolved_first);
    RUN(test_engine_twice_last_wins);
    RUN(test_unknown_engine);
    RUN(test_unknown_option);
    RUN(test_bad_engine_value);
    RUN(test_demo_without_demo_load);
    RUN(test_period_rules);
    RUN(test_spi_warning);
    RUN(test_version);
    RUN(test_help);
    T_DONE();
}
