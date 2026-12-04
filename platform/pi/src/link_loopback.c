/* SPDX-License-Identifier: MIT */
/* Loopback link for tests: the Next is three arrays the test owns (2 MB SRAM, 256 NextRegs, STATUS). */
#include <stdlib.h>
#include <string.h>
#include "link.h"
#include "pidbg.h"

typedef struct {
    link_t l; uint8_t *sram, *nr, *status; int fail;
#ifdef LINK_LOOPBACK_HOOK
    link_loopback_hook_fn hook; void *hook_ctx;
#endif
} loop_t;

#ifdef LINK_LOOPBACK_HOOK
#define HOOK(l, w, phys, n) do { if (((loop_t *)(l))->hook) ((loop_t *)(l))->hook(((loop_t *)(l))->hook_ctx, w, phys, n); } while (0)
void link_loopback_hook(link_t *l, link_loopback_hook_fn fn, void *ctx) { ((loop_t *)l)->hook = fn; ((loop_t *)l)->hook_ctx = ctx; }
#else
#define HOOK(l, w, phys, n) do { } while (0)
#endif

static int lb_status(link_t *l, uint8_t *st) { if (((loop_t *)l)->fail) return ((loop_t *)l)->fail; *st = *((loop_t *)l)->status; return 0; }
static int lb_nr_read(link_t *l, uint8_t reg, uint8_t *val) { if (((loop_t *)l)->fail) return ((loop_t *)l)->fail; *val = ((loop_t *)l)->nr[reg]; return 0; }
static int lb_read(link_t *l, uint32_t phys, void *buf, uint16_t n)
{
    if (((loop_t *)l)->fail) return ((loop_t *)l)->fail;
    if (phys > PIDBG_SRAM_SIZE || n > PIDBG_SRAM_SIZE - phys) return -22;
    HOOK(l, 0, phys, n);
    memcpy(buf, ((loop_t *)l)->sram + phys, n);
    return 0;
}
static int lb_write(link_t *l, uint32_t phys, const void *buf, uint16_t n)
{
    if (((loop_t *)l)->fail) return ((loop_t *)l)->fail;
    if (phys > PIDBG_SRAM_SIZE || n > PIDBG_SRAM_SIZE - phys) return -22;
    HOOK(l, 1, phys, n);
    memcpy(((loop_t *)l)->sram + phys, buf, n);
    return 0;
}
static void lb_close(link_t *l) { free(l); }
void link_loopback_fail(link_t *l, int err) { ((loop_t *)l)->fail = err; }

link_t *link_loopback_open(uint8_t *sram, uint8_t *nr, uint8_t *status)
{
    loop_t *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->l.status_raw = lb_status; p->l.nr_read_raw = lb_nr_read;
    p->l.read_raw = lb_read; p->l.write_raw = lb_write; p->l.close = lb_close;
    p->sram = sram; p->nr = nr; p->status = status;
    return &p->l;
}
