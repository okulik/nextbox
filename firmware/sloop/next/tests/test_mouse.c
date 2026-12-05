/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the portable part of mouse.c: raw Kempston counters into a pointer cell, the drag in steps, the
 * wheel, and the hit boxes of layout.h. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "../layout.h"
#include "../cards.h"
#include "../mouse.h"

#define UP 0xFF               /* the buttons port with no button down and the wheel at 15 */
#define LEFT_DOWN 0xFD        /* bit 1 low: the left button */

static void start(mouse_t *m, uint8_t rx, uint8_t ry, uint8_t rb)
{
    memset(m, 0, sizeof *m);
    mouse_move(m, rx, ry, rb);
}

static void test_wrap(void)
{
    mouse_t m;
    uint16_t x0;
    uint8_t y0;

    start(&m, 250, 0, UP);
    x0 = m.x;
    y0 = m.y;
    mouse_move(&m, 4, 0, UP);                 /* 250 -> 4 wraps: +10 */
    CHECK(m.x == x0 + 10);
    CHECK(m.y == y0);
    mouse_move(&m, 250, 0, UP);               /* and back: -10 */
    CHECK(m.x == x0);
    mouse_move(&m, 250, 3, UP);               /* Y counts up as the mouse goes up the screen */
    CHECK(m.y == y0 - 3);
    mouse_move(&m, 250, 253, UP);             /* 3 -> 253 wraps: down 6 */
    CHECK(m.y == y0 + 3);
}

static void test_clamp(void)
{
    mouse_t m;
    uint8_t rx = 0, ry = 0;
    int i;

    start(&m, rx, ry, UP);
    for (i = 0; i < 10; i++) {                /* right and up, far past the edge */
        rx += 127;
        ry += 127;
        mouse_move(&m, rx, ry, UP);
        CHECK(m.cx <= 79 && m.cy <= 31);
    }
    CHECK(m.x == MOUSE_W - 1 && m.cx == 79);
    CHECK(m.y == 0 && m.cy == 0);
    for (i = 0; i < 10; i++) {                /* left and down */
        rx -= 128;
        ry -= 128;
        mouse_move(&m, rx, ry, UP);
        CHECK(m.cx <= 79 && m.cy <= 31);
    }
    CHECK(m.x == 0 && m.cx == 0);
    CHECK(m.y == MOUSE_H - 1 && m.cy == 31);
}

static void test_drag_steps(void)
{
    mouse_t m;
    uint16_t x0;
    uint8_t y0;

    start(&m, 0, 0, UP);
    CHECK(mouse_drag(&m) == 0);
    mouse_move(&m, 0, 0, LEFT_DOWN);
    CHECK(m.click == 1 && m.btn == MB_LEFT);
    x0 = m.x;
    y0 = m.y;
    mouse_move(&m, 0, 9, LEFT_DOWN);          /* up 9 pixels: 2 steps, 1 pixel left over */
    CHECK(mouse_drag(&m) == 2);
    CHECK(m.x == x0 && m.y == y0);            /* the pointer stays while the knob turns */
    mouse_move(&m, 5, 12, LEFT_DOWN);         /* up 3 more: with the 1 left over, one step */
    CHECK(mouse_drag(&m) == 1);
    CHECK(m.x == x0 && m.y == y0);
    mouse_move(&m, 5, 3, LEFT_DOWN);          /* down 9: -2 */
    CHECK(mouse_drag(&m) == -2);
    mouse_move(&m, 5, 0, UP);                 /* released: nothing more, and the pointer moves again */
    CHECK(mouse_drag(&m) == 0);
    CHECK(m.btn == 0);
    mouse_move(&m, 9, 0, UP);
    CHECK(m.x == x0 + 4);
}

static void test_wheel_wrap(void)
{
    mouse_t m;

    start(&m, 0, 0, UP);                      /* wheel 15 */
    mouse_move(&m, 0, 0, 0x1F);               /* 15 -> 1: +2 */
    CHECK(mouse_wheel(&m) == 2);
    CHECK(mouse_wheel(&m) == 0);
    mouse_move(&m, 0, 0, 0xFF);               /* 1 -> 15: -2 */
    mouse_move(&m, 0, 0, 0xEF);               /* 15 -> 14: -1 */
    CHECK(mouse_wheel(&m) == -3);
    CHECK(m.btn == 0);                        /* the wheel bits are no button */
}

