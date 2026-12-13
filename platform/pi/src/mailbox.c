/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../proto/nbnx.h"
#include "../../proto/crc32.h"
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
    char fwid[NBNX_FWID_LEN];   /* ours, NUL-padded (all zero: generic apps only) */
    char foreign[NBNX_FWID_LEN + 1];   /* the last refused FWID as text */
    uint8_t foreign_raw[NBNX_FWID_LEN];
    int foreign_page, foreign_new;     /* foreign_page -1: no refusal remembered */
    /* attached */
    uint8_t tail, drop_prev;
    uint8_t ctail;              /* command ring tail (ours) */
    uint8_t evh_seen, cmdh_seen;   /* the heads as last seen (re-read when they move) */
    mb_cmd_t cmd[MB_CMD_BUF];   /* read, not yet popped: ring buffer */
    unsigned cmd_r, cmd_n;
    uint32_t bad, cmds, state_writes;
    int reply_due;
    uint8_t reply_seq, reply_st;
    /* state block: cur is what the caller wants shown, sh what the page holds (sh_ok: known) */
    uint8_t cur[NBNX_STATE_MAX], sh[NBNX_STATE_MAX];
    uint16_t cur_len, sh_len;
    uint8_t cur_ver, sh_ver;
    int have_cur, dirty, sh_ok;
    uint8_t sseq;               /* STATE_SEQ: the last even value written (or found at the attach) */
    uint64_t state_due_us;
    uint16_t pi_hb, app_hb;
    unsigned hb_polls;          /* completed polls since the last PI_HB write */
    int reset_prev;
    uint64_t next_check_us, hb_seen_us, last_check_us;   /* hb_seen_us: APP_HB last moved no earlier than this */
    int err_since_ok;           /* a link error since the last completed check (or the attach) */
    uint64_t err_first_us;      /* when the first of those errors happened */
    int last_op_err;            /* the latest link op failed (an error, not busy) */
    uint32_t dropped;
    char reason[48];
    /* session and bulk */
    uint16_t last_session; int have_session, same_session;
    uint8_t bulk_page[2];       /* BULK0, BULK1 as read at the attach */
    uint32_t slot_writes;
    struct slot {
        uint8_t img[NBNX_BULK_SLOT - NBNX_BULK_HDR];
        uint16_t len, pos;
        uint8_t ver, seq, odd;  /* seq: the last even value (or the page's); odd: the value of the write going on */
        int have, seq_known;
        enum { SL_IDLE, SL_READ, SL_ODD, SL_DATA, SL_VL, SL_EVEN } stage;
    } slot[NBNX_BULK_SLOTS];
    /* file area */
    uint8_t fpage[NBNX_FILE_PAGES];     /* FILE0..FILE2 as read at the attach */
    uint8_t dev;                        /* FLAGS has DEV, as of the attach */
    uint8_t fbusy;                      /* FLAGS has FBUSY, as of the last header check */
    struct {                            /* put */
        uint8_t img[NBNX_FILE_MAX];
        uint16_t len, pos;
        uint8_t kind, seq, odd;
        uint32_t crc;
        int done;
        enum { FP_IDLE, FP_READ, FP_ODD, FP_DATA, FP_FIELDS, FP_EVEN } stage;
    } fput;
    struct {                            /* take */
        uint8_t img[NBNX_FILE_MAX];
        uint8_t fields[9];              /* F_SEQ, WHO, KIND, LEN(2), CRC(4) as first read */
        uint16_t len, pos;
        uint8_t kind;
        uint32_t crc;
        int res;
        enum { FT_IDLE, FT_HDR, FT_DATA, FT_RECHECK } stage;
    } ftake;
};

int mb_page_ok(int page)
{
    if (page < 0 || page >= 224) return 0;           /* 0xFF: nothing published */
    if (page == 32) return 0;                        /* AlpineNext doorbell */
    if (page >= 40 && page <= 43) return 0;          /* AlpineNext .xspi staging */
    if (page == 10 || page == 11 || page == 14) return 0;   /* ULA BRAM: the SRAM copy is not what the CPU sees */
    return 1;
}

