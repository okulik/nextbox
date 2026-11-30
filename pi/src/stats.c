/* SPDX-License-Identifier: GPL-3.0-only */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "stats.h"

void stats_block(stats_t *s, uint32_t render_ns)
{
    if (s->blocks == 0) s->render_ns_avg = render_ns;
    else s->render_ns_avg = (uint32_t)((int64_t)s->render_ns_avg + ((int64_t)render_ns - (int64_t)s->render_ns_avg) / 64);
    if (render_ns > s->render_ns_max) s->render_ns_max = render_ns;
    s->blocks++;
}

void stats_period(stats_t *s, uint32_t render_ns)
{
    if (s->period_ns_avg == 0) s->period_ns_avg = render_ns;
    else s->period_ns_avg = (uint32_t)((int64_t)s->period_ns_avg + ((int64_t)render_ns - (int64_t)s->period_ns_avg) / 64);
    if (render_ns > s->period_ns_max) s->period_ns_max = render_ns;
}

int stats_format(const stats_t *s, char *buf, size_t n)
{
    int r = snprintf(buf, n,
        "blocks=%llu xruns=%llu events=%llu ev_dropped=%llu render_ns_avg=%u render_ns_max=%u "
        "period_ns_avg=%u period_ns_max=%u poll_us_max=%u spi_us_max=%u key_to_dac_us_max=%u\n",
        (unsigned long long)s->blocks, (unsigned long long)s->xruns,
        (unsigned long long)s->events, (unsigned long long)s->ev_dropped,
        s->render_ns_avg, s->render_ns_max, s->period_ns_avg, s->period_ns_max, s->poll_us_max, s->spi_us_max, s->key_to_dac_us_max);
    if (r >= 0 && (size_t)r >= n) r = n ? (int)n - 1 : 0;
    return r;
}

typedef struct { int fd; const stats_t *s; } serve_t;

static void *serve_main(void *arg)
{
    serve_t *sv = arg;
    for (;;) {
        int c = accept(sv->fd, NULL, NULL);
        if (c < 0) { if (errno == EINTR) continue; break; }
        char buf[512];
        stats_t snap = *sv->s;       /* a plain copy: counters are written by the audio thread */
        int n = stats_format(&snap, buf, sizeof buf);
        if (n > 0) { ssize_t w = write(c, buf, (size_t)n); (void)w; }
        close(c);
    }
    return NULL;
}

int stats_serve(const char *sock_path, const stats_t *s)
{
    static serve_t sv;
    struct sockaddr_un a;
    if (strlen(sock_path) >= sizeof a.sun_path) return -1;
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
