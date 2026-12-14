/* SPDX-License-Identifier: GPL-3.0-only */
/* savel: the SAVE layer (spec 10.12, docs/mockups/m4-files.html screen 1; SLOOP ui_layers.c:995 layer_screen_draw
 * LY_SONG and ui_layers.c:369 its keys), drawn through scr.h at the cells of layout.h (LV_*):
 *   - the 16 tiles of the key block 1 2 3 4 / Q W E R / A S D F / Z X C V, each with its key letter:
 *       1-4 the sections A-D: the one playing lit (the track colour, SLS_SEC_LIVE), a used one in its two-thirds
 *           shade, an empty one G1; the one asked for next framed by a white band (SLS_SEC_NEXT);
 *       Q-R SAVE A .. SAVE D, the band in the shade of the section;
 *       A-F OPEN, SAVE, SAVE AS, NEW SONG (the new row), the band purple;
 *       Z LOOP (SONG with a white band in song mode), X REC (a red band while SONG REC is on), C nothing, V CHAIN
 *           (as SLOOP names its key 16: the SONG screen);
 *   - the header: SONG at 2 x, the sub line (CHAIN A B B C while the quick chain has two taps or more, else SONG
 *     MODE, SONG REC or PLAY  STORE), the song name (files_title) after a dot while the song has unsaved changes
 *     (SL_UNSAVED), the tempo, STOPPED or PLAYING;
 *   - the panel of what the rows do, the section playing under the rule, the key-help line with the messages and
 *     NO PI over it (the line both screens of the bank share: below).
 * Its keys (savel_key, KL_TILES: main sets it at the switch):
 *   1-4: SLC_SECTION PLAY s; Q-R: SLC_SECTION STORE s, a2 0 (the Pi asks AGAIN over a used section; a2 1 is the
 *   SECTION card); A OPEN, S SAVE, D SAVE AS, F NEW SONG: the layer closes, then app_file (FJ_OPEN_SCREEN, FJ_SAVE,
 *   FJ_SAVEAS_SCREEN, FJ_NEW, arg 0) and nothing after it (the contract of files.h app_file); F with unsaved changes
 *   first says AGAIN: NEW SONG and needs F again within 3 s (any other tile in between asks again); Z: SLC_SONG
 *   MODE; X: SLC_SONG SREC; C nothing; V: the layer closes and SONG opens (song_open, the same bank). A release,
 *   5-8 and the arrows do nothing (SLOOP: the layer owns the knobs and gives them nothing). S+O or BREAK close the
 *   layer (app_screen back to the screen it was opened from); another layer key (S+S, S+E, S+F, S+A, S+K, S+G)
 *   closes it and goes on to main, which opens that layer from there (over that same layer it only goes back to
 *   it). Closing the layer is SLOOP letting go of SAVE: the view leaves
 *   SLV_SAVE, and the Pi plays the quick chain (sloop_cmd.h SLS_SEC_PLAY). SPACE, ENTER and the rest go to main.
 *   BREAK on OPEN or SAVE AS shows the layer again (open.h: they set app_screen to SCREEN_SAVE, with no savel_open,
 *   so the layer still closes to the screen it was first opened from).
 *
 * Text styles: the layer loads its own table right after the clear of its full draw (the milestone 2 table but for
 * PV_*), and savel_leave clears the screen and loads scr_styles_m2 again (O1, as steps.h). Its tiles (SVT_*, from
 * TL_COUNT) are defined by each full draw. Every part is drawn through scr_tiles_diff, so a frame writes only the
 * cells that changed.
 *
 * The code, rodata and variables are in the screen bank SB_SONG (screens.h, bank 30, the variables in song_ram.asm),
 * with song.c; main maps it before every call here. Portable C: built by z88dk for the app and by cc for the host
 * test (tests/test_savel.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_SAVEL_H
#define SLOOP_SAVEL_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* The text styles of the layer (the others those of scr.h: PAL_INV_T(k) a section playing, PAL_HELP an empty one,
 * PAL_INV_T(k) also the band row of SAVE A-D, for its ramp) */