static int magic_ok(const uint8_t *h)
{
    return h[0] == NBNX_MAGIC0 && h[1] == NBNX_MAGIC1 && h[2] == NBNX_MAGIC2 && h[3] == NBNX_MAGIC3;
}
/* The odd seq for a write on top of s: s + 1 or s + 2, whichever is odd; never one whose even partner would be 0. */
static uint8_t next_odd(uint8_t s)
{
    uint8_t o = (uint8_t)(s + 1);
    if (!(o & 1)) o = (uint8_t)(o + 1);
    return o == 0xFF ? 1 : o;
}

static int header_ok(const uint8_t *h) { return magic_ok(h) && h[NBNX_OFF_VERSION] == NBNX_VERSION; }
static int fwid_ok(const mailbox_t *m, const uint8_t *h)
{
    static const uint8_t zero[NBNX_FWID_LEN];
    return !memcmp(h + NBNX_OFF_FWID, zero, NBNX_FWID_LEN) || !memcmp(h + NBNX_OFF_FWID, m->fwid, NBNX_FWID_LEN);
}
static uint16_t hdr_hb(const uint8_t *h) { return (uint16_t)(h[NBNX_OFF_APP_HB] | h[NBNX_OFF_APP_HB + 1] << 8); }

mailbox_t *mb_open(link_t *l, const char *fwid)
{
    mailbox_t *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->l = l; m->st = MB_IDLE; m->page = -1; m->foreign_page = -1;
    for (int i = 0; fwid && i < NBNX_FWID_LEN && fwid[i]; i++) m->fwid[i] = fwid[i];
    return m;
}
void mb_close(mailbox_t *m) { free(m); }

mb_state_t  mb_state(const mailbox_t *m) { return m->st; }
int         mb_page(const mailbox_t *m) { return m->st == MB_ATTACHED ? m->page : -1; }
int         mb_dev(const mailbox_t *m) { return m->dev; }
const char *mb_reason(const mailbox_t *m) { return m->reason; }
uint32_t    mb_z80_dropped(const mailbox_t *m) { return m->dropped; }
uint32_t    mb_bad(const mailbox_t *m) { return m->bad; }
uint32_t    mb_cmds(const mailbox_t *m) { return m->cmds; }
uint32_t    mb_state_writes(const mailbox_t *m) { return m->state_writes; }
const char *mb_foreign(const mailbox_t *m) { return m->foreign; }
int         mb_foreign_new(mailbox_t *m) { int r = m->foreign_new; m->foreign_new = 0; return r; }
int         mb_foreign_page(const mailbox_t *m) { return m->foreign_page; }
uint32_t    mb_link_errors(const mailbox_t *m, int *first, int *last)
{
    if (first) *first = m->first_err;
    if (last) *last = m->last_err;
    return m->errors;
}

int mb_commands(mailbox_t *m, mb_cmd_t *out, int max)
{
    int n = 0;
    while (n < max && m->cmd_n) {
        out[n++] = m->cmd[m->cmd_r];
        m->cmd_r = (m->cmd_r + 1) % MB_CMD_BUF; m->cmd_n--;
    }
    return n;
}

void mb_reply(mailbox_t *m, uint8_t seq, uint8_t status)
{
    m->reply_seq = seq; m->reply_st = status; m->reply_due = 1;
}

void mb_put_state(mailbox_t *m, const uint8_t *buf, uint16_t len, uint8_t ver)
{
    if (len > NBNX_STATE_MAX) len = NBNX_STATE_MAX;
    memcpy(m->cur, buf, len);
    m->cur_len = len; m->cur_ver = ver;
    m->have_cur = 1; m->dirty = 1;
}

void mb_put_slot(mailbox_t *m, uint8_t k, const uint8_t *buf, uint16_t len, uint8_t ver)
{
    if (k >= NBNX_BULK_SLOTS) return;
    struct slot *s = &m->slot[k];
    if (len > sizeof s->img) len = sizeof s->img;
    memcpy(s->img, buf, len);
    s->len = len; s->ver = ver; s->have = 1; s->pos = 0;
    if (s->stage == SL_DATA || s->stage == SL_VL || s->stage == SL_EVEN) s->stage = SL_ODD;   /* seq stays odd */
    else if (s->stage == SL_IDLE) {
        if (s->seq_known) { s->odd = next_odd(s->seq); s->stage = SL_ODD; }
        else s->stage = SL_READ;
    }
}
uint32_t mb_slot_writes(const mailbox_t *m) { return m->slot_writes; }
int      mb_same_session(const mailbox_t *m) { return m->same_session; }

