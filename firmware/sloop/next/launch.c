/* SPDX-License-Identifier: GPL-3.0-only */
/* launch: see launch.h. Bank 35 (SB_LAUNCH): this file, and at its end the platform launch (nbboot.c, uart.c,
 * nbboot_next.c, proto/nbver.c), as files.c includes farea.c; their state nbb is in bank 5 (NBB_ADDR, below). The
 * static names here start l_ and L_, apart from those of the files included (nbs_, NBS_, nbb_, UART_). This code
 * calls resident code only (esx_call through nbboot_next.c, kbd_ui_pop, nr_write, cr_send) and writes the launch
 * block LV in bank 5; it never maps a bank, so it calls no screens_status and no mb_alloc_page (main does both).
 * No apostrophes in this file (z88dk pragma pre-pass). */
#ifdef __SDCC
#pragma codeseg BANK_35
#pragma constseg BANK_35
#endif
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "launch.h"
#include "nbboot.h"
#include "kbd.h"
#include "mailbox.h"
#include "../../../platform/next/common/pages.h"   /* pg_banks (pages.h here is the page screens) */
#include "keys.h"                 /* KC_ENTER, KC_BREAK, KC_REL */
#include "applink.h"
#include "cmdring.h"              /* cr_send: ENTER is SLC_REC when connected */
#include "../proto/sloop_cmd.h"   /* SLC_REC */
#include "nb_release.h"           /* NB_INSTALL_NEX, NB_FWID */
#include "../../../platform/proto/nbnx.h"
#ifdef __SDCC
#include "sloop_launch.h"         /* LAUNCH_DEVFILE (the Makefile): a path, or not defined */
#else
lv_t launch_lv;
extern uint8_t host_mb[];         /* MB on the host (the test) */
extern uint8_t pg_banks[PG_NEX_BANKS];
#endif

extern al_t app_link;             /* main.c */
extern uint8_t app_page;

typedef char l_modes[LAUNCH_START == NBB_M_START && LAUNCH_INSTALL == NBB_M_INSTALL && LAUNCH_ASK == NBB_M_ASK &&
                     LAUNCH_REL == 1 + NBB_RING_WANT ? 1 : -1];
/* LV.mode .. LV.ro are the bytes of nbb from mode on, in its order: one copy */
#define L_NB 7
typedef char l_fields[offsetof(nbb_t, ro) - offsetof(nbb_t, mode) == L_NB - 1 ? 1 : -1];
/* nbb in bank 5 (launch.h): its address from NBB_ADDR alone, after the block, before the IM2 jump */
typedef char l_nbb_fits[NBB_ADDR + NBB_RAM <= LV_END ? 1 : -1];   /* sizeof (nbb_t) <= NBB_RAM: nbboot.c */
#if defined(__SDCC) && defined(KBD_IM2_I)
typedef char l_im2[(KBD_IM2_I - 1) * 0x101 == LV_END ? 1 : -1];   /* LV_END is the IM2 jump of kbd.asm */
#endif
#ifdef __SDCC
/* nbb is the nbb_t at NBB_ADDR, its only address (launch.h), for this file and the platform files it includes: not
 * reserved in bank 35, which has no room for it, and a bank address would not do (zsdcc splits the address of nbb
 * into bytes, which z80asm refuses for a bank address: docs/next-memory.md). Not zero at the start: launch_mode
 * clears it. (After nbboot.h, whose extern declaration names no address.) */
#define nbb (*(nbb_t *)NBB_ADDR)
#endif

static const char L_FWID[] = NB_FWID;
static const char L_INST[] = NB_INSTALL_NEX;
static const uint8_t L_REC[5] = { 0, 0, 0, 0, 0 };   /* SLC_REC SLR_TOGGLE */
#ifdef LAUNCH_DEVFILE
static const char L_DEV[] = LAUNCH_DEVFILE;
#endif

/* kbd_ticks whole (the ISR may move it between its two bytes) */
static uint16_t l_ticks(void)
{
    uint16_t t;

    do
        t = kbd_ticks;
    while (t != kbd_ticks);
    return t;
}

