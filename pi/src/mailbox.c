/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../proto/slnx.h"
#include "mailbox.h"
#include "pidbg.h"

#define NR_MAILBOX 0x7F

struct mailbox {
    link_t *l;
    mb_state_t st;
    int page;
    uint32_t phys;
    uint64_t last_now;
    /* link errors (never busy): counted, the first and the last kept */
    uint32_t errors;
    int first_err, last_err;
    /* idle */
    uint64_t next_idle_us;
    int have_idle, idle_page;
    uint16_t idle_hb;
    /* attached */
    uint8_t tail, drop_prev;
    uint16_t pi_hb, app_hb;
    unsigned hb_polls;          /* completed polls since the last PI_HB write */
    int reset_prev;
    uint64_t next_check_us, hb_seen_us, last_check_us;   /* hb_seen_us: APP_HB last moved no earlier than this */
    int err_since_ok;           /* a link error since the last completed check (or the attach) */
    uint64_t err_first_us;      /* when the first of those errors happened */
    int last_op_err;            /* the latest link op failed (an error, not busy) */
    uint32_t dropped;
    char reason[48];
};

int mb_page_ok(int page)
{
    if (page < 0 || page >= 224) return 0;           /* 0xFF: nothing published */
    if (page == 32) return 0;                        /* AlpineNext doorbell */
    if (page >= 40 && page <= 43) return 0;          /* AlpineNext .xspi staging */
    if (page == 10 || page == 11 || page == 14) return 0;   /* ULA BRAM: the SRAM copy is not what the CPU sees */
    return 1;
}

static int header_ok(const uint8_t *h)
{
    return h[0] == SLNX_MAGIC0 && h[1] == SLNX_MAGIC1 && h[2] == SLNX_MAGIC2 && h[3] == SLNX_MAGIC3
        && h[SLNX_OFF_VERSION] == SLNX_VERSION;
}
static uint16_t hdr_hb(const uint8_t *h) { return (uint16_t)(h[SLNX_OFF_APP_HB] | h[SLNX_OFF_APP_HB + 1] << 8); }

mailbox_t *mb_open(link_t *l)
{
    mailbox_t *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->l = l; m->st = MB_IDLE; m->page = -1;
    return m;
}
void mb_close(mailbox_t *m) { free(m); }

mb_state_t  mb_state(const mailbox_t *m) { return m->st; }
int         mb_page(const mailbox_t *m) { return m->st == MB_ATTACHED ? m->page : -1; }
const char *mb_reason(const mailbox_t *m) { return m->reason; }
uint32_t    mb_z80_dropped(const mailbox_t *m) { return m->dropped; }
uint32_t    mb_link_errors(const mailbox_t *m, int *first, int *last)
{
    if (first) *first = m->first_err;
    if (last) *last = m->last_err;
    return m->errors;
}

void mb_detach(mailbox_t *m, const char *reason)
{
    snprintf(m->reason, sizeof m->reason, "%s", reason);
    m->st = MB_IDLE; m->page = -1;
    m->have_idle = 0;
    m->next_idle_us = m->last_now + MB_IDLE_US;
}

/* r: a link result. 0 ok; 1 busy or error: give up on this tick (errors are counted). */
static int bad(mailbox_t *m, int r)
{
    m->last_op_err = r < 0;
    if (r < 0) {
        if (!m->errors) m->first_err = r;
        m->last_err = r; m->errors++;
        if (!m->err_since_ok) { m->err_since_ok = 1; m->err_first_us = m->last_now; }
    }
    return r != 0;
}

static int idle_tick(mailbox_t *m, uint64_t now)
{
    if (now < m->next_idle_us) return 0;
    uint8_t page, h[SLNX_HDR_LEN];
    int r = link_nr_read(m->l, NR_MAILBOX, &page);
    if (bad(m, r)) { if (r < 0) m->next_idle_us = now + MB_IDLE_US; return 0; }   /* busy: try again next tick */
    if (!mb_page_ok(page)) { m->have_idle = 0; m->next_idle_us = now + MB_IDLE_US; return 0; }
    uint32_t phys = PIDBG_PAGE_PHYS(page);
    r = link_read(m->l, phys, h, sizeof h);
    if (bad(m, r)) { if (r < 0) m->next_idle_us = now + MB_IDLE_US; return 0; }
    if (!header_ok(h)) { m->have_idle = 0; m->next_idle_us = now + MB_IDLE_US; return 0; }
    uint16_t hb = hdr_hb(h);
    /* Every attach needs a live app: APP_HB must move between two looks MB_LIVE_US apart, because a header left
     * over from before (soft reset, NextZXOS welcome screen, an earlier attach) stays valid in SRAM. */
    int live = m->have_idle && m->idle_page == page && m->idle_hb != hb;
    if (!live) {
        m->have_idle = 1; m->idle_page = page; m->idle_hb = hb;
        m->next_idle_us = now + MB_LIVE_US;          /* look again soon: a live app moves APP_HB every 20 ms */
        return 0;
    }
    /* attach: STATUS for the had_reset baseline, then tail = head */
    uint8_t st, ring[3];
    if (bad(m, r = link_status(m->l, &st)) || bad(m, r = link_read(m->l, phys + SLNX_OFF_EV_HEAD, ring, 3)) ||
        bad(m, r = link_write(m->l, phys + SLNX_OFF_EV_TAIL, &ring[0], 1))) {
        if (r < 0) m->next_idle_us = now + MB_IDLE_US;
        return 0;                                    /* busy: the next tick tries again (the idle record stays) */
    }
    m->st = MB_ATTACHED; m->page = page; m->phys = phys;
    m->tail = ring[0]; m->drop_prev = ring[2]; m->dropped = 0; m->hb_polls = 0;
    m->reset_prev = (st & PIDBG_ST_HAD_RESET) != 0;
    m->app_hb = hb; m->hb_seen_us = now; m->last_check_us = now;
    m->next_check_us = now + MB_CHECK_US;
    m->err_since_ok = 0;
    m->have_idle = 0; m->reason[0] = 0;
    return 0;
}

