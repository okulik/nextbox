/* SPDX-License-Identifier: MIT */
/* The daemon's command line: its own options, --engine NAME, and everything else handed to the engine. */
#ifndef NBOPTS_H
#define NBOPTS_H
#include <stddef.h>
#include <stdint.h>
#include "audio.h"
#include "engine.h"

#define NB_DZRP_HOST_MAX 64    /* the longest HOST of --dzrp, with its end byte */
#define NB_DAEMON "nextboxd"
#define NB_STATS_SOCK "/run/" NB_DAEMON ".sock"
#define NB_LOCK_PATH "/run/" NB_DAEMON ".lock"
/* The output with no --device: the Mac's default device (Core Audio) on macOS, AUDIO_DEV_AUTO elsewhere (on the
 * Pi: a USB sound card when one is present, else the I2S, hw:0: audio_pick.h). */
#ifdef __APPLE__
#define NB_DEVICE_DEFAULT "default"
#else
#define NB_DEVICE_DEFAULT AUDIO_DEV_AUTO
#endif

#ifndef NEXTBOXD_VERSION
#define NEXTBOXD_VERSION "unknown"
#endif

typedef struct { const char *dev, *sock, *link, *lock, *dzrp, *spilock; unsigned period, periods; long seconds;
                 uint32_t spi_hz; int demo, attach_demo; const engine_t *eng; } nb_opts_t;

/* HOST:PORT into host (cap bytes, may be NULL) and *port (may be NULL); 0 ok, -1 not of that form */
int nb_dzrp_split(const char *s, char *host, size_t cap, uint16_t *port);

/* 0: run; 1: printed --version or --help, exit 0; 2: bad usage, reported on stderr, exit 2 */
int nb_parse_args(int argc, char **argv, const engine_t *const *engines, nb_opts_t *o);

#endif
