/* SPDX-License-Identifier: MIT */
#ifndef AUDIO_H
#define AUDIO_H
#include <stdint.h>

/* The device name that asks the back-end for its preferred output: the ALSA back-end plays through a USB sound
 * card when one is present and falls back to the I2S (audio_pick.h), the Core Audio back-end takes it as
 * "default", and the null back-end ignores the name. */
#define AUDIO_DEV_AUTO "auto"

typedef struct audio audio_t;
audio_t *audio_open(const char *dev, unsigned rate, unsigned period_frames, unsigned periods); /* NULL on error */
int      audio_write(audio_t *a, const int16_t *lr, unsigned frames);  /* 0 ok, 1 xrun recovered, <0 fatal */
long     audio_delay_frames(audio_t *a);
void     audio_close(audio_t *a);

#endif
