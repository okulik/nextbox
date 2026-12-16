/* SPDX-License-Identifier: GPL-3.0-only */
/* open: OPEN, the file browser (spec 10.16, mockup m4-files.html screen 3), drawn through scr.h at the cells of
 * layout.h (LO_*, the header LV_*). A in the SAVE layer opens it (app_file FJ_OPEN_SCREEN, the layer closed first: the
 * screen it came from is the one under the layer); BREAK goes one level up, back to the SAVE layer (SCREEN_SAVE, which
 * keeps the screen it was opened from: its own BREAK goes on to it).
 *
 * The list: every .nxb (no case) in C:/NEXTBOX/SONGS/, read once on opening through esxDOS (F_OPENDIR with long
 * names, then F_READDIR, OPEN_DIR_BATCH entries a frame, then sorted OPEN_SORT_BATCH records a frame: a full folder
 * never holds the frame loop for long), into the list page (below). Folders, other files, and names over 255 bytes
 * are skipped (they still count in dirpos). The list stops at OPEN_MAX files, or when the next record does not fit
 * in the page: the title then says n SHOWN. Each row:
 * the name (up to 40 characters), OPEN for the open song (the name equal to files_title, no case), the sections it
 * holds as four coloured letters, and the date saved (only with a clock: M_GETDATE answered). The sections come from
 * the header of the file (the first 24 bytes: the NXB1 chunk and its mask), read for the rows on screen, one file a
 * frame; a name cut at 40 has its header read while the list is built, when its full name is at hand. A header that
 * does not read shows a ?, and ENTER on it says BAD FILE.
 * The sort is the app own, over the index of the page (no NextZXOS version matters): by name (no case; the default)
 * or by date, newest first; without a clock, by date keeps the card order.
 *
 * Its keys (open_key, KL_LIST: main sets it at the switch): UP / DOWN move (they repeat); comma sorts by name, full
 * stop by date; ENTER loads the file under the cursor through app_file(FJ_OPEN, index), after ENTER AGAIN: LOSE
 * CHANGES and a second ENTER within 3 s when the song has unsaved changes, then OPEN goes back to the screen it came
 * from (a refusal stays, with its message); without a Pi ENTER says NO PI. DELETE (SR_DELTAP: ACT_CLEAR at the press)
 * asks DELETE AGAIN: GONE, and a second DELETE within 3 s gives app_file(FJ_DELETE, index); the row goes at once (the
 * job says nothing when it ends), and the entries after it in the folder move up one. The open song gives OPEN SONG.
 * Every other key is taken and does nothing (ENTER, comma, full stop, the tempo keys and the arrows never reach main
 * from here), but EDIT (undo, redo) and SPACE, which go to main.
 * The contract of app_file (files.h): nothing here maps another bank; a pointer into the list page is never kept
 * across app_file (it maps the screen bank back into slot 7).
 *
 * Text styles: its own table right after the clear of its full draw (the milestone 2 table but for PO_*), and
 * open_leave clears and loads scr_styles_m2 again (O1). Its tiles (OT_*, from TL_COUNT) are defined by each full draw.
 * Every part is drawn through scr_tiles_diff, so a frame writes only the cells that changed.
 *
 * The code, rodata and variables are in the screen bank SB_OPEN (screens.h, bank 32, the variables in open_ram.asm),
 * with saveas.c, at most 8,192 bytes (slot 6 only: slot 7 is the window onto the list page). main maps it before every
 * call here. Portable C: built by z88dk for the app and by cc for the host test (tests/test_open.c, with
 * tests/esx_fake.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_OPEN_H
#define SLOOP_OPEN_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* The list page (app_list_page, main.c; built here, files.c reads a record of it for FJ_OPEN and FJ_DELETE),
 * one 8 KB page seen through MMU slot 7: from offset 0 an index of u16 offsets (LE, from the start of the page), one
 * per record, OL_IDX(i) for record i, OPEN_MAX of them; the records from OL_REC0. A record: the length of the name kept
 * (up to OL_KEEP), 1 if the name was cut at OL_KEEP, its place in the folder listing (dirpos: the F_READDIR entries
 * before it, the . and .. entries counted), the FAT date and time (the time in the low half), the sections byte
 * (OL_SEC_NONE until its header is read, OL_SEC_BAD when it does not read, else the NXB1 mask), then the name kept
 * (no NUL). files.c reads the full name again from the folder at dirpos, and checks that it is the name kept
 * (a name not cut) or starts with it (a name cut; ruling R19). The index is in the order shown: list index i is row
 * i. */