/* app_launch_ms at the first attach */
static void l_attached(uint8_t yes)
{
    if (yes && !app_launch_ms)
        app_launch_ms = l_ticks();
}

/* The bytes of nbb the screens show into LV: on a change the install screen draws again and the status text has a
 * new tag */
/* A new status tag (2..254): the status bar draws its text again */
static void l_tag(void)
{
    if (++LV.tag < 2 || LV.tag == LAUNCH_SHOWN)
        LV.tag = 2;
}

static void l_put(void)
{
    if (!memcmp(&LV.mode, &nbb.mode, L_NB))
        return;
    memcpy(&LV.mode, &nbb.mode, L_NB);
    LV.dirty = 1;
    l_tag();
}

/* The launch from the console step; with no boot or ring page it fails at once (NBB_E_NOMEM). In NBB_M_NONE (the
 * own file could not be read) nbb_begin does nothing: the failure stays. */
static void l_begin(void)
{
    if (nbb.boot == 0xFF || !nbb.nring) {
        nbb.err = NBB_E_NOMEM;
        nbb.step = NBB_S_FAIL;
        return;
    }
    nbb_begin();
}

/* The retry of ENTER (launch_enter) and of the PI USB flip (launch_bg): the launch nbb holds begins again in the
 * background (LV_START); after an install that ended done, a start of the installed pair */
static void l_retry(void)
{
    if (nbb.step == NBB_S_DONE)   /* installed: a background install ended NBB_OK, so a retry is a start of */
        nbb.mode = NBB_M_START;   /* the installed pair */
    LV.ui = LV_START;
    LV.hold = 0;
    l_begin();
}

/* The first press this frame of ENTER or BREAK, or of any key with any; 0xFF none. The ring is emptied. */
static uint8_t l_key(uint8_t any)
{
    uint8_t k, got = 0xFF;

    while ((k = kbd_ui_pop()) != 0xFF)
        if (got == 0xFF && !(k & KC_REL) && (any || k == KC_ENTER || k == KC_BREAK))
            got = k;
    return got;
}

uint8_t launch_mode(uint8_t fd) __z88dk_fastcall
{
    uint8_t e;

    memset(&LV, 0, sizeof LV);
    memset(&nbb, 0, sizeof nbb);      /* bank 5 holds what the NEX loader left there */
    nbb.boot = 0xFF;
#ifdef LAUNCH_DEVFILE
    if (fd == 0xFF && nbb_hw_open(L_DEV, ESX_MODE_READ | ESX_MODE_OPEN_EXIST, &fd))
        fd = 0xFF;                    /* no such file: dev */
#endif
    if (fd == 0xFF)
        return LAUNCH_DEV;
    e = nbb_probe(fd, L_FWID, pg_banks);
    if (e == NBB_NOBANKS)
        e = NBB_E_FILE;               /* not even the NEX header: no bank table, mb_nex_banks stays NULL */
    else
        mb_nex_banks = pg_banks;      /* the NEX header was read: mb_open avoids its banks, NR 0x7F is no dev page */
    if (e == NBB_DEV)
        return LAUNCH_DEV;
    LV.ui = LV_START;
    if (e != NBB_REL) {               /* NBB_E_FILE: the install screen shows it */
        LV.ui = LV_INSTALL;
        nbb.err = e;
        nbb.step = NBB_S_FAIL;
    }
    return LAUNCH_REL;
}

