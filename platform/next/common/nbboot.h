/* SPDX-License-Identifier: MIT */
/* The launch of a release on the Next (spec 7, rows 227-244): install or start, the Pi console, the boot page and the
 * ring, the Pi loader followed through its states, the attach, and in an install the atomic copy of the app to the
 * card. Portable C (nbboot.c), built by z88dk into the launch bank of an app and by cc for the host test
 * (next/tests/test_nbboot.c); the hardware goes through the nbb_hw_ calls below, which nbboot_next.c gives on the
 * Next and the test fakes on the host. The layouts, states, codes and times are proto/nbpl.h.
 * No apostrophes in this file (z88dk pragma pre-pass).
 *
 * One launch, one state: nbb (below). On the Next the app gives it NBB_RAM bytes in an asm file (zsdcc puts C data in
 * the resident memory only) at a fixed 16-bit address outside MMU slot 7, at 0x4000 or above: a bank address does
 * not do, as zsdcc splits the address of nbb into bytes and z80asm refuses that for a bank address. On the host
 * nbboot.c defines it.
 *
 * The order in the app:
 *   nbb_probe (before mb_open) -> mb_open -> nbb_pages (before kbd_start) -> kbd_start ... files_start ->
 *   nbb_choose -> (NBB_M_ASK: nbb_answer) -> nbb_begin -> nbb_frame once a frame until NBB_OK or NBB_FAIL;
 *   nbb_begin again retries from the console step.
 * An app may stop calling nbb_frame early (say, connected to a nextboxd that ran already) only while nbb.lpos is 0:
 * from the first line byte on it must go on to NBB_OK or NBB_FAIL. A line left half-typed stays in the shell, and
 * the CR of the next nbb_begin runs it: an open quote makes the shell print its continuation prompt, which counts as
 * a prompt, and the line typed next goes into the continuation (a syntax error, no NB-E, NBB_E_NOREPLY).
 *
 * nbb_frame is one step a frame (spec rows 229, 238, 239): at most one nbb_hw_ file call (an esxDOS call), none
 * while the app runs a file job (filebusy), at most NBB_LINE_STEP bytes of the line, the UART read without waiting,
 * the ring fed only while the Pi STATE is NBB_ST_NEED and never more than the ring holds ahead of TAKEN. Its times
 * count frames (NBB_FPS a second): a frame that runs late makes a wait longer, never shorter. The own file is read
 * in order: a seek, the loader, the chunks; for the copy a seek to 0, then the file. Between its seeks only the
 * launch moves the handle; the files step of a release (nbfiles.h) moves it too, but never while nbb_frame runs, and
 * a retry (nbb_begin) seeks again before it reads.
 *
 * What a frame does, by step:
 *   NBB_S_WAIT    CR, then CR again every NBB_T_RETRY_S while no prompt (uart.h) has come, for NBB_T_SILENT_S
 *                 (then NBB_E_NOUART; also when the UART takes no CR at all). A prompt counts once a frame passes
 *                 with nothing more received. secs: the seconds waited.
 *   NBB_S_CHECK   the link (NR 0xA0 bit 1, else NBB_E_SPIOFF); the boot page staged: cleared up to NBB_RO, the
 *                 payload header copy, the ring list, CHUNKS, the compressed loader read from the file, then NBBT;
 *                 the line typed (NBB_LINE_A, the boot page address, NBB_LINE_B, CR; not all of it within
 *                 NBB_T_PROMPT_S: NBB_E_NOUART); then the Pi loader followed
 *                 (STATE 0, 1, 3).
 *   NBB_S_SEND    STATE 2 (the ring fed, pct from TAKEN) and 4 (pct 100).  NBB_S_SAVE  STATE 7.
 *   NBB_S_START   STATE 5 and 6. Throughout: no NB-E within NBB_T_REPLY_S of the line: NBB_E_NOREPLY; TAKEN still
 *                 for NBB_T_NSTALL_S in STATE 2: NBB_E_NSTALL. NB-E0 or NB-E10 (warn 10): NR 0x7F written again,
 *                 then NBB_S_ATTACH; another code is the failure (127 counts as NBB_E_NOLZMA).
 *   NBB_S_ATTACH  the Pi heartbeat moves within NBB_T_ATTACH_S (else NBB_E_NOATTACH): NBB_S_DONE, or in an install
 *                 NBB_S_COPY.
 *   NBB_S_COPY    F_MKDIR of the installed folder (already there is fine); the .TMP (the installed name with TMP
 *                 for its extension) created; the own file from 0, 8 KB a frame into ring page 0, written the next
 *                 frame; closed; read back 8 KB a frame, its CRC-32 up to the payload NBB_CRC_STEP bytes a frame;
 *                 the CRC equal to NBPL_H_APPCRC, the payload header to hdr and the loader to the one in the boot
 *                 page (the compressed binary is not read back: the Pi checks its SHA-256 at a repair, E6); closed;
 *                 the installed file removed
 *                 (ENOENT is fine), the .TMP renamed. A failure before the rename: the .TMP closed and removed, the
 *                 installed file as it was, NBB_E_FILE. A failed rename: NBB_E_FILE, the installed file already
 *                 removed and the checked .TMP kept (running the download again installs again). pct over the write
 *                 and the read back.
 *   NBB_S_DONE    NBB_OK.   NBB_S_FAIL  NBB_FAIL, err the code. */
