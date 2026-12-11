/* SPDX-License-Identifier: GPL-3.0-only */
/* pages: the generic card screen of milestone 5b (spec 10.20, docs/mockups/m5b-sound.html screens 1-7 and 9). It
 * draws the page image the Pi writes into bulk slot 4 (proto/sloop_page.h): one card per page of a sound button
 * (ENV, LFO, FX, SEL, EDIT, ARP, GLO), laid out by the PG_* table of layout.h, one layout per button and card count.
 * It knows nothing of engines, units or ranges: every text comes finished from the Pi.
 *
 * The look (the global constraints of plan 5b, shown to the owner at O1):
 *   - a card is a box with its title in the top border (and a GLOBAL tag on the right of it for a song card of a
 *     button other than GLO), the box in G3 and the title white on the card with the white frame, G2 and G4 on the
 *     others;
 *   - its values laid out 2 x 2 as the knobs sit (a card of one value: that value over the whole area), each label in
 *     its knob colour, the value in G4 (white in the frame), its unit in G3, centred in its quarter;
 *   - three scales (PG_SC_*): big values are unscii at 4 x (4 x 4 cells a character) on 15 quadrant tiles; medium
 *     text is the app font (unscii) twice as tall, 8 x 16 pixels: two tiles a character, its top and bottom half,
 *     from a cache of PG_NTALL pairs defined as the characters first come and kept: a pair is freed only when a new
 *     character finds none free and the image no longer needs its character (a tile still shown never becomes
 *     another glyph). A character past it is drawn in the app font, on the lower of its two rows. Small text, every
 *     label too, is the app font.
 *     A value too wide for its quarter steps down (big to medium, then without its unit, then cut), at the same
 *     place, so a value never runs into the next quarter;
 *   - the graphs as filled columns, one a cell, in the colour of the selected track: a curve (ENV, LFO), bars (FX
 *     sends), the 16 slicer steps (dim where closed, the step playing underlined) and the 12 keys of the scale (the
 *     root white, the scale in the track colour, the rest dim);
 *   - the status bar on row 0 and the footer on rows 29..31 as cards.c draws them; the footer names the button, its
 *     number of pages and the title of the card with the frame;
 *   - COLOR (theme.h): each full draw loads the styles of the theme of the state (sl_view_t.theme), the titles of the
 *     cards without the frame and the labels of the bar in TH_TITLE and TH_LABEL; a new theme draws in full again.
 *
 * No flicker (row 174): every cell is written through scr_tiles_diff (scr_col_diff for the sides of a box), only
 * when its tile or style changed, and the cards of a layout cover rows 2..28 entirely, so a new image, or a new
 * layout (EDIT 5 to 4 cards, FX on the drum track), draws over the old one with no clear. The first draw waits for
 * the first image of the button opened: the screen before stays until it comes. An image that differs from the one
 * drawn only in some values or graphs draws only their quarters and graphs (a held arrow sends one about every 80
 * ms); a new header (button, track, engine, card count) or card title draws the screen or the card again.
 *
 * The keys (plan 5b task 5, spec 10.3, 10.4 and 10.20): UP and DOWN walk the white frame over the values in reading
 * order across the cards (card x 4 + place, round), past the empty places; LEFT and RIGHT (C+ by 10) add to the steps
 * of the frame, which go to the Pi as one SLC_PAGE at the end of the frame (a held arrow too, as vals.h does), and the
 * value changes when the next image comes; the same page key again puts the frame on the first value of the next
 * card; BREAK goes back to TRACKS. The frame is kept by its card and place: when the image of a new card set has no
 * value there, it goes to the value before it. The note keys play (the keys of KL_NONE). Main opens the screen from
 * the page keys (pages_go) and makes it follow the selected track (pages_follow): on the drum track ENV, LFO, SEL and
 * ARP do not open (DRUM TRACK), EDIT is DRUMS, FX shows its six cards (row 175, row 182).
 *
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_pages.c, with tests/scr_host.c).
 * No apostrophes in this file (z88dk pragma pre-pass).
 *
 * The code and rodata are in the screen bank SB_PAGES (screens.h, bank 33, from 0xC000 up to its buffers at 0xF500);
 * the variables are in the section too and the buffers (the image, the image drawn) at fixed addresses in its second
 * page, slot 7 (pages_ram.asm), where pg_fetch copies with the second bulk page in slot 6; pages_btn and pages_from
 * are resident. */
#ifndef SLOOP_PAGES_H
#define SLOOP_PAGES_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* The tiles of this screen (TL_COUNT and up), defined by each full draw, the tall ones as their characters come.
 * uint8_t: zsdcc warns (158) when an int constant above 127 goes to a uint8_t parameter. */
