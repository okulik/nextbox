/* SPDX-License-Identifier: GPL-3.0-only */
/* ALSA back-end: blocking snd_pcm_writei, S16_LE stereo. */
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include "audio.h"

struct audio { snd_pcm_t *pcm; };

audio_t *audio_open(const char *dev, unsigned rate, unsigned period_frames, unsigned periods)
{
    audio_t *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    int err = snd_pcm_open(&a->pcm, dev, SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0) { fprintf(stderr, "audio: open %s: %s\n", dev, snd_strerror(err)); free(a); return NULL; }
    snd_pcm_uframes_t period = period_frames, buffer = (snd_pcm_uframes_t)period_frames * periods;
    snd_pcm_hw_params_t *hw; snd_pcm_hw_params_alloca(&hw);
    snd_pcm_sw_params_t *sw; snd_pcm_sw_params_alloca(&sw);
    unsigned rr = rate;
    if ((err = snd_pcm_hw_params_any(a->pcm, hw)) < 0 ||
        (err = snd_pcm_hw_params_set_access(a->pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0 ||
        (err = snd_pcm_hw_params_set_format(a->pcm, hw, SND_PCM_FORMAT_S16_LE)) < 0 ||
        (err = snd_pcm_hw_params_set_channels(a->pcm, hw, 2)) < 0 ||
        (err = snd_pcm_hw_params_set_rate_near(a->pcm, hw, &rr, 0)) < 0 ||
        (err = snd_pcm_hw_params_set_period_size_near(a->pcm, hw, &period, 0)) < 0 ||
        (err = snd_pcm_hw_params_set_buffer_size_near(a->pcm, hw, &buffer)) < 0 ||
        (err = snd_pcm_hw_params(a->pcm, hw)) < 0) { fprintf(stderr, "audio: hw_params: %s\n", snd_strerror(err)); goto fail; }
    if (rr != rate) { fprintf(stderr, "audio: device rate %u, wanted %u\n", rr, rate); goto fail; }
    if ((err = snd_pcm_sw_params_current(a->pcm, sw)) < 0 ||
        (err = snd_pcm_sw_params_set_start_threshold(a->pcm, sw, buffer)) < 0 ||
        (err = snd_pcm_sw_params(a->pcm, sw)) < 0) { fprintf(stderr, "audio: sw_params: %s\n", snd_strerror(err)); goto fail; }
    snd_pcm_uframes_t gp = 0, gb = 0;
    snd_pcm_get_params(a->pcm, &gb, &gp);
    fprintf(stderr, "audio: %s %u Hz period %lu buffer %lu frames\n", dev, rr, (unsigned long)gp, (unsigned long)gb);
    if (gp != period_frames || gb != (snd_pcm_uframes_t)period_frames * periods)
        fprintf(stderr, "audio: WARNING: device gave period %lu buffer %lu, wanted %u x %u\n",
                (unsigned long)gp, (unsigned long)gb, period_frames, periods);
    return a;
fail:
    snd_pcm_close(a->pcm); free(a); return NULL;
}

int audio_write(audio_t *a, const int16_t *lr, unsigned frames)
{
    int xrun = 0;
    while (frames) {
        snd_pcm_sframes_t n = snd_pcm_writei(a->pcm, lr, frames);
        if (n == -EPIPE || n == -ESTRPIPE) {
            if (xrun) return -EPIPE;           /* a second xrun in one write: give up, never spin */
            int e = snd_pcm_prepare(a->pcm);
            if (e < 0) return e;
            xrun = 1;
            continue;                          /* write the same data again after recovering */
        }
        if (n < 0) return (int)n;              /* includes -EINTR (caller checks its stop flag) and -EAGAIN */
        lr += (unsigned)n * 2; frames -= (unsigned)n;
    }
    return xrun;
}

long audio_delay_frames(audio_t *a)
{
    snd_pcm_sframes_t d;
    return snd_pcm_delay(a->pcm, &d) < 0 ? -1 : (long)d;
}

void audio_close(audio_t *a)
{
    if (!a) return;
    snd_pcm_drop(a->pcm); snd_pcm_close(a->pcm); free(a);
}
