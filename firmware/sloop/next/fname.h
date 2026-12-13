/* SPDX-License-Identifier: GPL-3.0-only */
/* fname: the song names (spec 10.5, 10.17; Plan 4 Global Constraints). static functions, so each bank that includes
 * it (files.c, open.c, saveas.c) gets its own copy and no code calls between banks. Such a bank puts its codeseg and
 * constseg pragmas before this include: zsdcc sets the section back to the default after a function with a string
 * literal that came before the pragma, and the functions after it land in the resident memory. zsdcc keeps a static
 * function even when nothing calls it, so a bank short of room keeps only what it uses: a bank that only compares
 * names (open.c) defines FN_COMPARE_ONLY before the include and gets fn_up and fn_eq alone; one that only checks a
 * typed name (saveas.c) defines FN_OK_ONLY and gets fn_up and fn_ok alone. Pure C: built by z88dk and by cc
 * (tests/test_fname.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_FNAME_H
#define SLOOP_FNAME_H
#include <stdint.h>

#ifdef __SDCC
#define FN_UNUSED
#else
#define FN_UNUSED __attribute__((unused))   /* a bank may use only some of them */
#endif

#define FN_MAX   32                         /* a typed name: 1..32 characters */
#define FN_HOME   "C:/NEXTBOX"              /* the settings file and its temp file */
#define FN_FOLDER FN_HOME "/SONGS"          /* the songs and their temp file */
#define FN_DIR    FN_FOLDER "/"             /* the folder, ended by its slash */
#define FN_DIR_N  17
#define FN_EXT   ".nxb"

/* Character codes (z88dk sources hold no character literals: no apostrophes) */
#define FN_C_SPACE 32
#define FN_C_DASH  45
#define FN_C_DOT   46
#define FN_C_0     48
#define FN_C_9     57
#define FN_C_A     65
#define FN_C_Z     90
#define FN_C_UNDER 95
#define FN_C_LA    97
#define FN_C_LZ    122

/* The capital of c (only a-z change) */
FN_UNUSED static char fn_up(char c)
{
    return c >= FN_C_LA && c <= FN_C_LZ ? (char)(c - 32) : c;
}

#ifndef FN_COMPARE_ONLY
/* 1 for a name typed: 1..32 characters from A-Z (a-z too: the card compares without case), 0-9, space, -, _ and .,
 * not only spaces and dots (NAME?) */
FN_UNUSED static uint8_t fn_ok(const char *name)
{
    uint8_t n = 0, real = 0;
    char c;

    while ((c = fn_up(*name++)) != 0) {
        if (++n > FN_MAX)
            return 0;
        if ((c >= FN_C_A && c <= FN_C_Z) || (c >= FN_C_0 && c <= FN_C_9) || c == FN_C_DASH || c == FN_C_UNDER)
            real = 1;
        else if (c != FN_C_SPACE && c != FN_C_DOT)
            return 0;
    }
    return real;
}
#endif

#if !defined(FN_COMPARE_ONLY) && !defined(FN_OK_ONLY)
/* out = C:/NEXTBOX/SONGS/ + name + ext */
FN_UNUSED static void fn_path(char *out, const char *name, const char *ext)
{
    const char *s = FN_DIR;

    while ((*out = *s++) != 0)
        out++;
    while ((*out = *name++) != 0)
        out++;
    while ((*out++ = *ext++) != 0)
        ;
}
#endif

#ifndef FN_OK_ONLY
/* 1 when a and b are the same name without case */
FN_UNUSED static uint8_t fn_eq(const char *a, const char *b)
{
    while (*a && fn_up(*a) == fn_up(*b)) {
        a++;
        b++;
    }
    return fn_up(*a) == fn_up(*b);
}
#endif

#if !defined(FN_COMPARE_ONLY) && !defined(FN_OK_ONLY)
/* out = SONG-nnn (n 1..999) */
FN_UNUSED static void fn_songnum(char *out, uint16_t n)
{
    const char *s = "SONG-";

    while ((*out = *s++) != 0)
        out++;
    out[0] = (char)(FN_C_0 + n / 100);
    out[1] = (char)(FN_C_0 + n / 10 % 10);
    out[2] = (char)(FN_C_0 + n % 10);
    out[3] = 0;
}
#endif

#endif
