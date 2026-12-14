/* SPDX-License-Identifier: GPL-3.0-only */
/* esx_fake: see esx_fake.h. */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include "esx_fake.h"

#define MAX_ENT  600
#define MAX_FH   8
#define NAME_MAX 300
#define ESX_EBADF  13

typedef struct {
    uint8_t used, dir;
    char path[NAME_MAX];
    uint8_t *data;
    uint32_t len;
    uint32_t order;            /* when it was made: the listing order */
    uint16_t date, time;       /* FAT, as the listing gives them */
} ent_t;

typedef struct {
    uint8_t used, dir, write;
    int ent;                   /* a file */
    char folder[NAME_MAX];     /* a folder */
    uint32_t pos;              /* the byte, or the entry listed next */
} fh_t;

static ent_t ents[MAX_ENT];
static fh_t fhs[MAX_FH];
static uint32_t order_next, space = 1u << 30;
static uint8_t clock_on;
static uint16_t fail_n;
static uint8_t fail_err;
static uint16_t counts[256];
static uint16_t costs[256], clk_now;
static const void *ptrs[8];
static uint8_t ptr_next;
uint16_t esx_fake_calls;

uint16_t esx_host_ptr(const void *p)
{
    uint8_t i = ptr_next++ & 7;

    ptrs[i] = p;
    return (uint16_t)(0x4000 + i);
}

static void *deref(uint16_t t)
{
    return (void *)ptrs[(t - 0x4000) & 7];
}

static int eq(const char *a, const char *b)
{
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
        a++;
        b++;
    }
    return toupper((unsigned char)*a) == toupper((unsigned char)*b);
}

/* The card rule: the app writes only inside C:/NEXTBOX/ (and makes C:/NEXTBOX itself): any other path written,
 * renamed, removed or made stops the test */
static void inside(const char *path)
{
    static const char D[] = "C:/NEXTBOX";
    size_t i;

    for (i = 0; D[i]; i++)
        if (toupper((unsigned char)path[i]) != D[i])
            break;
    if (D[i] || (path[i] && path[i] != '/')) {
        fprintf(stderr, "esx_fake: a write outside C:/NEXTBOX/: \"%s\"\n", path);
        abort();
    }
}

static int find(const char *path)
{
    int i;

    for (i = 0; i < MAX_ENT; i++)
        if (ents[i].used && eq(ents[i].path, path))
            return i;
    return -1;
}

/* the folder of path (all before the last slash), "C:" for the root */
static void parent(const char *path, char *out)
{
    const char *s = strrchr(path, '/');
    size_t n = s ? (size_t)(s - path) : 0;

    memcpy(out, path, n);
    out[n] = 0;
}

static int folder_ok(const char *path)
{
    char p[NAME_MAX];
    int i;

    parent(path, p);
    if (eq(p, "C:"))
        return 1;
    i = find(p);
    return i >= 0 && ents[i].dir;
}

static uint32_t used_bytes(void)
{
    uint32_t n = 0;
    int i;

    for (i = 0; i < MAX_ENT; i++)
        if (ents[i].used && !ents[i].dir)
            n += ents[i].len;
    return n;
}

static int make(const char *path, uint8_t dir)
{
    int i;

    for (i = 0; i < MAX_ENT; i++)
        if (!ents[i].used)
            break;
    if (i == MAX_ENT)
        abort();
    memset(&ents[i], 0, sizeof ents[i]);
    ents[i].used = 1;
    ents[i].dir = dir;
    strncpy(ents[i].path, path, NAME_MAX - 1);
    ents[i].order = order_next++;
    return i;
}

void esx_fake_reset(void)
{
    int i;

    for (i = 0; i < MAX_ENT; i++) {
        free(ents[i].data);
        ents[i].data = 0;
        ents[i].used = 0;
    }
    memset(fhs, 0, sizeof fhs);
    memset(counts, 0, sizeof counts);
    memset(costs, 0, sizeof costs);
    order_next = 0;
    space = 1u << 30;
    clock_on = 0;
    fail_n = 0;
    esx_fake_calls = 0;
}

void esx_fake_mkdir(const char *path)
{
    if (find(path) < 0)
        make(path, 1);
}

void esx_fake_put(const char *path, const uint8_t *data, uint32_t len)
{
    int i = find(path);

    if (i < 0)
        i = make(path, 0);
    free(ents[i].data);
    ents[i].data = malloc(len ? len : 1);
    memcpy(ents[i].data, data, len);
    ents[i].len = len;
}

uint8_t esx_fake_get(const char *path, const uint8_t **data, uint32_t *len)
{
    int i = find(path);

    if (i < 0 || ents[i].dir)
        return 0;
    *data = ents[i].data;
    *len = ents[i].len;
    return 1;
}

