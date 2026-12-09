/* SPDX-License-Identifier: GPL-3.0-only */
/* song: SONG (spec 10.13, mockup m4-files.html screen 2).
 * C+O on TRACKS or DRUMS opens it (main.c act, ACT_PAGES), and V in the SAVE layer.
 * Plan 4 T9 gives it its row of screen_tab (screens.h) and these entries, which do nothing yet: T11 draws it.
 * The code and rodata are in the screen bank SB_SONG (screens.h, bank 30); main maps it before every call here.
 * Portable C: built by z88dk for the app and by cc for the host test. No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_SONG_H
#define SLOOP_SONG_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* Opens it: app_screen becomes SCREEN_SONG */
void song_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows, a key first (1 used, 0 main), a
 * message for 1.5 s (0 takes it away) */
void song_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t song_key(act_t a, uint8_t rep);
void song_help(const char *msg);

#endif
