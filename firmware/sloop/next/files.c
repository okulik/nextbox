/* SPDX-License-Identifier: GPL-3.0-only */
/* files: see files.h. Empty entries until T12. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "files.h"

/* The bank SB_FILES (screens.h); files_title stays resident (C data always does) */
#ifdef __SDCC
#pragma codeseg BANK_31
#pragma constseg BANK_31
#endif

char files_title[41];

void files_start(void)
{
}

void files_frame(void)
{
}

uint8_t files_request(uint8_t job, uint16_t arg)
{
    (void)job;
    (void)arg;
    return FR_REFUSED;
}

void files_key(act_t a)
{
    (void)a;
}

uint8_t files_hold(act_t a)
{
    (void)a;
    return 0;
}

const char *files_corner(void)
{
    return 0;
}