#define PG_TBOX3  ((uint8_t)163)  /* + 0..5: the box of the card with the frame, ART_G3: corners TL TR BL BR, */
#define PG_TBOX2  ((uint8_t)169)  /* the edge across, the edge down (lines through the middle of the cell); ART_G2 */
#define PG_TPLAY  ((uint8_t)175)  /* 2: the transport (cards.c) */
#define PG_TQUAD  ((uint8_t)176)  /* + q, q = 1..15: a cell of 2 x 2 glyph pixels, top left 8, top right 4, bottom */
                                  /* left 2, bottom right 1, ink on paper; q = 0 is the space (tile 0), so + 0 is */
                                  /* the second tile of the transport */
#define PG_TLEVEL ((uint8_t)192)  /* + k, k = 0..7: a graph column cell filled k + 1 rows from the bottom, ink */
#define PG_TKEY   ((uint8_t)200)  /* + 0..3: a key of the scale, its cap with the stem on the right cell and on the */
                                  /* left cell, then the stem alone on each, ink */
#define PG_TTALL  ((uint8_t)204)  /* + 2 k, + 2 k + 1: pair k of the tall glyph cache, top half and bottom half, ink */
#define PG_NTALL  26              /* pairs: up to tile 255 */
#define PG_TLAST  ((uint8_t)255)  /* the last tile defined */

/* The button of the screen open or last open (SLG_B_*): an image of another button is never drawn. The screen it was
 * opened from (app_screen, cards.h): where the drum track sends ENV, LFO, SEL and ARP back to. Resident. */
extern uint8_t pages_btn, pages_from;

/* Opens the screen of button btn (SLG_B_ENV .. SLG_B_GLO): pages_btn, the frame on the first value, and the next
 * pages_draw waits for the first image of btn the Pi writes (the slot is read again from scratch). The steps of the
 * button before go first (dropped if the ring is full). */
void pages_open(uint8_t btn);

/* The page key of main (ACT_PAGES with the letter let, N L F K E A G for ENV LFO FX SEL EDIT ARP GLO; C+E on the drum
 * track, DRUMS, is main before this): on the drum track N, L, K and A open nothing and return 1, for main to say DRUM
 * TRACK. Otherwise the screen of the button opens (pages_open), app_screen becomes SCREEN_PAGES, pages_from the screen
 * it was opened from (another button opened over it keeps it), and SLC_VIEW SLV_PAGES with the button goes at once
 * (al_view); 0. Main sends the same view after each key (main.c switched: pages_btn on SCREEN_PAGES). */
uint8_t pages_go(uint8_t let);

/* Main, after every key and every state (main.c switched): the screen follows the selected track, kbd_track. On the
 * drum track ENV, LFO, SEL and ARP go back to pages_from (app_screen) and return PG_F_BACK, for main to say DRUM
 * TRACK; EDIT returns PG_F_DRUMS, for main to open DRUMS (drums.h, another bank); FX and GLO stay (PG_F_NONE) and the
 * image of the drum track draws them again (FX: six cards). PG_F_NONE off this screen. */
#define PG_F_NONE  0
#define PG_F_BACK  1
#define PG_F_DRUMS 2
uint8_t pages_follow(void);

/* The mouse (main.c point): pages_hit is the value whose quarter holds cell (x, y), card x 4 + place, or HIT_NONE
 * (mouse.h: an empty place, a border, the bar, no image); pages_point frames value idx as UP and DOWN would and adds
 * n steps (n may be 0) as LEFT and RIGHT do, 1; 0 when idx is no value of the image drawn. */
uint8_t pages_hit(uint8_t x, uint8_t y);
uint8_t pages_point(uint8_t idx, int8_t n);

/* Once per frame while the screen shows: sends the steps of the frame (SLC_PAGE; kept while the ring is full), takes
 * a new image (pg_fetch, applink.h; PAGES_CANNED: the canned one) and draws what differs from the screen, the white
 * frame where it moved; full (main sets it on the switch) draws the frame of the screen again at the next image. v
 * may be 0 (no state yet): the status bar and the footer then show what needs no state. */
void pages_draw(const sl_view_t *v, uint8_t full);

/* The cells of value idx (card x 4 + place) in the layout of the image drawn: its quarter, the place of its label,
 * its value and its unit (the mouse). 0 when nothing is drawn or idx has no quarter there. */
typedef struct { uint8_t x, y, w, h; } pg_rect_t;
uint8_t pages_rect(uint8_t idx, pg_rect_t *r);

/* Its row of screen_tab (screens.h). pages_tab_key takes UP, DOWN, LEFT, RIGHT (a repeat as a press), the page key of
 * its button and BREAK (above), and in the PAGES_CANNED build SPACE, which shows the next canned image; any other
 * key is for main (0). pages_help shows a message over the status bar for 1.5 s (0 takes it away), pages_status one
 * that stays until pages_status(0) (NO PI), as cards.c does; pages_leave sends the steps of the frame (dropped if the
 * ring is full) and forgets the image drawn, so the next opening waits for a new one, read from scratch, and loads
 * scr_styles_m2 again when the screen shown next has no theme (theme.h TH_SCREEN). */
void pages_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t pages_tab_key(act_t a, uint8_t rep);
void pages_help(const char *msg);
void pages_status(const char *msg);
void pages_leave(void);

#endif
