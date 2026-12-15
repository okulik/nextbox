/* SPDX-License-Identifier: MIT */
/* The files of a release payload on the Next: see nbfiles.h. Portable C; the card through nbf_hw_ (nbfiles_next.c, or
 * the fakes of next/tests/test_nbfiles.c). Written for the size of a bank: one global state, 16-bit counters, no
 * 32-bit multiply, divide or modulo. An app may include it with nbboot.c in one file, so its static names start nbf_
 * and its macros NBF_. No apostrophes in this file (z88dk pragma pre-pass): characters are their codes. */
#include <stddef.h>
#include <string.h>
#include "nbfiles.h"
#include "nbboot.h"

#ifndef NBF_BUF
#error "NBF_BUF: the buffer the app gives (nbfiles.h)"
#endif

typedef char nbf_fits[sizeof(nbf_t) <= NBF_RAM ? 1 : -1];
#define F nbf

#define NBF_CRC_INIT 0xFFFFFFFFUL     /* crc32.h CRC32_INIT */
#define NBF_SLASH    0x2F
#define NBF_DOT      0x2E
#define NBF_HEAD     (NBPL_FDIR_LEN + 1)            /* the folder and the count */
#define NBF_ENTRY    (NBPL_FNAME_LEN + 8)           /* a name, a length, a CRC-32 */
#define NBF_PART_MAX (NBF_HEAD + NBPL_FILES_MAX * (NBF_ENTRY + NBPL_FILE_MAX))

/* the steps: one nbf_hw_ call each, but NBF_S_CRC (none) */
#define NBF_S_HSEEK  0                /* to the head */
#define NBF_S_HEAD   1
#define NBF_S_SEEK   2                /* to the entry of file i */
#define NBF_S_ENTRY  3
#define NBF_S_PROBE  4                /* the path opened to read */
#define NBF_S_SHUT   5                /* it is there: closed */
#define NBF_S_MKDIR  6
#define NBF_S_CREATE 7
#define NBF_S_READ   8
#define NBF_S_CRC    9
#define NBF_S_WRITE  10
#define NBF_S_CLOSE  11
#define NBF_S_RENAME 12
#define NBF_S_FCLOSE 13               /* a failure: the temporary file closed, */
#define NBF_S_UNLINK 14               /* and removed */
#define NBF_S_DONE   15

static uint32_t nbf_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* ---- CRC-32 ---- */

/* crc32.h CRC-32 a byte a step: the byte table T[x] is LO[x & 15] ^ HI[x >> 4] (the CRC is linear), and a shift by 8
 * (byte moves on the Z80). Its own tables, as the launch bank may be another bank; indexed as 32-bit entries, so zsdcc
 * takes their addresses whole (in byte tables it splits them into bytes, which z80asm refuses for a bank address). */
static const uint32_t nbf_crc_lo[16] = {
    0x00000000UL, 0x77073096UL, 0xEE0E612CUL, 0x990951BAUL, 0x076DC419UL, 0x706AF48FUL, 0xE963A535UL, 0x9E6495A3UL,
    0x0EDB8832UL, 0x79DCB8A4UL, 0xE0D5E91EUL, 0x97D2D988UL, 0x09B64C2BUL, 0x7EB17CBDUL, 0xE7B82D07UL, 0x90BF1D91UL
};
static const uint32_t nbf_crc_hi[16] = {
    0x00000000UL, 0x1DB71064UL, 0x3B6E20C8UL, 0x26D930ACUL, 0x76DC4190UL, 0x6B6B51F4UL, 0x4DB26158UL, 0x5005713CUL,
    0xEDB88320UL, 0xF00F9344UL, 0xD6D6A3E8UL, 0xCB61B38CUL, 0x9B64C2B0UL, 0x86D3D2D4UL, 0xA00AE278UL, 0xBDBDF21CUL
};

static uint32_t nbf_crc(uint32_t c, const uint8_t *p, uint16_t n)
{
    uint8_t x;

    while (n--) {
        x = (uint8_t)c ^ *p++;
        c = (c >> 8) ^ nbf_crc_lo[x & 15] ^ nbf_crc_hi[x >> 4];
    }
    return c;
}

