/* SPDX-License-Identifier: MIT */
/* nb_parse_args: the daemon's own options, --engine, an engine's options and the checks, with testeng. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "t.h"
#include "capture.h"
#include "parse.h"
#include "../src/audio.h"

extern const engine_t testeng_engine;
extern const engine_t testdemo_engine;
extern int testeng_level;                       /* testeng.c */

static const engine_t *const engines[] = { &testeng_engine, NULL };

/* other: a second engine for the --engine tests; it knows no options and has no demo load */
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

/* halfdemo: demo_init without demo_tick, which is no demo load */
static int halfdemo_init(stats_t *st) { (void)st; return 0; }
static const engine_t halfdemo_engine = {
    .name = "halfdemo", .rate = 44100, .block_frames = 32, .init = other_init, .render = other_render,
    .note = other_note, .panic = other_panic, .demo_init = halfdemo_init,
};
static const engine_t *const halfdemo_engines[] = { &halfdemo_engine, NULL };

/* The default output: the Mac's default device on macOS (Core Audio), AUDIO_DEV_AUTO elsewhere (the Pi: a USB
 * sound card when one is present, else the I2S). */
#ifdef __APPLE__
#define DEV_DEFAULT "default"
#else
#define DEV_DEFAULT AUDIO_DEV_AUTO
#endif

static nb_opts_t g_o;
static int parse(const char *args) { return parse_with(engines, args, &g_o); }

/* parse with `table`, capturing stderr (or stdout) into *text */
static int parse_cap_with(const engine_t *const *table, int fd, const char *args, const char **text)
{
    cap_begin(fd);
    int r = parse_with(table, args, &g_o);
    *text = cap_end();
    return r;
}
static int parse_cap(int fd, const char *args, const char **text) { return parse_cap_with(engines, fd, args, text); }

