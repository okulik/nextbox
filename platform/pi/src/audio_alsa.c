/* SPDX-License-Identifier: MIT */
/* ALSA back-end: blocking snd_pcm_writei, S16_LE stereo.
 * The device AUDIO_DEV_AUTO (audio.h, the default off a Mac) opens the first USB sound card when one is present
 * and falls back to the I2S when there is none or it will not open; any other name is opened as given, and a
 * failure is final. The policy is audio_pick.h's; this file only enumerates the cards and opens the devices. */
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "audio_pick.h"

struct audio { snd_pcm_t *pcm; };

/* The ALSA card number of the first USB sound card, -1 when there is none: the cards are enumerated and each
 * one's driver name (the driver field of /proc/asound/cards) tested (audio_pick.h). */
static int usb_card(void)
{
    int card = -1;
    while (snd_card_next(&card) >= 0 && card >= 0) {
        char dev[16];
        snd_ctl_t *ctl = NULL;
        snprintf(dev, sizeof dev, "hw:%d", card);
        if (snd_ctl_open(&ctl, dev, 0) < 0) continue;
        snd_ctl_card_info_t *info;
        snd_ctl_card_info_alloca(&info);
        int usb = 0;
        if (snd_ctl_card_info(ctl, info) == 0) {
            const char *driver = snd_ctl_card_info_get_driver(info);
            if (driver) usb = audio_driver_is_usb(driver);
        }
        snd_ctl_close(ctl);
        if (usb) return card;
    }
    return -1;
}

static audio_t *open_dev(const char *dev, unsigned rate, unsigned period_frames, unsigned periods)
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

audio_t *audio_open(const char *dev, unsigned rate, unsigned period_frames, unsigned periods)
{
    char buf[AUDIO_DEV_USB_LEN];
    int usb = strcmp(dev, AUDIO_DEV_AUTO) ? -1 : usb_card();   /* the cards are read for auto only */
    const char *first = audio_dev_first(dev, usb, buf, sizeof buf);
    audio_t *a = open_dev(first, rate, period_frames, periods);
    if (a) return a;
    const char *fallback = audio_dev_fallback(dev, first);
    if (!fallback) return NULL;
    fprintf(stderr, "audio: WARNING: %s did not open, falling back to %s\n", first, fallback);
    return open_dev(fallback, rate, period_frames, periods);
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
