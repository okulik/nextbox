/* SPDX-License-Identifier: MIT */
/* Core Audio back-end for the Mac (audio.h): an AudioQueue of `periods` buffers, 16-bit stereo at the engine's rate.
 * Each buffer holds a whole number of periods, enough that the queue holds at least QUEUE_MIN frames: a queue
 * smaller than the device's own IO buffer plays at a fraction of real time. audio_write copies into the current
 * buffer and enqueues it when full; with every buffer queued it blocks until the device has played one, as ALSA's
 * does. The device "null" is silent and paced by the period alone. */
#include <AudioToolbox/AudioToolbox.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "audio_coreaudio.h"

#define MAX_BUFS 16
#define QUEUE_MIN 2048                   /* frames: about 43 ms at 48 kHz */

struct audio {
    unsigned rate, period, periods;
    unsigned buf_frames;                  /* frames in one queue buffer: a whole number of periods */
    int null;                             /* silent: paced by the clock only */
    struct timespec next;                 /* null: the time the written frames end */
    AudioQueueRef q;
    AudioQueueBufferRef buf[MAX_BUFS];
    int free_stack[MAX_BUFS], nfree;      /* indexes of the buffers the device has played */
    int cur;                              /* the buffer being filled, -1 none */
    unsigned fill;                        /* frames in it */
    pthread_mutex_t mu;
    pthread_cond_t cv;
};

static void add_ns(struct timespec *t, long long ns)
{
    long long v = t->tv_nsec + ns;
    t->tv_sec += v / 1000000000LL; t->tv_nsec = v % 1000000000LL;
}

/* Runs on Core Audio's thread when a buffer has been played. */
static void played(void *user, AudioQueueRef q, AudioQueueBufferRef b)
{
    audio_t *a = user;
    (void)q;
    pthread_mutex_lock(&a->mu);
    a->free_stack[a->nfree++] = (int)(intptr_t)b->mUserData;
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
}

audio_t *audio_open(const char *dev, unsigned rate, unsigned period_frames, unsigned periods)
{
    if (!periods || periods > MAX_BUFS || !period_frames) return NULL;
    audio_t *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->rate = rate; a->period = period_frames; a->periods = periods; a->cur = -1;
    unsigned per_buf = (QUEUE_MIN + period_frames * periods - 1) / (period_frames * periods);
    a->buf_frames = period_frames * (per_buf ? per_buf : 1);
    if (!strcmp(dev, "null")) {
        a->null = 1;
        clock_gettime(CLOCK_MONOTONIC, &a->next);
        return a;
    }
    if (!strcmp(dev, AUDIO_DEV_AUTO)) dev = "default";   /* audio.h's preferred output: the Mac's default */
    if (strcmp(dev, "default")) { free(a); return NULL; }   /* only the default output is chosen here */
    AudioStreamBasicDescription f = {
        .mSampleRate = rate, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
        .mBytesPerPacket = 4, .mFramesPerPacket = 1, .mBytesPerFrame = 4, .mChannelsPerFrame = 2,
        .mBitsPerChannel = 16,
    };
    pthread_mutex_init(&a->mu, NULL);
    pthread_cond_init(&a->cv, NULL);
    if (AudioQueueNewOutput(&f, played, a, NULL, NULL, 0, &a->q) != noErr) { free(a); return NULL; }
    for (unsigned i = 0; i < periods; i++) {
        if (AudioQueueAllocateBuffer(a->q, a->buf_frames * 4, &a->buf[i]) != noErr) goto fail;
        a->buf[i]->mUserData = (void *)(intptr_t)i;
        a->free_stack[a->nfree++] = (int)i;
    }
    if (AudioQueueStart(a->q, NULL) != noErr) goto fail;
    return a;
fail:
    AudioQueueDispose(a->q, true);
    free(a);
    return NULL;
}

static int write_null(audio_t *a, unsigned frames)
{
    /* the clock runs `periods-1` periods ahead of real time, as audio_null.c */
    add_ns(&a->next, (long long)frames * 1000000000LL / a->rate);
    struct timespec t = a->next, now;
    add_ns(&t, -(long long)(a->periods - 1) * a->period * 1000000000LL / a->rate);
    clock_gettime(CLOCK_MONOTONIC, &now);
    long long ns = (long long)(t.tv_sec - now.tv_sec) * 1000000000LL + (t.tv_nsec - now.tv_nsec);
    if (ns > 0) { struct timespec r = { ns / 1000000000LL, ns % 1000000000LL }; nanosleep(&r, NULL); }
    return 0;
}

int audio_write(audio_t *a, const int16_t *lr, unsigned frames)
{
    if (a->null) return write_null(a, frames);
    while (frames) {
        if (a->cur < 0) {
            pthread_mutex_lock(&a->mu);
            /* a device that stops returning buffers is an error, not a wait for good (ALSA reports one too) */
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            add_ns(&until, (long long)a->periods * a->buf_frames * 1000000000LL / a->rate + 1000000000LL);
            while (!a->nfree)
                if (pthread_cond_timedwait(&a->cv, &a->mu, &until) != 0) {
                    pthread_mutex_unlock(&a->mu);
                    return -1;
                }
            a->cur = a->free_stack[--a->nfree];
            pthread_mutex_unlock(&a->mu);
            a->fill = 0;
        }
        AudioQueueBufferRef b = a->buf[a->cur];
        unsigned n = a->buf_frames - a->fill;
        if (n > frames) n = frames;
        memcpy((uint8_t *)b->mAudioData + (size_t)a->fill * 4, lr, (size_t)n * 4);
        a->fill += n; lr += n * 2; frames -= n;
        if (a->fill == a->buf_frames) {
            b->mAudioDataByteSize = a->buf_frames * 4;
            if (AudioQueueEnqueueBuffer(a->q, b, 0, NULL) != noErr) return -1;
            a->cur = -1;
        }
    }
    return 0;
}

/* Frames written and not yet played: the queued buffers and the partly filled one. */
long audio_delay_frames(audio_t *a)
{
    if (a->null) return (long)a->period * (a->periods - 1);
    pthread_mutex_lock(&a->mu);
    long queued = (long)(a->periods - (unsigned)a->nfree) - (a->cur >= 0);
    pthread_mutex_unlock(&a->mu);
    return queued * (long)a->buf_frames + (a->cur >= 0 ? (long)a->fill : 0);
}

void audio_close(audio_t *a)
{
    if (!a->null) {
        AudioQueueStop(a->q, true);
        AudioQueueDispose(a->q, true);
        pthread_cond_destroy(&a->cv);
        pthread_mutex_destroy(&a->mu);
    }
    free(a);
}

int audio_coreaudio_format(audio_t *a, AudioStreamBasicDescription *out)
{
    UInt32 n = sizeof *out;
    if (a->null) return -1;
    return AudioQueueGetProperty(a->q, kAudioQueueProperty_StreamDescription, out, &n) == noErr ? 0 : -1;
}

int audio_coreaudio_stall(audio_t *a) { return a->null ? -1 : (AudioQueuePause(a->q) == noErr ? 0 : -1); }
