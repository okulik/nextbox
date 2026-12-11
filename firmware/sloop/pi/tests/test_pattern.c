/* SPDX-License-Identifier: GPL-3.0-only */
/* The pattern image (proto/sloop_pattern.h) and the bulk hooks of the SLOOP engine: sloop_bulk_dirty, sloop_bulk,
 * sloop_detached, and the engine init that starts on a new project (slot 4, the page image: test_edit_page.c). Each
 * test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "slnx.h"
#include "engine.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "sloop_core.h"
#include "sloop_engine_cmd.h"

extern const engine_t sloop_engine;

/* SLOOP firmware/host/preview.c: a preview_step / preview_locks write reads its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);
void     preview_locks(uint32_t k, uint32_t count);

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
static void setup(void) { CHECK(sloop_engine.init() == 0); }

static uint64_t image_len_body(void)
{
    uint8_t img[SLP_IMAGE_MAX];
    setup();
    CHECK(SLP_IMAGE_LEN == 864 && SLP_IMAGE_LEN <= SLP_IMAGE_MAX);
    for (uint32_t k = 0; k < 4; k++) {
        CHECK(core_pattern_image(k, img, sizeof img) == 864);
        CHECK(img[SLP_TRACK] == k);
    }
    CHECK(core_pattern_image(0, img, 863) == 0);
    CHECK(core_pattern_image(4, img, sizeof img) == 0);
    return fresh_ok();
}
static void test_image_len(void) { CHECK_FRESH(image_len_body); }

static uint64_t image_steps_body(void)
{
    uint8_t img[SLP_IMAGE_MAX], *x = preview_buffer();
    setup();
    memset(x, 0, 12); x[0] = 60; x[4] = 1; x[5] = SLP_ST_NOTE; x[7] = 100; x[10] = (uint8_t)-3; x[11] = SLP_FC_FILL;
    preview_step(1, 5);
    CHECK(core_pattern_image(1, img, sizeof img) == SLP_IMAGE_LEN);
    const uint8_t *s = img + SLP_STEPS + 5 * SLP_STEP_LEN;
    CHECK(s[SLP_S_NOTE] == 60 && s[SLP_S_N] == 1 && s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_VEL] == 100);
    CHECK(img[SLP_MICRO + 5] == (uint8_t)-3);
    CHECK(((img[SLP_FILL + 1] >> 2) & 3) == SLP_FC_FILL);
    CHECK(img[SLP_LASTNOTE] == 60 && !(img[SLP_FLAGS] & SLP_F_DRUMS));
    CHECK(img[SLP_LEN] == core_param(1, SL_P_SLEN) && img[SLP_POLY] == 1);
    return fresh_ok();
}
static void test_image_steps(void) { CHECK_FRESH(image_steps_body); }

static uint64_t image_lock_le_body(void)
{
    uint8_t img[SLP_IMAGE_MAX], *x = preview_buffer();
    setup();
    memset(x, 0, 12); x[0] = 3; x[1] = SL_P_PAN; x[2] = 0xFE; x[3] = 0xFF;   /* step 3, PAN, -2 */
    preview_locks(0, 1);
    CHECK(core_pattern_image(0, img, sizeof img) == SLP_IMAGE_LEN);
    CHECK(img[SLP_LOCKS] == 3 && img[SLP_LOCKS + 1] == SL_P_PAN && img[SLP_LOCKS + 2] == 0xFE &&
          img[SLP_LOCKS + 3] == 0xFF);
    CHECK(img[SLP_LOCKS + 4] == SLP_LOCK_FREE);
    return fresh_ok();
}
static void test_image_lock_le(void) { CHECK_FRESH(image_lock_le_body); }

static uint64_t image_drums_body(void)
{
    uint8_t img[SLP_IMAGE_MAX], *x = preview_buffer();
    setup();
    memset(x, 0, 12); x[SLP_D_ON] = 1u << 2; x[SLP_D_LVL] = (uint8_t)(SLP_LV_HARD << 4);
    preview_step(3, 0);
    core_set_param(3, SL_P_MUTE, 0);
    CHECK(core_pattern_image(3, img, sizeof img) == SLP_IMAGE_LEN);
    CHECK(img[SLP_FLAGS] & SLP_F_DRUMS);
    CHECK(img[SLP_STEPS + SLP_D_ON] & (1u << 2));
    CHECK(((img[SLP_STEPS + SLP_D_LVL] >> 4) & 3) == SLP_LV_HARD);
    CHECK(img[SLP_LASTNOTE] == 0);
    return fresh_ok();
}
static void test_image_drums(void) { CHECK_FRESH(image_drums_body); }

static uint64_t dirty_once_body(void)
{
    uint8_t *x = preview_buffer();
    setup();
    CHECK(sloop_bulk_dirty() == 0x0F);   /* (no bit 4: TRACKS shows no page image) */
    CHECK(sloop_bulk_dirty() == 0);
    memset(x, 0, 12); x[0] = 64; x[4] = 1;
    preview_step(2, 7);
    CHECK(sloop_bulk_dirty() == 0x04);
    CHECK(sloop_bulk_dirty() == 0);
    core_set_param(1, SL_P_SLEN, 8);
    CHECK(sloop_bulk_dirty() == 0x02);
    return fresh_ok();
}
static void test_dirty_once(void) { CHECK_FRESH(dirty_once_body); }

static uint64_t bulk_slots_body(void)
{
    uint8_t buf[SLP_IMAGE_MAX], ver = 0;
    setup();
    CHECK(sloop_bulk(4, buf, sizeof buf, &ver) == 0);   /* the page image: none outside the page views */
    for (uint8_t s = 5; s < 8; s++) CHECK(sloop_bulk(s, buf, sizeof buf, &ver) == 0);
    CHECK(sloop_bulk(0, buf, 100, &ver) == 0);
    ver = 0;
    CHECK(sloop_bulk(0, buf, sizeof buf, &ver) == SLP_IMAGE_LEN && ver == SLP_VER);
    CHECK(sloop_bulk(3, buf, sizeof buf, &ver) == SLP_IMAGE_LEN && buf[SLP_TRACK] == 3);
    CHECK(sloop_engine.bulk_dirty && sloop_engine.bulk && sloop_engine.detached);
    return fresh_ok();
}
static void test_bulk_slots(void) { CHECK_FRESH(bulk_slots_body); }

static uint64_t fresh_digest_body(void) { core_init(); core_new_project(); return core_state_digest(); }
static uint64_t init_digest_body(void) { return sloop_engine.init() == 0 ? core_state_digest() : 0; }
static void test_init_is_new_project(void)
{
    uint64_t a = in_fresh_process(fresh_digest_body), b = in_fresh_process(init_digest_body);
    CHECK(a != 0 && a == b);
}

static uint64_t detached_body(void)
{
    setup();
    core_play(1);
    blocks(4);
    CHECK(core_playing());
    sloop_engine.detached();
    blocks(2);
    CHECK(!core_playing());
    return fresh_ok();
}
static void test_detached_stops(void) { CHECK_FRESH(detached_body); }

int main(void)
{
    RUN(test_image_len);
    RUN(test_image_steps);
    RUN(test_image_lock_le);
    RUN(test_image_drums);
    RUN(test_dirty_once);
    RUN(test_bulk_slots);
    RUN(test_init_is_new_project);
    RUN(test_detached_stops);
    T_DONE();
}
