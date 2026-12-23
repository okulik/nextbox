/* SPDX-License-Identifier: GPL-3.0-only */
/* The song (.nxb) and settings images (sloop_files.h, spec 10.5). Never compiled alone: sloop_core.c includes it after
 * sloop_edit.c, at its end, so it reaches project.c's proj_capture, proj_import, proj_ok and proj_slot[], the
 * arranger's arrangement and arr_valid, seq.c's live_sec and live_req, core_project_apply and fnv1a. Called on the
 * audio thread with the transport stopped (the engine's file job refuses a make or a take while playing). */
#include "sloop_files.h"
#include "crc32.h"

/* SLOOP's user presets: upreset.c's host part (UP_HOST), the two banks in RAM, as its tests/upreset_test.c keeps them.
 * (On the FM-1 they live in its flash; the Pi keeps them in the settings image.) */
#define UP_HOST 1
#include "sloopfw/src/upreset.c"

/* SLOOP 2.7's favourites, ported from ui.c:812 (ui.c is UI code, not built headless): up to 16 entries, a factory
 * sound's BANK index or FAV_USER | a user slot, FAV_NONE empty, in the order they were added */
#define FAV_N 16u
#define FAV_NONE 0xFFFFu
#define FAV_USER 0x8000u
static uint16_t fav[FAV_N] = {FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE,
                              FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE};

/* The images hold SLOOP's structures as they lie in memory, as SLOOP stores them in its flash (little-endian: the
 * core asserts it). The asserts fail the build if SLOOP changes one. */
_Static_assert(sizeof(project_t) == NXB_PROJ_LEN, "LOOP, SECx: project_t (FUN6) is 3,816 bytes");
_Static_assert(sizeof(arr_config_t) == NXB_SONG_LEN, "SONG: arr_config_t is 36 bytes");
_Static_assert(sizeof(up_bank_t) == NXC_UPB_LEN && UP_SLOTS == 2u * UP_PER_BANK, "UPB0, UPB1: two up_bank_t");
_Static_assert(sizeof fav == NXC_FAVS_LEN, "FAVS: 16 x u16");
_Static_assert(NXB_MAX == 8 + NXB_HDR_LEN + 8 + NXB_SONG_LEN + 5 * (8 + NXB_PROJ_LEN) + 8 + 4, "NXB_MAX");
_Static_assert(NXC_LEN == 8 + NXB_HDR_LEN + 2 * (8 + NXC_UPB_LEN) + 8 + NXC_FAVS_LEN + 8 + NXC_HOME_LEN, "NXC_LEN");

static const char SEC_TAG[4][5] = {"SECA", "SECB", "SECC", "SECD"};

static uint32_t f_rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void f_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t f_chunk(uint8_t *b, const char *tag, const void *data, uint32_t n)   /* the bytes written */
{
    memcpy(b, tag, 4);
    f_wr32(b + 4, n);
    memcpy(b + 8, data, n);
    return 8 + n;
}
static uint32_t f_header(uint8_t *b, const char *tag, uint8_t mask)   /* NXB1 / NXC1 */
{
    uint8_t h[NXB_HDR_LEN];
    memset(h, 0, sizeof h);
    h[0] = 1;                                           /* fmt */
    h[1] = mask;
    h[2] = (uint8_t)(SLA_VERSION & 0xFF);
    h[3] = (uint8_t)(SLA_VERSION >> 8);
    memcpy(h + 4, "fm1", 3);                            /* fwid, NUL-padded to 8; then 4 zero bytes */
    return f_chunk(b, tag, h, sizeof h);
}
/* the header of an image: NXB_OK, NXB_BAD (not tag first, 16 long), NXB_NEWER (fmt > 1) */
static int f_check_header(const uint8_t *b, uint32_t len, const char *tag)
{
    if (len < 8 + NXB_HDR_LEN || memcmp(b, tag, 4) || f_rd32(b + 4) != NXB_HDR_LEN) return NXB_BAD;
    if (b[8] > 1) return NXB_NEWER;
    return b[8] == 1 ? NXB_OK : NXB_BAD;
}

/* ------------------------------------------------------------------------------------------------- song --- */
static project_t f_proj[5];                             /* nxb_make's loop; nxb_take's sections 0..3 and loop (4) */

static uint8_t f_mask(void)                             /* the used sections (project.c project_used) */
{
    uint8_t m = 0;
    for (uint32_t s = 0; s < 4u; s++)
        if (proj_ok(&proj_slot[s])) m |= (uint8_t)(1u << s);
    return m;
}