/* The pages the first len bytes of an image lie in must all be usable. */
static int file_pages_ok(const mailbox_t *m, unsigned len)
{
    for (unsigned i = 0; i * NBNX_FILE_PAGE < len; i++)
        if (!mb_page_ok(m->fpage[i])) return 0;
    return 1;
}

int mb_file_put(mailbox_t *m, const uint8_t *img, uint16_t len, uint8_t kind)
{
    if (len > NBNX_FILE_MAX) len = NBNX_FILE_MAX;
    m->fput.done = 0;
    if (m->st != MB_ATTACHED || !file_pages_ok(m, len)) { m->fput.stage = FP_IDLE; return 0; }
    memcpy(m->fput.img, img, len);
    m->fput.len = len; m->fput.kind = kind; m->fput.pos = 0;
    m->fput.crc = crc32_final(crc32_update(CRC32_INIT, m->fput.img, len));
    if (m->fput.stage == FP_DATA || m->fput.stage == FP_FIELDS || m->fput.stage == FP_EVEN) m->fput.stage = FP_ODD;   /* seq stays odd */
    else if (m->fput.stage == FP_IDLE) m->fput.stage = FP_READ;   /* F_SEQ is shared with the Next: read it again */
    return 1;
}
int mb_file_put_done(const mailbox_t *m) { return m->fput.done; }

void mb_file_take(mailbox_t *m)
{
    m->ftake.res = m->st == MB_ATTACHED ? 0 : -1;
    m->ftake.stage = m->st == MB_ATTACHED ? FT_HDR : FT_IDLE;
}
int mb_file_taken(mailbox_t *m, const uint8_t **img, uint16_t *len, uint8_t *kind)
{
    if (m->ftake.res == 1) {
        if (img) *img = m->ftake.img;
        if (len) *len = m->ftake.len;
        if (kind) *kind = m->ftake.kind;
    }
    return m->ftake.res;
}

