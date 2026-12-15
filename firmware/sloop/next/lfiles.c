/* SPDX-License-Identifier: GPL-3.0-only */
/* lfiles: the files step of the launch (launch.h): after a release launch that ended NBB_OK, the files of its payload
 * (the songs the module packs, module.mk NB_RELEASE_FILES) copied into their folder on the card when missing, by the
 * platform nbfiles.c (nbfiles.h), which this file includes at its end, as launch.c includes nbboot.c. Bank 25
 * (SB_LFILES, with cards.c): bank 35 has no room for it. This code calls resident code only (esx_call through
 * nbfiles_next.c) and reads nbb and LV in bank 5; it maps no bank and draws nothing.
 *
 * Its state nbf is in bank 5 at NBF_ADDR (launch.h), right after nbb: a fixed 16-bit address, at 0x4000 or above and
 * outside MMU slot 7, as nbfiles.h wants. Its buffer (NBF_BUF, NBF_CHUNK bytes, also the temporary name) is
 * lfiles_buf at 0xFE00 in the second page of this bank (lfiles_ram.asm; mapcheck keeps the code under it): mapped
 * whenever this code runs, so also during its esxDOS calls, which map the ROM into slots 0 and 1 only. The static
 * names here start lf_, apart from those of the files included (nbf_, NBF_). No apostrophes in this file (z88dk
 * pragma pre-pass). */
#ifdef __SDCC
#pragma codeseg BANK_25
#pragma constseg BANK_25
#endif
#include <stdint.h>
#include "launch.h"
#include "nbboot.h"
#include "nbfiles.h"

/* nbf in bank 5, after nbb, before the IM2 jump; sizeof (nbf_t) <= NBF_RAM: nbfiles.c */
typedef char lf_nbf_fits[NBB_ADDR + NBB_RAM <= NBF_ADDR && NBF_ADDR + NBF_RAM <= LV_END ? 1 : -1];
#ifdef __SDCC
/* nbb and nbf at their only addresses (launch.h), for this file and the platform files it includes. Not zero at the
 * start: launch_mode clears nbb, nbf_begin sets nbf. (After nbboot.h and nbfiles.h, whose extern declarations name
 * no address.) */
#define nbb (*(nbb_t *)NBB_ADDR)
#define nbf (*(nbf_t *)NBF_ADDR)
extern uint8_t lfiles_buf[NBF_CHUNK];
#define NBF_BUF lfiles_buf
#endif
#define LF_BUF 512                    /* the bytes of lfiles_buf: 0xFE00 to the end of the bank (lfiles_ram.asm) */
typedef char lf_buf_fits[NBF_CHUNK <= LF_BUF ? 1 : -1];

/* 1 when the launch of a start or an install runs no more frames and did not fail: NBB_OK (nbb.step stays
 * NBB_S_DONE until a retry, which waits for the step), or a start connected to a nextboxd that ran already before
 * its line began (launch.c L_MID: no line byte typed, so launch_bg makes no more steps). Never in NBB_M_KEEP,
 * NBB_M_ASK or NBB_M_NONE (dev, or the own file unreadable), never at NBB_S_FAIL: nbb_probe read nbb.hdr whole. */
static uint8_t lf_ended(void)
{
    if (nbb.mode != NBB_M_START && nbb.mode != NBB_M_INSTALL)
        return 0;
    return nbb.step == NBB_S_DONE || (LV.ui == LV_LINKED && nbb.step < NBB_S_DONE && !nbb.lpos);
}

uint8_t lfiles_frame(uint8_t filebusy) __z88dk_fastcall
{
    if (LV.files == LV_F_RUN) {
        if (nbf_frame() == NBF_DONE)
            LV.files = LV_F_DONE;
        return 1;                     /* the step had this frame: the launch makes no file call */
    }
    /* Begun once a run, on a frame with no file job; no esxDOS call in it: the first comes with the next frame */
    if (LV.files == LV_F_NONE && !filebusy && lf_ended()) {
        nbf_begin();
        LV.files = LV_F_RUN;
    }
    return filebusy;
}

#ifdef __SDCC
/* The platform files step, in this bank too */
#include "../../../platform/next/common/nbfiles.c"
#include "../../../platform/next/common/nbfiles_next.c"
#endif