uint8_t esx_fake_exists(const char *path)
{
    return find(path) >= 0;
}

void esx_fake_fail_at(uint16_t n, uint8_t err)
{
    fail_n = n ? (uint16_t)(esx_fake_calls + n) : 0;
    fail_err = err;
}

void esx_fake_date(const char *path, uint16_t date, uint16_t time)
{
    int i = find(path);

    if (i < 0)
        abort();
    ents[i].date = date;
    ents[i].time = time;
}

void esx_fake_clock(uint8_t on)
{
    clock_on = on;
}

void esx_fake_space(uint32_t bytes)
{
    space = bytes;
}

uint16_t esx_fake_count(uint8_t fn)
{
    return counts[fn];
}

uint8_t esx_fake_open_handles(void)
{
    uint8_t i, n = 0;

    for (i = 0; i < MAX_FH; i++)
        n += fhs[i].used;
    return n;
}

static int new_fh(void)
{
    int i;

    for (i = 0; i < MAX_FH; i++)
        if (!fhs[i].used) {
            memset(&fhs[i], 0, sizeof fhs[i]);
            fhs[i].used = 1;
            return i;
        }
    return -1;
}

static fh_t *get_fh(uint8_t h)
{
    if (h < 1 || h > MAX_FH || !fhs[h - 1].used)
        return 0;
    return &fhs[h - 1];
}

static uint8_t f_open(esx_regs_t *r)
{
    const char *name = deref(r->ix);
    uint8_t mode = (uint8_t)(r->bc >> 8);
    int e = find(name), h;

    if (mode & (ESX_MODE_WRITE | ESX_MODE_OPEN_CREAT | ESX_MODE_CREAT_NOEXIST))
        inside(name);

    if (e >= 0 && ents[e].dir)
        return 16;
    if (e < 0) {
        if (!(mode & (ESX_MODE_OPEN_CREAT | ESX_MODE_CREAT_NOEXIST)))
            return ESX_ENOENT;
        if (!folder_ok(name))
            return ESX_ENOENT;
        e = make(name, 0);
    } else if ((mode & ESX_MODE_CREAT_TRUNC) == ESX_MODE_CREAT_NOEXIST) {
        return ESX_EEXIST;
    } else if ((mode & ESX_MODE_CREAT_TRUNC) == ESX_MODE_CREAT_TRUNC) {
        ents[e].len = 0;
    }
    h = new_fh();
    if (h < 0)
        return 12;
    fhs[h].ent = e;
    fhs[h].write = (mode & ESX_MODE_WRITE) != 0;
    r->a = (uint8_t)(h + 1);
    return 0;
}

static uint8_t f_rw(esx_regs_t *r, uint8_t wr)
{
    fh_t *f = get_fh(r->a);
    ent_t *e;
    uint8_t *p = deref(r->ix);
    uint32_t n = r->bc, room;

    if (!f || f->dir)
        return ESX_EBADF;
    e = &ents[f->ent];
    if (wr) {
        if (!f->write)
            return 8;
        room = space > used_bytes() ? space - used_bytes() : 0;
        if (f->pos + n > e->len && f->pos + n - e->len > room)
            n = e->len + room > f->pos ? e->len + room - f->pos : 0;   /* full: a short write */
        if (f->pos + n > e->len) {
            e->data = realloc(e->data, f->pos + n);
            e->len = f->pos + n;
        }
        memcpy(e->data + f->pos, p, n);
    } else {
        if (f->pos >= e->len)
            n = 0;
        else if (f->pos + n > e->len)
            n = e->len - f->pos;
        memcpy(p, e->data + f->pos, n);
    }
    f->pos += n;
    r->bc = (uint16_t)n;
    return 0;
}

static uint8_t f_fstat(esx_regs_t *r)
{
    fh_t *f = get_fh(r->a);
    uint8_t *p = deref(r->ix);
    uint32_t len;

    if (!f || f->dir)
        return ESX_EBADF;
    len = ents[f->ent].len;
    memset(p, 0, 11);
    p[0] = 'C';
    p[2] = 0x20;
    p[7] = (uint8_t)len;
    p[8] = (uint8_t)(len >> 8);
    p[9] = (uint8_t)(len >> 16);
    p[10] = (uint8_t)(len >> 24);
    return 0;
}

static uint8_t f_opendir(esx_regs_t *r)
{
    const char *name = deref(r->ix);
    int e = find(name), h;

    if (e < 0 || !ents[e].dir)
        return ESX_ENOTDIR;        /* as NextZXOS answers on the KS3 for a folder that is not there (esx.h) */
    h = new_fh();
    if (h < 0)
        return 12;
    fhs[h].dir = 1;
    strncpy(fhs[h].folder, name, NAME_MAX - 1);
    r->a = (uint8_t)(h + 1);
    return 0;
}