#define OL_IDX(i)   (2 * (uint16_t)(i))
#define OLR_LEN     0
#define OLR_CUT     1
#define OLR_DIRPOS  2
#define OLR_DATE    4
#define OLR_SEC     8
#define OLR_NAME    9
#define OPEN_MAX    255
#define OL_REC0     OL_IDX(OPEN_MAX)
#define OL_PAGE     8192
#define OL_KEEP     40
#define OL_SEC_NONE 0xFF
#define OL_SEC_BAD  63              /* the character ? */
extern uint8_t app_list_page;     /* main.c: the page, 0 none */

#define OPEN_DIR_BATCH    8       /* folder entries read a step (a frame) */
#define OPEN_SORT_BATCH   12      /* records sorted in a step: the worst step measured with z88dk-ticks is in
                                     firmware/sloop/docs/next-memory.md */
#define OPEN_HELP_FRAMES  75      /* a message shows 1.5 s */
#define OPEN_AGAIN_FRAMES 150     /* ENTER AGAIN, DELETE AGAIN wait 3 s for the second key */

/* The text styles of the screen (the others those of scr.h: PAL_INV_T(k) a section held, PAL_HELP one not held) */
#define PO_CURG 3                 /* green on G2: OPEN on the cursor row */
#define PO_CURW 7                 /* white on G2: the name on the cursor row */
#define PO_CUR3 13                /* G3 on G2: the rest of the cursor row */

/* Its tiles, from TL_COUNT (163): the title, 4 per character (OPEN at 2 x; SAVE AS, through open_top, up to
 * OPEN_TOP_MAX characters) */
#define OT_TITLE ((uint8_t)163)
#define OT_END   (163 + 4 * 4)    /* the first tile OPEN does not use (179) */
#define OPEN_TOP_MAX 7

/* Opens it: app_screen becomes SCREEN_OPEN (main sets the key mode, KL_LIST, at the switch); the list is read again
 * from the next draw on */
void open_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (v 0: no state yet; the listing and
 * the headers go on here), a key first (1 used, 0 main), a message for 1.5 s (0 takes it away), the screen going (the
 * clear, scr_styles_m2) */
void open_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t open_key(act_t a, uint8_t rep);
void open_help(const char *msg);
void open_leave(void);

/* The list in steps, one a frame, so no frame holds the loop long (the heartbeat, 500 ms): open_list_start, then
 * open_list_step once a frame until it answers 1. A step is one of: the clock and the folder opened; up to
 * OPEN_DIR_BATCH folder entries (or fewer: a name cut at 40 has its header read, and the step ends there); up to
 * OPEN_SORT_BATCH records sorted. Then the index holds the files in the sort, list index i the record at
 * OL_IDX(i), n of them. open_list_stop closes the folder when the screen goes before the end (its leave).
 * SAVE AS (saveas.c, the same bank) uses the same three for the names it lists: open_list_start when it opens,
 * open_list_step in each of its draws until 1 (READING meanwhile), open_list_stop in its leave. The list, its sort
 * and its state are those of OPEN (one page, one of the two screens shows at a time). */
void open_list_start(void);
uint8_t open_list_step(void);
void open_list_stop(void);
/* For saveas.c, in the same bank (no call between banks): the header of both screens (the clear, the styles of
 * OPEN, the title s of n characters at 2 x, n at most OPEN_TOP_MAX, the folder two cells after it, the rule); the
 * tempo, STOPPED or PLAYING; s in a field of w cells at (x, y) from cell dx, in capitals, the rest blank, all in text
 * style pal (scr_tiles_diff); v in decimal then s, into b; the files listed (once open_list_step answered 1); the
 * name of list index i as shown (without .nxb, up to 40), into b; 1 when list index i is the open song */
void open_top(const char *s, uint8_t n);
void open_head(const sl_view_t *v);
void open_field(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal);
char *open_num(char *b, int16_t v, const char *s);
uint8_t open_list_n(void);
char *open_name(char *b, uint8_t i);
uint8_t open_is_open(uint8_t i);

#ifndef __SDCC
/* The host tests only: all the steps at once (it would block the frame loop on the Next): the files listed */
uint8_t open_list_build(void);
#endif

#endif
