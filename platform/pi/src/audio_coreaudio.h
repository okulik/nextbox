/* SPDX-License-Identifier: MIT */
/* What the tests of the Core Audio output reach beyond audio.h. */
#ifndef AUDIO_COREAUDIO_H
#define AUDIO_COREAUDIO_H
#include <AudioToolbox/AudioToolbox.h>
#include "audio.h"

/* The queue's stream description as Core Audio reports it; 0 ok. */
int audio_coreaudio_format(audio_t *a, AudioStreamBasicDescription *out);
/* Pauses the queue: no buffer comes back, as when the device is lost. */
int audio_coreaudio_stall(audio_t *a);

#endif