/* The entries of the folder in the order made; "." and ".." first, as FAT lists them */
static uint8_t f_readdir(esx_regs_t *r)
{
    static int idx[MAX_ENT];
    fh_t *f = get_fh(r->a);
    uint8_t *p = deref(r->ix);
    char par[NAME_MAX];
    const char *name;
    uint32_t len = 0, k;
    uint16_t date = 0, time = 0;
    int i, n = 0, a, b, t;
    uint8_t attr = 0x10;

    if (!f || !f->dir)
        return ESX_EBADF;
    if (f->pos < 2) {
        name = f->pos ? ".." : ".";
    } else {
        for (i = 0; i < MAX_ENT; i++) {
            if (!ents[i].used)
                continue;
            parent(ents[i].path, par);
            if (eq(par, f->folder))
                idx[n++] = i;
        }
        for (a = 0; a < n; a++)
            for (b = a + 1; b < n; b++)
                if (ents[idx[b]].order < ents[idx[a]].order) {
                    t = idx[a];
                    idx[a] = idx[b];
                    idx[b] = t;
                }
        k = f->pos - 2;
        if (k >= (uint32_t)n) {
            r->a = 0;
            return 0;
        }
        name = strrchr(ents[idx[k]].path, '/') + 1;
        len = ents[idx[k]].len;
        date = ents[idx[k]].date;
        time = ents[idx[k]].time;
        attr = ents[idx[k]].dir ? 0x10 : 0x20;
    }
    p[0] = attr;
    i = (int)strlen(name);
    memcpy(p + 1, name, (size_t)i + 1);
    p += 1 + i + 1;
    p[0] = (uint8_t)time;
    p[1] = (uint8_t)(time >> 8);
    p[2] = (uint8_t)date;
    p[3] = (uint8_t)(date >> 8);
    p[4] = (uint8_t)len;
    p[5] = (uint8_t)(len >> 8);
    p[6] = (uint8_t)(len >> 16);
    p[7] = (uint8_t)(len >> 24);
    f->pos++;
    r->a = 1;
    return 0;
}

uint16_t esx_host_clk(void)
{
    return clk_now;
}

void esx_fake_cost(uint8_t fn, uint16_t ticks)
{
    costs[fn] = ticks;
}

void esx_fake_tick(uint16_t n)
{
    clk_now = (uint16_t)(clk_now + n);
}

uint8_t esx_call(uint8_t fn, esx_regs_t *r)
{
    int e;
    const char *name, *to;

    esx_fake_calls++;
    counts[fn]++;
    clk_now = (uint16_t)(clk_now + costs[fn]);
    if (fail_n && esx_fake_calls == fail_n) {
        fail_n = 0;
        return fail_err;
    }
    switch (fn) {
    case ESX_F_OPEN:
        return f_open(r);
    case ESX_F_CLOSE:
        if (!get_fh(r->a))
            return ESX_EBADF;
        fhs[r->a - 1].used = 0;
        return 0;
    case ESX_F_READ:
        return f_rw(r, 0);
    case ESX_F_WRITE:
        return f_rw(r, 1);
    case ESX_F_FSTAT:
        return f_fstat(r);
    case ESX_M_GETDATE:
        if (!clock_on)
            return 0xFF;           /* carry: no clock */
        r->bc = (uint16_t)((2026 - 1980) << 9 | 12 << 5 | 9);
        r->de = (uint16_t)(12 << 11);
        return 0;
    case ESX_F_OPENDIR:
        return f_opendir(r);
    case ESX_F_READDIR:
        return f_readdir(r);
    case ESX_F_MKDIR:
        name = deref(r->ix);
        inside(name);
        if (find(name) >= 0)
            return ESX_EEXIST;
        if (!folder_ok(name))
            return ESX_ENOENT;
        make(name, 1);
        return 0;
    case ESX_F_UNLINK:
        name = deref(r->ix);
        inside(name);
        e = find(name);
        if (e < 0 || ents[e].dir)
            return ESX_ENOENT;
        free(ents[e].data);
        ents[e].data = 0;
        ents[e].used = 0;
        return 0;
    case ESX_F_RENAME:
        name = deref(r->ix);
        to = deref(r->de);
        inside(name);
        inside(to);
        e = find(name);
        if (e < 0)
            return ESX_ENOENT;
        if (find(to) >= 0)
            return ESX_EEXIST;
        if (!folder_ok(to))
            return ESX_ENOENT;
        strncpy(ents[e].path, to, NAME_MAX - 1);
        return 0;
    default:
        return 2;
    }
}
