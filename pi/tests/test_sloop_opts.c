/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP engine's options through nb_parse_args: --preset ENGINE:N, attach mode only; --demo. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "t.h"
#include "fresh.h"
#include "capture.h"
#include "../src/nbopts.h"

extern const engine_t sloop_engine;
static const engine_t *const engines[] = { &sloop_engine, NULL };

static char g_buf[512];
static nb_opts_t g_o;
static int parse(const char *args)          /* "a b c", split on spaces, as a fresh argv */
{
    static char *argv[32];
    int argc = 0;
    argv[argc++] = "sloopd";
    snprintf(g_buf, sizeof g_buf, "%s", args);
    for (char *p = strtok(g_buf, " "); p && argc < 31; p = strtok(NULL, " ")) argv[argc++] = p;
    argv[argc] = NULL;
    memset(&g_o, 0, sizeof g_o);
    return nb_parse_args(argc, argv, engines, &g_o);
}

static void test_preset_ok(void)
{
    CHECK(parse("--preset ANALOG:17") == 0);
    CHECK(g_o.eng == &sloop_engine);
    CHECK(!strcmp(sloop_engine.describe(), "track 0 ANALOG:17"));
}

static uint64_t default_describe(void)
{
    return parse("") == 0 && !strcmp(sloop_engine.describe(), "track 0 default sound");
}
static void test_default_describe(void)
{
    CHECK(in_fresh_process(default_describe) == 1);
}

static void test_preset_bad(void)
{
    cap_begin(STDERR_FILENO);
    int r = parse("--preset NOPE:1");
    const char *err = cap_end();
    CHECK(r == 2);
    CHECK(strstr(err, "--preset takes ENGINE:N") != NULL);
}

static void test_preset_with_demo(void)
{
    cap_begin(STDERR_FILENO);
    int r = parse("--demo --preset ANALOG:17");
    const char *err = cap_end();
    CHECK(r == 2);
    CHECK(strstr(err, "--preset takes ENGINE:N") != NULL);
}

static uint64_t demo_ok(void) { return parse("--demo") == 0 && g_o.demo == 1; }
static void test_demo_ok(void)
{
    CHECK(in_fresh_process(demo_ok) == 1);
}

int main(void)
{
    /* first: their forked children must inherit a process in which no --preset was ever parsed */
    RUN(test_default_describe);
    RUN(test_demo_ok);
    RUN(test_preset_ok);
    RUN(test_preset_bad);
    RUN(test_preset_with_demo);
    T_DONE();
}
