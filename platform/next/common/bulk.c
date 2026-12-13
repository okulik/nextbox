/* SPDX-License-Identifier: MIT */
/* NBNX bulk slot reader: see bulk.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include "bulk.h"
#include "../../proto/nbnx.h"

#ifdef BK_TEST
void (*bk_test_mid)(void);
#endif

uint8_t bk_copy(const volatile uint8_t *slot, uint8_t *dst, uint16_t max, uint8_t last_seq, uint8_t *seq_out,
                uint16_t *len_out)
{
    uint8_t seq = slot[NBNX_SLOT_SEQ];
    uint16_t len, i;

    if (seq == 0 || (seq & 1) || seq == last_seq)
        return 0;
    len = slot[NBNX_SLOT_LEN] | (uint16_t)slot[NBNX_SLOT_LEN + 1] << 8;
    if (len > max)
        return 0;
    for (i = 0; i < len; i++)
        dst[i] = slot[NBNX_BULK_HDR + i];
#ifdef BK_TEST
    if (bk_test_mid)
        bk_test_mid();
#endif
    if (slot[NBNX_SLOT_SEQ] != seq)
        return 0;
    *seq_out = seq;
    *len_out = len;
    return 1;
}
