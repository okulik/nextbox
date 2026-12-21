/* SPDX-License-Identifier: MIT */
/* audio_pick: the ALSA output-device policy, without ALSA: which driver name is a USB sound card, and what
 * AUDIO_DEV_AUTO opens first and falls back to. */
#include <string.h>
#include "t.h"
#include "../src/audio_pick.h"

static void test_auto_name(void)
{
    CHECK(!strcmp(AUDIO_DEV_AUTO, "auto"));       /* the name nbopts.h and the back-ends share */
    CHECK(!strcmp(AUDIO_DEV_I2S, "hw:0"));
}

static void test_driver_is_usb(void)
{
    CHECK(audio_driver_is_usb("USB-Audio") == 1);          /* snd-usb-audio */
    CHECK(audio_driver_is_usb("snd-usb-caiaq") == 1);     /* the other USB audio drivers carry "usb" too */
    CHECK(audio_driver_is_usb("snd-usb-us122l") == 1);
    CHECK(audio_driver_is_usb("HDA-Intel") == 0);
    CHECK(audio_driver_is_usb("snd-soc-dummy") == 0);
    CHECK(audio_driver_is_usb("bush") == 0);               /* the letters in a word that is not usb */
    CHECK(audio_driver_is_usb("") == 0);
    CHECK(audio_driver_is_usb("u") == 0);                  /* no read past the end of the name */
    CHECK(audio_driver_is_usb("us") == 0);
    CHECK(audio_driver_is_usb("USB") == 1);
}

static void test_dev_first_explicit(void)
{
    char buf[AUDIO_DEV_USB_LEN];
    const char *long_dev = "plughw:CARD=DAC,DEV=0";       /* longer than buf: passed through, never copied */
    CHECK(!strcmp(audio_dev_first("hw:1", 2, buf, sizeof buf), "hw:1"));
    CHECK(!strcmp(audio_dev_first("null", -1, buf, sizeof buf), "null"));
    CHECK(!strcmp(audio_dev_first(long_dev, -1, buf, sizeof buf), long_dev));
}

static void test_dev_first_auto(void)
{
    char buf[AUDIO_DEV_USB_LEN];
    CHECK(!strcmp(audio_dev_first(AUDIO_DEV_AUTO, 3, buf, sizeof buf), "hw:3"));
    CHECK(!strcmp(audio_dev_first(AUDIO_DEV_AUTO, 0, buf, sizeof buf), "hw:0"));
    CHECK(!strcmp(audio_dev_first(AUDIO_DEV_AUTO, -1, buf, sizeof buf), AUDIO_DEV_I2S));
}

static void test_dev_fallback(void)
{
    char buf[AUDIO_DEV_USB_LEN];
    const char *first = audio_dev_first(AUDIO_DEV_AUTO, 3, buf, sizeof buf);
    CHECK(!strcmp(first, "hw:3"));
    CHECK(!strcmp(audio_dev_fallback(AUDIO_DEV_AUTO, first), AUDIO_DEV_I2S));
    /* the I2S is not tried twice: auto without a USB card opens it first, so a failure is final */
    CHECK(audio_dev_fallback(AUDIO_DEV_AUTO, AUDIO_DEV_I2S) == NULL);
    CHECK(audio_dev_fallback(AUDIO_DEV_AUTO, "hw:0") == NULL);   /* the same text, another pointer */
    /* an explicit device fails loud: no fallback */
    CHECK(audio_dev_fallback("hw:1", "hw:1") == NULL);
    CHECK(audio_dev_fallback("null", "null") == NULL);
    CHECK(audio_dev_fallback("plughw:1,0", "plughw:1,0") == NULL);
}

int main(void)
{
    RUN(test_auto_name);
    RUN(test_driver_is_usb);
    RUN(test_dev_first_explicit);
    RUN(test_dev_first_auto);
    RUN(test_dev_fallback);
    T_DONE();
}
