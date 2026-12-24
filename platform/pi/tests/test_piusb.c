/* SPDX-License-Identifier: MIT */
/* piusb: the boot-role file logic (proto/piusb.h) against temp files, and the reboot schedule. The remount and
 * the reboot itself are not tested here: they fail cleanly off the Pi. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "t.h"
#include "../../proto/piusb.h"

static char g_path[64];

static void wfile(const char *text)
{
    FILE *f = fopen(g_path, "w");
    if (!f) { printf("  cannot write %s\n", g_path); exit(1); }
    fputs(text, f);
    fclose(f);
}

static void rfile(char *buf, size_t cap)
{
    FILE *f = fopen(g_path, "r");
    if (!f) { buf[0] = 0; return; }
    size_t n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
}

/* DEV MODE on the role: LINK (dev mode on) is an uncommented dtoverlay=dwc2 line whose dr_mode is not host (the
 * dwc2 default is otg, which on the KS3 stays a peripheral); CARD (dev mode off) is no such line, a stock Pi, or
 * dr_mode=host; UNKNOWN only an unreadable file */
static void test_get(void)
{
    char buf[128];
    wfile("dtoverlay=dwc2,dr_mode=peripheral\ndtoverlay=ramoops\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_LINK);
    wfile("dtoverlay=dwc2,dr_mode=host\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);
    wfile("dtoverlay=dwc2,dr_mode=otg\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_LINK);
    wfile("dtoverlay=dwc2\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_LINK);          /* no dr_mode: otg */
    wfile("dtoverlay=disable-bt\ndtoverlay=specnext-dac\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);          /* a stock Pi: no dwc2 line, a host */
    wfile("#dtoverlay=dwc2,dr_mode=peripheral\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);          /* commented out */
    wfile("dtoverlay=dwc2foo,dr_mode=peripheral\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);          /* not the dwc2 overlay */
    wfile("# c\ndtoverlay=dwc2,dr_mode=host\n[all]\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);          /* not the first line */
    wfile("dtoverlay=dwc2,dr_mode=host,x=1\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);          /* the value ends at the comma */
    wfile("dtoverlay=dwc2,xdr_mode=host\n");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_LINK);          /* not a parameter boundary: no dr_mode */
    wfile("");
    CHECK(nb_usbrole_get_at(g_path) == NB_USBROLE_CARD);          /* an empty file */
    snprintf(buf, sizeof buf, "%s.missing", g_path);
    CHECK(nb_usbrole_get_at(buf) == NB_USBROLE_UNKNOWN);          /* no file */
}

static int set_gives(const char *from, int role, const char *want)
{
    char buf[256];
    wfile(from);
    if (nb_usbrole_set_at(g_path, role) != 0) { printf("  set failed on '%s'\n", from); return 0; }
    rfile(buf, sizeof buf);
    if (!strcmp(buf, want)) return 1;
    printf("  got '%s'\n  want '%s'\n", buf, want);
    return 0;
}

static void test_set_rewrite(void)
{
    char buf[256], want[256];
    nb_usbrole_reset();
    /* off (CARD): the dwc2 line is commented out, as a stock Pi has none; on (LINK): back, as a peripheral */
    CHECK(set_gives("dtoverlay=dwc2,dr_mode=peripheral\ndtoverlay=ramoops\n", NB_USBROLE_CARD,
                    "#dtoverlay=dwc2,dr_mode=peripheral\ndtoverlay=ramoops\n"));
    CHECK(set_gives("#dtoverlay=dwc2,dr_mode=peripheral\ndtoverlay=ramoops\n", NB_USBROLE_LINK,
                    "dtoverlay=dwc2,dr_mode=peripheral\ndtoverlay=ramoops\n"));
    CHECK(set_gives("dtoverlay=dwc2\n", NB_USBROLE_CARD, "#dtoverlay=dwc2\n"));
    CHECK(set_gives("#dtoverlay=dwc2\n", NB_USBROLE_LINK, "dtoverlay=dwc2,dr_mode=peripheral\n"));
    CHECK(set_gives("dtoverlay=dwc2,dr_mode=host\n", NB_USBROLE_LINK, "dtoverlay=dwc2,dr_mode=peripheral\n"));
    CHECK(set_gives("dtoverlay=dwc2,dr_mode=peripheral,x=1\n", NB_USBROLE_CARD,
                    "#dtoverlay=dwc2,dr_mode=peripheral,x=1\n"));
    CHECK(set_gives("#dtoverlay=dwc2,dr_mode=host,x=1\r\n", NB_USBROLE_LINK,
                    "dtoverlay=dwc2,dr_mode=peripheral,x=1\r\n"));
    /* a stock Pi: on appends the line, in an [all] section so no filter above it holds it back */
    CHECK(set_gives("dtoverlay=disable-bt\n[pi0]\narm_freq=1000\n", NB_USBROLE_LINK,
                    "dtoverlay=disable-bt\n[pi0]\narm_freq=1000\n[all]\ndtoverlay=dwc2,dr_mode=peripheral\n"));
    CHECK(set_gives("dtoverlay=disable-bt", NB_USBROLE_LINK,
                    "dtoverlay=disable-bt\n[all]\ndtoverlay=dwc2,dr_mode=peripheral\n"));
    CHECK(set_gives("", NB_USBROLE_LINK, "[all]\ndtoverlay=dwc2,dr_mode=peripheral\n"));
    /* no-op sets leave the file byte-identical: off on a stock Pi, on with dev mode on */
    CHECK(set_gives("dtoverlay=disable-bt\n", NB_USBROLE_CARD, "dtoverlay=disable-bt\n"));
    CHECK(set_gives("dtoverlay=dwc2,dr_mode=host\n", NB_USBROLE_CARD, "dtoverlay=dwc2,dr_mode=host\n"));
    CHECK(set_gives("dtoverlay=dwc2,dr_mode=otg\n", NB_USBROLE_LINK, "dtoverlay=dwc2,dr_mode=otg\n"));
    /* a bad role: refused */
    wfile("dtoverlay=dwc2,dr_mode=peripheral\n");
    CHECK(nb_usbrole_set_at(g_path, 2) == -1);
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_UNKNOWN) == -1);
    rfile(buf, sizeof buf);
    CHECK(!strcmp(buf, "dtoverlay=dwc2,dr_mode=peripheral\n"));
    /* a missing file: refused */
    snprintf(want, sizeof want, "%s.missing", g_path);
    CHECK(nb_usbrole_set_at(want, NB_USBROLE_CARD) == -1);
}

static void test_schedule(void)
{
    nb_usbrole_reset();
    nb_usbrole_reboot_delay(0);
    wfile("dtoverlay=dwc2,dr_mode=peripheral\n");
    CHECK(nb_usbrole_reboot_due() == 0);
    /* the booted role is LINK: setting CARD schedules a reboot */
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_CARD) == 0);
    CHECK(nb_usbrole_reboot_due() == 1);
    /* setting it again only re-schedules */
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_CARD) == 0);
    CHECK(nb_usbrole_reboot_due() == 1);
    /* setting the booted role back cancels the reboot */
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_LINK) == 0);
    CHECK(nb_usbrole_reboot_due() == 0);
    /* a no-op set of the configured role keeps the schedule of a differing boot role */
    nb_usbrole_reset();
    nb_usbrole_reboot_delay(0);
    wfile("dtoverlay=dwc2,dr_mode=host\n");          /* the boot config says CARD */
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_LINK) == 0);   /* boot CARD, set LINK: schedule */
    CHECK(nb_usbrole_reboot_due() == 1);
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_LINK) == 0);   /* no-op, still differs from boot */
    CHECK(nb_usbrole_reboot_due() == 1);
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_CARD) == 0);   /* back to the booted role: cancel */
    CHECK(nb_usbrole_reboot_due() == 0);
    /* the delay: a reboot is not due before the deadline */
    nb_usbrole_reset();
    nb_usbrole_reboot_delay(60000);
    wfile("dtoverlay=dwc2,dr_mode=peripheral\n");
    CHECK(nb_usbrole_set_at(g_path, NB_USBROLE_CARD) == 0);
    CHECK(nb_usbrole_reboot_due() == 0);
    nb_usbrole_reset();
    CHECK(nb_usbrole_reboot_due() == 0);
}

