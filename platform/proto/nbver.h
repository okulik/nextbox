/* SPDX-License-Identifier: MIT */
/* The version order of the install (spec 7, row 244). Portable C, built by z88dk (the Next app) and cc (its host
 * test); no apostrophes. tools/nxdev/nbpack.py vercmp gives the same answers (proto/nbver_cases.txt).
 *
 * A version parses as vX.Y.Z, optionally -N-gHASH (N commits after the tag, HASH lowercase hex) and/or -dirty; its
 * order key is (X, Y, Z, N), N 0 when absent; -dirty and the hash do not order. Each number is at most 65535.
 * Anything else does not parse. Each version is read up to its NUL or NBV_LEN characters, whichever comes first, so
 * the version field of a payload header (NBPL_H_VER, NUL padded, not NUL terminated when full) can be passed as it
 * is. */
#ifndef NBVER_H
#define NBVER_H

#include <stdint.h>

#define NBV_LEN      32    /* NBPL_VER_LEN */

#define NBV_LOWER    -1    /* the download orders below the installed version: a downgrade */
#define NBV_SAME     0     /* equal keys */
#define NBV_HIGHER   1
#define NBV_UNKNOWN  2     /* either version does not parse */

int8_t nbv_cmp(const char *download, const char *installed);

#endif
