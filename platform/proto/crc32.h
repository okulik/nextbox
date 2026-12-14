/* SPDX-License-Identifier: MIT */
/* CRC-32 (IEEE 802.3, reflected, polynomial 0xEDB88320) of the NBNX file images: plain C99, shared by the Next app
 * (z88dk) and nextboxd. No apostrophes in this file (z88dk pragma pre-pass). Start with CRC32_INIT, feed the bytes
 * in any pieces, end with crc32_final. */
#ifndef CRC32_H
#define CRC32_H
#include <stdint.h>

#define CRC32_INIT 0xFFFFFFFFu

uint32_t crc32_update(uint32_t crc, const uint8_t *p, uint16_t n);
#define crc32_final(c) ((uint32_t)(c) ^ 0xFFFFFFFFu)

#endif