static int fake_remount(const char *opt) { (void)opt; return 0; }

static void test_set_wrapper(void)
{
    char buf[128];
    nb_usbrole_reset();
    nb_usbrole_reboot_delay(0);
    wfile("dtoverlay=dwc2,dr_mode=peripheral\n");
    nb_usbrole_file(g_path);                  /* get and set work on this file ... */
    nb_usbrole_remount(fake_remount);          /* ... through this remount */
    CHECK(nb_usbrole_get() == NB_USBROLE_LINK);
    CHECK(nb_usbrole_set(NB_USBROLE_CARD) == 0);
    rfile(buf, sizeof buf);
    CHECK(!strcmp(buf, "#dtoverlay=dwc2,dr_mode=peripheral\n"));
    CHECK(nb_usbrole_get() == NB_USBROLE_CARD && nb_usbrole_reboot_due() == 1);
    nb_usbrole_reset();
    CHECK(nb_usbrole_reboot_due() == 0);
}

/* get reads the file once and keeps the role (the page image calls it on the audio thread): a later change of the
 * file is not seen, a set is, and nb_usbrole_file reads again */
static void test_get_cached(void)
{
    nb_usbrole_reset();
    nb_usbrole_reboot_delay(0);
    wfile("dtoverlay=dwc2,dr_mode=peripheral\n");
    nb_usbrole_file(g_path);
    nb_usbrole_remount(fake_remount);
    CHECK(nb_usbrole_get() == NB_USBROLE_LINK);
    wfile("dtoverlay=dwc2,dr_mode=host\n");                     /* a hand edit behind its back */
    CHECK(nb_usbrole_get() == NB_USBROLE_LINK);                 /* not read again */
    nb_usbrole_file(g_path);
    CHECK(nb_usbrole_get() == NB_USBROLE_CARD);                 /* the file named again: read again */
    CHECK(nb_usbrole_set(NB_USBROLE_LINK) == 0 && nb_usbrole_get() == NB_USBROLE_LINK);   /* a set: kept */
    nb_usbrole_reset();
}