/* Every MB_CHECK_US: 1 still attached (or busy/error: retried next tick), -1 detached. */
static int check(mailbox_t *m, uint64_t now)
{
    uint8_t st, h[SLNX_HDR_LEN];
    if (bad(m, link_status(m->l, &st)) || bad(m, link_read(m->l, m->phys, h, sizeof h))) return 1;
    m->next_check_us = now + MB_CHECK_US;
    m->err_since_ok = 0;
    int reset = (st & PIDBG_ST_HAD_RESET) != 0, was = m->reset_prev;
    m->reset_prev = reset;
    if (reset && !was) { mb_detach(m, "had_reset"); return -1; }
    if (!header_ok(h)) { mb_detach(m, "magic"); return -1; }
    uint16_t hb = hdr_hb(h);
    /* APP_HB moved since the previous check, so the app's last bump came after that check: time the timeout
     * from there (capped at one check interval back, in case busy delayed this check), so the detach comes at
     * most MB_HB_TIMEOUT_US after the last bump instead of up to MB_CHECK_US later. A paused CPU is not a
     * dead app: the timeout restarts now. */
    uint64_t prev = m->last_check_us;
    m->last_check_us = now;
    if (PIDBG_ST_BUSRQ(st) == PIDBG_BUSRQ_PAUSED) { m->app_hb = hb; m->hb_seen_us = now; }
    else if (hb != m->app_hb) {
        m->app_hb = hb;
        m->hb_seen_us = now - prev > MB_CHECK_US ? now - MB_CHECK_US : prev;
    }
    else if (now - m->hb_seen_us >= MB_HB_TIMEOUT_US) { mb_detach(m, "heartbeat"); return -1; }
    return 1;
}

static int attached_poll(mailbox_t *m, uint64_t now, mb_event_t *out, int max)
{
    uint8_t ring[3];                                 /* head, tail (ours), drop */
    if (bad(m, link_read(m->l, m->phys + SLNX_OFF_EV_HEAD, ring, 3))) return 0;
    m->dropped += (uint8_t)(ring[2] - m->drop_prev);
    m->drop_prev = ring[2];
    int n = (uint8_t)(ring[0] - m->tail);
    if (n > max) n = max;
    if (n > 0) {
        uint8_t buf[256 * 4];
        int first = 256 - m->tail < n ? 256 - m->tail : n;     /* entries before the wrap */
        if (bad(m, link_read(m->l, m->phys + SLNX_OFF_EVRING + m->tail * 4u, buf, (uint16_t)(first * 4)))) return 0;
        if (n > first &&
            bad(m, link_read(m->l, m->phys + SLNX_OFF_EVRING, buf + first * 4, (uint16_t)((n - first) * 4))))
            return 0;
        uint8_t tail = (uint8_t)(m->tail + n);
        if (bad(m, link_write(m->l, m->phys + SLNX_OFF_EV_TAIL, &tail, 1))) return 0;
        m->tail = tail;
        for (int i = 0; i < n; i++) {
            out[i].status = buf[i * 4]; out[i].data1 = buf[i * 4 + 1];
            out[i].data2 = buf[i * 4 + 2]; out[i].tick = buf[i * 4 + 3];
        }
    }
    if (++m->hb_polls >= MB_PI_HB_POLLS) {
        uint16_t hb = (uint16_t)(m->pi_hb + 1);
        uint8_t hbb[2] = { (uint8_t)hb, (uint8_t)(hb >> 8) };
        if (bad(m, link_write(m->l, m->phys + SLNX_OFF_PI_HB, hbb, 2))) return n;   /* due again next poll */
        m->pi_hb = hb; m->hb_polls = 0;
    }
    if (now >= m->next_check_us && check(m, now) < 0) return -1;
    return n;
}

static int attached_tick(mailbox_t *m, uint64_t now, mb_event_t *out, int max)
{
    int n = attached_poll(m, now, out, max);
    if (n < 0) return -1;
    /* Errors stop the checks, so the heartbeat timeout could never fire. Give up when errors have kept every
     * check from completing for MB_HB_TIMEOUT_US and the latest op failed too. Busy alone never detaches, and a
     * busy op after an error holds this off (see mailbox.h). */
    if (m->err_since_ok && m->last_op_err && now - m->err_first_us >= MB_HB_TIMEOUT_US) {
        mb_detach(m, "link"); return -1;
    }
    return n;
}

int mb_tick(mailbox_t *m, uint64_t now_us, mb_event_t *out, int max)
{
    m->last_now = now_us;
    if (m->st == MB_IDLE) return idle_tick(m, now_us);
    return attached_tick(m, now_us, out, max < 0 ? 0 : max);
}
