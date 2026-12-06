/* SPDX-License-Identifier: GPL-3.0-only */
/* tracks: the TRACKS screen (spec 10.2, docs/mockups/tracks.html), drawn through scr.h at the cells of layout.h.
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_tracks.c, with tests/scr_host.c).
 * No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Colours (spec 10.2, with the style table of scr.h): the selected track has its tile, name, engine and steps in
 * its track colour; the steps of the others are in the two-thirds shade (TL_STEP_MID), the drum track in G3
 * (TL_STEP_G3), and so is a silent track (muted, level 0, or another track soloed); steps beyond the length are
 * blank. The selected dial has the white frame.
 *
 * Tiles from TL_COUNT up are this screen own: tracks_draw defines them on each full draw (the dials, the BPM
 * digits, the transport, the track numbers and section letters on their DIM boxes), as another screen (cards.h)
 * uses them while it shows. The dial cells stay blank until a state has drawn the rings.
 *
 * The code and rodata are in the screen bank SB_TRACKS (screens.h): main maps it before every call here. */
#ifndef SLOOP_TRACKS_H
#define SLOOP_TRACKS_H
#include <stdint.h>
#include "model.h"
#include "dials.h"

/* Call it once per frame. full: the screen is drawn from scratch (the first call, and the first state after an
 * attach); v may be 0 (no state yet), and then only what needs no state is drawn (the frame, the labels, the
 * key-help line). Otherwise diff (sl_diff) says what changed in v since the last call: only those parts are drawn
 * again, and of those only what differs from what is on the screen. The white frame follows d->sel; the
 * key-help line counts its 1.5 s here. */
void tracks_draw(const sl_view_t *v, const dials_t *d, sl_diff_t diff, uint8_t full);

/* The key-help line shows msg (NOT YET) for 1.5 s, then goes back to the status or the default help. */
void tracks_help(const char *msg);

/* A message that stays on the key-help line until tracks_status(0) (NO PI). A tracks_help message goes over it. */
void tracks_status(const char *msg);

/* A screen of another bank takes over (the cards): tracks_help and tracks_status keep their message without
 * drawing it (the status shows again with the next full draw; a tracks_help message is dropped). The REC screens
 * share this key-help line (trk_help_on), so a switch between TRACKS and REC keeps it. */
void tracks_leave(void);

#define TRACKS_HELP_FRAMES 75   /* 1.5 s at 50 frames per second */

/* ---- for rec.c, in the same bank (screens.h SB_TRACKS) ---- */

/* The tiles of TRACKS below this one are the transport and the section letters, which REC draws with these
 * helpers; REC pools the tiles from here to 255 (rec.h) */
#define TRK_POOL0 172

/* The header parts that need no state, on a cleared screen: BPM, SONG, the section badges, the rule under it */
void trk_head_static(void);
/* The transport (a triangle playing, a square stopped) and bar.beat with the beat lights (pos -1: stopped) */
void trk_transport(uint8_t playing);
void trk_barbeat(int8_t pos);
/* The white frame round dial k (on), or the rule and blanks again (off) */
void trk_frame(uint8_t k, uint8_t on);
/* s centred on the left edge of column x */
void trk_centred(uint8_t x, uint8_t y, const char *s, uint8_t pal);
/* Cell (x, y) of a ring round (cx, cy) pixels (across 0..639, down 0..255), radii ri..ro pixels across (half as
 * many rows down: ri 0 is a disc), in colour index c, into the 32 bytes of d (a tile definition) */
void trk_ring_cell(uint8_t *d, uint8_t x, uint8_t y, int16_t cx, int16_t cy, uint8_t ro, uint8_t ri, uint8_t c);
/* The key-help line is drawn by this bank with dflt as its text when no message shows (REC: its own help) */
void trk_help_on(const char *dflt);
/* Once per frame: the 1.5 s of a tracks_help message (tracks_draw calls it itself) */
void trk_help_tick(void);

#endif
