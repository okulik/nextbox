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
#define SHOT_PERIOD_FRAMES 64u      /* the samples of a period (CORE_FRAMES a block, checked in shot_core.c) */
#define SHOT_RATE          44100u   /* the samples a second (CORE_RATE) */
#define SHOT_CHUNK_HDR     8u
#define SHOT_DUMP_MAX      16384u   /* STAT, PAT0..3, 8 page images of at most SLG_MAX, END: 12,052 at most */

/* The song image nxb (len bytes) opened as the app opens it (SLC_FILE SLF_TAKE_SONG, then the file hooks, which
 * call nxb_take), song mode on and PLAY, then blocks blocks of the core; the dump into out (at most max bytes).
 * Returns its length, or 0 (with a message on stderr) if a step fails. Once per process: SLOOP keeps global state. */
size_t shot_core_dump(const uint8_t *nxb, uint16_t len, uint32_t blocks, uint8_t *out, size_t max);

/* The Pi of the screenshots (`shot_core --serve NXB BLOCKS`, tools/shots/shot_draw.c): the song made ready as for the
 * dump, then the core answers the app, as nextboxd would, over the byte streams in (requests) and out (replies). A
 * session runs in a fork of the server, so each starts from the same moment of the song. The requests, a byte and
 * its arguments:
 *   SHOT_RQ_SESSION        a session begins: the reply below, with the state and every bulk slot;
 *   SHOT_RQ_CMD op a0..a4  a command of the app (the command hook, with the seq and the sum of a ring entry), applied
 *                          as it comes, with no cap a period (nextboxd takes the ring a period at a time);
 *   SHOT_RQ_EVENT s d1 d2 t   a key event of the app (the event hook), as it comes too;
 *   SHOT_RQ_PERIOD         a period: SHOT_PERIOD_BLOCKS blocks (what the commands asked for takes effect there, as
 *                          a stop), then the state, the dirty bulk slots and the file hooks, so the state is the one
 *                          after the blocks of the period; the reply below;
 *   SHOT_RQ_END            the session ends (its fork exits; the server waits for the next).
 * A reply is chunks as the dump has them: STAT (the layout version, then the state block), BLKk (slot k: its version,
 * then its image) for each slot that changed since the last reply (every slot at the start), then END. The server
 * returns 0 at the end of in, or 1 (with a message on stderr) if a step fails. */
#define SHOT_RQ_SESSION 'S'
#define SHOT_RQ_CMD     'C'
#define SHOT_RQ_EVENT   'K'
#define SHOT_RQ_PERIOD  'P'
#define SHOT_RQ_END     'Q'
int shot_core_serve(const uint8_t *nxb, uint16_t len, uint32_t blocks, int in, int out);

#endif