/* ---- names ---- */

/* The name in a field of max bytes (NUL padded), as nbpl.h allows it: [A-Za-z0-9 ._-], and for a folder (dir) also
 * colon and slash; 1 to max - 1 characters; no part (the name, or what a colon or a slash of a folder separates)
 * starts with a dot (so no . or .., nothing hidden) or ends with a space or a dot (FAT drops those: another name).
 * Its length, or 0 when refused. */
static uint8_t nbf_name(const uint8_t *p, uint8_t max, uint8_t dir)
{
    uint8_t n, c, b = NBF_SLASH;      /* the character before: a separator at the start */

    for (n = 0; n < max && (c = p[n]) != 0; n++) {
        if (c == NBF_SLASH || c == 0x3A) {
            if (!dir || b == NBF_DOT || b == 0x20)
                return 0;
            c = NBF_SLASH;
        } else if (c == NBF_DOT) {
            if (b == NBF_SLASH)
                return 0;
        } else if ((uint8_t)((c | 0x20) - 0x61) >= 26 && (uint8_t)(c - 0x30) >= 10 && c != 0x20 && c != 0x5F &&
                   c != 0x2D) {
            return 0;
        }
        b = c;
    }
    if (n == 0 || n == max || b == NBF_DOT || b == 0x20)
        return 0;
    return n;
}

/* NBF_BUF: the temporary name, NBF_TMP in the folder of nbf.path (no name of nbpl.h, nor one the app lets a user
 * type, holds a tilde) */
static void nbf_tmp(void)
{
    char *b = (char *)NBF_BUF;

    memcpy(b, F.path, F.dlen);
    strcpy(b + F.dlen, NBF_TMP);
}

/* ---- the run ---- */

void nbf_begin(void)
{
    uint32_t n = nbf_le32(nbb.hdr + NBPL_H_FILES);

    F.fd = nbb.fd;
    F.tfd = 0xFF;
    F.made = 0;
    F.copied = 0;
    F.i = 0;
    F.count = 0;
    F.at = nbb.pay + NBPL_HDR + (uint16_t)(nbb.hdr[NBPL_H_S2LEN] | nbb.hdr[NBPL_H_S2LEN + 1] << 8) +
           nbf_le32(nbb.hdr + NBPL_H_ZLEN);
    F.end = F.at + n;
    F.step = n < NBF_HEAD || n > NBF_PART_MAX ? NBF_S_DONE : NBF_S_HSEEK;
}

/* the next file, or done */
static void nbf_next(void)
{
    F.step = ++F.i < F.count ? NBF_S_SEEK : NBF_S_DONE;
}