static int g_remounts;
static int count_remount(const char *opt) { (void)opt; g_remounts++; return 0; }

/* set remounts /boot only to write a change: not for the configured role, not for a file it cannot change */
static void test_set_remounts_only_to_write(void)
{
    char buf[128];
    nb_usbrole_reset();
    nb_usbrole_reboot_delay(0);
    nb_usbrole_file(g_path);
    nb_usbrole_remount(count_remount);
    wfile("dtoverlay=dwc2,dr_mode=host\n");
    g_remounts = 0;
    CHECK(nb_usbrole_set(NB_USBROLE_CARD) == 0 && g_remounts == 0);    /* the configured role: nothing to write */
    CHECK(nb_usbrole_set(NB_USBROLE_LINK) == 0 && g_remounts == 2);    /* a change: rw, then ro */
    nb_usbrole_reset();                                                  /* (the change above is pending) */
    nb_usbrole_reboot_delay(0);
    nb_usbrole_file(g_path);
    nb_usbrole_remount(count_remount);
    wfile("dtoverlay=ramoops\n");                                        /* a stock Pi: dev mode off */
    g_remounts = 0;
    CHECK(nb_usbrole_set(NB_USBROLE_CARD) == 0 && g_remounts == 0);     /* off already: nothing to write */
    rfile(buf, sizeof buf);
    CHECK(!strcmp(buf, "dtoverlay=ramoops\n") && !nb_usbrole_reboot_due());
    CHECK(nb_usbrole_set(NB_USBROLE_LINK) == 0 && g_remounts == 2);     /* on: the line appended */
    rfile(buf, sizeof buf);
    CHECK(!strcmp(buf, "dtoverlay=ramoops\n[all]\ndtoverlay=dwc2,dr_mode=peripheral\n") && nb_usbrole_reboot_due());
    g_remounts = 0;
    snprintf(buf, sizeof buf, "%s.missing", g_path);                    /* no file: /boot is never touched */
    nb_usbrole_file(buf);
    CHECK(nb_usbrole_set(NB_USBROLE_CARD) == -1 && g_remounts == 0);
    nb_usbrole_reset();
}

/* the card driver: loaded only when a device sits on the port (a stock Pi runs the port as a host), through the
 * tool hook; a failed load is not an error the caller sees */
static int g_loads;
static char g_last[64];
static int count_tool(const char *const argv[])
{
    g_loads++;
    g_last[0] = 0;
    for (int i = 0; argv[i]; i++)
        snprintf(g_last + strlen(g_last), sizeof g_last - strlen(g_last), "%s%s", i ? " " : "", argv[i]);
    return 0;
}

static void test_card_driver(void)
{
    char dev[80];
    nb_usbrole_reset();
    nb_usbrole_tool(count_tool);
    snprintf(dev, sizeof dev, "%s.dev", g_path);
    nb_usbcard_port(dev);                     /* the port device: here a temp file that is there or not */
    unlink(dev);
    g_loads = 0;
    CHECK(nb_usbcard_driver() == 0 && g_loads == 0);   /* nothing on the port: nothing loaded */
    FILE *f = fopen(dev, "w");
    CHECK(f != NULL);
    if (f) fclose(f);
    CHECK(nb_usbcard_driver() == 1 && g_loads == 1 && !strcmp(g_last, "modprobe -q snd-usb-audio"));
    unlink(dev);
    nb_usbrole_reset();
}

/* the reboot goes through the reboot command (init stops the services and unmounts), not reboot(2) */
static void test_reboot_is_orderly(void)
{
    nb_usbrole_reset();
    nb_usbrole_tool(count_tool);
    g_loads = 0;
    CHECK(nb_usbrole_reboot() == 0 && g_loads == 1 && !strcmp(g_last, "reboot"));
    nb_usbrole_reset();
}

int main(void)
{
    snprintf(g_path, sizeof g_path, "/tmp/test_piusb_%d.cfg", (int)getpid());
    RUN(test_get);
    RUN(test_set_rewrite);
    RUN(test_schedule);
    RUN(test_set_wrapper);
    RUN(test_get_cached);
    RUN(test_set_remounts_only_to_write);
    RUN(test_card_driver);
    RUN(test_reboot_is_orderly);
    unlink(g_path);
    T_DONE();
}
