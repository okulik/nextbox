/* SPDX-License-Identifier: MIT */
/* The Core Audio output (macOS only): writes are paced by the device, the delay stays within the buffer, and
 * "null" is silent and paced. With no output device the default case is skipped. */
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "audio_coreaudio.h"

#ifdef __APPLE__
enum { RATE = 48000, PERIOD = 256, PERIODS = 4 };

static double now_s(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* Writes half a second of silence in periods; returns the seconds it took, the delay's range in lo/hi. */
static double play_half_second(audio_t *a, long *lo, long *hi)
{
    static int16_t buf[PERIOD * 2];
    memset(buf, 0, sizeof buf);
    *lo = 1 << 30; *hi = -1;
    double t0 = now_s();
    for (unsigned n = 0; n < RATE / 2 / PERIOD; n++) {
        CHECK(audio_write(a, buf, PERIOD) == 0);
        long d = audio_delay_frames(a);
        if (d < *lo) *lo = d;
        if (d > *hi) *hi = d;
    }
    return now_s() - t0;
}

static void test_default_paced(void)
{
    audio_t *a = audio_open("default", RATE, PERIOD, PERIODS);
    if (!a) { printf("  skip: no output device\n"); return; }
    long lo, hi;
    double s = play_half_second(a, &lo, &hi);
    CHECK(s >= 0.3 && s <= 1.5);
    CHECK(lo >= 0 && hi <= PERIODS * PERIOD);
    audio_close(a);
}

static void test_format(void)
{
    audio_t *a = audio_open("default", RATE, PERIOD, PERIODS);
    if (!a) { printf("  skip: no output device\n"); return; }
    AudioStreamBasicDescription f;
    CHECK(audio_coreaudio_format(a, &f) == 0);
    CHECK(f.mFormatID == kAudioFormatLinearPCM);
    CHECK(f.mSampleRate == RATE);
    CHECK(f.mChannelsPerFrame == 2 && f.mBitsPerChannel == 16);
    CHECK(f.mBytesPerFrame == 4 && f.mFramesPerPacket == 1 && f.mBytesPerPacket == 4);
    CHECK(f.mFormatFlags & kAudioFormatFlagIsSignedInteger);
    CHECK(f.mFormatFlags & kAudioFormatFlagIsPacked);
    CHECK(!(f.mFormatFlags & kAudioFormatFlagIsNonInterleaved));
    CHECK(!(f.mFormatFlags & kAudioFormatFlagIsBigEndian));   /* native: little on every Mac */
    CHECK(!(f.mFormatFlags & kAudioFormatFlagIsFloat));
    audio_close(a);
}

static void test_stalled_device_errors(void)
{
    audio_t *a = audio_open("default", RATE, PERIOD, PERIODS);
    if (!a) { printf("  skip: no output device\n"); return; }
    static int16_t buf[PERIOD * 2];
    CHECK(audio_coreaudio_stall(a) == 0);
    double t0 = now_s();
    int r = 0;
    for (unsigned n = 0; n < PERIODS + 2 && r == 0; n++) r = audio_write(a, buf, PERIOD);
    double s = now_s() - t0;
    CHECK(r < 0);
    CHECK(s < 3.0);
    audio_close(a);
}

static void test_null_paced(void)
{
    audio_t *a = audio_open("null", RATE, PERIOD, PERIODS);
    CHECK(a != NULL);
    if (!a) return;
    long lo, hi;
    double s = play_half_second(a, &lo, &hi);
    CHECK(s >= 0.3 && s <= 1.5);
    CHECK(lo >= 0 && hi <= PERIODS * PERIOD);
    audio_close(a);
}

int main(void)
{
    RUN(test_default_paced);
    RUN(test_format);
    RUN(test_stalled_device_errors);
    RUN(test_null_paced);
    T_DONE();
}
#else
int main(void) { printf("skip: Core Audio is macOS only\n"); return 0; }
#endif
