/* SPDX-License-Identifier: GPL-3.0-only */
/* names: the name tables of sloop_bank.h (the preset bank) and sloop_ids.h (engines, kits) in one translation
 * unit. They are static in those headers, and zsdcc keeps a copy in every file that includes them, so the screens
 * reach them through these functions, from the shared page (shared.h), which every screen bank can call.
 * Portable C (z88dk and the host tests). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_NAMES_H
#define SLOOP_NAMES_H
#include <stdint.h>

/* The sounds track can have: SLB_N bank rows (tracks 0..2) or SL_NKITS kits (track 3, the drums) */
uint8_t nm_count(uint8_t track);
/* The name of sound s on track (a bank row, or a kit on track 3); "?" out of range */
const char *nm_sound(uint8_t track, uint16_t s);
/* The kind tag of bank row s (BASS, KEYS ...) */
const char *nm_kind(uint8_t s);
/* The name of engine e, or 0 out of range (SLS_ENGINE_DRUMS) */
const char *nm_engine(uint8_t e);

#endif
