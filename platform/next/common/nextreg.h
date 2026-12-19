/* SPDX-License-Identifier: MIT */
#ifndef NEXTREG_H
#define NEXTREG_H

/* NextReg numbers and values used by the nextbox Next apps. */

#define NR_MACHINE_ID   0x00  /* the machine ID: 0x0A on a Next, NB_MACHINE_EMU in CSpect */
#define NR_RESET        0x02  /* write 0x01: soft reset */
#define NR_MMU3         0x53  /* MMU slot 3 (0x6000-0x7FFF) page */
#define NR_USER_7F      0x7F  /* mailbox page number (user register) */
#define NR_PI_PERIPH    0xA0  /* Pi peripheral enable */
#define NR_PI_I2S       0xA2  /* Pi I2S audio control */

#define PI_PERIPH_SPI_SLAVE 0x02  /* NR 0xA0 bit 1: enable the Pi SPI slave */
#define NB_MACHINE_EMU      0x08  /* NR 0x00 in CSpect (its default): the emulator mode of a dev build (NB_EMU) */

/* NR 0xA2 fields (https://wiki.specnext.dev/Pi_I2S_Audio_Control_Register):
 *   7:6 I2S enable (11 = stereo), 4 direction (1 = Pi), 3/2 mute L/R (0),
 *   1 reserved, must be 1 (slave mode), 0 direct to EAR (0).
 * PI_I2S_ROUTE = stereo | Pi direction | slave = 0xC0 | 0x10 | 0x02.
 *
 * VERIFIED on hardware 2026-12-01 (KS3, core 3.03.03): with NR 0xA2 = 0xD2 the owner hears the output of nextboxd
 * (ALSA hw:0) from the audio output of the Next. The Pi-side tools of AlpineNext 0.5.9 never write NR 0xA2, so the
 * value comes from the wiki bit fields above; 0xC2 was not needed. Reading it with the link on before any app wrote
 * it gave 0x02 (I2S off).
 */
#define PI_I2S_ROUTE    0xD2

#endif
