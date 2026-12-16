/* SPDX-License-Identifier: GPL-3.0-only */
/* files: see files.h. Each job is a program of phases (PR_*), each phase a few steps (F.st), one step a frame.
 * No apostrophes in this file (z88dk pragma pre-pass). */
/* The bank SB_FILES (screens.h): code and rodata; the variables of the job in files_ram.asm (below). C data stays
 * resident: files_title, files_cnr, files_say, files_held, files_opts, files_age are read by main and the screen
 * banks. Before the includes:
 * the static functions of fname.h go to the bank too (a literal in one of them set back the default section). */
#ifdef __SDCC
#pragma codeseg BANK_31
#pragma constseg BANK_31
#endif
#include <stdint.h>
#include <string.h>
#include "files.h"
#include "fname.h"
#include "model.h"
#include "applink.h"
#include "cards.h"
#include "open.h"
#include "screens.h"
#include "esx.h"
#include "farea.h"
#include "cmdring.h"
#include "../../../platform/proto/crc32.h"
#include "../../../platform/proto/nbnx.h"
#include "../proto/sloop_cmd.h"
#ifdef __SDCC
#include <arch/zxn.h>
#include "mailbox.h"
#include "shared.h"
#endif

char files_title[41];
char files_cnr[6];
uint8_t files_say;
act_t files_held;
uint8_t files_opts;
uint8_t files_age;

#define NOFH        0xFF          /* no file or folder open */
#define CHUNK       512           /* the most one F_READ or F_WRITE moves (one a frame) */
#define WAIT_FRAMES 250           /* 5 s for MADE or TAKEN, or for room in the command ring */
#define BACK_FRAMES 10            /* after an attach: a state from the Pi is in by then */
#define DIR_BATCH   4             /* folder entries read a frame */
/* SCRATCH: the top of the file area: a folder entry, F_FSTAT (before the reads of a load), never while it holds an
 * image. BITS: the SONG-nnn used, 1,000 bits */
#define SCRATCH     (NBNX_FILE_MAX - 512)
#define BITS        (SCRATCH + 288)
#define ESX_ENOSPC  9             /* esxDOS: no space */
#define MIN_FRAMES  3000          /* a minute at 50 frames per second (files_age) */
#define RETRY_FRAMES 500          /* 10 s with no key: the settings write again after it failed with a new name */

/* The phases */
#define P_END    0
#define P_FIND   1                /* the full name of a list record: the folder read to its dirpos (F.path) */
#define P_SCAN   2                /* the next free SONG-nnn, when the song has no name (F.name) */
#define P_MKSONG 3                /* the song into ~SAVING.TMP, closed (its CRC checked) */
#define P_NAME   4                /* the song takes the name of F.path; the settings file names it, if not yet */
#define P_PUTSONG 5               /* the old song file removed and ~SAVING.TMP renamed to it */
#define P_MKCFG  6                /* the settings file saved, when the settings or the name changed (not on OPEN) */
#define P_LDCFG  7                /* SETTINGS.CFG read (OPTS, NAME); the Pi takes it (J_BACK, J_KEEP) */
#define P_LDSONG 8                /* a song loaded and taken */
#define P_NEW    9                /* SLC_TOOL SLT_NEWSONG, the song without a name */
#define P_UNLINK 10               /* a file deleted */
#define P_CHECK  11               /* files_start: ~SAVING.TMP read and its CRC chunk checked (recover) */

/* The steps */
#define S_MAKE   1
#define S_MADE   2
#define S_DIR1   3
#define S_DIR2   4
#define S_OPEN   5
#define S_WRITE  6
#define S_CLOSE  7
#define S_UNLINK 8
#define S_RENAME 9
#define L_OPEN   10
#define L_STAT   11
#define L_READ   12
#define L_CLOSE  13
#define L_TAKE   14
#define L_TAKEN  15
#define D_OPEN   16
#define D_READ   17
#define D_CLOSE  18
#define U_DEL    19
#define N_SEND   20
#define S_SAID   21               /* SLF_SAVED or SLF_CFG_SAVED sent (again next frame while the ring is full) */

/* The jobs of files.c itself, after the FJ_* (and J_CHECK in the place of FJ_OPEN_SCREEN, never a job) */
#define J_CHECK 8                 /* files_start: a temp song checked before it becomes the song file */
#define J_BACK  11                /* an attach to a fresh Pi */
#define J_KEEP  12                /* an attach to a Pi that is not fresh */
#define J_START 13                /* files_start */
#define J_ACFG  14                /* the settings file written by itself: gives way to a play key, as FJ_AUTO */

/* A song save names its file in the settings before the rename (P_NAME), so a power cut or a later start never
 * finds the settings naming another song than the one replaced; OPEN names its song after the load */
static const uint8_t PR_SAVE[] = { P_SCAN, P_MKSONG, P_NAME, P_PUTSONG, P_MKCFG, P_END };
static const uint8_t PR_SAVEAS[] = { P_MKSONG, P_NAME, P_PUTSONG, P_MKCFG, P_END };   /* its own name: no SCAN */
static const uint8_t PR_AUTO[] = { P_SCAN, P_MKSONG, P_NAME, P_PUTSONG, P_END };
static const uint8_t PR_OPEN[] = { P_FIND, P_LDSONG, P_MKCFG, P_END };
static const uint8_t PR_NEW[] = { P_NEW, P_SCAN, P_MKCFG, P_END };
static const uint8_t PR_CFG[] = { P_MKCFG, P_END };
static const uint8_t PR_DEL[] = { P_FIND, P_UNLINK, P_END };
static const uint8_t PR_BACK[] = { P_LDCFG, P_LDSONG, P_MKCFG, P_END };
static const uint8_t PR_KEEP[] = { P_LDCFG, P_SCAN, P_END };
static const uint8_t PR_START[] = { P_LDCFG, P_END };
static const uint8_t PR_CHECK[] = { P_CHECK, P_END };
static const uint8_t *const PROG[] = { 0, PR_SAVE, PR_SAVEAS, PR_OPEN, PR_NEW, PR_CFG, PR_DEL, PR_AUTO, 0, 0,
                                       PR_SAVEAS };

