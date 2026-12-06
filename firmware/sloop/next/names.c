/* SPDX-License-Identifier: GPL-3.0-only */
/* names: see names.h. In the shared page (shared.h), so every screen bank reaches the tables. No apostrophes in
 * this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "names.h"

#ifdef __SDCC
#pragma codeseg PAGE_56
#pragma constseg PAGE_56
#endif
#include "../proto/sloop_cmd.h"
#define SLB_NO_ENGINE             /* the engine of a bank row comes in the state */
#include "sloop_bank.h"
#define SL_IDS_NO_LANES           /* the names only */
#include "sloop_ids.h"

uint8_t nm_count(uint8_t track)
{
    return track == SLC_DRUMS ? SL_NKITS : SLB_N;
}

const char *nm_sound(uint8_t track, uint16_t s)
{
    if (s >= nm_count(track))
        return "?";
    return track == SLC_DRUMS ? sl_kit_name[s] : slb_name[s];
}

const char *nm_kind(uint8_t s)
{
    return s < SLB_N ? slb_kind_name[slb_kind[s]] : "";
}

const char *nm_engine(uint8_t e)
{
    return e < SL_NENGINES ? sl_engine_name[e] : 0;
}
