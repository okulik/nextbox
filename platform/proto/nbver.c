/* SPDX-License-Identifier: MIT */
/* The version order (nbver.h). No apostrophes: z88dk builds it. */
#include <stdint.h>
#include "nbver.h"

/* Character i of s, 0 past NBV_LEN. The parse never moves past a NUL, so it reads nothing after one. */
static char nbv_at(const char *s, uint8_t i)
{
    return i < NBV_LEN ? s[i] : 0;
}

/* A decimal number at *i, at most 65535: its value in *out and *i past it; 0 when there is none */
static uint8_t nbv_num(const char *s, uint8_t *i, uint16_t *out)
{
    uint16_t v = 0;
    uint8_t j = *i, d;
    char c;
    while ((c = nbv_at(s, j)) >= 48 && c <= 57) {
        d = (uint8_t)(c - 48);
        if (v > 6553 || (v == 6553 && d > 5))
            return 0;
        v = (uint16_t)(v * 10 + d);
        j++;
    }
    if (j == *i)
        return 0;
    *i = j;
    *out = v;
    return 1;
}

/* The order key (X, Y, Z, N) of s; 0 when s does not parse */
static uint8_t nbv_key(const char *s, uint16_t *k)
{
    static const char dirty[] = "-dirty";
    uint8_t i = 1, n, j;
    char c;
    if (nbv_at(s, 0) != 118)                            /* v */
        return 0;
    k[3] = 0;
    for (n = 0; n < 3; n++) {
        if (n) {
            if (nbv_at(s, i) != 46)                     /* . */
                return 0;
            i++;
        }
        if (!nbv_num(s, &i, &k[n]))
            return 0;
    }
    if (nbv_at(s, i) == 45 && (c = nbv_at(s, i + 1)) >= 48 && c <= 57) {   /* -N-gHASH */
        i++;
        if (!nbv_num(s, &i, &k[3]) || nbv_at(s, i) != 45 || nbv_at(s, i + 1) != 103)
            return 0;
        i += 2;
        j = i;
        while (((c = nbv_at(s, i)) >= 48 && c <= 57) || (c >= 97 && c <= 102))
            i++;
        if (i == j)
            return 0;
    }
    if (nbv_at(s, i) == 45) {                           /* -dirty */
        for (j = 0; dirty[j]; j++, i++)
            if (nbv_at(s, i) != dirty[j])
                return 0;
    }
    return nbv_at(s, i) == 0;
}

int8_t nbv_cmp(const char *download, const char *installed)
{
    uint16_t a[4], b[4];
    uint8_t n;
    if (!nbv_key(download, a) || !nbv_key(installed, b))
        return NBV_UNKNOWN;
    for (n = 0; n < 4; n++)
        if (a[n] != b[n])
            return a[n] < b[n] ? NBV_LOWER : NBV_HIGHER;
    return NBV_SAME;
}