/* The SLF_* of a kind by arithmetic (step): MAKE (kind - 1) * 2, TAKE one more, SAVED SLF_SAVED + kind - 1 */
typedef char slf_order[SLF_MAKE_SONG == 0 && SLF_TAKE_SONG == 1 && SLF_MAKE_CFG == 2 && SLF_TAKE_CFG == 3 &&
                       SLF_CFG_SAVED == SLF_SAVED + 1 && SLF_K_CFG == SLF_K_SONG + 1 ? 1 : -1];

/* The step after a folder made, by the kind (S_DIR1, S_DIR2): F.st + F.kind */
typedef char st_order[S_DIR1 + SLF_K_SONG == S_DIR2 && S_DIR1 + SLF_K_CFG == S_OPEN && S_DIR2 + SLF_K_SONG == S_OPEN ?
                      1 : -1];

/* The autosave idle time of OPTS 0..4 in frames: OFF, 10 S, 30 S, 1 MIN, 5 MIN */
static const uint16_t IDLE[5] = { 0, 500, 1500, 3000, 15000 };

/* The songs in C:/NEXTBOX/SONGS, the settings in C:/NEXTBOX (fname.h); nothing reads or writes anywhere else */
static const char DIR1[] = FN_HOME;
static const char DIR2[] = FN_FOLDER;
static const char TMP_SONG[] = FN_FOLDER "/~SAVING.TMP";
static const char TMP_CFG[] = FN_HOME "/~SETTING.TMP";
static const char PATH_CFG[] = FN_HOME "/SETTINGS.CFG";
static const char SONG_TPL[] = "SONG-###.NXB";

static const char M_STOP[] = "STOP FIRST";
static const char M_NOPI[] = "NO PI";
static const char M_BUSY[] = "BUSY";
static const char M_NOMEM[] = "NO MEMORY";
static const char M_NAME[] = "NAME?";
static const char M_SAVE[] = "SAVE ERROR";
static const char M_FULL[] = "CARD FULL";
static const char M_NOCARD[] = "NO CARD";
static const char M_BAD[] = "BAD FILE";
static const char M_NEWER[] = "NEWER FILE";
static const char M_LOAD[] = "LOAD ERROR";
static const char M_OPEN[] = "OPEN SONG";
static const char C_SAVING[] = "SAVING";
static const char C_SAVED[] = "SAVED";

/* The variables of the job. On the Next they are files_ram (files_ram.asm), FILES_RAM bytes in bank 31: only this
 * code reads them, with the bank mapped. */
typedef struct {
    esx_regs_t r;                 /* the registers of a call (at 0x4000 or above: in the bank) */
    uint8_t job, ph, st, pi;      /* the job, its phase, the step, the next phase in prog */
    uint8_t kind;                 /* SLF_K_SONG or SLF_K_CFG */
    uint8_t fh;                   /* the file or folder open, NOFH none */
    uint8_t tmp;                  /* the temp file: 1 made (removed on an error), 2 the old file gone (kept) */
    uint8_t seq;                  /* F_SEQ when the make was asked */
    uint8_t cs;                   /* the command seq of the make */
    uint8_t seen;                 /* MAKING, the ack or TAKING seen for this request; P_FIND: the entry found */
    uint8_t wait;                 /* frames waiting for the Pi */
    uint8_t dirs;                 /* the folders made this run */
    uint8_t named;                /* SETTINGS.CFG names the song as it is now (0 too after a new autosave choice) */
    uint8_t cfgfail;              /* a settings save failed: by itself again only for a name (RETRY_FRAMES), or
                                     after the next attach or save */
    uint8_t pre;                  /* P_NAME wrote the settings in this job (P_MKCFG has nothing more to write) */
    uint8_t cfgbad;               /* the come-back failed to read SETTINGS.CFG (not a missing file): the sounds of
                                     the player may be in it, so no settings write for the rest of the run */
    uint8_t back;                 /* frames to the come-back job after an attach, 0 none */
    uint8_t fresh;                /* the come-back job ran for this fresh Pi (cleared when the Pi is not fresh) */
    uint8_t held;                 /* hold is a key held back */
    uint8_t hold_scr;             /* app_screen when it was held: on another screen at the end it is dropped */
    uint8_t saved_t;              /* frames SAVED stays in the corner */
    const uint8_t *prog;
    const char *tgt, *tmpp;       /* the file of the phase, its temp file */
    uint16_t len, pos, mark;      /* the bytes of the image, moved so far, the next mark (chunk) */
    uint16_t ilen;                /* the length of the image of the Pi */
    uint16_t idle;                /* frames since the last key */
    uint16_t chg;                 /* the counter the image was made at */
    uint16_t schg;                /* that of the song image while P_NAME makes the settings image */
    uint16_t age_at;              /* app_frames when files_age last counted (or the song was saved) */
    uint16_t dirpos, cnt;         /* P_FIND: the entry asked for, the entries read */
    uint8_t cut;                  /* P_FIND: the record kept only the start of the name (OLR_CUT) */
    uint32_t crc, icrc;           /* the CRC so far; that of the Pi (save) or of the settings before CRC (load) */
    act_t hold;
    char name[256];               /* the song name, in full (up to 255 bytes) */
    char path[FN_DIR_N + 255 + 4 + 1];
    uint16_t t0;                  /* clk() when the job started (files_tm) */
} fs_t;
#ifdef __SDCC
#define FILES_RAM 602             /* the bytes of files_ram.asm: sizeof (fs_t) exactly, checked here */
typedef char fs_fits[sizeof(fs_t) == FILES_RAM ? 1 : -1];
extern fs_t files_ram;
#define FILES_TM 34               /* the bytes of files_tm in files_ram.asm */
typedef char tm_fits[sizeof(files_tm_t) == FILES_TM ? 1 : -1];
#else
static fs_t files_ram;
files_tm_t files_tm;
#endif
#define F files_ram
#define R files_ram.r

