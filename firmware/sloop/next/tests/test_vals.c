/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of vals.c: a screen values (a table of kind, id, SLS_VALS index, format), the white frame walking
 * round them, the steps coalesced into one add command per frame, and the op each kind sends. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"
#include "../vals.h"
#include "../../proto/sloop_cmd.h"

static uint8_t ops[16], args[16][5];
static int n_ops;
static uint8_t refuse;

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (refuse)
        return 0;
    if (n_ops < 16) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

/* The REC screen dials, one of each kind after them */
static const val_t TAB[] = {
    { VK_EDIT, SLE_REC_MODE, 0, 0 },
    { VK_EDIT, SLE_REC_LEN, 1, 0 },
    { VK_PARAM, SL_P_SDIV, 10, 0 },
    { VK_GLOBAL, SL_G_SWING, 11, 0 },
    { VK_SOUND, 0, 6, 0 },
    { VK_LOCAL, 7, 2, 0 },
};
#define N (sizeof TAB / sizeof TAB[0])

static void test_walk_wraps(void)
{
    vals_t v;

    memset(&v, 0, sizeof v);
    vals_set(&v, TAB, N);
    CHECK(v.sel == 0);
    vals_walk(&v, -1);
    CHECK(v.sel == N - 1);
    vals_walk(&v, 1);
    CHECK(v.sel == 0);
    vals_walk(&v, 1);
    vals_walk(&v, 1);
    CHECK(v.sel == 2);
    vals_set(&v, TAB, 2);                     /* another screen, with two values: the frame on the first */
    CHECK(v.sel == 0);
    vals_walk(&v, 1);
    vals_walk(&v, 1);
    CHECK(v.sel == 0);
}

static void test_coalesce(void)
{
    vals_t v;

    memset(&v, 0, sizeof v);
    n_ops = 0;
    vals_set(&v, TAB, N);
    vals_walk(&v, 1);                         /* LENGTH */
    CHECK(vals_step(&v, 1, 0, fake_send) == 1);
    CHECK(vals_step(&v, 1, 0, fake_send) == 1);
    CHECK(vals_step(&v, 1, 0, fake_send) == 1);
    CHECK(vals_flush(&v, 0, fake_send) == 1);
    CHECK(n_ops == 1);
    CHECK(ops[0] == SLC_EDIT);
    CHECK(args[0][0] == SLE_REC_LEN && args[0][1] == SLC_MODE_ADD && args[0][2] == 3 && args[0][3] == 0);
    CHECK(vals_flush(&v, 0, fake_send) == 0); /* nothing more pending */
    CHECK(n_ops == 1);
    /* C+ (x10, from keys.c) and a negative sum; the ring full: kept, then sent once */
    refuse = 1;
    vals_step(&v, -10, 0, fake_send);
    CHECK(vals_flush(&v, 0, fake_send) == 0);
    vals_step(&v, -1, 0, fake_send);
    refuse = 0;
    CHECK(vals_flush(&v, 0, fake_send) == 1);
    CHECK(n_ops == 2 && args[1][2] == (uint8_t)-11 && args[1][3] == 0xFF);
}

static void test_kind_routes_op(void)
{
    vals_t v;

    memset(&v, 0, sizeof v);
    n_ops = 0;
    vals_set(&v, TAB, N);
    v.sel = 2;                                /* DIV: a track parameter */
    vals_step(&v, 1, 0, fake_send);
    vals_flush(&v, 2, fake_send);
    CHECK(ops[0] == SLC_PARAM);
    CHECK(args[0][0] == 2 && args[0][1] == SL_P_SDIV && args[0][2] == SLC_MODE_ADD && args[0][3] == 1 &&
          args[0][4] == 0);
    v.sel = 3;                                /* SWING: global */
    vals_step(&v, -2, 0, fake_send);
    vals_flush(&v, 2, fake_send);
    CHECK(ops[1] == SLC_GLOBAL);
    CHECK(args[1][0] == SL_G_SWING && args[1][1] == SLC_MODE_ADD && args[1][2] == 0xFE && args[1][3] == 0xFF);
    v.sel = 4;                                /* the sound of the track */
    vals_step(&v, 1, 0, fake_send);
    vals_flush(&v, 1, fake_send);
    CHECK(ops[2] == SLC_SOUND);
    CHECK(args[2][0] == 1 && args[2][1] == SLC_MODE_ADD && args[2][2] == 1 && args[2][3] == 0);
    v.sel = 5;                                /* local: the screen handles it, nothing goes */
    CHECK(vals_step(&v, 1, 0, fake_send) == 0);
    CHECK(vals_flush(&v, 1, fake_send) == 0);
    CHECK(n_ops == 3);
    /* the frame moves while a sum waits: the sum still goes to the value it was made on */
    v.sel = 0;
    vals_step(&v, 1, 0, fake_send);
    vals_walk(&v, 1);
    vals_flush(&v, 0, fake_send);
    CHECK(n_ops == 4 && ops[3] == SLC_EDIT && args[3][0] == SLE_REC_MODE);
}

/* T11 review: a step on another value while a sum waits (the frame moved within the frame) sends that sum first,
 * as made, instead of dropping it; the ring full: the old sum stays and the new step is dropped */
static void test_step_elsewhere_flushes(void)
{
    vals_t v;

    memset(&v, 0, sizeof v);
    n_ops = 0;
    vals_set(&v, TAB, N);
    vals_step(&v, 1, 0, fake_send);           /* MODE +2 */
    vals_step(&v, 1, 0, fake_send);
    vals_walk(&v, 1);
    CHECK(vals_step(&v, -1, 0, fake_send) == 1);   /* LENGTH -1: MODE +2 goes now */
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_REC_MODE && args[0][2] == 2);
    CHECK(vals_flush(&v, 0, fake_send) == 1);
    CHECK(n_ops == 2 && args[1][0] == SLE_REC_LEN && args[1][2] == 0xFF && args[1][3] == 0xFF);
    v.sel = 2;                                /* DIV of track 1 */
    vals_step(&v, 3, 1, fake_send);
    refuse = 1;
    v.sel = 0;
    vals_step(&v, 1, 1, fake_send);           /* the ring full: DIV +3 stays, MODE +1 is dropped */
    refuse = 0;
    CHECK(vals_flush(&v, 1, fake_send) == 1);
    CHECK(n_ops == 3 && ops[2] == SLC_PARAM && args[2][0] == 1 && args[2][1] == SL_P_SDIV && args[2][3] == 3);
    CHECK(vals_flush(&v, 1, fake_send) == 0);
}

int main(void)
{
    RUN(test_walk_wraps);
    RUN(test_coalesce);
    RUN(test_kind_routes_op);
    RUN(test_step_elsewhere_flushes);
    T_DONE();
}