static void test_hits(void)
{
    uint8_t k;

    CHECK(layout_hit(SCREEN_TRACKS, LY_DIAL_CX(3), LY_DIAL_Y + 1) == 3);   /* the centre of dial 3 */
    CHECK(layout_hit(SCREEN_TRACKS, 20, 9) == HIT_TRACK(1));
    for (k = 0; k < 4; k++) {
        CHECK(layout_hit(SCREEN_TRACKS, LY_DIAL_CX(k), LY_DVALUE_Y) == k);
        CHECK(layout_hit(SCREEN_TRACKS, LY_HIT_DIAL_X(k), LY_HIT_DIAL_Y) == k);
        CHECK(layout_hit(SCREEN_TRACKS, LY_HIT_DIAL_X(k) + LY_HIT_DIAL_W - 1, LY_HIT_DIAL_Y + LY_HIT_DIAL_H - 1) == k);
        CHECK(layout_hit(SCREEN_TRACKS, LY_HIT_DIAL_X(k) - 1, LY_HIT_DIAL_Y) == HIT_NONE);
        CHECK(layout_hit(SCREEN_TRACKS, LY_HIT_DIAL_X(k) + LY_HIT_DIAL_W, LY_HIT_DIAL_Y) == HIT_NONE);
        CHECK(layout_hit(SCREEN_TRACKS, 0, LY_TRK_Y(k)) == HIT_TRACK(k));
        CHECK(layout_hit(SCREEN_TRACKS, 79, LY_TRK_Y(k) + LY_TRK_H - 1) == HIT_TRACK(k));
        CHECK(layout_hit(SCREEN_TRACKS, 40, LY_TRK_Y(k) + LY_TRK_H) == HIT_NONE);   /* the gap below the row */
        CHECK(layout_hit(SCREEN_CARDS, LC_VAL_X(k), LC_VAL_Y(k) + 1) == k);       /* a card value */
        CHECK(layout_hit(SCREEN_CARDS, LC_VFRAME_X0(k), LC_VFRAME_Y0(k)) == k);
        CHECK(layout_hit(SCREEN_CARDS, LC_VFRAME_X1(k), LC_VFRAME_Y1(k)) == k);
        CHECK(layout_hit(SCREEN_CARDS, LC_VFRAME_X1(k) + 1, LC_VFRAME_Y1(k)) == HIT_NONE);
    }
    CHECK(layout_hit(SCREEN_TRACKS, 20, 0) == HIT_NONE);                    /* the header */
    CHECK(layout_hit(SCREEN_TRACKS, 20, LY_DRULE_Y) == HIT_NONE);
    CHECK(layout_hit(SCREEN_TRACKS, 20, LY_HELP_Y) == HIT_NONE);
    CHECK(layout_hit(SCREEN_CARDS, 20, 9) == HIT_NONE);                     /* no track rows on a card */
    CHECK(layout_hit(SCREEN_CARDS, 40, 0) == HIT_NONE);
}

/* The app frames a dial on hover only when the cell changes: a still pointer, or a move inside its cell, must not
 * take back a dial the keys framed */
static void test_still_no_hover(void)
{
    mouse_t m;

    start(&m, 0, 0, UP);
    CHECK(m.moved == 0 && m.click == 0);
    mouse_move(&m, 0, 0, UP);
    CHECK(m.moved == 0);
    mouse_move(&m, (uint8_t)(4 - (m.x & 3) - 1), 0, UP);   /* within the cell */
    CHECK(m.moved == 0);
    mouse_move(&m, 8, 0, UP);                               /* into the next cell */
    CHECK(m.moved == 1);
    m.moved = 0;
    mouse_move(&m, 8, 0, LEFT_DOWN);
    CHECK(m.click == 1 && m.moved == 0);
    m.click = 0;
    mouse_move(&m, 8, 0, LEFT_DOWN);                        /* held: no second click */
    CHECK(m.click == 0);
}

/* A mouse is there once a port changes; 2 s of 0xFF on all three hide it again; a port that never changes, at
 * 0x00 0x00 0x0F as the KS3 reads with no mouse, or at 0xFF, never shows it */
static void test_detect(void)
{
    mouse_t m;
    int i;

    start(&m, 0, 0, 0x0F);
    for (i = 0; i < 300; i++)
        mouse_move(&m, 0, 0, 0x0F);
    CHECK(m.live == 0);
    mouse_move(&m, 1, 0, 0x0F);               /* it moved */
    CHECK(m.live == 1);
    for (i = 0; i < 300; i++)                 /* still: it stays */
        mouse_move(&m, 1, 0, 0x0F);
    CHECK(m.live == 1);
    for (i = 0; i < MOUSE_GONE - 1; i++)
        mouse_move(&m, 0xFF, 0xFF, 0xFF);
    CHECK(m.live == 1);
    mouse_move(&m, 0xFF, 0xFF, 0xFF);         /* 2 s of 0xFF: not plugged in */
    CHECK(m.live == 0);
    for (i = 0; i < 300; i++)
        mouse_move(&m, 0xFF, 0xFF, 0xFF);
    CHECK(m.live == 0);
    mouse_move(&m, 0xFF, 0xFE, 0xFF);         /* back */
    CHECK(m.live == 1 && m.idle == 0);
    start(&m, 0xFF, 0xFF, 0xFF);
    for (i = 0; i < 300; i++)
        mouse_move(&m, 0xFF, 0xFF, 0xFF);
    CHECK(m.live == 0);
}

int main(void)
{
    RUN(test_wrap);
    RUN(test_clamp);
    RUN(test_drag_steps);
    RUN(test_wheel_wrap);
    RUN(test_hits);
    RUN(test_still_no_hover);
    RUN(test_detect);
    T_DONE();
}
