/* SPDX-License-Identifier: GPL-3.0-only */
/* saveas: SAVE AS, typing a name (spec 10.17, mockup m4-files.html screen 4).
 * D in the SAVE layer opens it (app_file FJ_SAVEAS_SCREEN). DELETE comes to it as a tap (screens.h SR_DELTAP).
 * Plan 4 T9 gives it its row of screen_tab (screens.h) and these entries, which do nothing yet: T14 draws it.
 * The code and rodata are in the screen bank SB_OPEN (screens.h, bank 32); main maps it before every call here.
 * Portable C: built by z88dk for the app and by cc for the host test. No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_SAVEAS_H
#define SLOOP_SAVEAS_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* Opens it: app_screen becomes SCREEN_SAVEAS (main sets the key mode, KL_TEXT, at the switch) */
void saveas_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows, a key first (1 used, 0 main), a
 * message for 1.5 s (0 takes it away) */
void saveas_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t saveas_key(act_t a, uint8_t rep);
void saveas_help(const char *msg);

#endif
