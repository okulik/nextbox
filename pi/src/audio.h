/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef AUDIO_H
#define AUDIO_H
#include <stdint.h>

typedef struct audio audio_t;
audio_t *audio_open(const char *dev, unsigned rate, unsigned period_frames, unsigned periods); /* NULL on error */
int      audio_write(audio_t *a, const int16_t *lr, unsigned frames);  /* 0 ok, 1 xrun recovered, <0 fatal */
long     audio_delay_frames(audio_t *a);
void     audio_close(audio_t *a);

#endif