uint8_t launch_choose(void)
{
    uint8_t m = LAUNCH_INSTALL, i = LAUNCH_REL, p;

    if (LV.ui == LV_OFF)
        return LAUNCH_NONE;
    while (i--) {                     /* the pages main took: the first the boot page, then the ring */
        p = LV.page[i];
        if (p == 0xFF)
            continue;
        if (nbb.boot == 0xFF)
            nbb.boot = p;
        else
            nbb.ring[nbb.nring++] = p;
    }
    MB[NBNX_OFF_FLAGS] &= (uint8_t)~NBNX_FLAG_DEV;   /* launched from its payload (spec row 216) */
    nbb.mb = app_page;
    if (LV.ui == LV_START) {          /* else the file error of launch_mode */
        m = nbb_choose(L_INST);
        if (m == NBB_M_ASK) {
            LV.ui = LV_ASK;
            LV.ask = nbb.ask;
            memcpy(LV.dl, nbb.hdr + NBPL_H_VER, LV_VER);
            memcpy(LV.inst, nbb.inst + NBPL_H_VER, LV_VER);
        } else {
            if (m != NBB_M_START)
                LV.ui = LV_INSTALL;
            l_begin();
        }
    }
    if (m != LAUNCH_START) {          /* the install screen: no notes while it shows */
        kbd_flags &= (uint8_t)~KBD_F_NOTES;
        LV.full = 1;
        nbb_hw_nr7f(0xFF);            /* nothing attaches until NB-E0 (nbboot.c) or BREAK: APP_HB has not moved */
    }
    l_put();
    return m;
}

uint8_t launch_install_frame(void)
{
    uint8_t k = l_key(LV.ui == LV_KEPT), r = LAUNCH_BUSY;

    if (LV.ui == LV_KEPT) {
        if (k != 0xFF) {
            nr_write(0x02, 0x01);     /* the soft reset to NextZXOS: on the Next this does not return */
            r = LAUNCH_RESET;
        }
    } else if (LV.ui == LV_ASK) {
        if (k != 0xFF) {
            nbb_answer(k == KC_ENTER);   /* BREAK: NBB_M_KEEP, nothing begins and nothing is written */
            LV.ui = LV_KEPT;
            if (k == KC_ENTER) {
                LV.ui = LV_INSTALL;
                if (nbb.boot == 0xFF || !nbb.nring)
                    l_begin();        /* no page: NBB_E_NOMEM before any step */
            }
            LV.dirty = 1;
        }
    } else if (nbb.step == NBB_S_FAIL) {
        if (k == KC_ENTER && nbb.mode) {   /* not after the own NEX could not be read (no mode): BREAK only */
            l_begin();
        } else if (k == KC_BREAK) {   /* without the Pi: NO PI; ENTER retries a launch that ran (launch_enter), */
            LV.ui = nbb.mode ? LV_BREAK : LV_OFF;   /* else it is REC */
            LV.files = LV_F_DONE;     /* never the files step after a failure, a retry included */
            if (nbb.st)               /* attachable again, as a start, once the loader ran: it stopped any nextboxd */
                nbb_hw_nr7f(app_page);   /* of another version; before that (101 to 104) one may run: none attaches */
            r = LAUNCH_GO_ON;
        }
    } else if (nbb.step == NBB_S_DONE) {
        if (k == KC_ENTER) {
            nbb.mode = NBB_M_START;   /* installed: a retry later is a start of the installed pair */
            LV.ui = LV_START;
            r = LAUNCH_DONE;
        }
    } else {
        nbb_frame(0);
    }
    l_attached(nbb.step == NBB_S_COPY || nbb.step == NBB_S_DONE);
    l_put();
    if (r)
        kbd_flags |= KBD_F_NOTES;
    return r;
}

/* The line began (nbb.lpos) and the loader has not answered: nbb_frame goes on to NBB_S_DONE or NBB_S_FAIL, else a
 * half-typed line would stay in the shell for the CR of the next nbb_begin to run (nbboot.h) */
#define L_MID() (nbb.lpos && nbb.step < NBB_S_DONE)

/* NB-E10 (the Pi did not persist the repair) and done: PI: NOT SAVED ON THE PI CARD for LV_HOLD frames, once */
static void l_warn(void)
{
    if (nbb.warn && nbb.step == NBB_S_DONE) {
        LV.hold = LV_HOLD;
        l_tag();
    }
}

