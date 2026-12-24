/* SPDX-License-Identifier: MIT */
/* The Pi USB port (pi/src/piusb.c), DEV MODE on HOME. A stock Pi runs the port as a USB host, so a sound card on it
 * needs only its driver (nb_usbcard_driver): dev mode off. Dev mode on is a dtoverlay=dwc2 line in force in
 * /boot/usercfg.txt, the port a USB peripheral linked to a development computer, and no card plays. The role is
 * boot config: setting it writes the file and schedules a reboot of the Pi, which nextboxd performs when
 * nb_usbrole_reboot_due says so. Plain C99, no apostrophes and no includes, so the module and the host tests
 * include it like nbnx.h. */
#ifndef PIUSB_H
#define PIUSB_H

#define NB_USBROLE_LINK    0    /* dev mode on: a dwc2 line in force, not dr_mode=host (the link to a computer) */
#define NB_USBROLE_CARD    1    /* dev mode off: no dwc2 line in force (a stock Pi) or dr_mode=host (USB audio) */
#define NB_USBROLE_UNKNOWN 0xFF /* an unreadable file (not a Pi): no DEV MODE row */

/* The configured role, NB_USBROLE_*: what the next boot of the Pi will use. */
int nb_usbrole_get(void);

/* Writes the role into the boot config and schedules a reboot (nb_usbrole_reboot_due). 0 ok, -1 on a bad role,
 * an unreadable or unwritable file or a failed remount. Setting the configured role again only re-schedules;
 * setting the role the Pi booted with cancels a pending reboot. */
int nb_usbrole_set(int role);

/* 1 when the play loop should reboot the Pi now. */
int nb_usbrole_reboot_due(void);

/* Clears the pending reboot, syncs and runs the reboot command, so init stops the services and unmounts first;
 * reboot(2) at once only when there is no reboot command. 0 when the reboot is under way, -1 when it failed. */
int nb_usbrole_reboot(void);

/* Loads snd-usb-audio when a device sits on the port (a stock Pi runs it as a host): 1 loaded, 0 nothing on the
 * port, -1 the load failed. Once at start, before the audio opens (its device auto then finds the card). */
int nb_usbcard_driver(void);

/* Test hooks: the file behind get and set (NULL restores /boot/usercfg.txt), the remount behind set (NULL
 * restores the mount -o remount default), the tool runner behind the remount, the reboot and the driver load
 * (a NULL-ended argv, 0 ok; NULL restores the exec), the port device the driver load looks for (NULL restores
 * /sys/bus/usb/devices/1-1), the file-level get and set, the reboot delay in ms (default 1000), and a reset of
 * all of them with the captured boot role and the pending reboot. */
int  nb_usbrole_get_at(const char *path);
int  nb_usbrole_set_at(const char *path, int role);
void nb_usbrole_file(const char *path);
void nb_usbrole_remount(int (*fn)(const char *opt));
void nb_usbrole_tool(int (*fn)(const char *const argv[]));
void nb_usbcard_port(const char *path);
void nb_usbrole_reboot_delay(unsigned ms);
void nb_usbrole_reset(void);

#endif
