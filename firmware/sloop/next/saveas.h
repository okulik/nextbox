/* SPDX-License-Identifier: GPL-3.0-only */
/* saveas: SAVE AS, typing a name (spec 10.17, mockup m4-files.html screen 4), drawn through scr.h at the cells of
 * layout.h (LA_*, the header LV_*). D in the SAVE layer opens it (app_file FJ_SAVEAS_SCREEN, the layer closed first:
 * the screen it came from is the one under the layer); BREAK goes one level up, back to the SAVE layer (as OPEN,
 * open.h), and the song keeps its name.
 *
 * The field starts with the current name (files_title: its first 32 characters, a longer name from elsewhere cut),
 * the cursor after it. What is typed or rubbed out, and the cursor, stay across BREAK for the same song (the next
 * opening finds them); a started save, or another song, fills the field again from the name; the name is
 * app_fname (files.h, resident) as it is typed. Its keys (saveas_key, KL_TEXT: main
 * sets it at the switch): a character (ACT_CHAR: letters as capitals, digits, space, S+J -, S+0 _, full stop) goes in
 * at the cursor, up to 32; LEFT and RIGHT (ACT_DIAL_CHANGE, with C+ too) move the cursor (C+5..8 type nothing:
 * Deviation 2, spec row 111); DELETE (SR_DELTAP: ACT_CLEAR at the press) rubs out the character before it. ENTER: an
 * empty name, or one of only spaces and dots, says NAME?; else app_file(FJ_SAVEAS): FR_STARTED goes back to the
 * screen it came from, FR_EXISTS (another file has the name, no case; the song own name is not another) asks ENTER
 * AGAIN: REPLACE, and a second ENTER within 3 s gives app_file(FJ_SAVEAS_FORCE); any key between, or 3 s, and it asks
 * again; a refusal stays, its reason on the help line (main shows it through saveas_help). Every other key is taken
 * and does nothing (ENTER, comma, the tempo keys and the arrows never reach main from here), but EDIT (undo, redo)
 * and SPACE (ACT_PLAY, as files_held may give it back), which go to main.
 * The other songs are listed underneath, the names only, from the list of open.c (open.h: open_list_start when it
 * opens, open_list_step in each draw until it answers 1, READING meanwhile; its leave is open_leave, which closes the
 * folder and undoes the styles). The contract of app_file (files.h): nothing here maps another bank before it.
 *
 * The code, rodata and variables (saveas_ram, open_ram.asm) are in the screen bank SB_OPEN (screens.h, bank 32), with
 * open.c, whose header, fields and list it uses (open.h); main maps it before every call here. Portable C: built by
 * z88dk for the app and by cc for the host test (tests/test_saveas.c, with open.c and tests/esx_fake.c). No
 * apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_SAVEAS_H
#define SLOOP_SAVEAS_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* Opens it: app_screen becomes SCREEN_SAVEAS (main sets the key mode, KL_TEXT, at the switch); the field keeps what was
 * typed for the same song, else it is the current name; the list is read again from the next draw on */
void saveas_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (v 0: no state yet; the listing goes on
 * here), a key first (1 used, 0 main), a message for 1.5 s (0 takes it away). Its leave is open_leave (open.h). */
void saveas_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t saveas_key(act_t a, uint8_t rep);
void saveas_help(const char *msg);
#ifndef __SDCC
void saveas_forget(void);         /* host tests: the typed name is forgotten (a new run) */
#endif

#endif