/* The mailbox control page, a pointer for IX and DE, the list page */
#ifdef __SDCC
#define CTL MB
#define XP(p) ((uint16_t)(p))
static uint8_t *list_page(void)
{
    ZXN_WRITE_MMU7(app_list_page);
    return (uint8_t *)0xE000u;
}
#else
extern volatile uint8_t files_host_ctl[];
extern uint8_t files_host_list[];
extern uint8_t mb_file[NBNX_FILE_PAGES];
uint16_t esx_host_ptr(const void *p);
#define CTL files_host_ctl
#define XP(p) esx_host_ptr(p)
#define list_page() files_host_list
#endif

/* The clock of files_tm: CTC channel 1 counts the ticks of channel 0, channel 2 counts the turns of channel 1 (each
 * ZC/TO drives the next channel). They run with interrupts off too, so they time an esxDOS call. */
#ifdef __SDCC
__sfr __banked __at 0x193B IO_CTC1;
__sfr __banked __at 0x1A3B IO_CTC2;

static void clk_start(void)
{
    IO_CTC2 = 0x03;               /* reset, twice (a channel waiting for a time constant ignores the first) */
    IO_CTC2 = 0x03;
    IO_CTC2 = 0x55;               /* no interrupt, counter mode, rising edge, time constant follows */
    IO_CTC2 = 0x00;               /* 256 */
    IO_CTC1 = 0x03;
    IO_CTC1 = 0x03;
    IO_CTC1 = 0x55;
    IO_CTC1 = 0x00;
}

/* The ticks since clk_start, 16 bits. The channels count down from 256 (0); channel 2 is read on both sides of
 * channel 1 so a carry between the reads is never mixed in. */
static uint16_t clk(void)
{
    uint8_t h, l;

    do {
        h = IO_CTC2;
        l = IO_CTC1;
    } while (h != IO_CTC2);
    return (uint16_t)((uint8_t)(0 - h) << 8 | (uint8_t)(0 - l));
}
#else
uint16_t esx_host_clk(void);
#define clk_start()
#define clk() esx_host_clk()
#endif

static void next(void);

/* ---- small parts ---- */

static void say(const char *m)
{
    strcpy(app_msg, m);
    files_say = 1;
}

/* The corner: the tiles of s (the glyph of ASCII c is tile c - 32, scr.h), zero padded; 0 blank */
static void cnr(const char *s)
{
    uint8_t i;

    memset(files_cnr, 0, sizeof files_cnr);
    for (i = 0; s && s[i]; i++)
        files_cnr[i] = (char)(s[i] - 32);
}

static uint8_t stopped(void)
{
    return !(app_view.flags & SLS_F_PLAYING) &&
           !(app_view.rec & (SLS_R_ARMED | SLS_R_REC | SLS_R_COUNT | SLS_R_FREE));
}

static uint8_t mem(void)
{
    return mb_file[0] != 0xFF && mb_file[1] != 0xFF && mb_file[2] != 0xFF;
}

static uint8_t send(uint8_t op, uint8_t a0, uint16_t a12)
{
    uint8_t b[5];

    b[0] = a0;
    b[1] = (uint8_t)a12;
    b[2] = (uint8_t)(a12 >> 8);
    b[3] = b[4] = 0;
    return cr_send(op, b);
}

/* The name n bytes from s: the song name, and its title (the first 40, zero padded); not named in the settings
 * file any more when it changed */
static void set_name(const char *s, uint8_t n)
{
    uint8_t i;

    if (strlen(F.name) != n || memcmp(F.name, s, n)) {
        memcpy(F.name, s, n);
        F.name[n] = 0;
        F.named = 0;
    }
    memset(files_title, 0, sizeof files_title);
    for (i = 0; i < 40 && F.name[i]; i++)
        files_title[i] = F.name[i];
}

/* The song name from F.path (the folder, the name, the 4-byte extension) */
static void path_name(void)
{
    char *q = F.path + FN_DIR_N;

    set_name(q, (uint8_t)(strlen(q) - 4));
}

/* ---- esxDOS ---- */

/* One esxDOS call, timed: the longest into files_tm */
static uint8_t call(uint8_t fn)
{
    uint16_t t = clk();
    uint8_t e = esx_call(fn, &R);

    t = clk() - t;
    if (t > files_tm.call_max) {
        files_tm.call_max = t;
        files_tm.call_fn = fn;
        files_tm.call_st = F.st;
    }
    return e;
}

/* F_OPEN, F_OPENDIR, F_MKDIR, F_UNLINK: the drive, the path in IX, mode in B; an open handle into F.fh */
static uint8_t xpath(uint8_t fn, const char *p, uint8_t mode)
{
    uint8_t e;

    R.a = ESX_DRIVE_DEFAULT;
    R.ix = XP(p);
    R.bc = (uint16_t)mode << 8;
    e = call(fn);
    if (!e && (fn == ESX_F_OPEN || fn == ESX_F_OPENDIR))
        F.fh = R.a;
    return e;
}

/* F_CLOSE, F_READ, F_WRITE, F_FSTAT, F_READDIR on F.fh */
static uint8_t xfh(uint8_t fn, void *p, uint16_t n)
{
    R.a = F.fh;
    R.ix = XP(p);
    R.bc = n;
    return call(fn);
}

static void xclose(void)
{
    if (F.fh != NOFH)
        xfh(ESX_F_CLOSE, 0, 0);
    F.fh = NOFH;
}

static uint8_t xrename(const char *from, const char *to)
{
    R.a = ESX_DRIVE_DEFAULT;
    R.ix = XP(from);
    R.de = XP(to);
    return call(ESX_F_RENAME);
}

