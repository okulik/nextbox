/* SPDX-License-Identifier: MIT */
#include <string.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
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
    stats_block(&s, 5000);                       /* a poisoned first sample must wash out */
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
    CHECK(strstr(buf, " attached=0 page=-1") != NULL);
    CHECK(buf[n - 1] == '\n');
}
static void format_shows_attach(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    s.attached = 1; s.page = 221;
    char buf[512]; stats_format(&s, buf, sizeof buf);
    CHECK(strstr(buf, " attached=1 page=221 ") != NULL);
}
static void format_ends_with_mailbox_v2_counters(void)   /* appended: older readers keep their fields */
{
    stats_t s; memset(&s, 0, sizeof s);
    s.link_errors = 9; s.bad = 1; s.cmds = 22; s.state_writes = 333;
    char buf[512]; stats_format(&s, buf, sizeof buf);
    CHECK(strstr(buf, " link_errors=9 attached=0 page=-1 bad=1 cmds=22 state_writes=333 ") != NULL);
}
static void format_ends_with_k2s_and_slot_writes(void)   /* tools/smoke.py reads key=int pairs */
{
    stats_t s; memset(&s, 0, sizeof s);
    s.state_writes = 333; s.k2s_us_max = 41234; s.k2s_us_avg = 17000; s.slot_writes = 80;
    char buf[512]; int n = stats_format(&s, buf, sizeof buf);
    CHECK(n > 0 && buf[n - 1] == '\n');
    CHECK(strstr(buf, " state_writes=333 k2s_us_max=41234 k2s_us_avg=17000 slot_writes=80\n") != NULL);
}
static void k2s_tracks_max_and_avg(void)
{
    stats_t s; memset(&s, 0, sizeof s);
    stats_k2s(&s, 30000); stats_k2s(&s, 50000);
    CHECK(s.k2s_us_max == 50000);
    CHECK(s.k2s_us_avg > 30000 && s.k2s_us_avg < 31000);   /* the first sample is the avg, then 1/64 steps */
    for (int i = 0; i < 1000; i++) stats_k2s(&s, 10000);
    CHECK(s.k2s_us_avg >= 9990 && s.k2s_us_avg <= 10010);
    CHECK(s.k2s_us_max == 50000);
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
static void serve_survives_early_close(void)   /* a client closing before the reply must not kill us */
{
    static stats_t s;
    const char *path = "/tmp/nextboxd_test_stats.sock";
    CHECK(stats_serve(path, &s) == 0);
    for (int i = 0; i < 50; i++) {
        struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; strcpy(a.sun_path, path);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) {
            struct linger l = { 1, 0 }; setsockopt(fd, SOL_SOCKET, SO_LINGER, &l, sizeof l);
        }
        close(fd);
    }
    usleep(100000);
    /* still alive and serving */
    struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; strcpy(a.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(connect(fd, (struct sockaddr *)&a, sizeof a) == 0);
    char b[512]; ssize_t n = read(fd, b, sizeof b - 1); close(fd);
    CHECK(n > 0);
    unlink(path);
}
int main(void)
{
    RUN(max_tracks_worst); RUN(avg_converges); RUN(format_has_keys); RUN(format_shows_attach); RUN(format_ends_with_mailbox_v2_counters); RUN(format_ends_with_k2s_and_slot_writes); RUN(k2s_tracks_max_and_avg); RUN(format_truncates_safely); RUN(period_tracks_max_and_avg); RUN(serve_survives_early_close);
    T_DONE();
}
