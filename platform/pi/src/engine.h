/* SPDX-License-Identifier: MIT */
/* What the daemon needs from a sound engine (spec 5.6). The daemon owns threads, timing, ALSA, the link and the
 * stats; the engine renders and plays notes. Each engine defines `const engine_t <name>_engine;`. */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdint.h>
#include "stats.h"
#include "../../proto/nbnx.h"

typedef struct engine {
    const char *name;            /* --engine NAME */
    unsigned rate;               /* sample rate, e.g. 44100 */
    unsigned block_frames;       /* render() writes this many interleaved L,R frames; the period is a multiple */
    int  (*init)(void);          /* 0 ok */
    void (*render)(int16_t *out);
    void (*note)(uint32_t part, uint32_t note, uint32_t on);   /* part 0..3, from NBNX_EV_ON/OFF | part */
    /* The raw event hook, optional. When set, attach mode passes it every event of the attach (status, data1,
     * data2, tick), in ring order, on the audio thread before each block, and calls note for none of them.
     * NULL: the daemon decodes NBNX_EV_ON / NBNX_EV_OFF into note and ignores every other event. */
    void (*event)(const uint8_t ev[4]);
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
    /* Attach mode, the command ring and the state block (proto/nbnx.h). All three may be NULL. */
    const char *fwid;                     /* the firmware id its app writes (FWID); NULL: generic apps only */
    /* One command entry (seq, op, a0..a4, sum; the sum already checked), on the audio thread between blocks, in
     * ring order. Never called for NBNX_OP_PING, which the daemon answers itself. Returns an NBNX_RS_* code.
     * NULL: every op but PING is answered NBNX_RS_BADOP. */
    uint8_t (*command)(const uint8_t cmd[NBNX_CMD_LEN]);
    /* The state block: on the audio thread once per period, after that period's commands; writes at most max
     * bytes into buf and the layout version into *ver, returns the length (0: no state). */
    uint16_t (*state)(uint8_t *buf, uint16_t max, uint8_t *ver);
    /* Bulk images (slots 0..NBNX_BULK_SLOTS-1), all three optional. bulk_dirty: on the audio thread once per period,
     * after state; bit k set = slot k changed since the last call. bulk: slot's image into buf (at most max
     * bytes), its layout version into *ver, returns the length (0: none); called for each dirty bit, and for
     * every slot once after each attach. detached: on the audio thread, once per attach, after the all-notes-off
     * that ends it. */
    uint8_t  (*bulk_dirty)(void);
    uint16_t (*bulk)(uint8_t slot, uint8_t *buf, uint16_t max, uint8_t *ver);
    void     (*detached)(void);
    /* The file area (one image at a time, either way), both optional. file_poll: on the audio thread once per
     * period, after bulk_dirty, and never while a send or a take it asked for is in flight. Returns NB_FILE_NONE;
     * NB_FILE_SEND with an image in buf (*len bytes, at most max = NBNX_FILE_MAX) and its kind in *kind, which the
     * daemon writes into the file area (the send ends when the image has landed, when the mailbox drops it, or at a detach); or NB_FILE_TAKE:
     * read the image the Next wrote. file_taken: on the audio thread, once per take: ok 1 with the image (buf, len,
     * kind; buf is valid only during the call), ok 0 with len 0 when the take failed (a bad CRC, no image from the
     * Next, the area changed while read) or was cut by a detach (then just before the detached hook of that attach,
     * or just after it when the daemon drops the attach itself, e.g. on an audio failure). */
    int      (*file_poll)(uint8_t *buf, uint16_t max, uint16_t *len, uint8_t *kind);
    void     (*file_taken)(const uint8_t *buf, uint16_t len, uint8_t kind, int ok);
} engine_t;

#define NB_FILE_NONE 0
#define NB_FILE_SEND 1
#define NB_FILE_TAKE 2

/* The engine table. The build generates its definition from the engines it links (mk/pi.mk, nb_engine_table). */
extern const engine_t *const nb_engines[];   /* NULL-terminated; [0] is the default engine */

#endif
