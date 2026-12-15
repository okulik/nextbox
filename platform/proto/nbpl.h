/* SPDX-License-Identifier: MIT */
/* NBPL: the release payload, the boot page and the launch line (spec 7). Plain C99 macros, no apostrophes and no
 * includes, so z88dk (the Next app) can include it; the Pi loader (tools/nxdev/nbboot.py) and the packer use the
 * same values and their tests read them from here.
 *
 * A release NEX is the app banks, then the payload: the header below (NBPL_HDR bytes, little-endian, the rest
 * zero), then the loader (NBPL_H_S2LEN bytes: zlib, level 9, of the minified loader text), then the compressed
 * binary (NBPL_H_ZLEN bytes), then the files part (NBPL_H_FILES bytes, none when 0); the file ends there. xz:
 * FORMAT_XZ, CHECK_CRC32, one LZMA2 filter, preset 9 extreme, a 1 MiB dictionary, no BCJ. */
#ifndef NBPL_H
#define NBPL_H

/* The payload header */
#define NBPL_MAGIC      "NBPL"         /* at 0, 4 bytes */
#define NBPL_H_FMT      4              /* u8: NBPL_FMT */
#define NBPL_FMT        1
#define NBPL_H_COMP     5              /* u8: NBPL_COMP_XZ or NBPL_COMP_GZ */
#define NBPL_COMP_XZ    1
#define NBPL_COMP_GZ    2
#define NBPL_H_FWID     8              /* the firmware id, NUL padded, NBNX_FWID_LEN (8) bytes, [A-Za-z0-9_] */
#define NBPL_H_VER      16             /* the version, NUL padded, [A-Za-z0-9._-] */
#define NBPL_VER_LEN    32
#define NBPL_H_S2LEN    48             /* u16: the compressed loader length */
#define NBPL_S2_MAX     4000           /* the most compressed loader bytes stage 1 reads */
#define NBPL_H_ZLEN     52             /* u32: the compressed binary length */
#define NBPL_H_BINLEN   56             /* u32: the plain binary length */
#define NBPL_H_APPCRC   60             /* u32: CRC-32 (proto/crc32.h) of the file before the payload */
#define NBPL_H_SHA      64             /* SHA-256 of the plain binary, 32 bytes */
#define NBPL_H_FILES    96             /* u32: the files part length, 0 for none */
#define NBPL_HDR        128            /* the header size */

/* The files part: files for one folder on the card, at the payload + NBPL_HDR + S2LEN + ZLEN (after the compressed
 * binary, so the installed copy, which ends after the binary, has none). The folder (NBPL_FDIR_LEN bytes, NUL
 * padded, 1 to 31 characters of [A-Za-z0-9:/ ._-]), a u8 count (1 to NBPL_FILES_MAX), then each file: its name
 * (NBPL_FNAME_LEN bytes, NUL padded, 1 to 31 characters of [A-Za-z0-9 ._-], no two the same ignoring case), a u32
 * length (1 to NBPL_FILE_MAX), a u32 CRC-32 (proto/crc32.h) of its bytes, then its bytes. The file ends there. No
 * part of the folder (what a colon or a slash separates) and no name starts with a dot (so no . or ..) or ends with
 * a space or a dot (FAT drops those): the packer refuses them, the Next skips them. */
#define NBPL_FDIR_LEN   32
#define NBPL_FILES_MAX  8
#define NBPL_FNAME_LEN  32
#define NBPL_FILE_MAX   32768UL

/* The boot page: one 8 KB page the app stages and the Pi reads over SPI */
#define NBB_MAGIC       "NBBT"         /* at 0, written last (Next) */
#define NBB_S2          4              /* the compressed loader, then zeros (Next) */
#define NBB_S1_READ     4005           /* bytes stage 1 reads from the page: NBBT, NBPL_S2_MAX, a zero */
#define NBB_HDR         0x1000         /* a copy of the payload header, NBPL_HDR bytes (Next) */
#define NBB_RING_N      0x1080         /* u8: the ring pages, 1 to NBB_RING_MAX (Next) */
#define NBB_RING        0x1081         /* the ring page numbers (Next) */
#define NBB_RING_MAX    8
#define NBB_RING_WANT   4              /* the ring pages the app asks for */
#define NBB_FILLED      0x1090         /* u8: chunks put in the ring so far, mod 256 (Next) */
#define NBB_CHUNKS      0x1091         /* u16: the 8 KB chunks of the compressed binary (Next) */
#define NBB_TAKEN       0x10A0         /* u8: chunks the Pi has read, mod 256 (Pi) */
#define NBB_STATE       0x10A1         /* u8: NBB_ST_* (Pi) */
#define NBB_ERR         0x10A2         /* u8: the loader exit code (Pi) */
#define NBB_RO          0x10A3         /* u8: 1 in the AlpineNext RO overlay mode, written before NBB_ST_SAVE (Pi) */
#define NBB_CHUNK       8192           /* chunk i is in ring page i mod N */
#define NBB_PAGE0       0x040000UL     /* the physical address of page 0: page p at NBB_PAGE0 + p * 0x2000 */

/* NBB_STATE */
#define NBB_ST_RUN      1              /* the loader runs */
#define NBB_ST_NEED     2              /* it needs the binary: the Next feeds the ring */
#define NBB_ST_HAVE     3              /* it has the binary */
#define NBB_ST_UNPACK   4              /* all chunks taken: the checks */
#define NBB_ST_START    5              /* starting nextboxd */
#define NBB_ST_DONE     6              /* nextboxd runs */
#define NBB_ST_SAVE     7              /* installing nextboxd on the Pi card and persisting it */

