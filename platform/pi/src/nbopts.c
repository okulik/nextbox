/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nbopts.h"
#include "spilock.h"

static void print_engines(FILE *f, const engine_t *const *engines)
{
    for (int k = 0; engines[k]; k++) fprintf(f, "%s%s", k ? ", " : "", engines[k]->name);
}

static void print_help(const engine_t *const *engines, const engine_t *eng)
{
    printf("usage: " NB_DAEMON " [options]\n"
           "Attach mode (the default) plays the note events of a Next app; --demo plays the engine's demo load.\n"
           "  --engine NAME   sound engine (default %s; this " NB_DAEMON " has: ", engines[0]->name);
    print_engines(stdout, engines);
    printf(")\n"
           "  --demo          play the demo load instead of waiting for a Next app\n"
           "  --attach-demo   attach mode with the demo load added (CPU measurements with a real app)\n"
           "  --period N      ALSA period in frames, a multiple of %u (default 64)\n"
           "  --periods N     ALSA periods, at least 2 (default 4)\n"
#ifdef __APPLE__
           "  --device DEV    output device: default (the Mac's output) or null for none\n"
#else
           "  --device DEV    ALSA device, or null for none (default " NB_DEVICE_DEFAULT ")\n"
           "                  " NB_DEVICE_DEFAULT ": a USB sound card when one is present, else hw:0 (the I2S)\n"
#endif
           "  --link L        spi, dzrp (CSpect) or loopback (default spi)\n"
           "  --dzrp HOST:PORT  CSpect's DeZog plugin, for --link dzrp (default 127.0.0.1:11000)\n"
           "  --spilock PATH  SPI bus lock file (default " SPILOCK_DEFAULT_PATH ")\n"
           "  --spi-hz HZ     SPI clock (default 2000000)\n"
           "  --sock PATH     stats socket (default " NB_STATS_SOCK ")\n"
           "  --lock PATH     one-daemon lock file (default " NB_LOCK_PATH ")\n"
           "  --seconds N     stop after N seconds (default 0: run until stopped)\n"
           "  --version, --help\n", eng->block_frames);
    if (eng->usage) printf("%s options:\n%s", eng->name, eng->usage);
}

/* HOST:PORT into host (cap bytes, may be NULL) and *port; 0 ok, -1 not of that form */
int nb_dzrp_split(const char *s, char *host, size_t cap, uint16_t *port)
{
    const char *c = strrchr(s, ':');
    if (!c || c == s) return -1;
    char *end;
    long p = strtol(c + 1, &end, 10);
    if (!c[1] || *end || p < 1 || p > 65535 || (host && (size_t)(c - s) >= cap)) return -1;
    if (host) { memcpy(host, s, (size_t)(c - s)); host[c - s] = 0; }
    if (port) *port = (uint16_t)p;
    return 0;
}

int nb_parse_args(int argc, char **argv, const engine_t *const *engines, nb_opts_t *o)
{
    *o = (nb_opts_t){ .dev = NB_DEVICE_DEFAULT, .sock = NB_STATS_SOCK, .link = "spi", .lock = NB_LOCK_PATH,
                      .dzrp = "127.0.0.1:11000", .spilock = SPILOCK_DEFAULT_PATH, .period = 64, .periods = 4,
                      .seconds = 0, .spi_hz = 2000000, .demo = 0, .attach_demo = 0, .eng = engines[0] };
    /* --engine first, wherever it is (the last one wins), so the engine's options go to the right engine */
    const char *name = NULL;
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--engine")) name = argv[++i];
    if (name) {
        o->eng = NULL;
        for (int k = 0; engines[k]; k++) if (!strcmp(engines[k]->name, name)) o->eng = engines[k];
        if (!o->eng) {
            fprintf(stderr, NB_DAEMON ": unknown engine '%s'; this " NB_DAEMON " has: ", name);
            print_engines(stderr, engines);
            fputc('\n', stderr);
            return 2;
        }
    }
    const engine_t *eng = o->eng;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        int more = i + 1 < argc;
        if (!strcmp(a, "--version")) { printf(NB_DAEMON " %s\n", NEXTBOXD_VERSION); return 1; }
        else if (!strcmp(a, "--help")) { print_help(engines, eng); return 1; }
        else if (!strcmp(a, "--demo")) o->demo = 1;
        else if (!strcmp(a, "--attach-demo")) o->attach_demo = 1;
        else if (!strcmp(a, "--engine") && more) i++;          /* resolved above */
        else if (!strcmp(a, "--period") && more) o->period = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--periods") && more) o->periods = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--device") && more) o->dev = argv[++i];
        else if (!strcmp(a, "--sock") && more) o->sock = argv[++i];
        else if (!strcmp(a, "--lock") && more) o->lock = argv[++i];
        else if (!strcmp(a, "--seconds") && more) o->seconds = atol(argv[++i]);
        else if (!strcmp(a, "--dzrp") && more) o->dzrp = argv[++i];
        else if (!strcmp(a, "--spilock") && more) o->spilock = argv[++i];
        else if (!strcmp(a, "--link") && more) o->link = argv[++i];
        else if (!strcmp(a, "--spi-hz") && more) o->spi_hz = (uint32_t)strtoul(argv[++i], NULL, 0);
        else {
            int n = eng->option ? eng->option(argc, argv, i) : 0;
            if (n < 0) return 2;                                 /* the engine said why */
            if (n == 0) { fprintf(stderr, NB_DAEMON ": bad argument '%s'\n", a); return 2; }
            i += n - 1;
        }
    }
    if (o->period == 0 || o->period % eng->block_frames || o->periods < 2) {
        fprintf(stderr, NB_DAEMON ": --period must be a multiple of %u, --periods at least 2\n", eng->block_frames);
        return 2;
    }
    if (strcmp(o->link, "spi") && strcmp(o->link, "dzrp") && strcmp(o->link, "loopback")) {
        fprintf(stderr, NB_DAEMON ": --link must be spi, dzrp or loopback\n");
        return 2;
    }
    char dz_host[NB_DZRP_HOST_MAX];
    if (nb_dzrp_split(o->dzrp, dz_host, sizeof dz_host, NULL) != 0) {
        fprintf(stderr, NB_DAEMON ": --dzrp must be HOST:PORT\n");
        return 2;
    }
    if (o->spi_hz == 0) { fprintf(stderr, NB_DAEMON ": --spi-hz must be > 0\n"); return 2; }
    if (o->spi_hz > 2000000)   /* Task 13: every read came back wrong at 4 and 8 MHz, and the link cannot tell */
        fprintf(stderr, NB_DAEMON ": WARNING: --spi-hz %u: the KS3 corrupts SPI reads above 2000000 (4 and 8 MHz "
                "measured), silently (link_errors stays 0)\n", o->spi_hz);
    if (o->demo && (!eng->demo_init || !eng->demo_tick)) {   /* a demo load is the pair */
        fprintf(stderr, NB_DAEMON ": --demo: engine %s has no demo load\n", eng->name);
        return 2;
    }
    if (o->attach_demo && o->demo) {
        fprintf(stderr, NB_DAEMON ": --attach-demo is attach mode; it cannot be used with --demo\n");
        return 2;
    }
    if (o->attach_demo && (!eng->demo_init || !eng->demo_tick)) {
        fprintf(stderr, NB_DAEMON ": --attach-demo: engine %s has no demo load\n", eng->name);
        return 2;
    }
    if (eng->check_options && eng->check_options(o->demo) != 0) return 2;   /* the engine said why */
    return 0;
}