void mb_detach(mailbox_t *m, const char *reason)
{
    snprintf(m->reason, sizeof m->reason, "%s", reason);
    m->st = MB_IDLE; m->page = -1;
    m->fput.stage = FP_IDLE; m->fput.done = 0;
    if (m->ftake.stage != FT_IDLE) { m->ftake.stage = FT_IDLE; m->ftake.res = -1; }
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

/* A page with the magic but the wrong version or a foreign firmware id: never attached, never written. */
static void refuse(mailbox_t *m, int page, const uint8_t *h)
{
    if (h[NBNX_OFF_VERSION] != NBNX_VERSION) { snprintf(m->reason, sizeof m->reason, "version"); return; }
    snprintf(m->reason, sizeof m->reason, "firmware");
    const uint8_t *f = h + NBNX_OFF_FWID;
    int i;
    for (i = 0; i < NBNX_FWID_LEN && f[i]; i++) m->foreign[i] = f[i] >= 0x20 && f[i] < 0x7F ? (char)f[i] : '?';
    m->foreign[i] = 0;
    if (m->foreign_page != page || memcmp(m->foreign_raw, f, NBNX_FWID_LEN)) {
        m->foreign_page = page; memcpy(m->foreign_raw, f, NBNX_FWID_LEN);
        m->foreign_new = 1;
    }
}

static int idle_tick(mailbox_t *m, uint64_t now)
{
    if (now < m->next_idle_us) return 0;
    uint8_t page, h[NBNX_HDR_LEN];
    int r = link_nr_read(m->l, NR_MAILBOX, &page);
    if (bad(m, r)) { if (r < 0) m->next_idle_us = now + MB_IDLE_US; return 0; }   /* busy: try again next tick */
    if (!mb_page_ok(page)) { m->have_idle = 0; m->next_idle_us = now + MB_IDLE_US; return 0; }
    uint32_t phys = PIDBG_PAGE_PHYS(page);
    r = link_read(m->l, phys, h, sizeof h);
    if (bad(m, r)) { if (r < 0) m->next_idle_us = now + MB_IDLE_US; return 0; }
    if (!header_ok(h) || !fwid_ok(m, h)) {
        if (magic_ok(h)) refuse(m, page, h);
        m->have_idle = 0; m->next_idle_us = now + MB_IDLE_US; return 0;
    }
    uint16_t hb = hdr_hb(h);
    /* Every attach needs a live app: APP_HB must move between two looks MB_LIVE_US apart, because a header left
     * over from before (soft reset, NextZXOS welcome screen, an earlier attach) stays valid in SRAM. */
    int live = m->have_idle && m->idle_page == page && m->idle_hb != hb;
    if (!live) {
        m->have_idle = 1; m->idle_page = page; m->idle_hb = hb;
        m->next_idle_us = now + MB_LIVE_US;          /* look again soon: a live app moves APP_HB every 20 ms */
        return 0;
    }
    /* attach: STATUS for the had_reset baseline, the ring indexes and STATE_SEQ, the newest dropped command's
     * seq if any, then EV_TAIL = EV_HEAD and last CMD_TAIL = CMD_HEAD (with the DROPPED reply): when that write
     * has gone through, the attach is done. Busy or an error on the way: the next tick does it all again. */
    uint8_t st, ab[11], *ring = ab + 6, sseq, cw[3], fp[NBNX_FILE_PAGES];   /* ab: SESSION(2), BULK0, BULK1, TICK(2), then the ring:
                                                           EV_HEAD, EV_TAIL, EV_DROP, CMD_HEAD, CMD_TAIL */
    if (bad(m, r = link_status(m->l, &st)) || bad(m, r = link_read(m->l, phys + NBNX_OFF_SESSION, ab, 11)) ||
        bad(m, r = link_read(m->l, phys + NBNX_OFF_STATE_SEQ, &sseq, 1)) ||
        bad(m, r = link_read(m->l, phys + NBNX_OFF_FILE0, fp, NBNX_FILE_PAGES))) goto retry;
    uint16_t session = (uint16_t)(ab[0] | ab[1] << 8);
    int same = session != 0 && m->have_session && session == m->last_session;
    uint8_t ch = ring[3] & (NBNX_CMD_N - 1);
    int dropped = !same && ch != (ring[4] & (NBNX_CMD_N - 1));
    cw[0] = ch; cw[1] = NBNX_RS_DROPPED;
    if (dropped && bad(m, r = link_read(m->l, phys + NBNX_OFF_CMDRING + ((ch - 1u) & (NBNX_CMD_N - 1)) * NBNX_CMD_LEN,
                                        &cw[2], 1))) goto retry;
    if (bad(m, r = link_write(m->l, phys + NBNX_OFF_EV_TAIL, &ring[0], 1)) ||
        (!same && (dropped || ring[4] != ch) &&
         bad(m, r = link_write(m->l, phys + NBNX_OFF_CMD_TAIL, cw, dropped ? 3 : 1))))
        goto retry;
    m->st = MB_ATTACHED; m->page = page; m->phys = phys;
    m->tail = ring[0]; m->drop_prev = ring[2]; m->dropped = 0; m->hb_polls = 0;
    m->ctail = same ? (uint8_t)(ring[4] & (NBNX_CMD_N - 1)) : ch; m->evh_seen = ring[0]; m->cmdh_seen = ring[3];
    if (!same) m->cmd_r = m->cmd_n = 0;             /* same session: commands already taken from the ring stay */
    m->bad = m->cmds = m->state_writes = 0; m->reply_due = 0;
    m->sseq = sseq & 0xFE; m->sh_ok = 0; m->dirty = m->have_cur; m->state_due_us = now;
    m->foreign_page = -1;
    m->last_session = session; m->have_session = 1; m->same_session = same;
    m->bulk_page[0] = ab[2]; m->bulk_page[1] = ab[3]; m->slot_writes = 0;
    for (int k = 0; k < NBNX_BULK_SLOTS; k++) {     /* every slot put is written again, from the page's seq */
        struct slot *sl = &m->slot[k];
        sl->seq_known = 0; sl->pos = 0;
        sl->stage = sl->have ? SL_READ : SL_IDLE;
    }
    memcpy(m->fpage, fp, sizeof fp);
    m->fput.stage = FP_IDLE; m->fput.done = 0;
    m->ftake.stage = FT_IDLE;
    m->fbusy = h[NBNX_OFF_FLAGS] & NBNX_FLAG_FBUSY;
    m->dev = (h[NBNX_OFF_FLAGS] & NBNX_FLAG_DEV) != 0;
    m->reset_prev = (st & PIDBG_ST_HAD_RESET) != 0;
    m->app_hb = hb; m->hb_seen_us = now; m->last_check_us = now;
    m->next_check_us = now + MB_CHECK_US;
    m->err_since_ok = 0;
    m->have_idle = 0; m->reason[0] = 0;
    return 0;
retry:
    if (r < 0) m->next_idle_us = now + MB_IDLE_US;
    return 0;                                    /* busy: the next tick tries again (the idle record stays) */
}

/* Every MB_CHECK_US: 1 still attached (or busy/error: retried next tick), -1 detached. */
static int check(mailbox_t *m, uint64_t now)
{
    uint8_t st, h[NBNX_HDR_LEN];
    if (bad(m, link_status(m->l, &st)) || bad(m, link_read(m->l, m->phys, h, sizeof h))) return 1;
    m->next_check_us = now + MB_CHECK_US;
    m->err_since_ok = 0;
    int reset = (st & PIDBG_ST_HAD_RESET) != 0, was = m->reset_prev;
    m->reset_prev = reset;
    if (reset && !was) { mb_detach(m, "had_reset"); return -1; }
    if (!header_ok(h)) { mb_detach(m, "magic"); return -1; }
    uint16_t hb = hdr_hb(h);
    uint8_t was_busy = m->fbusy;
    m->fbusy = h[NBNX_OFF_FLAGS] & NBNX_FLAG_FBUSY;
    if (was_busy && !m->fbusy) m->hb_seen_us = now;   /* out of a file call: the normal timeout to move APP_HB, from now */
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
    else if (now - m->hb_seen_us >= (m->fbusy ? MB_FBUSY_TIMEOUT_US : MB_HB_TIMEOUT_US)) { mb_detach(m, "heartbeat"); return -1; }
    return 1;
}

/* A key event: NBNX_EV_ON, NBNX_EV_OFF or NBNX_EV_CTL | track 0..3. Its data bytes are the app's: data1 bit 7 can
 * be a key number and data2 can be a flags byte. */
static int ev_ok(const uint8_t *e)
{
    uint8_t k = e[0] & 0xF0, t = e[0] & 0x0F;
    return (k == NBNX_EV_ON || k == NBNX_EV_OFF || k == NBNX_EV_CTL) && t < 4;
}
static int cmd_ok(const uint8_t *e)
{
    uint8_t sum = NBNX_CMD_SUM_SEED;
    for (int i = 0; i < NBNX_CMD_LEN - 1; i++) sum = (uint8_t)(sum + e[i]);
    return sum == e[NBNX_CMD_LEN - 1];
}

/* Read n entries of size sz from a ring of cap entries at off, starting at index from (two reads if it wraps). */
static int ring_read(mailbox_t *m, uint32_t off, unsigned sz, unsigned cap, unsigned from, unsigned n, uint8_t *buf)
{
    unsigned first = cap - from < n ? cap - from : n;   /* entries before the wrap */
    if (bad(m, link_read(m->l, m->phys + off + from * sz, buf, (uint16_t)(first * sz)))) return 1;
    if (n > first && bad(m, link_read(m->l, m->phys + off, buf + first * sz, (uint16_t)((n - first) * sz)))) return 1;
    return 0;
}

/* The state block, when due: 0 done or nothing to do, 1 busy or error (retried on the next tick). */
static int state_write(mailbox_t *m, uint64_t now)
{
    if (!m->dirty || now < m->state_due_us) return 0;
    unsigned len = m->cur_len, first = 0, last = len;   /* the data span to write: [first, last) */
    if (m->sh_ok) {
        first = len; last = 0;
        for (unsigned i = 0; i < len; i++)
            if (i >= m->sh_len || m->cur[i] != m->sh[i]) { if (first == len) first = i; last = i + 1; }
        if (first == len) first = last = 0;
        if (last == 0 && len == m->sh_len && m->cur_ver == m->sh_ver) { m->dirty = 0; return 0; }   /* the same */
    }
    uint8_t hdr[4] = { (uint8_t)(m->sseq + 1), (uint8_t)len, (uint8_t)(len >> 8), m->cur_ver };   /* SEQ odd first */
    uint8_t even = (uint8_t)(m->sseq + 2);
    if (bad(m, link_write(m->l, m->phys + NBNX_OFF_STATE_SEQ, hdr, 4))) return 1;
    m->sh_ok = 0;                                /* the page is part-written until SEQ is even again */
    if (last > first &&
        bad(m, link_write(m->l, m->phys + NBNX_OFF_STATE + first, m->cur + first, (uint16_t)(last - first)))) return 1;
    if (bad(m, link_write(m->l, m->phys + NBNX_OFF_STATE_SEQ, &even, 1))) return 1;
    m->sseq = even;
    memcpy(m->sh, m->cur, len);
    m->sh_len = (uint16_t)len; m->sh_ver = m->cur_ver; m->sh_ok = 1;
    m->dirty = 0; m->state_writes++;
    m->state_due_us = now + MB_STATE_US;
    return 0;
}

/* The Pi-clock time of a key: the event tick against the Z80 tick low byte read in the same poll. */
static uint64_t age_us(uint64_t now, uint8_t tick_lo, uint8_t ev_tick)
{
    uint64_t age = (uint64_t)(uint8_t)(tick_lo - ev_tick) * 1000u;
    return now > age ? now - age : 0;
}

/* One bulk transaction for the lowest slot with work left: 0 done or nothing to do, 1 busy or error. */
static int slot_step(mailbox_t *m)
{
    for (int k = 0; k < NBNX_BULK_SLOTS; k++) {
        struct slot *s = &m->slot[k];
        uint8_t page = m->bulk_page[k >> 2];
        if (s->stage == SL_IDLE || !mb_page_ok(page)) continue;
        uint32_t base = PIDBG_PAGE_PHYS(page) + (uint32_t)(k & 3) * NBNX_BULK_SLOT;
        switch (s->stage) {
        case SL_READ: {
            uint8_t v;
            if (bad(m, link_read(m->l, base + NBNX_SLOT_SEQ, &v, 1))) return 1;
            s->seq = v; s->seq_known = 1; s->odd = next_odd(v); s->stage = SL_ODD;
            return 2;
        }
        case SL_ODD:
            if (bad(m, link_write(m->l, base + NBNX_SLOT_SEQ, &s->odd, 1))) return 1;
            s->pos = 0; s->stage = s->len ? SL_DATA : SL_VL;
            return 2;
        case SL_DATA: {
            unsigned n = s->len - s->pos;
            if (n > NBNX_BULK_CHUNK) n = NBNX_BULK_CHUNK;
            if (bad(m, link_write(m->l, base + NBNX_BULK_HDR + s->pos, s->img + s->pos, (uint16_t)n))) return 1;
            s->pos = (uint16_t)(s->pos + n);
            if (s->pos >= s->len) s->stage = SL_VL;
            return 2;
        }
        case SL_VL: {
            uint8_t vl[3] = { s->ver, (uint8_t)s->len, (uint8_t)(s->len >> 8) };
            if (bad(m, link_write(m->l, base + NBNX_SLOT_VER, vl, 3))) return 1;
            s->stage = SL_EVEN;
            return 2;
        }
        case SL_EVEN: {
            uint8_t even = (uint8_t)(s->odd + 1);
            if (bad(m, link_write(m->l, base + NBNX_SLOT_SEQ, &even, 1))) return 1;
            s->seq = even; s->stage = SL_IDLE; m->slot_writes++;
            return 2;
        }
        default: return 0;
        }
    }
    return 0;
}

/* The file area's page and offset of image byte pos, and how many bytes (at most a chunk) fit before the page ends. */
static uint32_t file_addr(const mailbox_t *m, unsigned pos, unsigned left, unsigned *n)
{
    unsigned in_page = NBNX_FILE_PAGE - pos % NBNX_FILE_PAGE;
    *n = left < NBNX_FILE_CHUNK ? left : NBNX_FILE_CHUNK;
    if (*n > in_page) *n = in_page;
    return PIDBG_PAGE_PHYS(m->fpage[pos / NBNX_FILE_PAGE]) + pos % NBNX_FILE_PAGE;
}

/* One file transaction (a put, else a take): 0 nothing to do, 1 busy or error, 2 one transaction done. */
static int file_step(mailbox_t *m)
{
    uint32_t base = m->phys;
    if (m->fput.stage != FP_IDLE) {
        switch (m->fput.stage) {
        case FP_READ: {
            uint8_t v;
            if (bad(m, link_read(m->l, base + NBNX_OFF_F_SEQ, &v, 1))) return 1;
            m->fput.seq = v; m->fput.odd = next_odd(v); m->fput.stage = FP_ODD;
            return 2;
        }
        case FP_ODD:
            if (bad(m, link_write(m->l, base + NBNX_OFF_F_SEQ, &m->fput.odd, 1))) return 1;
            m->fput.pos = 0; m->fput.stage = m->fput.len ? FP_DATA : FP_FIELDS;
            return 2;
        case FP_DATA: {
            unsigned n;
            uint32_t a = file_addr(m, m->fput.pos, (unsigned)(m->fput.len - m->fput.pos), &n);
            if (bad(m, link_write(m->l, a, m->fput.img + m->fput.pos, (uint16_t)n))) return 1;
            m->fput.pos = (uint16_t)(m->fput.pos + n);
            if (m->fput.pos >= m->fput.len) m->fput.stage = FP_FIELDS;
            return 2;
        }
        case FP_FIELDS: {
            uint8_t f[8] = { NBNX_FW_PI, m->fput.kind, (uint8_t)m->fput.len, (uint8_t)(m->fput.len >> 8),
                             (uint8_t)m->fput.crc, (uint8_t)(m->fput.crc >> 8), (uint8_t)(m->fput.crc >> 16),
                             (uint8_t)(m->fput.crc >> 24) };
            if (bad(m, link_write(m->l, base + NBNX_OFF_F_WHO, f, sizeof f))) return 1;
            m->fput.stage = FP_EVEN;
            return 2;
        }
        case FP_EVEN: {
            uint8_t even = (uint8_t)(m->fput.odd + 1);
            if (bad(m, link_write(m->l, base + NBNX_OFF_F_SEQ, &even, 1))) return 1;
            m->fput.seq = even; m->fput.stage = FP_IDLE; m->fput.done = 1;
            return 2;
        }
        default: return 0;
        }
    }
    switch (m->ftake.stage) {
    case FT_HDR: {
        uint8_t *f = m->ftake.fields;
        if (bad(m, link_read(m->l, base + NBNX_OFF_F_SEQ, f, 9))) return 1;
        unsigned len = f[3] | f[4] << 8;
        if (f[1] != NBNX_FW_NEXT || (f[0] & 1) || len > NBNX_FILE_MAX || !file_pages_ok(m, len)) {
            m->ftake.res = -1; m->ftake.stage = FT_IDLE;
            return 2;
        }
        m->ftake.len = (uint16_t)len; m->ftake.kind = f[2];
        m->ftake.crc = (uint32_t)f[5] | (uint32_t)f[6] << 8 | (uint32_t)f[7] << 16 | (uint32_t)f[8] << 24;
        m->ftake.pos = 0; m->ftake.stage = len ? FT_DATA : FT_RECHECK;
        return 2;
    }
    case FT_DATA: {
        unsigned n;
        uint32_t a = file_addr(m, m->ftake.pos, (unsigned)(m->ftake.len - m->ftake.pos), &n);
        if (bad(m, link_read(m->l, a, m->ftake.img + m->ftake.pos, (uint16_t)n))) return 1;
        m->ftake.pos = (uint16_t)(m->ftake.pos + n);
        if (m->ftake.pos >= m->ftake.len) m->ftake.stage = FT_RECHECK;
        return 2;
    }
    case FT_RECHECK: {
        uint8_t f[9];
        if (bad(m, link_read(m->l, base + NBNX_OFF_F_SEQ, f, 9))) return 1;
        m->ftake.stage = FT_IDLE;
        m->ftake.res = !memcmp(f, m->ftake.fields, 9) &&
            crc32_final(crc32_update(CRC32_INIT, m->ftake.img, m->ftake.len)) == m->ftake.crc ? 1 : -1;
        return 2;
    }
    default: return 0;
    }
}

static int attached_poll(mailbox_t *m, uint64_t now, mb_event_t *out, int max)
{
    uint8_t rb[7], *ring = rb + 2;               /* TICK(2), EV_HEAD, EV_TAIL (ours), EV_DROP, CMD_HEAD, CMD_TAIL (ours) */
    if (bad(m, link_read(m->l, m->phys + NBNX_OFF_TICK, rb, 7))) return 0;
    m->dropped += (uint8_t)(ring[2] - m->drop_prev);
    m->drop_prev = ring[2];
    if (ring[0] != m->evh_seen || ring[3] != m->cmdh_seen) {
        /* A head moved: read it again, so a byte caught mid-write is never trusted. */
        uint8_t again[4];
        if (bad(m, link_read(m->l, m->phys + NBNX_OFF_EV_HEAD, again, 4))) return 0;
        if (again[0] != ring[0] || again[3] != ring[3]) return 0;
        m->evh_seen = ring[0]; m->cmdh_seen = ring[3];
    }
    int n = (uint8_t)(ring[0] - m->tail);
    if (n > max) n = max;
    unsigned free_ = MB_CMD_BUF - m->cmd_n;
    unsigned nc = ((unsigned)ring[3] - m->ctail) & (NBNX_CMD_N - 1);
    if (nc > free_) nc = free_;
    uint8_t buf[256 * 4], cbuf[NBNX_CMD_N * NBNX_CMD_LEN];
    if (n > 0 && ring_read(m, NBNX_OFF_EVRING, 4, 256, m->tail, (unsigned)n, buf)) return 0;
    if (nc > 0 && ring_read(m, NBNX_OFF_CMDRING, NBNX_CMD_LEN, NBNX_CMD_N, m->ctail, nc, cbuf)) return 0;
    /* Hand out (and count) only what a tail write has gone through for: busy then loses and repeats nothing. */
    int nev = 0;
    if (n > 0) {
        uint8_t tail = (uint8_t)(m->tail + n);
        if (bad(m, link_write(m->l, m->phys + NBNX_OFF_EV_TAIL, &tail, 1))) return 0;
        m->tail = tail;
        for (int i = 0; i < n; i++) {
            const uint8_t *e = buf + i * 4;
            if (!ev_ok(e)) { m->bad++; continue; }
            out[nev].status = e[0]; out[nev].data1 = e[1]; out[nev].data2 = e[2]; out[nev].tick = e[3];
            out[nev].key_us = age_us(now, rb[0], e[3]);
            nev++;
        }
    }
    if (nc > 0) {
        uint8_t ctail = (uint8_t)((m->ctail + nc) & (NBNX_CMD_N - 1));
        if (bad(m, link_write(m->l, m->phys + NBNX_OFF_CMD_TAIL, &ctail, 1))) return nev;
        m->ctail = ctail;
        for (unsigned i = 0; i < nc; i++) {
            const uint8_t *e = cbuf + i * NBNX_CMD_LEN;
            if (!cmd_ok(e)) { m->bad++; mb_reply(m, e[0], NBNX_RS_BADSUM); continue; }
            memcpy(m->cmd[(m->cmd_r + m->cmd_n) % MB_CMD_BUF].b, e, NBNX_CMD_LEN);
            m->cmd_n++; m->cmds++;
        }
    }
    if (m->reply_due) {
        uint8_t rp[2] = { m->reply_st, m->reply_seq };   /* REPLY_ST, then REPLY_SEQ */
        if (bad(m, link_write(m->l, m->phys + NBNX_OFF_REPLY_ST, rp, 2))) return nev;
        m->reply_due = 0;
    }
    if (state_write(m, now)) return nev;
    if (++m->hb_polls >= MB_PI_HB_POLLS) {
        uint16_t hb = (uint16_t)(m->pi_hb + 1);
        uint8_t hbb[2] = { (uint8_t)hb, (uint8_t)(hb >> 8) };
        if (bad(m, link_write(m->l, m->phys + NBNX_OFF_PI_HB, hbb, 2))) return nev;   /* due again next poll */
        m->pi_hb = hb; m->hb_polls = 0;
    }
    int st = slot_step(m);
    if (st == 1 || (st == 0 && file_step(m) == 1)) return nev;
    if (now >= m->next_check_us && check(m, now) < 0) return -1;
    return nev;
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