uint16_t nxb_make(uint8_t *buf, uint16_t max)
{
    uint8_t mask = f_mask(), crc[4];
    uint32_t n = 8 + NXB_HDR_LEN + 8 + NXB_SONG_LEN + 8 + NXB_PROJ_LEN + 8 + 4, off, s;
    for (s = 0; s < 4u; s++)
        if ((mask >> s) & 1u) n += 8 + NXB_PROJ_LEN;
    if (n > max) return 0;
    off = f_header(buf, "NXB1", mask);
    off += f_chunk(buf + off, "SONG", &arrangement, sizeof arrangement);
    proj_capture(&f_proj[4]);                           /* the working loop, as section_store captures it */
    off += f_chunk(buf + off, "LOOP", &f_proj[4], sizeof f_proj[4]);
    for (s = 0; s < 4u; s++)
        if ((mask >> s) & 1u) off += f_chunk(buf + off, SEC_TAG[s], &proj_slot[s], sizeof proj_slot[s]);
    f_wr32(crc, crc32_final(crc32_update(CRC32_INIT, buf, (uint16_t)off)));
    off += f_chunk(buf + off, "CRC ", crc, 4);
    return (uint16_t)off;
}

/* 1 when the order is the one SLOOP boots with (arr_defaults): its count, its loop flag and the entries up to the
 * count (section and bars); the entries past the count are not compared */
static int nxb_default_order(const arr_config_t *c)
{
    arr_config_t d;
    arr_defaults(&d);
    if (c->count != d.count || c->loop != d.loop) return 0;
    for (uint32_t i = 0; i < d.count; i++)
        if (c->entry[i].scene != d.entry[i].scene || c->entry[i].bars != d.entry[i].bars) return 0;
    return 1;
}

int nxb_take(const uint8_t *buf, uint16_t len)
{
    const uint8_t *song = 0, *loop = 0, *sec[4] = {0, 0, 0, 0};
    uint32_t loop_n = 0, sec_n[4] = {0, 0, 0, 0}, off, s;
    arr_config_t order;
    int rc = f_check_header(buf, len, "NXB1");
    uint8_t mask;
    if (rc != NXB_OK) return rc;
    mask = buf[9];
    if (mask & 0xF0u) return NXB_BAD;
    for (off = 8 + NXB_HDR_LEN;;) {                     /* the chunks, up to CRC , which must end the image */
        const uint8_t *tag = buf + off;
        uint32_t n, at = off + 8;
        if (off + 8 > len) return NXB_BAD;
        n = f_rd32(buf + off + 4);
        if (n > len - at) return NXB_BAD;               /* past the end */
        if (!memcmp(tag, "CRC ", 4)) {
            if (n != 4 || at + 4 != len) return NXB_BAD;
            if (f_rd32(buf + at) != crc32_final(crc32_update(CRC32_INIT, buf, (uint16_t)off))) return NXB_BAD;
            break;
        }
        if (!memcmp(tag, "SONG", 4)) {
            if (song || n != NXB_SONG_LEN) return NXB_BAD;
            song = buf + at;
        } else if (!memcmp(tag, "LOOP", 4)) {
            if (loop) return NXB_BAD;
            loop = buf + at;
            loop_n = n;
        } else if (!memcmp(tag, "SEC", 3) && tag[3] >= 'A' && tag[3] <= 'D') {
            s = (uint32_t)(tag[3] - 'A');
            if (sec[s]) return NXB_BAD;
            sec[s] = buf + at;
            sec_n[s] = n;
        }                                               /* (any other tag: skipped) */
        off = at + n;
    }
    if (!song || !loop) return NXB_BAD;
    memcpy(&order, song, sizeof order);
    if (!arr_valid(&order, 15u)) return NXB_BAD;        /* as project.c settings_restore checks a song order */
    if (!proj_import(&f_proj[4], loop, (int)loop_n)) return NXB_BAD;
    for (s = 0; s < 4u; s++) {
        if ((sec[s] != 0) != ((mask >> s) & 1u)) return NXB_BAD;
        if (sec[s] && !proj_import(&f_proj[s], sec[s], (int)sec_n[s])) return NXB_BAD;
    }
    /* all checked: now the song */
    core_project_apply(&f_proj[4]);                     /* project.c project_apply: the transport stops */
    for (s = 0; s < 4u; s++) {
        if (sec[s]) proj_slot[s] = f_proj[s];
        else memset(&proj_slot[s], 0, sizeof proj_slot[s]);   /* as project_erase leaves a section */
    }
    arrangement = order;
    /* song mode: an order of its own that plays (SONG REC armed: loop mode, as SLOOP never has both) */
    arrangement_enabled = (uint8_t)(!srec && arr_valid(&arrangement, arrangement_ready()) &&
                                    !nxb_default_order(&arrangement));
    live_sec = -1;                                      /* no section played yet (project_erase: -1) */
    live_req = -1;
    return NXB_OK;
}

