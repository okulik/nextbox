/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <string.h>
#include "audio_pick.h"

int audio_driver_is_usb(const char *driver)
{
    for (const char *p = driver; *p; p++)
        if (p[1] && p[2] &&
            (p[0] == 'u' || p[0] == 'U') && (p[1] == 's' || p[1] == 'S') && (p[2] == 'b' || p[2] == 'B'))
            return 1;
    return 0;
}

const char *audio_dev_first(const char *dev, int usb, char *buf, size_t cap)
{
    if (strcmp(dev, AUDIO_DEV_AUTO)) return dev;
    if (usb < 0) return AUDIO_DEV_I2S;
    snprintf(buf, cap, "hw:%d", usb);
    return buf;
}

const char *audio_dev_fallback(const char *dev, const char *first)
{
    if (strcmp(dev, AUDIO_DEV_AUTO) || !strcmp(first, AUDIO_DEV_I2S)) return NULL;
    return AUDIO_DEV_I2S;
}
