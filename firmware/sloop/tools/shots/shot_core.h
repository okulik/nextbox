/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_core: what nextboxd would send the Next with House One playing, for the screenshots of the manual. SLOOP's core
 * runs behind the fm1 engine table (engine_sloop.c) through the calls nextboxd makes: init, then once a period the
 * commands, the state block, the dirty bulk images and the file hooks, and the blocks between.
 *
 * The dump is a series of chunks: a 4-byte tag, a u32 LE length, then the bytes. In this order:
 *   STAT  the state block (proto/sloop_state.h, SLS_LEN bytes), as the state hook writes it;
 *   PAT0  .. PAT3: the pattern image of each track (proto/sloop_pattern.h, SLP_IMAGE_LEN bytes), bulk slots 0..3;
 *   PGxx  the page image of button xx (proto/sloop_page.h, two hex digits: PG00 ENV .. PG07 HOME), bulk slot SLG_SLOT
 *         with that button's view applied, for every button SLG_B_ENV .. SLG_B_HOME;
 *   END   length 0. */
#ifndef SHOTS_SHOT_CORE_H
#define SHOTS_SHOT_CORE_H
#include <stddef.h>
#include <stdint.h>

#define SHOT_PERIOD_BLOCKS 2u       /* nextboxd's default period, 64 frames: two blocks of the core */
#define SHOT_CHUNK_HDR     8u
#define SHOT_DUMP_MAX      16384u   /* STAT, PAT0..3, 8 page images of at most SLG_MAX, END: 12,052 at most */

/* The song image nxb (len bytes) opened as the app opens it (SLC_FILE SLF_TAKE_SONG, then the file hooks, which
 * call nxb_take), song mode on and PLAY, then blocks blocks of the core; the dump into out (at most max bytes).
 * Returns its length, or 0 (with a message on stderr) if a step fails. Once per process: SLOOP keeps global state. */
size_t shot_core_dump(const uint8_t *nxb, uint16_t len, uint32_t blocks, uint8_t *out, size_t max);

#endif
