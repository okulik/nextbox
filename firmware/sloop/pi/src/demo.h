/* SPDX-License-Identifier: GPL-3.0-only */
/* nextboxd --demo: the fixed heavy load of spike 1b (SLOOP regress's cpu/mix/3parts_heavy_now_drums). */
#ifndef DEMO_H
#define DEMO_H
#include <stdint.h>
#include "stats.h"

typedef struct { uint64_t frame; unsigned chord; uint64_t next_chord, chord_len; stats_t *st; } demo_t;

int  demo_init(demo_t *d, stats_t *st);   /* after core_init; 0 ok, -1 unknown engine (reported) */
void demo_tick(demo_t *d);                /* once per core block, before rendering it; counts st->events */

#endif
