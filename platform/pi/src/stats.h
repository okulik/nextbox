/* SPDX-License-Identifier: MIT */
#ifndef STATS_H
#define STATS_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t blocks, xruns, events, ev_dropped;
    uint32_t render_ns_avg, render_ns_max;    /* per 32-frame core block */
    /* Render time of one full ALSA period (all its core blocks). Spike 1b gate: xruns=0 over 30 min AND
     * period_ns_max < period time (then 128 frames = 2,902,494 ns; the default is 64 frames = 1,451,247 ns since
     * spike 1c). render_ns_max x blocks-per-period is NOT the gate: the worst blocks did not come back to back in
     * the soaks. render_ns_max is informational. */
    uint32_t period_ns_avg, period_ns_max;
    uint32_t poll_us_max, spi_us_max;         /* filled by Task 12 */
    uint32_t key_to_dac_us_max;               /* Task 12: event read -> estimated DAC time */
    uint32_t link_errors;                     /* Task 12: SPI link errors (not busy) seen by the mailbox */
    uint32_t attached;                        /* attach mode: 1 while playing for a Next app (main thread) */
    int32_t page;                             /* the mailbox page while attached; printed as -1 otherwise */
    uint32_t bad;                             /* mailbox thread: bad events and commands since the attach */
    uint32_t cmds;                            /* mailbox thread: valid commands since the attach */
    uint32_t state_writes;                    /* mailbox thread: state block writes since the attach */
    uint32_t k2s_us_max, k2s_us_avg;          /* audio thread: key press (Z80 tick) -> estimated DAC time, known keys only */
    uint32_t slot_writes;                     /* mailbox thread: complete bulk slot writes since the attach */
} stats_t;

void stats_block(stats_t *s, uint32_t render_ns);          /* counts a block; EWMA avg (1/64), running max */
void stats_period(stats_t *s, uint32_t render_ns);         /* one whole period: EWMA avg (1/64), running max */
void stats_k2s(stats_t *s, uint32_t us);                   /* one key-to-sound sample: EWMA avg (1/64), running max */
int  stats_format(const stats_t *s, char *buf, size_t n);  /* one "key=value ..." line ending in \n */
int  stats_serve(const char *sock_path, const stats_t *s); /* thread; replies stats_format() per connection; 0 ok */

#endif