uint8_t launch_bg(uint8_t filebusy)
{
    l_attached(app_link.pi_ok);
    /* The PI USB flip (applink.h): the frames since its step was sent, counted here, in the code that runs every
     * frame with the launch (the install screens never see a flip: HOME needs an attach first). A re-attach
     * clears it (nextboxd is back), and so does a flip that never took the Pi down: no NO PI within
     * AL_FLIP_GIVEUP frames (the set failed or changed nothing) */
    if (app_link.usb_flip) {
        if (app_link.attached || (!app_link.nopi && app_link.usb_flip >= AL_FLIP_GIVEUP))
            app_link.usb_flip = 0;
        else if (app_link.usb_flip < 0xFFFF)
            app_link.usb_flip++;
    }
    /* With the flip pending and the Pi gone (NO PI, not attached) the launch begins again on its own at the
     * first due (AL_FLIP_FIRST frames from the step), then every AL_FLIP_EVERY from the last (flip_at, zeroed by
     * home.c with each flip). Not in mid launch (L_MID), not from LV_BREAK (BREAK means no retry), not in dev,
     * not while the files step runs */
    if (!app_link.pi_ok && !LAUNCH_FILES_RUN && app_link.nopi && app_link.usb_flip >= AL_FLIP_FIRST &&
        ((LV.ui == LV_LINKED && !L_MID()) || (LV.ui == LV_START && nbb.step == NBB_S_FAIL)) &&
        (uint16_t)(app_link.usb_flip - app_link.flip_at) >= AL_FLIP_EVERY) {
        app_link.flip_at = app_link.usb_flip;   /* this attempt: the next waits AL_FLIP_EVERY frames from here */
        l_retry();
    }
    if (LV.ui == LV_START && app_link.pi_ok) {   /* connected: ours, or the dev service that ran already */
        LV.ui = LV_LINKED;
        l_warn();
    }
    if (LV.ui == LV_LINKED) {
        if (L_MID()) {                /* connected mid-launch (a running nextboxd attached): on to its end, no text */
            nbb_frame(filebusy);
            l_put();
            l_warn();
        }
        if (LV.hold) {
            LV.hold--;
            return LV.tag;
        }
        if (!app_link.pi_ok && app_link.usb_flip && app_link.nopi)
            /* the PI USB flip: the Pi is gone and no attempt runs. Retag as the wait goes on (a cell every 1024
             * frames) so the bar of lscreen.c fills; the launch texts take over when an attempt runs (LV_START) */
            return (uint8_t)(2 + (app_link.usb_flip >> 10));
        return app_link.nopi;
    }
    if (LV.ui != LV_START)
        return app_link.nopi;
    if (nbb.step < NBB_S_DONE)
        nbb_frame(filebusy);
    l_put();
    return LV.tag;
}

uint8_t launch_frame(uint8_t filebusy) __z88dk_fastcall
{
    uint8_t r;

    if (LV.ui == LV_OFF || LV.ui >= LV_START)
        return launch_bg(filebusy);
    r = launch_install_frame();
    return r == LAUNCH_BUSY ? LAUNCH_SHOWN : r;
}

uint8_t launch_enter(void)
{
    /* LV_BREAK: nbb.step NBB_S_FAIL, so the retry below, in the background (LV_START) */
    if (LV.ui == LV_OFF || app_link.pi_ok) {
        if (app_link.linked)          /* as main.c send: no command before nextboxd attached once */
            cr_send(SLC_REC, L_REC);
        return 0;
    }
    /* no retry while the files step runs (launch.h): it shares the NEX handle with nbb */
    if (!LAUNCH_FILES_RUN && ((LV.ui == LV_LINKED && !L_MID()) || nbb.step == NBB_S_FAIL))
        l_retry();
    return 1;
}

#ifdef __SDCC
/* The platform launch, in this bank too */
#include "../../../platform/next/common/uart.c"
#define NBB_NO_PAGES              /* main takes the pages (launch.h): no nbb_pages */
#include "../../../platform/next/common/nbboot.c"
#include "../../../platform/next/common/nbboot_next.c"
#include "../../../platform/proto/nbver.c"
#endif