static void test_defaults(void)
{
    CHECK(parse("") == 0);
    CHECK(!strcmp(g_o.dev, DEV_DEFAULT));
    CHECK(!strcmp(g_o.link, "spi"));
    CHECK(!strcmp(g_o.sock, NB_STATS_SOCK));
    CHECK(!strcmp(g_o.dzrp, "127.0.0.1:11000"));
    CHECK(!strcmp(g_o.spilock, "/run/nextspi.lock"));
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

static void test_dzrp_options(void)
{
    const char *err;
    CHECK(parse("--link dzrp") == 0);
    CHECK(!strcmp(g_o.link, "dzrp"));
    CHECK(parse("--link dzrp --dzrp 10.0.0.1:12000 --spilock /tmp/x") == 0);
    CHECK(!strcmp(g_o.dzrp, "10.0.0.1:12000"));
    CHECK(!strcmp(g_o.spilock, "/tmp/x"));
    CHECK(parse_cap(STDERR_FILENO, "--dzrp x", &err) == 2);
    CHECK(strstr(err, "--dzrp must be HOST:PORT") != NULL);
    char longh[96];
    memset(longh, 'h', 64); strcpy(longh + 64, ":11000");
    char args[128];
    snprintf(args, sizeof args, "--dzrp %s", longh);
    CHECK(parse_cap(STDERR_FILENO, args, &err) == 2);          /* a 64-character host does not fit */
    snprintf(args, sizeof args, "--dzrp %s", longh + 1);
    CHECK(parse(args) == 0);                                   /* 63 does */
    CHECK(parse_cap(STDERR_FILENO, "--dzrp h:0", &err) == 2);
    CHECK(parse_cap(STDERR_FILENO, "--dzrp h:70000", &err) == 2);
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
    /* the default, other, knows no --level: it must reach testeng, named after it */
    testeng_level = 0;
    CHECK(parse_with(two_engines, "--level 3 --engine testeng", &g_o) == 0);
    CHECK(testeng_level == 3);
    CHECK(g_o.eng == &testeng_engine);
}

static void test_engine_twice_last_wins(void)
{
    CHECK(parse_with(two_engines, "", &g_o) == 0);
    CHECK(g_o.eng == &other_engine);             /* [0] is the default */
    CHECK(parse_with(two_engines, "--engine other --engine testeng", &g_o) == 0);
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

static void test_demo_needs_init_and_tick(void)
{
    const char *err;
    CHECK(parse_cap_with(halfdemo_engines, STDERR_FILENO, "--demo", &err) == 2);
    CHECK(strstr(err, "has no demo") != NULL);
    CHECK(parse_with(halfdemo_engines, "", &g_o) == 0);      /* attach mode is fine without a demo */
}

static void test_attach_demo_with_demo_refused(void)
{
    static const engine_t *const demo_engines[] = { &testdemo_engine, NULL };
    const char *err;
    CHECK(parse_cap_with(demo_engines, STDERR_FILENO, "--demo --attach-demo", &err) == 2);
    CHECK(strstr(err, "--attach-demo") != NULL && strstr(err, "--demo") != NULL);
    CHECK(parse_with(demo_engines, "--attach-demo", &g_o) == 0);
    CHECK(g_o.attach_demo == 1 && g_o.demo == 0);
    CHECK(parse_with(demo_engines, "", &g_o) == 0);
    CHECK(g_o.attach_demo == 0);
}

static void test_attach_demo_needs_demo_pair(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--attach-demo", &err) == 2);          /* testeng has no demo load */
    CHECK(strstr(err, "has no demo") != NULL);
    CHECK(parse_cap_with(halfdemo_engines, STDERR_FILENO, "--attach-demo", &err) == 2);
}

static void test_period_rules(void)
{
    const char *err;
    CHECK(parse_cap(STDERR_FILENO, "--period 48", &err) == 2);   /* not a multiple of 32 */
    CHECK(strstr(err, "--period must be a multiple of 32, --periods at least 2") != NULL);
    CHECK(parse_cap(STDERR_FILENO, "--periods 1", &err) == 2);
    CHECK(parse_cap(STDERR_FILENO, "--link usb", &err) == 2);
    CHECK(strstr(err, "--link must be spi, dzrp or loopback") != NULL);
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
    CHECK(!strcmp(out, "nextboxd " NEXTBOXD_VERSION "\n"));
}

static void test_lock_option_and_default(void)
{
    CHECK(parse("") == 0);
    CHECK(!strcmp(g_o.lock, NB_LOCK_PATH));
    CHECK(!strcmp(NB_LOCK_PATH, "/run/nextboxd.lock"));
    CHECK(parse("--lock /tmp/x.lock") == 0);
    CHECK(!strcmp(g_o.lock, "/tmp/x.lock"));
    CHECK(parse("--lock") == 2);
    const char *out;
    CHECK(parse_cap(STDOUT_FILENO, "--help", &out) == 1);
    CHECK(strstr(out, "--lock PATH") != NULL);
    CHECK(strstr(out, NB_LOCK_PATH) != NULL);
}

static void test_help(void)
{
    const char *out;
    CHECK(parse_cap(STDOUT_FILENO, "--help", &out) == 1);
    CHECK(strstr(out, "--period") != NULL);
    CHECK(strstr(out, "--level") != NULL);
#ifdef __APPLE__
    CHECK(strstr(out, "default (the Mac's output)") != NULL);
#else
    CHECK(strstr(out, "(default " DEV_DEFAULT ")") != NULL);
    CHECK(strstr(out, "USB sound card") != NULL);
#endif
}

int main(void)
{
    RUN(test_defaults);
    RUN(test_daemon_options);
    RUN(test_dzrp_options);
    RUN(test_engine_option);
    RUN(test_engine_resolved_first);
    RUN(test_engine_twice_last_wins);
    RUN(test_unknown_engine);
    RUN(test_unknown_option);
    RUN(test_bad_engine_value);
    RUN(test_demo_without_demo_load);
    RUN(test_demo_needs_init_and_tick);
    RUN(test_attach_demo_with_demo_refused);
    RUN(test_attach_demo_needs_demo_pair);
    RUN(test_period_rules);
    RUN(test_spi_warning);
    RUN(test_version);
    RUN(test_lock_option_and_default);
    RUN(test_help);
    T_DONE();
}
