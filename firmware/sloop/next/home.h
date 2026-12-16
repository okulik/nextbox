/* SPDX-License-Identifier: GPL-3.0-only */
/* home: HOME (S+BREAK, the menu of SLOOP) and the ABOUT of Nextbox, with its logo (spec 10.20, rows 171, 176, 177,
 * 200; the mockups docs/mockups/m5b-sound.html screen 8 for HOME, m5b-about-o2.html design B for ABOUT, m5b-logo.html
 * option D for the logo).
 *
 * HOME draws the page image of SLG_B_HOME (proto/sloop_page.h, bulk slot 4 on the view SLV_HOME): one card a tab
 * (SCREEN, AUDIO, SEQ, SYSTEM), each value a row. The look:
 *   - row 0 HOME (before the first image: the link text in its place), and on the right the tab and its number
 *     (SEQ 3/4); a rule under it;
 *   - the tab line in the medium text (the app font twice as tall), the current tab white on G1, the others dim;
 *   - each row its knob bar (white on the row in use), K1..K4 in the knob colour, its name, and its value in the big
 *     text (unscii at 4 x on the quadrant tiles, as the page screens), white in the white frame of the row in use;
 *   - the help lines under the rows.
 * Its keys: semicolon and double quote change the tab (a tab of the Next only: the image holds all four), UP and DOWN
 * pick the row, LEFT and RIGHT send SLC_PAGE (SLG_B_HOME, tab x 4 + row, one step: SLOOP moves one value a command,
 * the sign only), 0 steps the row (OCT+ on the FM-1) or, on ABOUT (an action, SLG_VF_ACTION), opens ABOUT; 1 or
 * BREAK goes back to TRACKS. The note keys do not play (HOME_KL). The first draw clears the screen and draws the rules,
 * the help rows, the status bar and the title HOME until the first image of HOME comes, and an image of another
 * button is never drawn.
 *
 * ABOUT is the text of the Next, in the order of row 176 as the owner changed it at O2 (design B of the O2 mockup,
 * without FOR THE SPECTRUM NEXT): the logo (12 x 6 tiles, its own colours) and beside it NEXTBOX at 2 x (the app font
 * doubled across and down, 2 x 2 tiles a letter) over the lines of the project; a rule; the lines of SLOOP, and
 * Felucca dim. 1 or BREAK goes back to the SYSTEM tab of HOME.
 *
 * Both draw through a diff (row 174): each row of the screen is made in a line buffer and written with row_diff, so
 * only the cells that changed are written. COLOR (theme.h): each full draw loads the styles of the theme of the state
 * (sl_view_t.theme); a new theme draws the screen again.
 *
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_home.c). No apostrophes in this file
 * (z88dk pragma pre-pass). The code and rodata are in the screen bank SB_HOME (screens.h, bank 34, from 0xC000 up to
 * its buffers at 0xFC00); its variables in the section, the image (where pg_fetch copies with the second bulk page in
 * slot 6) and the line at fixed addresses in its second page, slot 7 (home_ram.asm). */
#ifndef SLOOP_HOME_H
#define SLOOP_HOME_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "scr.h"

/* The tiles of these screens (TL_COUNT and up), defined by each full draw. HOME and ABOUT share the range: each full
 * draw defines the tiles of its own screen (a switch between the two is a full draw, main.c draw), so ABOUT leaves
 * the knob bar alone and HOME the logo; on a switch, the tiles both use (164..187) are defined only once no cell
 * shows them (home.c home_tab_draw). uint8_t: zsdcc warns (158) when an int constant above 127
 * goes to a uint8_t parameter. */
#define HM_TBAR   ((uint8_t)163)  /* HOME: the knob bar of a row, a column of 4 pixels in the middle of the cell, ink */
#define HM_TQUAD  ((uint8_t)163)  /* + q, q = 1..15: a cell of 2 x 2 glyph pixels (tiletext.h SC_B); q = 0: tile 0 */
#define HM_TTALL  ((uint8_t)179)  /* + 2 k, + 2 k + 1: the medium glyph of character k of the tab line, top, bottom */
#define HM_NTALL  20              /* characters of the tab line in the medium text (the others: the app font) */
#define HM_TNAME  ((uint8_t)164)  /* ABOUT: + 4 k .. + 4 k + 3, the letter k of NEXTBOX at 2 x (top left, top right, */
#define AB_NAME_NT 6              /* bottom left, bottom right): its 6 kinds of letter, the second X as the first */
/* ABOUT: the logo at HM_TLOGO, its last tile 255 (home.c: it comes from the generated nextbox_logo.h) */

/* The cells. A row of HOME: its label row HM_ROW_Y(i), the white frame from the row above it to HM_FRAME_H rows
 * down, columns 0 .. HM_FRAME_X1; its knob bar at HM_BAR_X on 6 rows from the label row; K1..K4 at HM_K_X and its
 * name at HM_NAME_X on the label row; its value in the big text from HM_K_X, HM_VAL_DY rows under the label. */
#define HM_TITLE_X  1
#define HM_TAB_Y    3             /* and the row under it */
#define HM_TAB_X    2             /* the first tab; each has a cell of G1 each side when current, 3 cells apart */
#define HM_TAB_GAP  3
#define HM_ROWS     2             /* rows of a tab (HOME has at most 2, SEQ) */
#define HM_ROW_Y(i) (6 + 8 * (i))
#define HM_BAR_X    1
#define HM_K_X      3
#define HM_NAME_X   6
#define HM_VAL_DY   2
#define HM_FRAME_X1 46
#define HM_FRAME_H  8
#define HM_HELP_Y   24            /* and HM_HELP_Y + 2 */
#define AB_LOGO_X   2             /* ABOUT: the logo, 12 x 6 tiles (NB_LOGO_W x NB_LOGO_H) */
#define AB_LOGO_Y   3
#define AB_NAME_X   16            /* NEXTBOX beside it at 2 x, on 2 rows, and the lines of the project under it */
#define AB_NAME_Y   3
#define AB_TEXT_X   2             /* the lines under the rule; the rule from it to SCR_W - AB_TEXT_X */
#define AB_BACK_Y   30            /* its help line */

/* The style the logo is drawn in on ABOUT: its colour indices 0..7 hold the colours of the logo (nextbox_logo.h),
 * loaded by each full draw of ABOUT (PAL_RED: no red on ABOUT) */
#define HM_LOGO_PAL PAL_RED

/* The key mode of HOME and ABOUT (main.c SCREEN_KL, keys.h): the notes off, and 1 and 0 still ACT_OCT_DN and
 * ACT_OCT_UP (the piano keys give ACT_PIANO, which nothing takes) */
#define HOME_KL KL_PIANO

/* S+BREAK (main.c ACT_MENU): HOME opens (app_screen SCREEN_HOME) on its first tab, or on the tab it had from ABOUT,
 * and waits for a new image (the slot is read again from scratch). Nothing on HOME itself. */
void home_open(void);

/* Their rows of screen_tab (screens.h): one draw and one key entry for both, by app_screen. home_tab_key takes the
 * keys above (a repeat as a press); any other key is for main (0). home_help shows a message over row 0 for 1.5 s
 * (0 takes it away), home_status one that stays until home_status(0) (NO PI), as pages.c does; home_leave loads
 * scr_styles_m2 again when the screen shown next has no theme (theme.h TH_SCREEN). */
void home_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t home_tab_key(act_t a, uint8_t rep);
void home_help(const char *msg);
void home_status(const char *msg);
void home_leave(void);

#endif
