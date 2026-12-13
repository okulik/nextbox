/* SPDX-License-Identifier: MIT */
/* The NBNX file area: see farea.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include "farea.h"
#include "../../proto/nbnx.h"

#ifdef FA_TEST
/* host: the control page is an array (F_*) and the three file pages are three arrays */
static volatile uint8_t fa_ctl[NBNX_HDR_LEN + 16];
static uint8_t fa_pages[NBNX_FILE_PAGES][NBNX_FILE_PAGE];
static uint8_t fa_cur;
void (*fa_test_mid)(void);
uint8_t mb_file[NBNX_FILE_PAGES] = {0, 1, 2};
#define FA_CTL fa_ctl
#else
#include <arch/zxn.h>
#include "mailbox.h"
#define FA_CTL MB
#endif

void fa_map(uint8_t i)
{
#ifdef FA_TEST
    fa_cur = i;
#else
    ZXN_WRITE_MMU7(mb_file[i]);
#endif
}

uint8_t *fa_ptr(uint16_t off)
{
    uint8_t i = (uint8_t)(off >> 13);

    fa_map(i);
#ifdef FA_TEST
    return &fa_pages[fa_cur][off & (NBNX_FILE_PAGE - 1)];
#else
    return (uint8_t *)(0xE000u + (off & (NBNX_FILE_PAGE - 1)));
#endif
}

void fa_begin(void)
{
    FA_CTL[NBNX_OFF_F_SEQ] = (uint8_t)(FA_CTL[NBNX_OFF_F_SEQ] | 1);
    FA_CTL[NBNX_OFF_F_WHO] = NBNX_FW_NONE;
}

void fa_end(uint16_t len, uint32_t crc, uint8_t kind)
{
    uint8_t seq;

    FA_CTL[NBNX_OFF_F_LEN] = (uint8_t)len;
    FA_CTL[NBNX_OFF_F_LEN + 1] = (uint8_t)(len >> 8);
    FA_CTL[NBNX_OFF_F_CRC] = (uint8_t)crc;
    FA_CTL[NBNX_OFF_F_CRC + 1] = (uint8_t)(crc >> 8);
    FA_CTL[NBNX_OFF_F_CRC + 2] = (uint8_t)(crc >> 16);
    FA_CTL[NBNX_OFF_F_CRC + 3] = (uint8_t)(crc >> 24);
    FA_CTL[NBNX_OFF_F_KIND] = kind;
    FA_CTL[NBNX_OFF_F_WHO] = NBNX_FW_NEXT;
    seq = (uint8_t)((FA_CTL[NBNX_OFF_F_SEQ] + 1) & 0xFE);   /* even; 0 means no image, so it skips to 2 */
    if (seq == 0)
        seq = 2;
    FA_CTL[NBNX_OFF_F_SEQ] = seq;                           /* in a write of its own, last */
}

uint8_t fa_ready(uint16_t *len, uint32_t *crc, uint8_t *kind)
{
    uint8_t seq = FA_CTL[NBNX_OFF_F_SEQ];

    if (seq == 0 || (seq & 1) || FA_CTL[NBNX_OFF_F_WHO] != NBNX_FW_PI)
        return 0;
    *len = (uint16_t)(FA_CTL[NBNX_OFF_F_LEN] | (uint16_t)FA_CTL[NBNX_OFF_F_LEN + 1] << 8);
    *crc = (uint32_t)FA_CTL[NBNX_OFF_F_CRC] | (uint32_t)FA_CTL[NBNX_OFF_F_CRC + 1] << 8
         | (uint32_t)FA_CTL[NBNX_OFF_F_CRC + 2] << 16 | (uint32_t)FA_CTL[NBNX_OFF_F_CRC + 3] << 24;
    *kind = FA_CTL[NBNX_OFF_F_KIND];
#ifdef FA_TEST
    if (fa_test_mid)
        fa_test_mid();
#endif
    return FA_CTL[NBNX_OFF_F_SEQ] == seq;
}
