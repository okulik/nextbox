/* SPDX-License-Identifier: GPL-3.0-only */
/* Built from SLOOP (isod89) firmware/host/preview.c, included below. */
#include <stdint.h>
#include <string.h>
#define __attribute__(x)
#include "../../third_party/sloop-fm1/firmware/host/preview.c"
#include "sloop_core.h"

_Static_assert(CORE_FRAMES == CTL, "CORE_FRAMES must equal SLOOP CTL");
_Static_assert(CORE_RATE == FS, "CORE_RATE must equal SLOOP FS");

void core_init(void) { preview_init(); }

void core_render(int16_t out[CORE_FRAMES * 2])
{
    fm6_poll();
    mix_block(block, CTL);
    for (uint32_t i = 0; i < CTL * 2; i++) out[i] = (int16_t)clamp(block[i], -32768, 32767);
}

void core_track(uint32_t k, uint32_t engine, uint32_t preset) { preview_track(k, engine, preset); }
void core_poly_sustain(uint32_t k)
{
    preview_param(k, P_VOICE, V_POLY);
    preview_param(k, P_SUS, 127);
    preview_param(k, P_AMODE, 0);
}
void core_note(uint32_t k, uint32_t note, uint32_t on) { preview_note(k, note, on); }
void core_hit(uint32_t kit, uint32_t lane, uint32_t velocity) { preview_hit(kit, lane, velocity); }
void core_play(uint32_t on) { preview_play(on); }
void core_panic(void) { preview_panic(); }

uint32_t core_engine_id(const char *name)
{
    for (uint32_t i = 0; i < NENGINES; i++)
        if (strcmp(ENGINES[i]->name, name) == 0) return i;
    return UINT32_MAX;
}
