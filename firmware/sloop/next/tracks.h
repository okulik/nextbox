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
 * Tiles from TL_COUNT up are this screen own: tracks_draw defines them (the dials, the BPM digits, the
 * transport, the track numbers and section letters on their DIM boxes). */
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
void tracks_draw(const sl_view_t *v, const dials_t *d, uint16_t diff, uint8_t full);

/* The key-help line shows msg (NOT YET) for 1.5 s, then goes back to the status or the default help. */
void tracks_help(const char *msg);

/* A message that stays on the key-help line until tracks_status(0) (NO PI). A tracks_help message goes over it. */
void tracks_status(const char *msg);

#define TRACKS_HELP_FRAMES 75   /* 1.5 s at 50 frames per second */

#endif
