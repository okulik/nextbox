/* SPDX-License-Identifier: MIT */
/* The files of a release payload on the Next: each file of the files part (proto/nbpl.h, after the compressed
 * binary) copied into its folder on the card when no file of that name is there. Portable C (nbfiles.c), built by
 * z88dk into a bank of an app and by cc for the host test (next/tests/test_nbfiles.c); the card goes through the
 * nbf_hw_ calls below, which nbfiles_next.c gives on the Next and the test fakes on the host. A file that cannot be
 * copied is left out: the run always ends in NBF_DONE, and never writes to a name that is there.
 * No apostrophes in this file (z88dk pragma pre-pass).
 *
 * What the app gives (as for nbb, nbboot.h):
 *   - nbf, the one state: NBF_RAM bytes at a fixed 16-bit address, at 0x4000 or above and outside MMU slot 7 (esx_call
 *     reads nbf.r there), reserved by the app; on the Next the app defines nbf as the nbf_t at that address, before
 *     it includes nbfiles.c and nbfiles_next.c, with a guard that NBF_RAM bytes fit there. The host test defines it.
 *   - NBF_BUF, the buffer of the reads and writes: NBF_CHUNK bytes, an address (a uint8_t pointer) at 0x4000 or
 *     above, not hidden while esx_call runs (not in MMU slots 0 and 1, which hold the ROM then), defined before
 *     nbfiles.c is included. It also holds the temporary name while no file bytes are in it.
 *   - nbb (nbboot.h), as nbboot.c reads it: nbf_begin takes nbb.hdr, nbb.pay and nbb.fd from it.
 *
 * The own file: nbb.fd, the NEX handle nbb_probe was given. Nothing closes it (the launch neither), so it stays open
 * while the app runs and nbf reads through it, with a seek of its own before each read that follows another place.
 * It shares the handle with the launch: no nbb_frame runs from nbf_begin to NBF_DONE (the launch moves the handle
 * without a seek in its copy and its ring), and no file job of the app either (one esxDOS call at a time).
 *
 * The order in the app: nbb_probe ... the launch at NBB_OK or NBB_FAIL (or a start that needs no more frames) ->
 * nbf_begin -> nbf_frame once a frame until NBF_DONE.
 *
 * nbf_frame is one step a frame: at most one nbf_hw_ call (an esxDOS call), and the CRC of at most NBF_CHUNK bytes in
 * a frame of its own with no call.
 *
 * What a run does, by step:
 *   begin     NBPL_H_FILES 0, or less than the folder and the count: done, no call.
 *   the head  seek to the part (payload + NBPL_HDR + S2LEN + ZLEN), read the folder and the count. A short read is
 *             done: the installed copy ends after the binary. A folder or a count outside nbpl.h: done.
 *   a file    seek to its entry, read its name, length and CRC-32. A short read, or a length out of 1 to
 *             NBPL_FILE_MAX or past the part: done (no later offset is known). A name outside nbpl.h (one that
 *             starts with a dot, so no . or .., or ends with a space or a dot): the file skipped. The path is the
 *             folder, a slash, the name.
 *   the probe the path opened to read. Opened: closed, the file skipped (never touched). ESX_ENOENT, or ESX_ENOTDIR
 *             (NextZXOS for a folder that is not there): missing. Any other error: the file skipped.
 *   the folder the first time a file is missing, F_MKDIR of the folder (the last level only), once a run; its result
 *             is not checked (already there is fine; any other error fails the create next).
 *   the copy  the temporary file (NBF_TMP in the folder: a tilde, which no name of nbpl.h holds, so it is never a
 *             file of the payload, nor one a user typed in the app) created and truncated (a stale one goes too);
 *             then NBF_CHUNK bytes at most: a read, a frame of CRC, a write; closed; the CRC equal to the entry: the
 *             temporary file renamed to the path, counted. A failure of the create: the file skipped. Any later
 *             failure (an esxDOS error, a short read or write, the CRC): the temporary file closed and removed, the
 *             file skipped.
 *   then      the next file, until the count: NBF_DONE. */
#ifndef NBFILES_H
#define NBFILES_H
#include <stdint.h>
#include "esx.h"
#include "../../proto/nbpl.h"

#define NBF_CHUNK  512                /* the most bytes a read or a write moves, and the size of NBF_BUF */
#define NBF_PATH   (NBPL_FDIR_LEN + NBPL_FNAME_LEN)   /* the folder, a slash, the name, the NUL */
#define NBF_RAM    112                /* the bytes an app reserves for nbf (nbfiles.c checks sizeof (nbf_t)) */
#define NBF_TMP    "~NBF.TMP"         /* the temporary file of a copy, in the folder */

/* nbf_frame */
#define NBF_RUN    0
#define NBF_DONE   1

typedef struct {
    uint8_t  step;            /* the step of the run */
    uint8_t  made;            /* the folder was made this run */
    uint8_t  i, count;        /* the file, and the files of the part */
    uint8_t  copied;          /* files copied this run */
    uint8_t  fd;              /* the own NEX handle (nbb.fd) */
    uint8_t  tfd;             /* the probed file or the temporary file, 0xFF none */
    uint8_t  dlen;            /* the length of the folder and its slash in path */
    uint32_t at;              /* the offset in the own file of the head, then of the entry of file i */
    uint32_t end;             /* the offset where the part ends */
    uint16_t len, done, n;    /* the bytes of file i, those read, those in NBF_BUF */
    uint32_t want, crc;       /* the CRC-32 of the entry, and the running one */
    char     path[NBF_PATH];  /* the folder, a slash, the name */
    esx_regs_t r;             /* the registers of an esxDOS call (nbfiles_next.c) */
} nbf_t;

extern nbf_t nbf;

/* The run of the own file: its files part as nbb (nbboot.h) found it. Reads nothing: the first nbf_frame does. */
void nbf_begin(void);
/* One step (above): NBF_RUN, or NBF_DONE (then each frame again NBF_DONE, with no call) */
uint8_t nbf_frame(void);
/* The files copied in this run */
uint8_t nbf_copied(void);

/* ---- the card (nbfiles_next.c on the Next, the fakes of the host test) ---- */

/* Each one esxDOS call: 0, or the esxDOS error (nbf_hw_write: 0 only when all n bytes were written; nbf_hw_read: the
 * bytes read, NBF_HW_ERR on an error). Every buffer and name at 0x4000 or above, outside MMU slots 0 and 1. */
#define NBF_HW_ERR 0xFFFF
uint8_t  nbf_hw_seek(uint8_t fd, uint32_t pos);
uint16_t nbf_hw_read(uint8_t fd, void *dst, uint16_t n);
uint8_t  nbf_hw_write(uint8_t fd, const void *src, uint16_t n);
uint8_t  nbf_hw_open(const char *path, uint8_t mode, uint8_t *fd);   /* mode: esx.h ESX_MODE_* (create too) */
uint8_t  nbf_hw_close(uint8_t fd);
uint8_t  nbf_hw_mkdir(const char *path);
uint8_t  nbf_hw_unlink(const char *path);
uint8_t  nbf_hw_rename(const char *from, const char *to);

#endif
