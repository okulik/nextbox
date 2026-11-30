/* SPDX-License-Identifier: GPL-3.0-only */
/* SLOOP's headless adapter (firmware/host/preview.c) wrapped for plain C callers. */
#ifndef SLOOP_CORE_H
#define SLOOP_CORE_H
#include <stdint.h>

#define CORE_FRAMES 32          /* == SLOOP CTL */
#define CORE_RATE   44100       /* == SLOOP FS  */

void     core_init(void);
void     core_render(int16_t out[CORE_FRAMES * 2]);           /* interleaved L,R */
void     core_track(uint32_t k, uint32_t engine, uint32_t preset);
void     core_note(uint32_t k, uint32_t note, uint32_t on);   /* k 0..2 synth, 3 drums */
void     core_hit(uint32_t kit, uint32_t lane, uint32_t velocity);
int      core_track_has_preset(uint32_t k, uint32_t engine, uint32_t preset);  /* test hook */
void     core_poly_sustain(uint32_t k);  /* V_POLY, sustain 127, AMODE 0 (SLOOP regress's CPU-mix setup) */
void     core_play(uint32_t on);
void     core_panic(void);
uint32_t core_engine_id(const char *name);  /* UINT32_MAX if unknown */

#endif
