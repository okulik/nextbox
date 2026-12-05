/* SPDX-License-Identifier: GPL-3.0-only */
/* mouse: see mouse.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include <string.h>
#include "layout.h"
#include "cards.h"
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

uint8_t layout_hit(uint8_t screen, uint8_t cx, uint8_t cy)
{
    uint8_t k;

    for (k = 0; k < 4; k++) {
        if (screen == SCREEN_CARDS) {
            if (in(cx, cy, LC_HIT_VAL_X(k), LC_HIT_VAL_Y(k), LC_HIT_VAL_W, LC_HIT_VAL_H))
                return k;
        } else {
            if (in(cx, cy, LY_HIT_DIAL_X(k), LY_HIT_DIAL_Y, LY_HIT_DIAL_W, LY_HIT_DIAL_H))
                return k;
            if (in(cx, cy, LY_HIT_TRK_X, LY_HIT_TRK_Y(k), LY_HIT_TRK_W, LY_HIT_TRK_H))
                return HIT_TRACK(k);
        }
    }
    return HIT_NONE;
}

#ifdef __SDCC
/* ---- the Z80 part: the ports and the pointer sprite ---- */
#include <arch/zxn.h>

__sfr __banked __at 0xFBDF IO_MOUSE_X;
__sfr __banked __at 0xFFDF IO_MOUSE_Y;
__sfr __banked __at 0xFADF IO_MOUSE_B;

#define NR_SPRITE_CTRL   0x15      /* sprites visible, over the border, layer order S L U (sprites on top) */
#define SPRITE_CTRL_ON   0x03
#define NR_CLIP_SPRITES  0x19
#define NR_CLIP_CTRL     0x1C
#define CLIP_RESET_SPR   0x02
#define NR_PAL_INDEX     0x40
#define NR_PAL_VALUE8    0x41
#define NR_PAL_CTRL      0x43
#define PAL_CTRL_SPR1    0x20      /* write the first sprite palette, auto-increment, all layers on their first */
#define PAL_CTRL_TM1     0x30      /* as scr.c leaves it */
#define NR_SPR_TRANSP    0x4B
#define SPR_TRANSP       0xE3      /* the transparent index of 8-bit sprite patterns */
#define SPR_BLACK        0x00
#define SPR_WHITE        0xFF

/* The arrow, 8 x 8 in the top-left of the 16 x 16 pattern: the black edge, then the white inside (the hot spot is
 * the top-left pixel) */
static const uint8_t ARROW_EDGE[8] = { 0xC0, 0xA0, 0x90, 0x88, 0x84, 0x9C, 0xA0, 0xC0 };
static const uint8_t ARROW_FILL[8] = { 0x00, 0x40, 0x60, 0x70, 0x78, 0x60, 0x40, 0x00 };

void mouse_init(void)
{
    uint8_t r, c, e, f, bit;

    IO_SPRITE_SLOT = 0;            /* pattern 0, 8 bits per pixel, 16 x 16 */
    for (r = 0; r < 16; r++) {
        e = r < 8 ? ARROW_EDGE[r] : 0;
        f = r < 8 ? ARROW_FILL[r] : 0;
        bit = 0x80;
        for (c = 0; c < 16; c++) {
            IO_SPRITE_PATTERN = (e & bit) ? SPR_BLACK : (f & bit) ? SPR_WHITE : SPR_TRANSP;
            bit >>= 1;
        }
    }
    IO_SPRITE_SLOT = 0;            /* every sprite hidden: 4 attribute bytes each, the last 0 (not visible) */
    for (r = 0; r < 128; r++)
        for (c = 0; c < 4; c++)
            IO_SPRITE_ATTRIBUTE = 0;
    ZXN_NEXTREG(NR_PAL_CTRL, PAL_CTRL_SPR1);
    ZXN_NEXTREG(NR_PAL_INDEX, SPR_BLACK);
    ZXN_NEXTREG(NR_PAL_VALUE8, 0x00);
    ZXN_NEXTREG(NR_PAL_INDEX, SPR_WHITE);
    ZXN_NEXTREG(NR_PAL_VALUE8, 0xFF);
    ZXN_NEXTREG(NR_PAL_CTRL, PAL_CTRL_TM1);
    ZXN_NEXTREG(NR_SPR_TRANSP, SPR_TRANSP);
    ZXN_NEXTREG(NR_CLIP_CTRL, CLIP_RESET_SPR);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 0);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 255);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 0);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 255);
    ZXN_NEXTREG(NR_SPRITE_CTRL, SPRITE_CTRL_ON);
}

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
