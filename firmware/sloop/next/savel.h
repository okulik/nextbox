/* SPDX-License-Identifier: GPL-3.0-only */
/* savel: the SAVE layer (spec 10.12, mockup m4-files.html screen 1).
 * S+O opens it (main.c act, ACT_LAYER); its tiles store and play the sections, start the file jobs (app_file) and
 * open SONG.
 * Plan 4 T9 gives it its row of screen_tab (screens.h) and these entries, which do nothing yet: T11 draws it.
 * The code and rodata are in the screen bank SB_SONG (screens.h, bank 30); main maps it before every call here.
 * Portable C: built by z88dk for the app and by cc for the host test. No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_SAVEL_H
#define SLOOP_SAVEL_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* Opens it: app_screen becomes SCREEN_SAVE (main sets the key mode, KL_TILES, at the switch) */
void savel_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows, a key first (1 used, 0 main), a
 * message for 1.5 s (0 takes it away) */
void savel_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t savel_key(act_t a, uint8_t rep);
void savel_help(const char *msg);

#endif