static uint8_t f_img[NXB_MAX];
uint32_t nxb_song_digest(void)
{
    uint16_t n = nxb_make(f_img, sizeof f_img);
    uint32_t h = fnv1a(2166136261u, f_img, 10);         /* NXB1's tag, length, fmt and mask; then past appver */
    return fnv1a(h, f_img + 12, (size_t)n - 12u - 12u); /* up to CRC  (it covers appver) */
}

const uint8_t *core_section_bytes(uint32_t s) { return (const uint8_t *)&proj_slot[s & 3u]; }

/* --------------------------------------------------------------------------------------------- settings --- */
uint16_t cfg_make(uint8_t *buf, uint16_t max)
{
    uint32_t off, b;
    if (max < NXC_LEN) return 0;
    off = f_header(buf, "NXC1", 0);
    for (b = 0; b < 2u; b++) {
        up_bank_t bk = up_bank[b];
        bk.magic = UP_BANK_MAGIC;                       /* (a bank never written: an empty one, as up_put stages it) */
        bk.rsize = sizeof(up_rec_t);
        bk.nslot = UP_PER_BANK;
        off += f_chunk(buf + off, b ? "UPB1" : "UPB0", &bk, sizeof bk);
    }
    off += f_chunk(buf + off, "FAVS", fav, sizeof fav);
    {
        const uint8_t home[NXC_HOME_LEN] = {ed_theme, flt_reso, ed_step_adv_off, ed_drum_preview, ed_vol};
        off += f_chunk(buf + off, "HOME", home, sizeof home);
    }
    return (uint16_t)off;
}

int cfg_take(const uint8_t *buf, uint16_t len)
{
    const uint8_t *bank[2] = {0, 0}, *favs = 0, *home = 0;
    uint32_t bank_n[2] = {0, 0}, favs_n = 0, home_n = 0, off, b;
    int rc = f_check_header(buf, len, "NXC1");
    if (rc != NXB_OK) return rc;
    for (off = 8 + NXB_HDR_LEN; off < len;) {           /* OPTS, NAME, CRC  (the Next's) and any other: skipped */
        const uint8_t *tag = buf + off;
        uint32_t n, at = off + 8;
        if (off + 8 > len) return NXB_BAD;
        n = f_rd32(buf + off + 4);
        if (n > len - at) return NXB_BAD;
        if (!memcmp(tag, "UPB0", 4) || !memcmp(tag, "UPB1", 4)) {
            b = tag[3] == '1';
            if (bank[b]) return NXB_BAD;
            bank[b] = buf + at;
            bank_n[b] = n;
        } else if (!memcmp(tag, "FAVS", 4)) {
            if (favs) return NXB_BAD;
            favs = buf + at;
            favs_n = n;
        } else if (!memcmp(tag, "HOME", 4)) {
            if (home) return NXB_BAD;
            home = buf + at;
            home_n = n;
        }
        off = at + n;
    }
    for (b = 0; b < 2u; b++) {                          /* upreset.c up_bank_check: not a bank of this layout, empty */
        memset(&up_bank[b], 0, sizeof up_bank[b]);
        if (bank[b] && bank_n[b] == sizeof up_bank[b]) memcpy(&up_bank[b], bank[b], sizeof up_bank[b]);
        up_bank_check(b, bank[b] ? (int)bank_n[b] : -1);
    }
    if (favs && favs_n == sizeof fav) memcpy(fav, favs, sizeof fav);
    else for (b = 0; b < FAV_N; b++) fav[b] = FAV_NONE;
    if (home_n != NXC_HOME_LEN && home_n != NXC_HOME_OLD)
        home = 0;                                       /* HOME's settings, each in its range, else its default */
    ed_theme = home && home[0] <= 4u ? home[0] : 4u;
    flt_reso = home && home[1] <= 10u ? home[1] : 0u;
    ed_step_adv_off = home && home[2] <= 1u ? home[2] : 0u;
    ed_drum_preview = home && home[3] <= 1u ? home[3] : 0u;
    ed_vol = home && home_n == NXC_HOME_LEN && home[4] <= 100u ? home[4] : 100u;
    vol_apply();
    return NXB_OK;
}