#define PV_USED(k) (1 + (k))      /* black on the two-thirds shade of section k (ramp of track k) */
#define PV_LOOP    7              /* white on G2: the LOOP tile */
#define PV_LBL     12             /* G4 on G1: SAVE A-D, CHAIN */
#define PV_REC     13             /* red on G1: the REC tile */
#define PV_FILE    15             /* white on G1 (PAL_MSG), its ramp purple: the file row, the messages */

/* Its tiles, from TL_COUNT (163). The key letters of the tiles not coloured by a section (glyphs in G2 on G1, G3 on
 * G2 for Z, G2 on black for C); the band rows (the top 2 pixel rows in one colour, the rest in another, all fixed
 * indices or the ramp of the style); the panel rule; the unsaved dot; the title. */
#define SVT_KEY(i)      ((uint8_t)(163 + (i)))
#define SVT_BAND_W_FULL ((uint8_t)179)        /* white over the full colour: the next section, playing */
#define SVT_BAND_W_MID  ((uint8_t)180)        /* white over the two-thirds shade: the next, used */
#define SVT_BAND_W_G1   ((uint8_t)181)        /* white over G1 */
#define SVT_BAND_MID    ((uint8_t)182)        /* the shade over G1: SAVE A-D */
#define SVT_BAND_FULL   ((uint8_t)183)        /* the full ramp colour over G1: the file row (purple) */
#define SVT_BAND_RED    ((uint8_t)184)        /* red over G1: SONG REC on */
#define SVT_BAND_W_G2   ((uint8_t)185)        /* white over G2: song mode */
#define SVT_VRULE       ((uint8_t)186)
#define SVT_DOT         ((uint8_t)187)        /* the unsaved dot, in the ink of the style */
#define SVT_TITLE       ((uint8_t)188)        /* 4 per character: SONG at 2 x */
#define SVT_END         (188 + 4 * 4)         /* the first tile not used (204) */

#define SAVEL_HELP_FRAMES  75     /* a message shows 1.5 s */
#define SAVEL_AGAIN_FRAMES 150    /* AGAIN: NEW SONG waits 3 s for the second F */

/* Opens it: app_screen becomes SCREEN_SAVE (main sets the key mode, KL_TILES, at the switch); the screen it came
 * from is where closing goes back to (not over the layer itself) */
void savel_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (v 0: no state yet), a key first (1
 * used, 0 main), the layer going (the clear in its colours, then scr_styles_m2) */
void savel_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t savel_key(act_t a, uint8_t rep);
void savel_leave(void);

/* The key-help line of the bank, shared by the SAVE layer and SONG (song_help is savel_help): a message for 1.5 s
 * (0 takes it away), and one that stays until savel_status(0) (NO PI; the row of the SAVE layer has the status, the
 * row of SONG none: screens.h). Drawn only while one of the two shows. */
void savel_help(const char *msg);
void savel_status(const char *msg);

/* ---- bank 30 only: what song.c uses of savel.c (both in SB_SONG, so these calls stay in the bank) ---- */

/* s in a field of w cells at (x, y) from cell dx, the rest blank, all in text style pal (scr_tiles_diff) */
void sv_put(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal);
/* s centred on the left edge of column cx, in the 12 cells round it */
void sv_centred(uint8_t cx, uint8_t y, const char *s, uint8_t pal);
/* Pixels x0..x1 (0..7) of rows y0..y1 of tile t in colour index c */
void sv_span(uint8_t t, uint8_t y0, uint8_t y1, uint8_t x0, uint8_t x1, uint8_t c);
/* The white frame on the cells round a w x h box from (x0, y0) (on), or blanks there */
void sv_box(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h, uint8_t on);
/* The full draw of a screen of the bank (s: SCREEN_SAVE or SCREEN_SONG): the clear, the styles t, the title SONG
 * at 2 x from tile title, the rules; the help line of s from now on (until savel_leave or song_leave) */
void sv_full(uint8_t s, const void *t, uint8_t title);
/* The header: the tempo, STOPPED or PLAYING (pal while playing) */
void sv_head(const sl_view_t *v, uint8_t pal);
/* Once per frame: the message timer, and the help line drawn if it changed */
void sv_tick(void);
/* The screen of the bank goes: the clear, scr_styles_m2 */
void sv_leave(void);

#endif