#ifndef NBBOOT_H
#define NBBOOT_H
#include <stdint.h>
#include "uart.h"
#include "esx.h"
#include "../../proto/nbpl.h"

#define NBB_FPS        50     /* frames a second: the times of nbpl.h are counted in frames */
#define NBB_LINE_STEP  64     /* line bytes a frame */
#define NBB_RX_STEP    255    /* UART bytes read a frame at most (115200 baud brings 230 in 20 ms) */
#define NBB_CRC_STEP   2048   /* bytes of the read back CRC a frame */
#define NBB_PATH       48     /* the installed name and its .TMP, with the NUL */
#define NBB_RAM        400    /* the bytes an app reserves for nbb (checked against sizeof (nbb_t) in nbboot.c) */

/* nbb_probe */
#define NBB_DEV        0      /* no payload of this firmware: the dev path */
#define NBB_REL        1      /* a release of this firmware: install or start */
#define NBB_NOBANKS    2      /* NBB_E_FILE before the bank table was read: banks not valid */

/* nbb.mode */
#define NBB_M_NONE     0
#define NBB_M_START    1      /* the installed copy: the loader starts the installed nextboxd (or repairs it) */
#define NBB_M_INSTALL  2      /* the Pi first, then the copy to the card */
#define NBB_M_ASK      3      /* a downgrade, or an unknown order: nothing is done until nbb_answer */
#define NBB_M_KEEP     4      /* the answer was no: the launch does nothing more */

/* nbb.step */
#define NBB_S_IDLE     0
#define NBB_S_WAIT     1
#define NBB_S_CHECK    2
#define NBB_S_SEND     3
#define NBB_S_SAVE     4
#define NBB_S_START    5
#define NBB_S_ATTACH   6
#define NBB_S_COPY     7
#define NBB_S_DONE     8
#define NBB_S_FAIL     9

/* nbb_frame */
#define NBB_BUSY       0
#define NBB_OK         1
#define NBB_FAIL       2

