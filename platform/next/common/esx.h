/* SPDX-License-Identifier: MIT */
/* One esxDOS call from a running app (esx.asm). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * The app runs with its own pages in MMU slots 0 and 1 (a shared page, the mailbox), IM 2 and the CTC keyboard
 * interrupt (kbd.h). esx_call, in order:
 *   1. sets ESX_FBUSY in *esx_flags (when esx_flags is not 0), so the Pi allows a longer heartbeat gap;
 *   2. turns interrupts off and masks the CTC interrupts (NR 0xC5 = 0), keeping NR 0xC5 to restore;
 *   3. selects ROM 3, the 48K BASIC ROM (NR 0x8E = 0x03: normal paging, bit 3 clear so the RAM bank in slots
 *      6-7 stays), keeping NR 0x8E to restore, and maps the ROM into slots 0 and 1 (NR 0x50 = NR 0x51 = 0xFF):
 *      the DivMMC entry point at 0x0008 only maps esxDOS in while ROM 3 is at the bottom (NR 0xB9);
 *   4. loads A, BC, DE, HL and IX from *r, does RST 0x08 with fn as the byte after it, stores A, BC, DE, HL and IX
 *      back into *r;
 *   5. restores NR 0x8E (with bit 3 clear), maps esx_mmu0 and esx_mmu1 back into slots 0 and 1, restores
 *      NR 0xC5, and interrupts as they were;
 *   6. clears ESX_FBUSY.
 * The wrapper, its stack and every buffer and name it is given must lie at 0x4000 or above, never in slots 0-1
 * (the ROM is there during the call). Pointers go in IX, not HL: HL is only for dot commands (NextZXOS and esxDOS
 * APIs, "Calling esxDOS-compatible API hooks"). esxDOS keeps IX, IY and the alternate registers (same document);
 * esx_call keeps IX and IY for the C caller anyway.
 * Checked on the KS3 by the filespike app (platform/next/filespike, tools/filecheck.py). */
#ifndef ESX_H
#define ESX_H
#include <stdint.h>
#include "../../proto/nbnx.h"

typedef struct { uint8_t a; uint16_t bc, de, hl, ix; } esx_regs_t;

/* 0 on success; on carry the esxDOS error code (A), or 0xFF when esxDOS set carry with A = 0 (F_WRITE names no
 * code on failure). *r holds the registers after the call. Call it only after kbd_start, with esx_mmu0 and
 * esx_mmu1 set. Calling convention: z88dk sdcccall(0), arguments on the stack, the result in L. */
uint8_t esx_call(uint8_t fn, esx_regs_t *r);

extern uint8_t esx_mmu0, esx_mmu1;     /* the pages put back into slots 0 and 1 after the call */
extern volatile uint8_t *esx_flags;    /* when not 0: ESX_FBUSY is set there during the call (the NBNX FLAGS byte) */

/* FLAGS bit 1, FILE BUSY; esx.asm sets bit 1 (ESX_FBUSY_BIT), so the value is checked here */
#define ESX_FBUSY NBNX_FLAG_FBUSY
typedef char esx_fbusy_is_bit1[(ESX_FBUSY == 0x02) ? 1 : -1];

/* The calls, from the NextZXOS and esxDOS APIs document (24 May 2023), pages 42 and 48-57 */
#define ESX_M_GETDATE 0x8E   /* BC = date, DE = time (MS-DOS); carry: no clock */
#define ESX_F_OPEN    0x9A   /* A = drive, IX = name, B = mode; A = handle */
#define ESX_F_CLOSE   0x9B   /* A = handle (file or directory) */
#define ESX_F_READ    0x9D   /* A = handle, IX = address, BC = length; BC = bytes read (EOF is not an error) */
#define ESX_F_WRITE   0x9E   /* A = handle, IX = address, BC = length; BC = bytes written */
#define ESX_F_SEEK    0x9F   /* A = handle, BCDE = offset, IXL = ESX_SEEK_SET; BCDE = the new position */
#define ESX_F_FGETPOS 0xA0   /* A = handle; BCDE = the position (BC the high word) */
#define ESX_F_FSTAT   0xA1   /* A = handle, IX = 11-byte buffer */
#define ESX_F_OPENDIR 0xA3   /* A = drive, IX = folder, B = mode; A = handle */
#define ESX_F_READDIR 0xA4   /* A = handle, IX = buffer; A = entries returned (0 at the end) */
#define ESX_F_MKDIR   0xAA   /* A = drive, IX = path */
#define ESX_F_UNLINK  0xAD   /* A = drive, IX = name */
#define ESX_F_RENAME  0xB0   /* A = drive, IX = old name, DE = new name */

#define ESX_DRIVE_DEFAULT 0x2A /* the asterisk: A for the calls that take a drive: a name with C: in it overrides it */

/* F_OPEN modes */
#define ESX_MODE_READ         0x01
#define ESX_MODE_WRITE        0x02
#define ESX_MODE_OPEN_EXIST   0x00
#define ESX_MODE_OPEN_CREAT   0x08
#define ESX_MODE_CREAT_NOEXIST 0x04
#define ESX_MODE_CREAT_TRUNC  0x0C
/* F_SEEK modes (IXL): from the start; 1 and 2 (forward, back from the position) are not used */
#define ESX_SEEK_SET          0x00
/* F_OPENDIR: F_READDIR returns long names only: attributes (1), the name and its NUL (up to 261), time (2),
 * date (2), size (4) */
#define ESX_DIR_LFN           0x10
#define ESX_DIRENT_MAX        270

/* Error codes (the document, "esxDOS error codes") */
#define ESX_ENOENT 5           /* no such file or folder */
#define ESX_ENOTDIR 17         /* not a folder: what NextZXOS answers when F_OPENDIR names a folder that is not there
                                  (read on the KS3: A = 17 for C:/NEXTBOX/SONGS before the first save), not ESX_ENOENT */
#define ESX_EEXIST 18          /* already exists */

#endif