static void start_job(uint8_t job, const uint8_t *prog);
static void step(void);

/* Spec 10.5 at start: a temp file left behind becomes the file if that is missing, else it goes. A temp song only
 * once its CRC chunk checks (J_CHECK: a write cut before its end is removed); a temp settings file as it is
 * (SETTINGS.CFG is checked when read: a bad one says BAD FILE at the come-back, and the settings are not written in
 * that run). With no file area a temp song stays. */
static void recover(const char *tmp, const char *path)
{
    if (xpath(ESX_F_OPEN, tmp, ESX_MODE_READ))
        return;
    xclose();
    if (!xpath(ESX_F_OPEN, path, ESX_MODE_READ)) {
        xclose();
        xpath(ESX_F_UNLINK, tmp, 0);
    } else if (tmp == TMP_CFG) {
        xrename(tmp, path);
    } else if (mem()) {
        start_job(J_CHECK, PR_CHECK);
        while (F.job)
            step();
    }
}

/* ---- the file area ---- */

/* CRC-32 as crc32.h (IEEE 802.3, reflected), a byte a step: the byte table T[x] is LO[x & 15] ^ HI[x >> 4] (the CRC
 * is linear), 128 bytes of tables, and a shift by 8 (byte moves on the Z80) where crc32_update shifts by 4 twice.
 * crc32_update took most of a 40 ms frame for 512 bytes on the KS3. */
