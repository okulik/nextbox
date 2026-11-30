/* SPDX-License-Identifier: GPL-3.0-only */
#include <string.h>
#include "t.h"
#include "../src/stats.h"

static void max_tracks_worst(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    stats_block(&s, 100); stats_block(&s, 900); stats_block(&s, 200);
    CHECK(s.render_ns_max == 900);
    CHECK(s.blocks == 3);
}
static void avg_converges(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    for (int i = 0; i < 1000; i++) stats_block(&s, 500);
    CHECK(s.render_ns_avg >= 490 && s.render_ns_avg <= 510);
}
static void format_has_keys(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    stats_block(&s, 1234);
    char buf[512];
    int n = stats_format(&s, buf, sizeof buf);
    CHECK(n > 0 && n < (int)sizeof buf);
    CHECK(strstr(buf, "blocks=1") != NULL);
    CHECK(strstr(buf, "xruns=0") != NULL);
    CHECK(strstr(buf, "render_ns_max=1234") != NULL);
    CHECK(buf[n - 1] == '\n');
}
static void format_truncates_safely(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    char buf[8];
    int n = stats_format(&s, buf, sizeof buf);
    CHECK(n < (int)sizeof buf);
    CHECK(strlen(buf) < sizeof buf);
}
static void period_tracks_max_and_avg(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    stats_period(&s, 1000000); stats_period(&s, 2500000); stats_period(&s, 1000000);
    CHECK(s.period_ns_max == 2500000);
    for (int i = 0; i < 1000; i++) stats_period(&s, 1000000);
    CHECK(s.period_ns_avg >= 990000 && s.period_ns_avg <= 1010000);
    char buf[512]; stats_format(&s, buf, sizeof buf);
    CHECK(strstr(buf, "period_ns_max=2500000") != NULL);
    CHECK(strstr(buf, "period_ns_avg=") != NULL);
}
int main(void)
{
    RUN(max_tracks_worst); RUN(avg_converges); RUN(format_has_keys); RUN(format_truncates_safely); RUN(period_tracks_max_and_avg);
    T_DONE();
}
