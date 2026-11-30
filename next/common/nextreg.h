#ifndef NEXTREG_H
#define NEXTREG_H

/* NextReg numbers and values used by the SLOOP Next apps. */

#define NR_RESET        0x02  /* write 0x01: soft reset */
#define NR_USER_7F      0x7F  /* mailbox page number (user register) */
#define NR_PI_PERIPH    0xA0  /* Pi peripheral enable */
#define NR_PI_I2S       0xA2  /* Pi I2S audio control */

#define PI_PERIPH_SPI_SLAVE 0x02  /* NR 0xA0 bit 1: enable the Pi SPI slave */

/* NR 0xA2 fields (https://wiki.specnext.dev/Pi_I2S_Audio_Control_Register):
 *   7:6 I2S enable (11 = stereo), 4 direction (1 = Pi), 3/2 mute L/R (0),
 *   1 reserved, must be 1 (slave mode), 0 direct to EAR (0).
 * PI_I2S_ROUTE = stereo | Pi direction | slave = 0xC0 | 0x10 | 0x02.
 *
 * UNVERIFIED: AlpineNext 0.5.9's Pi-side tools (/opt/nextpi/bin/nextpi-player,
 * nextpi-play_*, nextspi.py) never write NR 0xA2, so there was no value to copy.
 * This value comes from the wiki bit fields above. Bit 4 (Pi vs Pi hat) is the
 * least certain bit; if the Pi's audio is silent, try 0xC2. Read back on the
 * Next with the link on, before any audio, was 0x02 (I2S off).
 */
#define PI_I2S_ROUTE    0xD2

#endif