void cfg_clear(void)
{
    memset(up_bank, 0, sizeof up_bank);
    for (uint32_t i = 0; i < FAV_N; i++) fav[i] = FAV_NONE;
}

/* ------------------------------------------------------------------------------- user sounds, favourites --- */
static void f_slot_label(char *b, uint32_t k)            /* ported from upreset.c up_slot_label: "U07" */
{
    b[0] = 'U';
    b[1] = (char)('0' + (k + 1u) / 10u);
    b[2] = (char)('0' + (k + 1u) % 10u);
    b[3] = 0;
}
/* ported from upreset.c up_store (its name 0: the engine's name and the slot number), and up_put, which stages the
 * bank (its copy, or an empty one) and writes it: here the RAM bank itself (UP_HOST), no flash */
int core_user_store(uint32_t k)
{
    up_rec_t r;
    up_bank_t *bk;
    uint32_t i;
    char b[16], l[4];
    if (k >= UP_SLOTS || is_drum(TSEL)) return 1;
    memset(&r, 0, sizeof r);
    r.used = UP_USED;
    r.ver = UP_VER;
    r.engine = TSEL->eng_req;
    r.np = P_COUNT;
    str_cpy(b, ENGINES[TSEL->eng_req % NENGINES]->name, 9);
    f_slot_label(l, k);
    str_cpy(b + str_len(b), " ", 2);
    str_cpy(b + str_len(b), l + 1, 3);
    for (i = 0; i < 12u && b[i]; i++)
        r.name[i] = b[i];
    for (i = 0; i < P_COUNT; i++)
        r.p[i] = TSEL->p[i];
    up_pat_from(&r, TSEL->step);
    bk = &up_bank[k / UP_PER_BANK];
    if (!up_bank_ok(bk, sizeof *bk)) memset(bk, 0, sizeof *bk);
    bk->magic = UP_BANK_MAGIC;
    bk->rsize = sizeof(up_rec_t);
    bk->nslot = UP_PER_BANK;
    bk->r[k % UP_PER_BANK] = r;
    return 0;
}
int core_user_used(uint32_t k) { return up_used(k); }

/* ported from ui.c:856 fav_toggle, the entry given (fav_key, which finds the selected track's, is UI code) */
int core_fav_toggle(uint32_t key, int add)
{
    uint32_t i;
    if (key == FAV_NONE) return 3;
    for (i = 0; i < FAV_N && fav[i] != key; i++)
        ;
    if (add) {
        if (i < FAV_N) return 1;                        /* FAV: ALREADY */
        for (i = 0; i < FAV_N && fav[i] != FAV_NONE; i++)
            ;
        if (i == FAV_N) return 2;                       /* FAVS FULL (16) */
        fav[i] = (uint16_t)key;
        return 0;
    }
    if (i == FAV_N) return 3;
    for (; i + 1u < FAV_N; i++)                         /* (the order kept) */
        fav[i] = fav[i + 1u];
    fav[FAV_N - 1u] = FAV_NONE;
    return 0;
}
uint16_t core_fav(uint32_t i) { return i < FAV_N ? fav[i] : (uint16_t)FAV_NONE; }

/* ported from ui.c:24 user_of: the user slot track k's sound came from, UP_SLOTS none */
uint32_t core_user_of(uint32_t k)
{
    const track_t *t = &trk[k % NTRK];
    return t->user && up_used(t->user - 1u) ? t->user - 1u : UP_SLOTS;
}

