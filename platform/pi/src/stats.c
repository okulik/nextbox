/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <signal.h>
#include "stats.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   /* macOS: SIGPIPE is ignored in stats_serve instead */
#endif

/* EWMA step 1/64 that rounds away from zero, so the average reaches the input instead of stalling up to 63 off */
static uint32_t ewma64(uint32_t avg, uint32_t x)
{
    int64_t diff = (int64_t)x - (int64_t)avg;
    int64_t step = diff >= 0 ? (diff + 63) / 64 : -((-diff + 63) / 64);
    return (uint32_t)((int64_t)avg + step);
}

void stats_block(stats_t *s, uint32_t render_ns)
{
    if (s->blocks == 0) s->render_ns_avg = render_ns;
    else s->render_ns_avg = ewma64(s->render_ns_avg, render_ns);
    if (render_ns > s->render_ns_max) s->render_ns_max = render_ns;
    s->blocks++;
}

void stats_period(stats_t *s, uint32_t render_ns)
{
    if (s->period_ns_avg == 0) s->period_ns_avg = render_ns;
    else s->period_ns_avg = ewma64(s->period_ns_avg, render_ns);
    if (render_ns > s->period_ns_max) s->period_ns_max = render_ns;
}

void stats_k2s(stats_t *s, uint32_t us)
{
    if (s->k2s_us_avg == 0) s->k2s_us_avg = us;
    else s->k2s_us_avg = ewma64(s->k2s_us_avg, us);
    if (us > s->k2s_us_max) s->k2s_us_max = us;
}

int stats_format(const stats_t *s, char *buf, size_t n)
{
    int r = snprintf(buf, n,
        "blocks=%llu xruns=%llu events=%llu ev_dropped=%llu render_ns_avg=%u render_ns_max=%u "
        "period_ns_avg=%u period_ns_max=%u poll_us_max=%u spi_us_max=%u key_to_dac_us_max=%u link_errors=%u "
        "attached=%u page=%d bad=%u cmds=%u state_writes=%u k2s_us_max=%u k2s_us_avg=%u slot_writes=%u\n",
        (unsigned long long)s->blocks, (unsigned long long)s->xruns,
        (unsigned long long)s->events, (unsigned long long)s->ev_dropped,
        s->render_ns_avg, s->render_ns_max, s->period_ns_avg, s->period_ns_max, s->poll_us_max, s->spi_us_max, s->key_to_dac_us_max, s->link_errors,
        s->attached, s->attached ? (int)s->page : -1, s->bad, s->cmds, s->state_writes,
        s->k2s_us_max, s->k2s_us_avg, s->slot_writes);
    if (r >= 0 && (size_t)r >= n) r = n ? (int)n - 1 : 0;
    return r;
}

typedef struct { int fd; const stats_t *s; } serve_t;

static void *serve_main(void *arg)
{
    serve_t *sv = arg;
    for (;;) {
        int c = accept(sv->fd, NULL, NULL);
        if (c < 0) {
            if (errno == EBADF || errno == EINVAL) break;
            if (errno == EMFILE || errno == ENFILE || errno == ENOBUFS || errno == ENOMEM) usleep(100000);
            continue;                       /* EINTR, ECONNABORTED, ... */
        }
        char buf[512];
        stats_t snap = *sv->s;       /* a plain copy: counters are written by the audio thread */
        int n = stats_format(&snap, buf, sizeof buf);
        if (n > 0) { ssize_t w = send(c, buf, (size_t)n, MSG_NOSIGNAL); (void)w; }
        close(c);
    }
    return NULL;
}

int stats_serve(const char *sock_path, const stats_t *s)
{
    static serve_t sv;
    signal(SIGPIPE, SIG_IGN);   /* a client that disconnects early must never kill the daemon */
    struct sockaddr_un a;
    if (strlen(sock_path) >= sizeof a.sun_path) { errno = ENAMETOOLONG; return -1; }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path, sock_path);
    unlink(sock_path);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, 4) < 0) { close(fd); return -1; }
    sv.fd = fd; sv.s = s;
    pthread_t t;
    if (pthread_create(&t, NULL, serve_main, &sv) != 0) { close(fd); return -1; }
    pthread_detach(t);
    return 0;
}
