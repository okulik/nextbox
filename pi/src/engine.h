/* SPDX-License-Identifier: GPL-3.0-only */
/* What the daemon needs from a sound engine (spec 5.2). The daemon owns threads, timing, ALSA, the link and the
 * stats; the engine renders and plays notes. Each engine defines `const engine_t <name>_engine;`. */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdint.h>
#include "stats.h"

typedef struct engine {
    const char *name;            /* --engine NAME */
    unsigned rate;               /* sample rate, e.g. 44100 */
    unsigned block_frames;       /* render() writes this many interleaved L,R frames; the period is a multiple */
    int  (*init)(void);          /* 0 ok */
    void (*render)(int16_t *out);
    void (*note)(uint32_t part, uint32_t note, uint32_t on);   /* part 0..3, from SLNX_EV_ON/OFF | part */
    void (*panic)(void);         /* all notes off */
    /* Engine options: called for each argument the daemon does not know, argv[i]. Returns how many argv entries
     * it consumed (1 or 2), 0 if it does not know the option, -1 if the option is bad (it reports why).
     * NULL: the engine has no options. */
    int  (*option)(int argc, char **argv, int i);
    const char *usage;           /* its options' lines for --help, each ending in \n; may be NULL */
    int  (*check_options)(int demo);      /* after parsing, e.g. --preset is attach mode only; 0 ok; may be NULL */
    int  (*attach_setup)(void);           /* attach mode, after init, e.g. --preset's track sound; 0 ok; may be NULL */
    const char *(*describe)(void);        /* attach-mode startup text, e.g. "track 0 ANALOG:17"; may be NULL */
    /* The demo load comes as a pair: both set, or the engine has no demo load and --demo is refused. */
    int  (*demo_init)(stats_t *st);       /* --demo, after init; 0 ok */
    void (*demo_tick)(void);              /* --demo: once per block, before render */
} engine_t;

/* The engine table. The build generates its definition from the engines it links (pi/Makefile). */
extern const engine_t *const nb_engines[];   /* NULL-terminated; [0] is the default engine */

#endif
