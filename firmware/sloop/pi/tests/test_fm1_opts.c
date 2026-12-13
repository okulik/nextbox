/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP engine's options through nb_parse_args: --preset ENGINE:N, attach mode only; --demo. Its hooks: the
 * firmware id, the command and state hooks, init on a new project. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "t.h"
#include "fresh.h"
#include "capture.h"
#include "parse.h"
#include "sloop_core.h"
#include "sloop_engine_cmd.h"
#include "sloop_state.h"
#include "nb_release.h"

extern const engine_t fm1_engine;
static const engine_t *const engines[] = { &fm1_engine, NULL };

static nb_opts_t g_o;
static int parse(const char *args) { return parse_with(engines, args, &g_o); }

static void test_preset_ok(void)
{
    CHECK(parse("--preset ANALOG:17") == 0);
    CHECK(g_o.eng == &fm1_engine);
    CHECK(!strcmp(fm1_engine.describe(), "track 0 ANALOG:17"));
}

static uint64_t default_describe(void)
{
    return parse("") == 0 && !strcmp(fm1_engine.describe(), "track 0 default sound");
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

/* the engine name (--engine fm1, nextboxd-fm1) and the firmware id are fm1, the id the app has (NB_FWID, module.mk) */
static void test_engine_is_fm1(void)
{
    CHECK(fm1_engine.name && !strcmp(fm1_engine.name, "fm1"));
    CHECK(fm1_engine.fwid && !strcmp(fm1_engine.fwid, "fm1"));
    CHECK(!strcmp(fm1_engine.fwid, NB_FWID));
}

static void test_hooks(void)
{
    CHECK(fm1_engine.command == sloop_command);
    CHECK(fm1_engine.state == sloop_state);
}

/* init: a new project with the bank map built (track 1 RHODES, 90 BPM), and --preset applies after it */
static uint64_t init_new_project(void)
{
    uint8_t s[SLS_LEN], ver = 0;
    uint32_t e = 0, p = 0;
    if (parse("--preset ANALOG:17") != 0 || fm1_engine.init() != 0 || fm1_engine.attach_setup() != 0) return 0;
    if (fm1_engine.state(s, SLS_LEN, &ver) != SLS_LEN || ver != SLS_VER) return 0;
    uint16_t t1 = (uint16_t)(s[SLS_TRK(1) + SLS_T_SOUND] | s[SLS_TRK(1) + SLS_T_SOUND + 1] << 8);
    return s[SLS_BPM] == 90 && s[SLS_BPM + 1] == 0 && sloop_bank_resolve(t1, &e, &p) == 0 &&
           !strcmp(core_preset_name(e, p), "RHODES") && core_track_has_preset(0, core_engine_id("ANALOG"), 17);
}
static void test_init_new_project(void) { CHECK(in_fresh_process(init_new_project) == 1); }

/* --demo: the new project releases every track at the first tick; the demo init takes that before its chord */
static uint64_t demo_chord_kept(void)
{
    stats_t st;
    memset(&st, 0, sizeof st);
    return parse("--demo") == 0 && fm1_engine.init() == 0 && fm1_engine.demo_init(&st) == 0 &&
           core_panic_req() == 0;
}
static void test_demo_chord_kept(void) { CHECK(in_fresh_process(demo_chord_kept) == 1); }

int main(void)
{
    /* first: their forked children must inherit a process in which no --preset was ever parsed */
    RUN(test_default_describe);
    RUN(test_demo_ok);
    RUN(test_demo_chord_kept);
    RUN(test_init_new_project);
    RUN(test_preset_ok);
    RUN(test_preset_bad);
    RUN(test_preset_with_demo);
    RUN(test_engine_is_fm1);
    RUN(test_hooks);
    T_DONE();
}
