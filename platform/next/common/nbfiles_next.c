/* SPDX-License-Identifier: MIT */
/* The card calls of nbfiles.h on the Next (z88dk only; the host test has fakes): one esxDOS call each, through
 * esx_call (esx.h), with the registers in nbf.r (nbf at 0x4000 or above, as esx_call wants). An app includes it with
 * nbfiles.c in a bank, after its definition of nbf (nbfiles.h); it runs after kbd_start, with esx_mmu0 and esx_mmu1
 * set. Every buffer and name it is given lies at 0x4000 or above, outside MMU slots 0 and 1.
 * No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "nbfiles.h"
#include "esx.h"

#define nbf_r nbf.r

/* F_READ, F_WRITE, F_CLOSE: the handle in A, the address in IX, the length in BC; 0, or the error. The bytes moved
 * are in nbf_r.bc after */
static uint8_t nbf_fh(uint8_t fn, uint8_t fd, uint16_t ix, uint16_t len)
{
    nbf_r.a = fd;
    nbf_r.ix = ix;
    nbf_r.bc = len;
    return esx_call(fn, &nbf_r);
}

/* F_OPEN, F_MKDIR, F_UNLINK, F_RENAME: the drive in A, the path in IX, the mode in B, the new name in DE */
static uint8_t nbf_path(uint8_t fn, const char *path, uint8_t mode, const char *to)
{
    nbf_r.a = ESX_DRIVE_DEFAULT;
    nbf_r.ix = (uint16_t)path;
    nbf_r.bc = (uint16_t)mode << 8;
    nbf_r.de = (uint16_t)to;
    return esx_call(fn, &nbf_r);
}

uint8_t nbf_hw_seek(uint8_t fd, uint32_t pos)
{
    nbf_r.a = fd;
    nbf_r.bc = (uint16_t)(pos >> 16);
    nbf_r.de = (uint16_t)pos;
    nbf_r.ix = ESX_SEEK_SET;
    return esx_call(ESX_F_SEEK, &nbf_r);
}

uint16_t nbf_hw_read(uint8_t fd, void *dst, uint16_t n)
{
    return nbf_fh(ESX_F_READ, fd, (uint16_t)dst, n) ? NBF_HW_ERR : nbf_r.bc;
}

uint8_t nbf_hw_write(uint8_t fd, const void *src, uint16_t n)
{
    return nbf_fh(ESX_F_WRITE, fd, (uint16_t)src, n) || nbf_r.bc != n;
}

uint8_t nbf_hw_open(const char *path, uint8_t mode, uint8_t *fd)
{
    uint8_t e = nbf_path(ESX_F_OPEN, path, mode, 0);

    if (!e)
        *fd = nbf_r.a;
    return e;
}

uint8_t nbf_hw_close(uint8_t fd)
{
    return nbf_fh(ESX_F_CLOSE, fd, 0, 0);
}

uint8_t nbf_hw_mkdir(const char *path)
{
    return nbf_path(ESX_F_MKDIR, path, 0, 0);
}

uint8_t nbf_hw_unlink(const char *path)
{
    return nbf_path(ESX_F_UNLINK, path, 0, 0);
}

uint8_t nbf_hw_rename(const char *from, const char *to)
{
    return nbf_path(ESX_F_RENAME, from, 0, to);
}

#undef nbf_r