/* Codes: 1 to 10 are the exit codes of the loader (the NB-E reply), 101 to 107 the Next own failures */
#define NBB_E_PY        1              /* a Python error, stage 1 or the loader (spidev missing too) */
#define NBB_E_NOLZMA    2              /* no lzma on the Pi */
#define NBB_E_OLD       3              /* no NBB_NEXTSPI: AlpineNext too old */
#define NBB_E_SPI       4              /* stage 1 read no NBBT */
#define NBB_E_STALL     5              /* the Pi saw no new chunk for NBB_T_PSTALL_S */
#define NBB_E_DAMAGED   6              /* an lzma error or the SHA-256 differs */
#define NBB_E_START     7              /* nextboxd exited within NBB_T_ALIVE_S */
#define NBB_E_WRITE     8              /* the install folder cannot be written or run from */
#define NBB_E_FORMAT    9              /* an unknown format, compression or firmware id */
#define NBB_E_PERSIST   10             /* NBB_PERSIST failed (RO overlay mode): nextboxd still started */
#define NBB_E_SHELL     127            /* the shell found no python3: counts as NBB_E_NOLZMA */
#define NBB_E_NOUART    101            /* no prompt on the console within NBB_T_SILENT_S */
#define NBB_E_SPIOFF    102            /* NR 0xA0 bit 1 reads back 0 */
#define NBB_E_NOMEM     103            /* NextZXOS gave no boot page */
#define NBB_E_FILE      104            /* the NEX cannot be read, or its payload header is bad */
#define NBB_E_NOREPLY   105            /* no NB-E reply within NBB_T_REPLY_S of the line */
#define NBB_E_NOATTACH  106            /* NB-E0, but no attach within NBB_T_ATTACH_S */
#define NBB_E_NSTALL    107            /* TAKEN still for NBB_T_NSTALL_S while the Pi needs chunks */

/* Times, in seconds */
#define NBB_T_PROMPT_S  2              /* the wait for a prompt after CR */
#define NBB_T_RETRY_S   2              /* a silent console: CR again this often */
#define NBB_T_SILENT_S  120            /* a silent console: then NBB_E_NOUART */
#define NBB_T_REPLY_S   90             /* the NB-E reply after the line */
#define NBB_T_ATTACH_S  10             /* the attach after NB-E0 */
#define NBB_T_NSTALL_S  15             /* the Next stall */
#define NBB_T_PSTALL_S  10             /* the Pi stall */
#define NBB_T_ALIVE_S   1              /* nextboxd still runs this long after its start */
#define NBB_T_KILL_S    3              /* SIGTERM, then SIGKILL after this */

/* SPI: every transaction under NBB_SPI_LOCK, at NBB_SPI_HZ, at most NBB_XFER_MAX bytes */
#define NBB_SPI_HZ      2000000UL
#define NBB_XFER_MAX    4096

/* Paths on the Pi, one release per Pi. The install: NBB_RELEASE_DIR/nextboxd-VERSION (.part while written) and
 * NBB_RELEASE_DIR/current (the version, the SHA-256 in hex and the file name, spaced, and a newline; current.part
 * while written); an install removes every other nextboxd-* file of NBB_RELEASE_DIR and leaves its folders alone.
 * The log: /tmp/nextboxd.log (new each start). In the AlpineNext RO overlay mode (the first mount on / of type
 * overlay, and /media/root-ro mounted) the loader adds each binary it removes to NBB_PERSIST_DELETES and runs
 * NBB_PERSIST --yes; in RW mode it syncs. */
#define NBB_RELEASE_DIR "/opt/nextbox/release"
#define NBB_PERSIST     "/opt/nextpi/bin/nextpi-admin_persist"
#define NBB_PERSIST_DELETES "/run/nextpi-persist-deletes"
#define NBB_NEXTSPI     "/opt/nextpi/bin/nextspi"
#define NBB_SPI_LOCK    "/run/nextspi.lock"
#define NBB_DEV_EXE     "/opt/nextbox/nextboxd"   /* the dev service: left alone */
#define NBB_DAEMON_LOCK "/run/nextboxd.lock"

/* The line the app types on the console: NBB_LINE_A, the boot page physical address in decimal, NBB_LINE_B. The
 * subshell keeps the login shell alive whatever the exit; stage 1 reads NBB_S1_READ bytes of the boot page with
 * one SRAM read (0xA7, 3 address bytes, 2 length bytes, a junk byte: 4,012 bytes a transfer), checks NBBT, and
 * decompresses and runs the loader with B (the address) and s (the open spidev); zlib ignores the zeros after the
 * loader. The shell receives the quotes inside as backslash and
 * double quote. */
#define NBB_LINE_A "(test -x /opt/nextpi/bin/nextspi||exit 3;exec python3 -c \"import spidev,fcntl,zlib;" \
    "s=spidev.SpiDev();s.open(0,0);s.mode=0;B="
#define NBB_LINE_B ";l=open(\\\"/run/nextspi.lock\\\",\\\"w\\\");fcntl.flock(l,2);" \
    "d=bytes(s.xfer2([167,B>>16,B>>8&255,B&255,15,165]+[0]*4006,2000000))[7:];fcntl.flock(l,8);" \
    "d[:4]==b\\\"NBBT\\\" or exit(4);exec(zlib.decompress(d[4:]),dict(B=B,s=s,__name__=\\\"__main__\\\"))\");echo NB-E$?"

#endif
