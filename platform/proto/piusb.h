/* SPDX-License-Identifier: MIT */
/* The Pi USB port role (pi/src/piusb.c): the dr_mode line of /boot/usercfg.txt, which makes the port the Mac
 * link (peripheral) or a USB host for a sound card (host). The role is boot config: setting it writes the file
 * and schedules a reboot of the Pi, which nextboxd performs when nb_usbrole_reboot_due says so. Plain C99, no
 * apostrophes and no includes, so the module and the host tests include it like nbnx.h. */
#ifndef PIUSB_H
#define PIUSB_H

#define NB_USBROLE_LINK    0    /* dr_mode=peripheral: the Ethernet gadget to the Mac */
#define NB_USBROLE_CARD    1    /* dr_mode=host: a USB sound card on the port */
#define NB_USBROLE_UNKNOWN 0xFF /* otg, no dwc2 line, an unreadable file */

/* The configured role, NB_USBROLE_*: what the next boot of the Pi will use. */
int nb_usbrole_get(void);

/* Writes the role into the boot config and schedules a reboot (nb_usbrole_reboot_due). 0 ok, -1 on a bad role,
 * no dwc2 line, an unwritable file or a failed remount. Setting the configured role again only re-schedules;
 * setting the role the Pi booted with cancels a pending reboot. */
int nb_usbrole_set(int role);

/* 1 when the play loop should reboot the Pi now. */
int nb_usbrole_reboot_due(void);

/* sync and reboot(2), clearing the pending reboot; a no-op off Linux. */
void nb_usbrole_reboot(void);

/* Test hooks: the file behind get and set (NULL restores /boot/usercfg.txt), the remount behind set (NULL
 * restores the mount -o remount default), the file-level get and set, the reboot delay in ms (default 1000),
 * and a reset of all of them with the captured boot role and the pending reboot. */
int  nb_usbrole_get_at(const char *path);
int  nb_usbrole_set_at(const char *path, int role);
void nb_usbrole_file(const char *path);
void nb_usbrole_remount(int (*fn)(const char *opt));
void nb_usbrole_reboot_delay(unsigned ms);
void nb_usbrole_reset(void);

#endif
