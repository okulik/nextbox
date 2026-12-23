/* SPDX-License-Identifier: GPL-3.0-only */
/* SLOOP's file images (spec 10.5): the song (.nxb) and the settings the Pi keeps. A chunk is a 4-letter tag, a u32 LE
 * length, then the bytes.
 *   .nxb, in this order: NXB1 (16: fmt 1, mask (bit s: section s present), appver u16 LE, fwid "fm1" NUL-padded to
 *   8, 4 zero bytes), SONG (36: SLOOP's arr_config_t), LOOP (3,816: proj_capture of the working loop), SECA..SECD
 *   (3,816 each: proj_slot[s], only the used ones), CRC  (4: CRC-32 of every byte before it).
 *   The settings: NXC1 (16, as NXB1 with mask 0), UPB0 and UPB1 (SLOOP's user-preset banks, upreset.c up_bank_t),
 *   FAVS (32: SLOOP's favourites, ui.c fav[16], u16 LE), HOME (5: HOME's settings, sloop_page.c: COLOR 0..4, FILTER
 *   RESO 0..10, STEP ADVANCE OFF 0..1, DRUM PREVIEW ON 0..1, VOL 0..100; 4 in a file from before VOL). No CRC  chunk: the Next adds OPTS, NAME and CRC  to it
 *   on the card, which cfg_take skips.
 * Built inside sloop_core.c (sloop_files.c); called on the audio thread with the transport stopped (the file job). */
#ifndef SLOOP_FILES_H
#define SLOOP_FILES_H
#include <stdint.h>

#define SLA_VERSION 0x0400          /* appver: milestone 4 */
#define NXB_OK    0
#define NXB_BAD   1                 /* not an image, a bad CRC, a bad FUN6, a chunk missing or past the end */
#define NXB_NEWER 2                 /* fmt > 1: made by a newer SLOOP on the Next */

#define NXB_HDR_LEN  16             /* NXB1, NXC1 */
#define NXB_SONG_LEN 36             /* SONG: arr_config_t */
#define NXB_PROJ_LEN 3816           /* LOOP, SECx: project_t (FUN6) */
#define NXB_MAX      19200          /* the image of a song with all four sections */
#define NXC_UPB_LEN  3080           /* UPB0, UPB1: up_bank_t */
#define NXC_FAVS_LEN 32             /* FAVS */
#define NXC_HOME_LEN 5              /* HOME */
#define NXC_HOME_OLD 4              /* HOME from before VOL: its first four values */
#define NXC_LEN      6253           /* the Pi's settings image */

/* The song image into buf: its length, or 0 if max is too small (NXB_MAX always holds it). */
uint16_t nxb_make(uint8_t *buf, uint16_t max);
/* A song image: everything is checked first; then the loop is applied as project.c project_apply does (the transport
 * stops), the sections come from SECx (absent ones empty, as project_erase leaves them) and the order from SONG.
 * Song mode goes on when the order plays (arr_valid over the sections taken) and is not the one SLOOP boots with
 * (arr_defaults: its count, loop flag and entries up to the count), and SONG REC is not armed; else loop mode.
 * NXB_OK, or NXB_BAD / NXB_NEWER and nothing changed. */
int      nxb_take(const uint8_t *buf, uint16_t len);
/* The settings image into buf: its length (NXC_LEN), or 0 if max is too small. */
uint16_t cfg_make(uint8_t *buf, uint16_t max);
/* A settings image: NXC1 first; OPTS, NAME, CRC  and unknown chunks are skipped. A missing UPB0, UPB1 or FAVS, or one
 * not of SLOOP's layout (upreset.c up_bank_check), leaves that empty; a missing HOME, or one neither 5 nor 4 long,
 * gives the defaults (SLOOP's MONO, OFF, STEP ADVANCE ON, DRUM PREVIEW OFF, and VOL 100), one 4 long (from before
 * VOL) VOL 100, and a value out of its range its default. NXB_OK, or NXB_BAD / NXB_NEWER and nothing changed. */
int      cfg_take(const uint8_t *buf, uint16_t len);
/* FNV-1a over the bytes nxb_make would write, without the header's appver and the CRC  chunk (which covers it): the
 * song, the same whatever SLOOP on the Next made it. For tests. */
uint32_t nxb_song_digest(void);

/* User sounds and favourites, the settings image's contents (sloop_edit.c drives them: SLC_USER, SLC_FAV). */
int      core_user_store(uint32_t k);     /* upreset.c up_store: the selected part's sound into user slot k (0..31),
                                           * named as SLOOP names it ("ANALOG 06"). 0, or 1 (the drum track, k > 31) */
int      core_user_used(uint32_t k);      /* upreset.c up_used */
int      core_user_load(uint32_t k);      /* upreset.c up_load: user slot k into the selected part. 0, or 1 (empty, the
                                           * drum track) */
int      core_user_erase(uint32_t k);     /* upreset.c up_put(k, 0): slot k empty. 0, or 1 (k > 31) */
uint32_t core_user_of(uint32_t k);        /* ui.c user_of: the user slot track k's sound came from, 32 none */
/* ui.c fav_toggle with the entry given (a factory sound's BANK index, or 0x8000 | a user slot): 1 adds it at the end,
 * 0 removes it (the order kept). 0 done, 1 already there (add), 2 full (16), 3 not there (remove) */
int      core_fav_toggle(uint32_t key, int add);
uint16_t core_fav(uint32_t i);            /* fav[i], 0xFFFF none */
void     cfg_clear(void);                 /* no user sound, no favourite (as SLOOP with nothing in its flash) */

/* test hook: proj_slot[s] as it lies in memory (NXB_PROJ_LEN bytes) */
const uint8_t *core_section_bytes(uint32_t s);

#endif
