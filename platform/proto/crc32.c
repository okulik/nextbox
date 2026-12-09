/* SPDX-License-Identifier: MIT */
/* CRC-32 with a 16-entry (nibble) table, 64 bytes: see crc32.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include "crc32.h"

static const uint32_t crc32_tab[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

uint32_t crc32_update(uint32_t crc, const uint8_t *p, uint16_t n)
{
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ crc32_tab[crc & 15];
        crc = (crc >> 4) ^ crc32_tab[crc & 15];
    }
    return crc;
}
