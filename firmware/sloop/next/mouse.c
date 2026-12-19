/* SPDX-License-Identifier: GPL-3.0-only */
/* mouse: see mouse.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include <string.h>
#include "layout.h"
#include "mouse.h"

/* The work is done on a static copy of *m: sdcc reaches a static struct in far fewer bytes than one through a
 * pointer (mouse_move through m was about 700 bytes) */
static mouse_t s;

void mouse_move(mouse_t *m, uint8_t rx, uint8_t ry, uint8_t rb)
{
    int16_t x, y;
    int8_t dx, dy, w;
    uint8_t btn, cx, cy;

    memcpy(&s, m, sizeof s);
    if ((rx & ry & rb) == 0xFF) {      /* nothing behind the port, or a mouse that reads so: hides after 2 s */
        if (s.idle < MOUSE_GONE && ++s.idle == MOUSE_GONE)
            s.live = 0;
    } else {
        s.idle = 0;
        if (s.have && (rx != s.rx || ry != s.ry || rb != s.rb))
            s.live = 1;                /* it moved: a mouse */
    }
    if (!s.have) {
        s.have = 1;
        s.x = MOUSE_W / 2;             /* the middle; no move, so no hover */
        s.y = MOUSE_H / 2;
        s.cx = MOUSE_W / 2 / 4;
        s.cy = MOUSE_H / 2 / 8;
    } else {
        dx = (int8_t)(uint8_t)(rx - s.rx);
        dy = (int8_t)(uint8_t)(ry - s.ry);
        w = (int8_t)((uint8_t)((rb >> 4) - (s.rb >> 4)) & 0x0F);
        if (w & 0x08)
            w -= 16;
        s.wheel += w;
        if (s.btn & MB_LEFT) {
            s.drag += dy;              /* the knob turns; the pointer stays */
        } else {
            x = (int16_t)s.x + dx;
            y = (int16_t)s.y - dy;     /* Y counts up as the mouse goes up the screen */
            if (x < 0)
                x = 0;
            else if (x >= MOUSE_W)
                x = MOUSE_W - 1;
            if (y < 0)
                y = 0;
            else if (y >= MOUSE_H)
                y = MOUSE_H - 1;
            s.x = (uint16_t)x;
            s.y = (uint8_t)y;
        }
    }
    s.rx = rx;
    s.ry = ry;
    s.rb = rb;
    btn = 0;
    if (!(rb & 0x02))
        btn = MB_LEFT;
    if (!(rb & 0x01))
        btn |= MB_RIGHT;
    if ((btn & MB_LEFT) && !(s.btn & MB_LEFT)) {
        s.click = 1;
        s.drag = 0;
    }
    s.btn = btn;
    cx = (uint8_t)(s.x >> 2);
    cy = (uint8_t)(s.y >> 3);
    if (cx != s.cx || cy != s.cy) {
        s.cx = cx;
        s.cy = cy;
        s.moved = 1;
    }
    memcpy(m, &s, sizeof s);
}

int8_t mouse_drag(mouse_t *m)
{
    uint16_t a;
    int8_t s;

    if (!(m->btn & MB_LEFT)) {
        m->drag = 0;
        return 0;
    }
    /* steps toward zero, so a pixel of jitter either way is no step */
    a = (uint16_t)(m->drag < 0 ? -m->drag : m->drag) / MOUSE_DRAG_PX;
    if (a > 127)
        a = 127;
    s = (int8_t)a;
    if (m->drag < 0)
        s = (int8_t)-s;
    m->drag -= (int16_t)s * MOUSE_DRAG_PX;
    return s;
}

int8_t mouse_wheel(mouse_t *m)
{
    int8_t w = m->wheel;

    m->wheel = 0;
    return w;
}

/* (cx, cy) in the box x, y, w, h */
static uint8_t in(uint8_t cx, uint8_t cy, uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
    return (uint8_t)(cx - x) < w && (uint8_t)(cy - y) < h;
}

uint8_t layout_hit(uint8_t cx, uint8_t cy)
{
    uint8_t k;

    for (k = 0; k < 4; k++) {
        if (in(cx, cy, LY_HIT_DIAL_X(k), LY_HIT_DIAL_Y, LY_HIT_DIAL_W, LY_HIT_DIAL_H))
            return k;
        if (in(cx, cy, LY_HIT_TRK_X, LY_HIT_TRK_Y(k), LY_HIT_TRK_W, LY_HIT_TRK_H))
            return HIT_TRACK(k);
    }
    return HIT_NONE;
}

#ifdef __SDCC
/* ---- the Z80 part: the ports and the pointer sprite ---- */
#include <arch/zxn.h>

__sfr __banked __at 0xFBDF IO_MOUSE_X;
__sfr __banked __at 0xFFDF IO_MOUSE_Y;
__sfr __banked __at 0xFADF IO_MOUSE_B;

void mouse_poll(mouse_t *m)
{
    mouse_move(m, IO_MOUSE_X, IO_MOUSE_Y, IO_MOUSE_B);
    IO_SPRITE_SLOT = 0;            /* sprite 0: x, y, the x high bit, visible with pattern 0 (or hidden) */
    IO_SPRITE_ATTRIBUTE = (uint8_t)m->x;
    IO_SPRITE_ATTRIBUTE = m->y;
    IO_SPRITE_ATTRIBUTE = (uint8_t)(m->x >> 8);
    IO_SPRITE_ATTRIBUTE = m->live ? 0x80 : 0x00;
}
#endif