static const uint32_t CRC_LO[16] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu, 0x076DC419u, 0x706AF48Fu, 0xE963A535u, 0x9E6495A3u,
    0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u, 0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u
};
static const uint32_t CRC_HI[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

static uint32_t crc_upd(uint32_t c, const uint8_t *p, uint16_t n)
{
    uint8_t x;

    while (n--) {
        x = (uint8_t)c ^ *p++;
        c = (c >> 8) ^ CRC_LO[x & 15] ^ CRC_HI[x >> 4];
    }
    return c;
}

/* n bytes of s at F.len on, F.len after them */
static void put(const void *s, uint16_t n)
{
    const uint8_t *q = s;

    while (n--)
        *fa_ptr(F.len++) = *q++;
}

static void put4(uint32_t v)
{
    uint8_t b[4];

    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
    put(b, 4);
}

static void get(uint16_t off, void *d, uint16_t n)
{
    uint8_t *q = d;

    while (n--)
        *q++ = *fa_ptr(off++);
}

/* The bytes of the next read or write: up to the mark, at most CHUNK, never across a page */
static uint16_t chunk(void)
{
    uint16_t n = (F.pos < F.mark ? F.mark : F.len) - F.pos, m = NBNX_FILE_PAGE - (F.pos & (NBNX_FILE_PAGE - 1));

    if (n > CHUNK)
        n = CHUNK;
    return n > m ? m : n;
}

/* The settings image read, its CRC chunk checked (L_CLOSE): OPTS and NAME taken; 0 for a bad file */
static uint8_t cfg_parse(void)
{
    uint16_t off = 0, end = F.len - 12, n;
    uint8_t t[8];

    while (off < end) {
        if (end - off < 8)
            return 0;
        get(off, t, 8);
        off += 8;
        n = (uint16_t)(t[4] | t[5] << 8);
        if (t[6] || t[7] || n > end - off)
            return 0;
        if (!memcmp(t, "OPTS", 4) && n == 1 && *fa_ptr(off) <= 4) {
            files_opts = *fa_ptr(off);
        } else if (!memcmp(t, "NAME", 4) && n < 256 && F.job != J_KEEP) {   /* J_KEEP: the name keep() left */
            get(off, F.path, n);
            set_name(F.path, (uint8_t)n);
            F.named = 1;
        }
        off += n;
    }
    return 1;
}

/* The SONG-nnn of a folder entry, 0 for any other name */
static uint16_t songnum(const char *q)
{
    uint16_t n = 0;
    uint8_t i;
    char c, t;

    for (i = 0; i < sizeof SONG_TPL; i++) {
        c = fn_up(q[i]);
        t = SONG_TPL[i];
        if (t == 35) {                          /* the number sign: a digit */
            if (c < FN_C_0 || c > FN_C_9)
                return 0;
            n = (uint16_t)(n * 10 + (uint8_t)(c - FN_C_0));
        } else if (c != t) {
            return 0;
        }
    }
    return n;
}

/* ---- the job ---- */

/* The time t of job j into files_tm (a banked address plus an 8-bit index makes z80asm warn on its high byte: the
 * index is 16 bits here) */
static void tm_job(uint16_t j, uint16_t t)
{
    files_tm.job[j] = t;
}

static void end(void)
{
    if (F.held && app_screen == F.hold_scr)    /* the screen changed meanwhile: the key meant something else */
        files_held = F.hold;
    F.held = 0;
    tm_job(F.job, clk() - F.t0);
    F.job = F.st = 0;
}

/* Closes what is open; the temp file goes unless the old file is gone already. m (0: none) for the help line */
static void fail(const char *m)
{
    xclose();
    if (F.tmp == 1)
        xpath(ESX_F_UNLINK, F.tmpp, 0);
    if (F.ph == P_NAME)                    /* the settings lack the name: the song file is not replaced */
        xpath(ESX_F_UNLINK, TMP_SONG, 0);
    F.tmp = 0;
    F.idle = 0;
    if ((uint8_t)(F.ph - P_MKSONG) < 3)    /* P_MKSONG, P_NAME, P_PUTSONG: the corner said SAVING */
        cnr(0);
    if (F.ph == P_NAME || F.ph == P_MKCFG)
        F.cfgfail = 1;
    /* P_LDCFG: no settings file (F.st 0): the defaults. Any other failure of a come-back (LOAD ERROR, BAD FILE, NEWER
     * FILE) keeps the file: no settings write in this run, and the next start reads it again (J_START and J_CHECK
     * set nothing). P_CHECK: the temp song gone */
    if (F.ph == P_LDCFG || F.ph == P_CHECK) {
        if (F.st && (F.job == J_BACK || F.job == J_KEEP)) {
            F.cfgbad = 1;
            say(m);
        }
        next();
        return;
    }
    if (F.ph == P_LDSONG && F.job == J_BACK) {
        F.prog = PR_NEW;                   /* coming back to a missing or bad song: a new one */
        F.pi = 0;
        next();
        return;
    }
    if (m)
        say(m);
    end();
}

static void start_job(uint8_t job, const uint8_t *prog)
{
    F.job = job;
    F.t0 = clk();
    F.prog = prog;
    F.pi = 0;
    F.pre = 0;
    next();
}

/* The next phase of the program, or the end of the job */
static void next(void)
{
    for (;;) {
        F.ph = F.prog[F.pi++];
        F.wait = F.seen = 0;
        switch (F.ph) {
        case P_END:
            end();
            return;
        case P_SCAN:
            if (F.name[0])
                continue;
            F.st = D_OPEN;
            return;
        case P_FIND:
            F.st = D_OPEN;
            return;
        case P_MKSONG:
            if (F.job == FJ_SAVE || F.job == FJ_AUTO)
                fn_path(F.path, F.name, FN_EXT);   /* SAVE AS: the path of app_fname, from files_request */
            cnr(C_SAVING);
            F.st = S_MAKE;
            goto song;
        case P_PUTSONG:
            if (F.pre)
                F.chg = F.schg;
            F.tmp = 1;                              /* the temp song made: removed on an error before the unlink */
            F.st = S_UNLINK;
        song:
            F.kind = SLF_K_SONG;
            F.tgt = F.path;
            F.tmpp = TMP_SONG;
            return;
        case P_NAME:                                /* the song takes the name of its file (SAVE AS), and the settings
                                                       get it unless they have it (a SONG-nnn of P_SCAN) */
            path_name();
            if (F.named)
                continue;
            F.tmp = 0;                              /* (the temp song: fail removes it in this phase) */
            F.pre = 1;
            F.schg = F.chg;
            goto cfg;
        case P_MKCFG:                               /* (on OPEN later: a rename would move its folder places) */
            if (app_screen == SCREEN_OPEN || (F.named && (F.pre || !SL_CFG_UNSAVED(&app_view))))
                continue;
        cfg:
            if (F.cfgbad)                           /* a SETTINGS.CFG the come-back could not read stays */
                continue;
            F.kind = SLF_K_CFG;
            F.tgt = PATH_CFG;
            F.tmpp = TMP_CFG;
            F.st = S_MAKE;
            return;
        case P_LDCFG:
            F.kind = SLF_K_CFG;
            F.tgt = PATH_CFG;
            F.st = L_OPEN;
            return;
        case P_LDSONG:
            if (F.job == J_BACK)
                fn_path(F.path, F.name, FN_EXT);   /* OPEN: the path P_FIND read */
            F.kind = SLF_K_SONG;
            F.tgt = F.path;
            F.st = L_OPEN;
            return;
        case P_NEW:
            F.st = N_SEND;
            return;
        case P_CHECK:
            F.tmp = 1;                              /* removed unless it checks */
            F.tmpp = F.tgt = TMP_SONG;
            F.kind = SLF_K_SONG;
            F.st = L_OPEN;
            return;
        default:                                    /* P_UNLINK */
            F.st = U_DEL;
            return;
        }
    }
}

/* The Pi has the image in the area (S_MADE): the settings get the chunks of the Next after it */
static void append(void)
{
    uint8_t n = (uint8_t)strlen(F.name);

    fa_begin();                                     /* the Next writes in the area (and ends no write: farea.h) */
    put("OPTS", 4);
    put4(1);
    put(&files_opts, 1);
    put("NAME", 4);
    put4(n);
    put(F.name, n);
    put("CRC ", 4);
    put4(4);
    F.len += 4;                                     /* the CRC itself, once the bytes before it are counted */
}

/* The rename done, the Pi told (S_SAID): the file holds the image */
static void saved(void)
{
    if (F.kind == SLF_K_SONG) {
        path_name();
        files_age = 0;
        F.age_at = app_frames;
        cnr(C_SAVED);
        F.saved_t = FILES_SAVED_FRAMES;
    } else {
        F.named = 1;
    }
    F.tmp = 0;
    F.cfgfail = 0;
    next();
}

/* SCAN: the first SONG-nnn not in the folder (SONG-999 when all are) */
static void pick(void)
{
    uint16_t n;
    uint8_t *b = fa_ptr(BITS);

    for (n = 1; n < 999 && (b[n >> 3] >> (n & 7) & 1); n++)
        ;
    fn_songnum(F.path, n);
    set_name(F.path, 8);
    next();
}

static void step(void)
{
    uint8_t e, k;
    uint16_t n;
    uint8_t *p;
    char *q;
    uint8_t t[12];

    switch (F.st) {
    /* ---- a save ---- */
    case S_MAKE:
        F.seq = CTL[NBNX_OFF_F_SEQ];
        F.cs = send(SLC_FILE, (uint8_t)((F.kind - SLF_K_SONG) * 2), 0);   /* SLF_MAKE_SONG, SLF_MAKE_CFG */
        if (F.cs)
            F.st = S_MADE;
        else if (++F.wait > WAIT_FRAMES)
            fail(M_SAVE);
        break;
    case S_MADE:
        if (app_view.job == SLS_J_MAKING || cr_done(F.cs, &k))
            F.seen = 1;
        if (F.seen && app_view.job == SLS_J_MADE && app_view.job_kind == F.kind && CTL[NBNX_OFF_F_SEQ] != F.seq &&
            fa_ready(&F.len, &F.icrc, &k) && k == F.kind) {
            if (app_view.job_res != SLF_R_OK || !F.len ||   /* the settings get up to 284 bytes after it */
                F.len > (F.kind == SLF_K_CFG ? NBNX_FILE_MAX - 300 : NBNX_FILE_MAX)) {
                fail(M_SAVE);
                break;
            }
            F.ilen = F.mark = F.len;
            F.pos = 0;
            F.crc = CRC32_INIT;
            F.chg = app_view.job_chg;
            if (F.kind == SLF_K_CFG)
                append();
            F.st = F.dirs ? S_OPEN : S_DIR1;
        } else if (++F.wait > WAIT_FRAMES) {
            fail(M_SAVE);
        }
        break;
    case S_DIR1:                  /* C:/NEXTBOX: the settings go there */
    case S_DIR2:                  /* C:/NEXTBOX/SONGS, for a song only (then F.dirs) */
        e = xpath(ESX_F_MKDIR, F.st == S_DIR1 ? DIR1 : DIR2, 0);
        if (e && e != ESX_EEXIST) {
            fail(M_NOCARD);
            break;
        }
        if (F.st == S_DIR2)
            F.dirs = 1;
        F.st += F.kind;           /* S_DIR1: a song to S_DIR2, the settings to S_OPEN; S_DIR2 to S_OPEN (st_order) */
        break;
    case S_OPEN:
        if ((e = xpath(ESX_F_OPEN, F.tmpp, ESX_MODE_CREAT_TRUNC | ESX_MODE_WRITE)) != 0) {
            fail(e == ESX_ENOSPC ? M_FULL : M_NOCARD);
            break;
        }
        F.tmp = 1;
        F.st = S_WRITE;
        break;
    case S_WRITE:
        n = chunk();
        p = fa_ptr(F.pos);
        F.crc = crc_upd(F.crc, p, n);
        e = xfh(ESX_F_WRITE, p, n);
        if (e || R.bc != n) {                       /* F_WRITE names no error when the card is full */
            fail(!e || e == ESX_ENOSPC || e == 0xFF ? M_FULL : M_SAVE);
            break;
        }
        F.pos += n;
        if (F.pos == F.mark) {
            if (F.mark == F.ilen) {                 /* the image of the Pi whole: its CRC, before any rename */
                if (crc32_final(F.crc) != F.icrc) {
                    fail(M_SAVE);
                    break;
                }
                F.mark = F.len - 12;                /* the settings: up to their CRC chunk (a song never gets there) */
            } else {
                F.len -= 4;                         /* the CRC of all before the chunk, into its last 4 bytes */
                put4(crc32_final(F.crc));
            }
        }
        if (F.pos == F.len)
            F.st = S_CLOSE;
        break;
    case S_CLOSE:
        if (xfh(ESX_F_CLOSE, 0, 0)) {
            fail(M_SAVE);
            break;
        }
        F.fh = NOFH;
        if (F.kind == SLF_K_SONG)
            next();                                 /* P_NAME, then P_PUTSONG */
        else
            F.st = S_UNLINK;
        break;
    case S_UNLINK:
        e = xpath(ESX_F_UNLINK, F.tgt, 0);
        if (e && e != ESX_ENOENT) {
            fail(M_SAVE);
            break;
        }
        F.tmp = 2;                                  /* from here an error keeps the temp file */
        F.st = S_RENAME;
        break;
    case S_RENAME:
        if (xrename(F.tmpp, F.tgt)) {
            fail(M_SAVE);
            break;
        }
        F.wait = 0;
        F.st = S_SAID;
        /* fall through */
    case S_SAID:                                    /* F.tmp stays 2 till saved: no play key cancels this */
        if (send(SLC_FILE, SLF_SAVED - SLF_K_SONG + F.kind, F.chg) || ++F.wait > WAIT_FRAMES)
            saved();
        break;

    /* ---- a load ---- */
    case L_OPEN:
        e = xpath(ESX_F_OPEN, F.tgt, ESX_MODE_READ);
        if (e) {                                    /* 0 no such file or folder (NextZXOS: ESX_ENOTDIR for a
                                                       missing folder): fail tells it from a read error */
            F.st = e == ESX_ENOTDIR ? 0 : (uint8_t)(e - ESX_ENOENT);
            fail(M_LOAD);
        } else {
            F.st = L_STAT;
        }
        break;
    case L_STAT:
        p = fa_ptr(SCRATCH);
        if (xfh(ESX_F_FSTAT, p, 0)) {
            fail(M_LOAD);
            break;
        }
        n = (uint16_t)(p[7] | p[8] << 8);
        if (p[9] || p[10] || n > NBNX_FILE_MAX || n < 64) {   /* before any read */
            fail(M_BAD);
            break;
        }
        F.len = n;
        F.mark = F.ph != P_LDSONG ? n - 12 : 0;     /* the settings, a temp song: up to the CRC chunk */
        F.pos = 0;
        F.crc = CRC32_INIT;
        fa_begin();                                 /* F_SEQ odd before the first read into the area */
        F.st = L_READ;
        break;
    case L_READ:
        n = chunk();
        p = fa_ptr(F.pos);
        if (xfh(ESX_F_READ, p, n) || R.bc != n) {
            fail(M_LOAD);
            break;
        }
        F.crc = crc_upd(F.crc, p, n);
        F.pos += n;
        if (F.pos == F.mark)
            F.icrc = crc32_final(F.crc);            /* the settings: the CRC of all before their CRC chunk */
        if (F.pos == F.len)
            F.st = L_CLOSE;
        break;
    case L_CLOSE:
        xclose();
        F.crc = crc32_final(F.crc);
        if (F.ph != P_LDSONG) {                     /* the settings, a temp song (P_CHECK): their CRC chunk last and
                                                       right (F.icrc little-endian in memory, as on the host) */
            get(F.len - 12, t, 12);
            if (memcmp(t, "CRC ", 4) || memcmp(t + 8, &F.icrc, 4) || (F.ph == P_LDCFG && !cfg_parse())) {
                fail(M_BAD);
                break;
            }
            if (F.ph == P_CHECK) {
                xrename(TMP_SONG, F.path);
                F.tmp = 0;
                next();
                break;
            }
            if (F.job == J_START) {                 /* no Pi yet: the come-back gives it the settings */
                next();
                break;
            }
        }
        fa_end(F.len, F.crc, F.kind);
        F.st = L_TAKE;
        break;
    case L_TAKE:
        if (send(SLC_FILE, (uint8_t)((F.kind - SLF_K_SONG) * 2 + 1), 0))   /* SLF_TAKE_SONG, SLF_TAKE_CFG */
            F.st = L_TAKEN;
        else if (++F.wait > WAIT_FRAMES)
            fail(M_LOAD);
        break;
    case L_TAKEN:
        if (app_view.job == SLS_J_TAKING) {
            F.seen = 1;
        } else if (F.seen && app_view.job == SLS_J_TAKEN && app_view.job_kind == F.kind) {
            k = app_view.job_res;
            if (k != SLF_R_OK) {
                fail(k == SLF_R_NEWER ? M_NEWER : M_BAD);
                break;
            }
            if (F.kind == SLF_K_SONG) {
                path_name();
                files_age = FILES_AGE_FILE;
            }
            next();
            break;
        }
        if (++F.wait > WAIT_FRAMES)
            fail(M_LOAD);
        break;

    /* ---- the folder ---- */
    case D_OPEN:
        if (F.ph == P_SCAN)
            memset(fa_ptr(BITS), 0, 125);
        e = xpath(ESX_F_OPENDIR, DIR2, ESX_DIR_LFN);
        /* no folder yet (NextZXOS says ESX_ENOTDIR, esxDOS ESX_ENOENT): SONG-001, and the save makes the folder.
         * Any other error names nothing: a name picked blind could replace a song of a folder that did not open */
        if ((e == ESX_ENOTDIR || e == ESX_ENOENT) && F.ph == P_SCAN) {
            pick();
            break;
        }
        if (e) {
            fail(M_NOCARD);
            break;
        }
        F.cnt = 0;
        F.st = D_READ;
        break;
    case D_READ:
        for (k = 0; k < DIR_BATCH; k++) {
            p = fa_ptr(SCRATCH);
            if (xfh(ESX_F_READDIR, p, 0)) {
                fail(M_NOCARD);
                return;
            }
            q = (char *)p + 1;
            if (!R.a) {
                F.st = D_CLOSE;
                return;
            }
            if (F.ph == P_SCAN) {
                n = songnum(q);
                p = fa_ptr(BITS);
                p[n >> 3] |= (uint8_t)(1 << (n & 7));
            } else if (F.cnt == F.dirpos) {        /* P_FIND: the name the list kept, all of it when not cut */
                for (n = 0; F.path[n] && fn_up(F.path[n]) == fn_up(q[n]); n++)
                    ;
                if (!F.path[n] && (F.cut || !q[n]) && strlen(q) < 256 + 4) {   /* (ruling R19) */
                    fn_path(F.path, q, "");
                    F.seen = 1;
                }
                F.st = D_CLOSE;
                return;
            }
            F.cnt++;
        }
        break;
    case D_CLOSE:
        xclose();
        if (F.ph == P_SCAN)
            pick();
        else if (F.seen)
            next();
        else
            fail(M_BAD);
        break;

    /* ---- delete, new ---- */
    case U_DEL:
        q = F.path + FN_DIR_N;
        n = strlen(q) - 4;
        e = q[n];
        q[n] = 0;
        k = fn_eq(q, F.name);
        q[n] = (char)e;
        if (k)
            fail(M_OPEN);
        else if (xpath(ESX_F_UNLINK, F.path, 0))
            fail(M_NOCARD);
        else
            next();
        break;
    default:                                        /* N_SEND */
        if (send(SLC_TOOL, SLT_NEWSONG, 0)) {
            set_name(F.name, 0);                    /* no name, no title (a scan that fails names nothing) */
            files_age = FILES_AGE_NONE;
            next();
        } else if (++F.wait > WAIT_FRAMES) {
            fail(M_SAVE);
        }
        break;
    }
}

/* ---- the entries ---- */

void files_start(void)
{
    memset(&F, 0, sizeof F);
    memset(&files_tm, 0, sizeof files_tm);
    clk_start();
    F.fh = NOFH;
    files_opts = 1;                                 /* no settings file: 10 S */
    memset(files_title, 0, sizeof files_title);
    cnr(0);
#ifdef __SDCC
    esx_mmu0 = SH_PAGE;                             /* the app pages of slots 0 and 1 */
    esx_mmu1 = app_page;
    esx_flags = &MB[NBNX_OFF_FLAGS];
#endif
    recover(TMP_CFG, PATH_CFG);
    if (mem()) {                                    /* SETTINGS.CFG through the file area, all at once: no Pi yet */
        start_job(J_START, PR_START);
        while (F.job)
            step();
    }
    files_age = FILES_AGE_NONE;                     /* (an if, not a ternary: 19 bytes less in this bank) */
    if (F.name[0]) {
        files_age = FILES_AGE_FILE;
        fn_path(F.path, F.name, FN_EXT);
        recover(TMP_SONG, F.path);
    }
}

/* The come-back to a Pi that is not fresh (nextboxd ran on, or a change reached it before the come-back): it takes
 * SETTINGS.CFG again; the name of the file kept only for a song it took or saved since nextboxd started
 * (SLS_CHG_SAVED not 0), else its song is not that file, which is never written: the scan names it, NOT SAVED */
static void keep(void)
{
    if (!app_view.chg_saved) {
        F.name[0] = 0;
        files_age = FILES_AGE_NONE;
    }
    start_job(J_KEEP, PR_KEEP);
}

static void frame(void)
{
    const sl_view_t *v = &app_view;
    uint16_t t;

    if (F.saved_t && !--F.saved_t)
        cnr(0);
    if (files_age < FILES_AGE_MAX && (uint16_t)(app_frames - F.age_at) >= MIN_FRAMES) {
        F.age_at += MIN_FRAMES;
        files_age++;
    }
    if (app_again)
        app_again--;
    if (F.idle != 0xFFFF)
        F.idle++;
    if (!SL_FRESH(v))
        F.fresh = 0;
    /* an attach; or a fresh Pi with none seen (nextboxd restarted within the 3 s that NO PI waits) */
    if (app_link.attached || (SL_FRESH(v) && !F.fresh && !F.back)) {
        F.back = BACK_FRAMES;
        F.cfgfail = 0;
    }
    if (F.job) {
        step();
        return;
    }
    if (!app_link.pi_ok || !app_link.have || !stopped() || !mem())
        return;
    if (F.back) {
        if (--F.back)
            return;
        if (SL_FRESH(v)) {
            F.fresh = 1;                            /* once for this fresh Pi, whatever comes of it */
            start_job(J_BACK, PR_BACK);
        } else {
            keep();
        }
        return;
    }
    t = IDLE[files_opts];
    if (t && SL_UNSAVED(v) && F.idle >= t && !app_again && app_screen != SCREEN_OPEN && app_screen != SCREEN_SAVEAS)
        start_job(FJ_AUTO, PR_AUTO);
    /* the settings: only with a song name, a second guard (every come-back takes SETTINGS.CFG first): a come-back
     * that ended with no name may not have taken it back, and a write then would replace the sounds of the player
     * on the card with the empty ones of a fresh Pi; after a come-back that could not read it (F.cfgbad) the job
     * starts and the cfg label of next ends it; not on OPEN (the rename moves its folder places); not in the frames
     * a key needs to reach the state (a play key that cancelled it); after a failure again only for a name, after
     * RETRY_FRAMES */
    else if (F.name[0] && app_screen != SCREEN_OPEN &&
             F.idle >= (F.cfgfail ? RETRY_FRAMES : BACK_FRAMES) && (!F.named || (!F.cfgfail && SL_CFG_UNSAVED(v))))
        start_job(J_ACFG, PR_CFG);
}

uint8_t files_frame(void)
{
    frame();
    return F.job != 0;
}

/* (A banked address kept in a local makes z80asm warn on its high byte: the message goes straight to say) */
static uint8_t refuse(const char *m)
{
    say(m);
    return FR_REFUSED;
}

uint8_t files_request(uint8_t job, uint16_t arg)
{
    uint8_t *r;

    if (job == FJ_CFG && arg >> 8) {            /* a new autosave choice (the FILE card): taken now */
        if ((uint8_t)arg <= 4) {
            files_opts = (uint8_t)arg;
            F.named = 0;                        /* the settings file is behind: files_frame writes it by itself */
        }
        if (F.job || F.back || !stopped())
            return FR_STARTED;                  /* once stopped and free, without a word */
    }
    if (F.job || F.back)                        /* a come-back pending: a save would write the fresh empty song */
        return refuse(M_BUSY);
    if (job != FJ_DELETE && !(app_link.pi_ok && app_link.have))
        return refuse(M_NOPI);
    if (!stopped())
        return refuse(M_STOP);
    if (!mem() || ((job == FJ_OPEN || job == FJ_DELETE) && !app_list_page))
        return refuse(M_NOMEM);
    if (job == FJ_SAVEAS || job == FJ_SAVEAS_FORCE) {
        if (!fn_ok(app_fname))
            return refuse(M_NAME);
        fn_path(F.path, app_fname, FN_EXT);         /* the name copied now */
        if (job == FJ_SAVEAS && !fn_eq(app_fname, F.name) && !xpath(ESX_F_OPEN, F.path, ESX_MODE_READ)) {
            xclose();
            return FR_EXISTS;
        }
    } else if (job == FJ_OPEN || job == FJ_DELETE) {
        r = list_page();
        r += r[OL_IDX(arg)] | r[OL_IDX(arg) + 1] << 8;
        F.dirpos = (uint16_t)(r[OLR_DIRPOS] | r[OLR_DIRPOS + 1] << 8);
        F.cut = r[OLR_CUT];
        memcpy(F.path, r + OLR_NAME, r[OLR_LEN]);
        F.path[r[OLR_LEN]] = 0;
    }
    start_job(job, PROG[job]);
    return FR_STARTED;
}

static uint8_t playkey(act_t a)
{
    return a.k == ACT_PLAY || a.k == ACT_REC ||
           (a.k == ACT_TILE && app_screen == SCREEN_SAVE && ((uint8_t)a.arg < 4 || a.arg == 13));
}

/* A job files.c started by itself, which a play key never waits for: the autosave and the settings write give way
 * (cancelled). A come-back holds the key: the Pi refuses a take while playing (a fresh Pi would make a new song of
 * it, one that is not fresh would leave the settings unread and unwritten for the run). */
static uint8_t own(void)
{
    return F.job == FJ_AUTO || F.job == J_ACFG;
}

void files_key(act_t a)
{
    uint8_t j = F.job;

    F.idle = 0;
    if ((j == FJ_AUTO || j == J_ACFG) && F.tmp != 2 && playkey(a)) {
        fail(0);                                    /* it gives way; once the old file is gone it ends */
        if (j == J_ACFG)
            F.cfgfail = 0;                          /* not a failure: again once the conditions hold */
    }
}

uint8_t files_hold(act_t a)
{
    files_key(a);
    if (!F.job || own() || !playkey(a))
        return 0;
    if (!F.held) {
        F.held = 1;
        F.hold = a;
        F.hold_scr = app_screen;
    }
    return 1;
}

#ifdef __SDCC
/* The file area (platform) in this bank too: only the file job uses it */
#include "../../../platform/next/common/farea.c"
#endif
