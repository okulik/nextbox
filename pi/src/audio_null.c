/* SPDX-License-Identifier: GPL-3.0-only */
/* Null audio back-end for the Mac and tests: paces writes in real time. */
#include <stdlib.h>
#include <time.h>
#include "audio.h"

struct audio { unsigned rate, period, periods; struct timespec next; long queued; };

static void add_ns(struct timespec *t, long long ns)
{
    long long v = t->tv_nsec + ns;
    t->tv_sec += v / 1000000000LL; t->tv_nsec = v % 1000000000LL;
}

audio_t *audio_open(const char *dev, unsigned rate, unsigned period_frames, unsigned periods)
{
    (void)dev;
    audio_t *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->rate = rate; a->period = period_frames; a->periods = periods;
    clock_gettime(CLOCK_MONOTONIC, &a->next);
    return a;
}

int audio_write(audio_t *a, const int16_t *lr, unsigned frames)
{
    (void)lr;
    /* A real device blocks when its buffer is full; model that with a clock that runs `periods-1`
     * periods ahead of real time. */
    add_ns(&a->next, (long long)frames * 1000000000LL / a->rate);
    struct timespec t = a->next;
    add_ns(&t, -(long long)(a->periods - 1) * a->period * 1000000000LL / a->rate);
#ifdef __APPLE__                      /* macOS has no clock_nanosleep */
    struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
    long long ns = (long long)(t.tv_sec - now.tv_sec) * 1000000000LL + (t.tv_nsec - now.tv_nsec);
    if (ns > 0) { struct timespec r = { ns / 1000000000LL, ns % 1000000000LL }; nanosleep(&r, NULL); }
#else
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
#endif
    return 0;
}

long audio_delay_frames(audio_t *a) { return (long)a->period * (a->periods - 1); }
void audio_close(audio_t *a) { free(a); }
