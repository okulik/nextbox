/* SPDX-License-Identifier: GPL-3.0-only */
/* mouse: the Kempston mouse (spec 10.3: hover or click a dial or value, drag or wheel to change it, click a track
 * row to select it). The Next turns a PS/2 mouse into three Kempston ports: 0xFBDF the X counter, 0xFFDF the Y
 * counter (it counts up as the mouse goes away from you, that is up the screen), 0xFADF the buttons (active low:
 * bit 1 the left, bit 0 the right) with the wheel counter in bits 7..4. The counters wrap: a move is the 8-bit
 * (wheel: 4-bit) difference from the last read.
 *
 * The portable part (mouse_move, mouse_drag, mouse_wheel, layout_hit) is built by z88dk for the app and by cc for
 * the host test (tests/test_mouse.c). The Z80 part (mouse_init in mouse_init.c, mouse_poll) reads the ports and
 * shows the pointer: hardware sprite 0, an 8 x 8 white arrow with a black edge in sprite pattern 0 (sprite RAM, not
 * Z80 memory).
 * No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_MOUSE_H
#define SLOOP_MOUSE_H
#include <stdint.h>

#define MOUSE_W        320    /* the pointer moves over the whole display in sprite pixels: 320 x 256, */
#define MOUSE_H        256    /* a cell is 4 x 8 of them (80 x 32 cells) */
#define MOUSE_DRAG_PX  4      /* pixels of vertical drag per step */
#define MOUSE_GONE     100    /* frames (2 s) of 0xFF on all three ports: not plugged in, the pointer hides */
/* Is a mouse there? The pointer shows from the first read that differs from the one before (the mouse moved or a
 * button or the wheel turned), and hides after MOUSE_GONE frames of 0xFF on all three ports, the brief rule for a
 * port with nothing behind it. A port that never changes keeps it hidden whatever it reads: the KS3 with no mouse
 * touched since the reset reads X 0, Y 0, buttons 0x0F (checked 2026-12-05, T18). */
#define MB_LEFT        0x01   /* the buttons held (mouse_t btn), active high */
#define MB_RIGHT       0x02

typedef struct {
    uint8_t rx, ry, rb;   /* the last raw reads of the three ports */
    uint8_t have;         /* rx, ry, rb hold a read: the next mouse_move moves from them */
    uint16_t x;           /* the pointer in pixels: x 0..319, y 0..255 */
    uint8_t y;
    uint8_t cx, cy;       /* its cell: x / 4, y / 8 */
    uint8_t btn;          /* the buttons held, MB_* */
    uint8_t click;        /* the left button went down (set by mouse_move, cleared by the app) */
    uint8_t moved;        /* the cell changed (set by mouse_move, cleared by the app) */
    int16_t drag;         /* drag pixels not taken yet (up is positive), while the left button is held */
    int8_t wheel;         /* wheel steps not taken yet */
    uint8_t idle;         /* frames all three ports read 0xFF (up to MOUSE_GONE) */
    uint8_t live;         /* a mouse is there (above): the pointer shows and the app takes the mouse */
} mouse_t;

/* The raw reads rx, ry, rb of one frame, and live (above). The first call takes them as the start and moves
 * nothing. While the left button is held the pointer stays where it is and the vertical motion goes to the drag
 * (a knob turn); otherwise x moves by the 8-bit wrapped difference of rx and y by that of ry (up the screen as ry
 * counts up), clamped to the display. The wheel adds the 4-bit wrapped difference of bits 7..4 of rb. */
void mouse_move(mouse_t *m, uint8_t rx, uint8_t ry, uint8_t rb);

/* The vertical drag in steps of MOUSE_DRAG_PX pixels (up positive) since the last call, while the left button is
 * held; what is left of a step stays for the next call. 0 with the button up. */
int8_t mouse_drag(mouse_t *m);

/* The wheel steps since the last call. */
int8_t mouse_wheel(mouse_t *m);

/* What is under the cell (cx, cy) on TRACKS, from the hit boxes of layout.h: dial 0..3 or HIT_TRACK(k) for a track
 * row, otherwise HIT_NONE. (The page screens hit their values with pages_hit, pages.h.) */
#define HIT_TRACK(k)   (0x10 + (k))
#define HIT_IS_TRACK(h) (((h) & 0xFC) == 0x10)
#define HIT_NONE       0xFF
uint8_t layout_hit(uint8_t cx, uint8_t cy);

/* Z80 only. mouse_init: the arrow into sprite pattern 0, every sprite hidden, the sprite layer on over the
 * tilemap and the border (NR 0x15), the sprite clip window the whole display. Call it after scr_init, with bank 36
 * mapped (SB_LSCREEN: mouse_init.c is in that bank).
 * mouse_poll: once per frame, reads the three ports, calls mouse_move and puts sprite 0 at the pointer, or hides
 * it while the mouse is not live. */
void mouse_init(void);
void mouse_poll(mouse_t *m);

#endif