/* ported from upreset.c:179 up_desc, :184 up_arp_of and :200 up_values (outside its UP_HOST part) */
static const param_desc_t *f_up_desc(uint32_t e, uint32_t i)
{
    return i >= P_E0 ? &ENGINES[e]->edit[i - P_E0] : &TP[i];
}
static int f_up_arp_of(uint32_t k, int16_t *a)          /* its arp, MODE .. ORDER, as up_values: 1 = no preset */
{
    const up_rec_t *r;
    uint32_t i, nc;
    if (!up_used(k)) return 1;
    r = up_rec(k);
    nc = r->np - 8u;
    for (i = 0; i < 8u; i++) {
        uint32_t id = P_AMODE + i;
        const param_desc_t *d = f_up_desc(r->engine, id);
        a[i] = (int16_t)clamp(id < nc ? r->p[id] : d->def, d->min, d->max);
    }
    return 0;
}
static void f_up_values(const up_rec_t *r, int16_t *v)  /* mapped and clamped for its engine */
{
    int16_t def[P_COUNT];
    uint32_t i;
    for (i = 0; i < P_COUNT; i++) def[i] = f_up_desc(r->engine, i)->def;
    up_params(r, v, def);
    for (i = 0; i < P_COUNT; i++)
        v[i] = (int16_t)clamp(v[i], f_up_desc(r->engine, i)->min, f_up_desc(r->engine, i)->max);
}

/* ported from ui.c:607 arp_is_sounds (2.7.1): the arp that runs is the one the sound brought (a factory preset or a
 * user sound), so the next sound replaces it */
static int f_arp_is_sounds(const track_t *t)
{
    int16_t a[8];
    uint32_t i, k = core_user_of((uint32_t)(t - trk));
    if (k < UP_SLOTS) {
        if (f_up_arp_of(k, a)) return 0;
    } else {
        const engine_t *e = ENGINES[t->engine % NENGINES];
        const preset_t *pr;
        if (t->user || !e->npresets) return 0;
        pr = &e->presets[t->preset % e->npresets];
        for (i = 0; i < 8u; i++) a[i] = (int16_t)(i < 4u && pr->arp[i] ? pr->arp[i] - 1 : TP[P_AMODE + i].def);
    }
    for (i = 0; i < 8u; i++)
        if (t->p[P_AMODE + i] != a[i]) return 0;
    return 1;
}

/* ported from upreset.c:292 up_load_to (up_load: the selected track): the engine and every parameter but the mix and
 * pattern ones (param_kept: core_param_kept, sloop_core.c), an arp the user runs kept (2.7), KBD HOLD the track's.
 * sync_reload and ui.force are the FM-1 editor's and screen's. 0, or 1 (an empty slot, the drum track). */
int core_user_load(uint32_t k)
{
    track_t *t = TSEL;
    const up_rec_t *r;
    int16_t v[P_COUNT];
    uint32_t i;
    int keep_arp;
    if (!up_used(k) || is_drum(t)) return 1;
    keep_arp = t->p[P_AMODE] && !f_arp_is_sounds(t);
    r = up_rec(k);
    f_up_values(r, v);
    for (i = 0; i < P_COUNT; i++)
        if (core_param_kept(i) || (keep_arp && i >= P_AMODE && i <= P_AORDER) ||
            (i == P_AHOLD && !t->p[P_AMODE] && t->p[P_AHOLD]))
            v[i] = t->p[i];
    if (!v[P_AMODE] && !t->p[P_AMODE])
        v[P_AHOLD] = t->p[P_AHOLD];
    sound_change(t);
    if (keep_arp)
        arp_keep_req |= (uint8_t)(1u << trk_index(t));
    panic_req |= (uint8_t)(1u << trk_index(t));
    fm1_irq_off();
    t->eng_req = r->engine;
    for (i = 0; i < P_COUNT; i++) t->p[i] = v[i];
    t->preset = 0;
    fm1_irq_on();
    fm6_track_loaded(t);
    t->user = (uint8_t)(k + 1u);
    return 0;
}

/* ported from upreset.c:220 up_put with no record (the USER page ERASE): the slot empty, the tracks loaded from it no
 * longer its (their sound stays); the RAM bank (UP_HOST), no flash. 0, or 1 (k > 31) */
int core_user_erase(uint32_t k)
{
    up_bank_t *bk;
    uint32_t i;
    if (k >= UP_SLOTS) return 1;
    bk = &up_bank[k / UP_PER_BANK];
    if (!up_bank_ok(bk, sizeof *bk)) memset(bk, 0, sizeof *bk);
    bk->magic = UP_BANK_MAGIC;
    bk->rsize = sizeof(up_rec_t);
    bk->nslot = UP_PER_BANK;
    memset(&bk->r[k % UP_PER_BANK], 0, sizeof(up_rec_t));
    for (i = 0; i < NTRK; i++)
        if (trk[i].user == k + 1u) trk[i].user = 0;
    return 0;
}