uint8_t nbf_frame(void)
{
    uint8_t *b = NBF_BUF, e;
    uint32_t len;

    switch (F.step) {
    case NBF_S_HSEEK:
    case NBF_S_SEEK:
        F.step = nbf_hw_seek(F.fd, F.at) ? NBF_S_DONE : F.step + 1;
        break;
    case NBF_S_HEAD:                    /* a short read: the installed copy, which ends after the binary */
        if (nbf_hw_read(F.fd, b, NBF_HEAD) != NBF_HEAD || !(F.dlen = nbf_name(b, NBPL_FDIR_LEN, 1)) ||
            !b[NBPL_FDIR_LEN] || b[NBPL_FDIR_LEN] > NBPL_FILES_MAX) {
            F.step = NBF_S_DONE;
            break;
        }
        F.count = b[NBPL_FDIR_LEN];
        memcpy(F.path, b, F.dlen);
        if (F.path[F.dlen - 1] != NBF_SLASH)
            F.path[F.dlen++] = NBF_SLASH;
        F.at += NBF_HEAD;
        F.step = NBF_S_ENTRY;           /* the handle is at the first entry */
        break;
    case NBF_S_ENTRY:                   /* then the handle is at the bytes of file i, and F.at at the next entry */
        if (nbf_hw_read(F.fd, b, NBF_ENTRY) != NBF_ENTRY || !(len = nbf_le32(b + NBPL_FNAME_LEN)) ||
            len > NBPL_FILE_MAX || F.end - F.at < NBF_ENTRY + len) {
            F.step = NBF_S_DONE;        /* no later offset can be trusted */
            break;
        }
        F.len = (uint16_t)len;
        F.want = nbf_le32(b + NBPL_FNAME_LEN + 4);
        F.at += NBF_ENTRY + len;
        e = nbf_name(b, NBPL_FNAME_LEN, 0);
        if (!e) {
            nbf_next();
            break;
        }
        memcpy(F.path + F.dlen, b, e);
        F.path[F.dlen + e] = 0;
        F.step = NBF_S_PROBE;
        break;
    case NBF_S_PROBE:
        e = nbf_hw_open(F.path, ESX_MODE_READ | ESX_MODE_OPEN_EXIST, &F.tfd);
        if (!e) {
            F.step = NBF_S_SHUT;        /* there: never touched */
        } else {
            F.tfd = 0xFF;
            if (e == ESX_ENOENT || e == ESX_ENOTDIR)
                F.step = F.made ? NBF_S_CREATE : NBF_S_MKDIR;
            else
                nbf_next();
        }
        break;
    case NBF_S_SHUT:
        nbf_hw_close(F.tfd);
        F.tfd = 0xFF;
        nbf_next();
        break;
    case NBF_S_MKDIR:                   /* already there is fine; another error fails the create */
        F.path[F.dlen - 1] = 0;
        nbf_hw_mkdir(F.path);
        F.path[F.dlen - 1] = NBF_SLASH;
        F.made = 1;
        F.step = NBF_S_CREATE;
        break;
    case NBF_S_CREATE:
        nbf_tmp();
        if (nbf_hw_open((const char *)b, ESX_MODE_WRITE | ESX_MODE_CREAT_TRUNC, &F.tfd)) {
            F.tfd = 0xFF;
            nbf_next();
            break;
        }
        F.done = 0;
        F.crc = NBF_CRC_INIT;
        F.step = NBF_S_READ;
        break;
    case NBF_S_READ:
        F.n = F.len - F.done;
        if (F.n > NBF_CHUNK)
            F.n = NBF_CHUNK;
        F.step = nbf_hw_read(F.fd, b, F.n) == F.n ? NBF_S_CRC : NBF_S_FCLOSE;
        break;
    case NBF_S_CRC:                     /* no call: the CRC of the chunk, the last checked before it is written */
        F.crc = nbf_crc(F.crc, b, F.n);
        F.done += F.n;
        F.step = F.done == F.len && (F.crc ^ NBF_CRC_INIT) != F.want ? NBF_S_FCLOSE : NBF_S_WRITE;
        break;
    case NBF_S_WRITE:
        F.step = nbf_hw_write(F.tfd, b, F.n) ? NBF_S_FCLOSE : F.done < F.len ? NBF_S_READ : NBF_S_CLOSE;
        break;
    case NBF_S_CLOSE:
        e = nbf_hw_close(F.tfd);
        F.tfd = 0xFF;
        F.step = e ? NBF_S_UNLINK : NBF_S_RENAME;
        break;
    case NBF_S_RENAME:
        nbf_tmp();
        if (nbf_hw_rename((const char *)b, F.path)) {
            F.step = NBF_S_UNLINK;
            break;
        }
        F.copied++;
        nbf_next();
        break;
    case NBF_S_FCLOSE:
        nbf_hw_close(F.tfd);
        F.tfd = 0xFF;
        F.step = NBF_S_UNLINK;
        break;
    case NBF_S_UNLINK:
        nbf_tmp();
        nbf_hw_unlink((const char *)b);
        nbf_next();
        break;
    default:
        F.step = NBF_S_DONE;
        break;
    }
    return F.step == NBF_S_DONE ? NBF_DONE : NBF_RUN;
}

uint8_t nbf_copied(void)
{
    return F.copied;
}

#undef F