typedef struct {
    uint8_t  mode, step;
    uint8_t  err;             /* the failure code (nbpl.h), 0 none */
    uint8_t  warn;            /* NBB_E_PERSIST when the Pi did not persist, else 0 */
    uint8_t  pct;             /* 0-100 in NBB_S_SEND and NBB_S_COPY */
    uint8_t  secs;            /* the console wait so far, in seconds */
    uint8_t  ro;              /* the boot page NBB_RO: 1 in the AlpineNext RO overlay mode */
    uint8_t  mb;              /* the mailbox page, for NR 0x7F after NB-E0: the caller sets it */
    int8_t   ask;             /* NBB_M_ASK: why, NBV_LOWER or NBV_UNKNOWN (proto/nbver.h) */
    uint8_t  hdr[NBPL_HDR];   /* the own payload header */
    uint8_t  inst[NBPL_HDR];  /* the payload header of the installed file (nbb_choose; zeros when it is no release);
                                 the copy reads back into it */
    /* the pages (nbb_pages) */
    uint8_t  boot, nring, ring[NBB_RING_WANT];
    /* the files */
    uint8_t  fd;              /* the own NEX handle (nbb_probe) */
    uint8_t  tfd;             /* the .TMP handle, 0xFF none */
    uint32_t pay;             /* the payload offset of the own file: 512 + 16,384 x nb */
    uint8_t  nb;              /* the banks of the own file: the payload starts 512 bytes into its chunk 2 x nb */
    const char *installed;    /* nbb_choose */
    char     path[NBB_PATH];  /* the folder, then the .TMP name */
    esx_regs_t r;             /* the registers of an esxDOS call (nbboot_next.c) */
    /* the counters */
    uint8_t  sub;             /* the part of the step */
    uint8_t  prompt;          /* a prompt is the last thing received */
    uint16_t t;               /* frames in the wait of the step */
    uint16_t tall;            /* frames since the console step began, then since the line */
    uint16_t stall;           /* frames TAKEN has stood still in STATE 2 */
    uint16_t lpos;            /* line bytes typed */
    char     addr[11];        /* the boot page address in decimal */
    uint8_t  na;              /* its characters */
    uint16_t chunks, filled, taken;  /* CHUNKS; chunks put in the ring; chunks the Pi took */
    uint16_t zlast;           /* the bytes of the last chunk */
    uint8_t  ri;              /* the ring page of the next chunk */
    uint8_t  taken8;          /* TAKEN as read last */
    uint8_t  st;              /* STATE as read last: 0 until the loader runs (nbb_begin clears it) */
    uint16_t hb;              /* the Pi heartbeat at NB-E */
    uint16_t k, kn, klast;    /* the copy: the chunk, the chunks of the own file, the bytes of its last */
    uint16_t n;               /* the bytes in ring page 0 */
    uint16_t crcoff, crcn;    /* the read back: the CRC done of the chunk, and to do */
    uint32_t crc;
    uart_rx_t rx;
} nbb_t;

extern nbb_t nbb;

/* Before mb_open. Reads the NEX header of fd: byte 10 (the loading screen flags) and bytes 18-129 (the bank table)
 * into banks (PG_NEX_BANKS bytes); then the payload header at 512 + 16,384 x the banks present into nbb.hdr.
 * NBB_REL; NBB_DEV for flags not 0, no NBPL, another format or another firmware id (fwid, NUL padded to 8);
 * NBB_NOBANKS when the NEX header read fails; NBB_E_FILE when the payload header read fails, the loader length is not
 * 1 to NBPL_S2_MAX, or the binary length is 0. Sets nbb.fd and nbb.pay. banks holds the bank table in all but
 * NBB_NOBANKS, which is NBB_E_FILE with banks not to be used (the app leaves mb_nex_banks NULL then). */
uint8_t nbb_probe(uint8_t fd, const char *fwid, uint8_t *banks);

/* Before kbd_start: the boot page, then up to NBB_RING_WANT ring pages, through mb_alloc_page. 0, or NBB_E_NOMEM
 * (no boot page, or no ring page). Only from code outside MMU slots 6 and 7: the NextZXOS IDE_BANK call behind
 * mb_alloc_page pages RAM 7 into 0xC000 while it runs. An app whose launch runs in a bank there takes the pages from
 * its resident code, puts them into nbb.boot, nbb.ring and nbb.nring itself, and builds nbboot.c with NBB_NO_PAGES
 * (no nbb_pages). */
uint8_t nbb_pages(void);

/* After files_start. Opens installed (kept in nbb.installed: it must stay), reads its NEX header and its payload
 * header into nbb.inst, closes it. No such file (ESX_ENOENT): NBB_M_INSTALL, the only plain install (spec row 244);
 * the same NBPL_HDR bytes as nbb.hdr: NBB_M_START; a file that cannot be read, is no release, or is a release of
 * another firmware: NBB_M_ASK with nbb.ask NBV_UNKNOWN (nothing is overwritten unasked); else nbv_cmp of the two
 * versions into nbb.ask: NBV_LOWER or NBV_UNKNOWN NBB_M_ASK, else NBB_M_INSTALL. Sets nbb.mode and returns it.
 * Opens for reading only: nothing is written. */
