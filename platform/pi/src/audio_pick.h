/* SPDX-License-Identifier: MIT */
/* The ALSA output-device policy, with no ALSA in it: which card is a USB sound card, and what the device name
 * AUDIO_DEV_AUTO (audio.h) opens first and falls back to. The ALSA back-end enumerates the cards and opens what
 * these say; the host tests check the policy directly. */
#ifndef AUDIO_PICK_H
#define AUDIO_PICK_H
#include <stddef.h>
#include "audio.h"

/* The Pi's I2S, what AUDIO_DEV_AUTO falls back to. */
#define AUDIO_DEV_I2S "hw:0"

/* Bytes enough for the "hw:N" that AUDIO_DEV_AUTO writes, the end byte included (ALSA numbers its cards to 31). */
#define AUDIO_DEV_USB_LEN 8

/* 1 when `driver` is a USB audio card's driver name. snd-usb-audio registers "USB-Audio", and the other USB audio
 * drivers carry "usb" in their name too, so the test is those three letters, ignoring case. */
int audio_driver_is_usb(const char *driver);

/* The first device to open for `dev`. For AUDIO_DEV_AUTO: "hw:<usb>" written into buf (cap bytes) when `usb` is
 * the USB card's ALSA card number, AUDIO_DEV_I2S when usb is negative (no USB card). For any other `dev`: `dev`
 * itself, never copied. Returns the string to open. */
const char *audio_dev_first(const char *dev, int usb, char *buf, size_t cap);

/* The device to try when `first` (audio_dev_first's answer for `dev`) failed to open, NULL when the failure is
 * final: AUDIO_DEV_AUTO falls back to AUDIO_DEV_I2S unless `first` already is it; any other device fails loud. */
const char *audio_dev_fallback(const char *dev, const char *first);

#endif
