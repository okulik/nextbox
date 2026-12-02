/* SPDX-License-Identifier: GPL-3.0-only */
/* The daemon's command line: its own options, --engine NAME, and everything else handed to the engine. */
#ifndef NBOPTS_H
#define NBOPTS_H
#include <stdint.h>
#include "engine.h"

#define NB_DAEMON "sloopd"            /* Task 7 changes this one line to "nextboxd" */
#define NB_STATS_SOCK "/run/" NB_DAEMON ".sock"

#ifndef SLOOPD_VERSION
#define SLOOPD_VERSION "unknown"
#endif

typedef struct { const char *dev, *sock, *link; unsigned period, periods; long seconds; uint32_t spi_hz;
                 int demo; const engine_t *eng; } nb_opts_t;

/* 0: run; 1: printed --version or --help, exit 0; 2: bad usage, reported on stderr, exit 2 */
int nb_parse_args(int argc, char **argv, const engine_t *const *engines, nb_opts_t *o);

#endif