uint8_t nbb_choose(const char *installed);

/* From NBB_M_ASK: 1 is NBB_M_INSTALL and nbb_begin; 0 is NBB_M_KEEP (nothing more is done by the launch). */
void nbb_answer(uint8_t install);

/* Starts, or starts again, at the console step (a .TMP handle left open closed, the UART on, the counters cleared).
 * Nothing in NBB_M_ASK, NBB_M_KEEP or NBB_M_NONE. */
void nbb_begin(void);

/* One step (above): NBB_BUSY, NBB_OK (connected; in an install, also copied), NBB_FAIL (nbb.err). */
uint8_t nbb_frame(uint8_t filebusy);

/* The line (nbpl.h): NBB_LINE_A, addr in decimal, NBB_LINE_B, NUL terminated; no CR. Its length, 0 when it does not
 * fit in max bytes. Host only (the test): on the Next nbb_frame types the same bytes one at a time, from the same
 * code, with no buffer. */
uint16_t nbb_line(char *dst, uint16_t max, uint32_t addr);

/* CRC-32 of crc32.h (fed as crc32_update is: start with CRC32_INIT, end with crc32_final), a byte a step with two
 * 16-entry tables (nbb_crc_lo, nbb_crc_hi: 4 bytes an entry, low first). C in nbboot.c on the host, a Z80 loop in
 * nbboot_next.c on the Next (301 T-states a byte, 10.8 us at 28 MHz: NBB_CRC_STEP takes 22 ms). */
uint32_t nbb_crc(uint32_t c, const uint8_t *p, uint16_t n);
extern const uint8_t nbb_crc_lo[64], nbb_crc_hi[64];

/* ---- the hardware (nbboot_next.c on the Next, the fakes of the host test) ---- */

void     nbb_hw_uart_on(void);       /* NR 0xA0 bits 5, 4 (and 1), port 0x153B = 0x40, the prescaler, Rx drained */
uint8_t  nbb_hw_rx(uint8_t *c);      /* 1 and the byte when one waits, else 0 */
uint8_t  nbb_hw_tx(uint8_t c);       /* 1 when sent; waits at most about a byte time (120 us) for Tx busy to clear,
                                        so a UART with no Tx FIFO still takes a byte a call; 0 when it did not */
uint8_t  nbb_hw_spi_on(void);        /* NR 0xA0 bit 1 reads back 1 */
void     nbb_hw_peek(uint8_t page, uint16_t off, void *dst, uint16_t n);
void     nbb_hw_poke(uint8_t page, uint16_t off, const void *src, uint16_t n);   /* src 0: zeros */
uint32_t nbb_hw_crc(uint32_t c, uint8_t page, uint16_t off, uint16_t n);       /* nbb_crc over page bytes */
uint16_t nbb_hw_pihb(void);          /* NBNX_OFF_PI_HB of the mailbox */
void     nbb_hw_nr7f(uint8_t page);  /* NR 0x7F = page */
/* The file calls, each one esxDOS call: 0, or the esxDOS error (nbb_hw_pread and nbb_hw_pwrite: 0 only when all n
 * bytes moved; nbb_hw_read: the bytes read, NBB_HW_ERR on an error) */
#define NBB_HW_ERR 0xFFFF
uint8_t  nbb_hw_seek(uint8_t fd, uint32_t pos);
uint16_t nbb_hw_read(uint8_t fd, void *dst, uint16_t n);
uint8_t  nbb_hw_pread(uint8_t fd, uint8_t page, uint16_t off, uint16_t n);
uint8_t  nbb_hw_pwrite(uint8_t fd, uint8_t page, uint16_t n);          /* from offset 0 of the page */
uint8_t  nbb_hw_open(const char *path, uint8_t mode, uint8_t *fd);   /* mode: esx.h ESX_MODE_* (create too) */
uint8_t  nbb_hw_close(uint8_t fd);
uint8_t  nbb_hw_mkdir(const char *path);
uint8_t  nbb_hw_unlink(const char *path);
uint8_t  nbb_hw_rename(const char *from, const char *to);

#endif
