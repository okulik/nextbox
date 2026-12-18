/* SPDX-License-Identifier: GPL-3.0-only */
/* lpic: see lpic.h. Bank 36 (SB_LSCREEN), the portable part: no hardware, no state of its own.
 *
 * zsdcc: no division or modulo (library code would go resident). No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifdef __SDCC
#pragma codeseg BANK_36
#pragma constseg BANK_36
#endif
#include <stdint.h>
#include "launch.h"
#include "nbboot.h"               /* NBB_S_* */
#include "lpic.h"

uint8_t lpic_line(uint8_t i)
{
    return (uint8_t)((i & 0xC0) | ((i & 7) << 3) | ((i >> 3) & 7));
}

uint8_t lpic_due(uint8_t pct)
{
    uint16_t n = (uint16_t)((uint16_t)pct * 123 >> 6);

    return n > LPIC_LINES ? LPIC_LINES : (uint8_t)n;
}

uint8_t lpic_phase(uint8_t ui, uint8_t step)
{
    if (ui == LV_ASK || ui == LV_KEPT)
        return LPIC_STILL;
    if (ui != LV_INSTALL)
        return LPIC_OFF;
    if (step == NBB_S_IDLE || step == NBB_S_WAIT || step == NBB_S_CHECK)
        return LPIC_LEADIN;
    if (step >= NBB_S_SEND && step <= NBB_S_COPY)
        return LPIC_DATA;
    return LPIC_STILL;
}

static uint16_t lp_next(uint16_t x)       /* the 16-bit xorshift, shifts 7 9 8 */
{
    x ^= (uint16_t)(x << 7);
    x ^= (uint16_t)(x >> 9);
    x ^= (uint16_t)(x << 8);
    return x;
}

uint16_t lpic_bands_max(uint8_t phase, uint8_t offset, uint16_t *seed, uint16_t *cop, uint16_t max)
{
    uint16_t n = 0, line = 0;
    uint8_t col, len, alt = 0;
    uint16_t x = 0;

    if (phase == LPIC_LEADIN) {
        uint8_t p = offset >= 28 ? 0 : (offset ? (uint8_t)(28 - offset) : 0);    /* the place in the pattern */

        if (p >= 14) {
            col = LPIC_C_CYAN;
            len = (uint8_t)(28 - p);
        } else {
            col = LPIC_C_RED;
            len = (uint8_t)(14 - p);
        }
        alt = 1;
    } else if (phase == LPIC_DATA) {
        x = *seed ? *seed : 1;
        alt = 2;
        col = LPIC_C_BLUE;
        len = 0;
    } else {
        cop[0] = LPIC_MOVE(LPIC_C_BLACK);
        cop[1] = LPIC_HALT;
        return 2;
    }
    for (;;) {
        if (alt == 2) {
            x = lp_next(x);
            len = (uint8_t)((x & 3) + 1);
            x = lp_next(x);
            col = (x & 0x100) ? LPIC_C_YELLOW : LPIC_C_BLUE;
        }
        cop[n++] = LPIC_MOVE(col);
        line += len;
        if (line >= LPIC_FRAME_LINES || n + 3 > max)
            break;
        cop[n++] = LPIC_WAIT(line);
        if (alt == 1) {
            col = col == LPIC_C_RED ? LPIC_C_CYAN : LPIC_C_RED;
            len = 14;
        }
    }
    cop[n++] = LPIC_HALT;
    if (alt == 2)
        *seed = x;
    return n;
}

uint16_t lpic_bands(uint8_t phase, uint8_t offset, uint16_t *seed, uint16_t *cop)
{
    return lpic_bands_max(phase, offset, seed, cop, LPIC_COP_MAX);
}

uint8_t lpic_pages_ok(const uint8_t *pages, uint8_t n)
{
    uint8_t i;

    for (i = 0; i < n; i++)
        if (pages[i] >= 18 && pages[i] <= 23)
            return 0;
    return 1;
}
