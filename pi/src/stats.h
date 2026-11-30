/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef STATS_H
#define STATS_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t blocks, xruns, events, ev_dropped;
    uint32_t render_ns_avg, render_ns_max;    /* per 32-frame core block */
    uint32_t poll_us_max, spi_us_max;         /* filled by Task 12 */
    uint32_t key_to_dac_us_max;               /* Task 12: event read -> estimated DAC time */
} stats_t;

void stats_block(stats_t *s, uint32_t render_ns);          /* counts a block; EWMA avg (1/64), running max */
int  stats_format(const stats_t *s, char *buf, size_t n);  /* one "key=value ..." line ending in \n */
int  stats_serve(const char *sock_path, const stats_t *s); /* thread; replies stats_format() per connection; 0 ok */

#endif
