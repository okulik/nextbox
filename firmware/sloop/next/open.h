/* SPDX-License-Identifier: GPL-3.0-only */
/* open: OPEN, the file browser (spec 10.16, mockup m4-files.html screen 3).
 * A in the SAVE layer opens it (app_file FJ_OPEN_SCREEN). DELETE comes to it as a tap (screens.h SR_DELTAP).
 * Plan 4 T9 gives it its row of screen_tab (screens.h) and these entries, which do nothing yet: T13 draws it.
 * The code and rodata are in the screen bank SB_OPEN (screens.h, bank 32); main maps it before every call here.
 * Portable C: built by z88dk for the app and by cc for the host test. No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_OPEN_H
#define SLOOP_OPEN_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* The list page (app_list_page, main.c; T13 builds it, files.c reads a record of it for FJ_OPEN and FJ_DELETE),
 * one 8 KB page seen through MMU slot 7: from offset 0 an index of u16 offsets (LE, from the start of the page), one
 * per record, OL_IDX(i) for record i. A record: the length of the name kept (up to 40), 1 if the name was cut at 40,
 * its place in the folder listing (dirpos: the F_READDIR entries before it, the . and .. entries counted), the FAT
 * date and time, the sections byte (0xFF until its header is read), then the name kept (no NUL). files.c reads the
 * full name again from the folder at dirpos, and checks that it starts with the name kept. */
#define OL_IDX(i)   (2 * (uint16_t)(i))
#define OLR_LEN     0
#define OLR_CUT     1
#define OLR_DIRPOS  2
#define OLR_DATE    4
#define OLR_SEC     8
#define OLR_NAME    9
extern uint8_t app_list_page;     /* main.c: the page, 0 none */

/* Opens it: app_screen becomes SCREEN_OPEN (main sets the key mode, KL_LIST, at the switch) */
void open_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows, a key first (1 used, 0 main), a
 * message for 1.5 s (0 takes it away) */
void open_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t open_key(act_t a, uint8_t rep);
void open_help(const char *msg);

#endif
