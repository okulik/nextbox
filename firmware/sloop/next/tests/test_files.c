/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of files.c (the file job, spec 10.5, 10.15, 10.18) on a fake card (esx_fake.c) with a fake Pi: the
 * command ring (cr_send, cr_done) and the file area (fa_*) are doubles here, and the Pi answers the SLC_FILE and
 * SLC_TOOL commands through app_view (MAKING then MADE with its image in the area; TAKING then TAKEN with the
 * image it read). A frame is the Pi, then files_frame, then the key main gives back (files_held). */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "t.h"
#include "esx_fake.h"
#include "farea.h"
#include "crc32.h"
#include "../files.h"
#include "../model.h"
#include "../applink.h"
#include "../cards.h"
#include "../open.h"
#include "../fname.h"
#include "../../proto/sloop_cmd.h"
#include "../../../../platform/proto/nbnx.h"

/* What main.c, the mailbox and the platform own on the Next */
sl_view_t app_view;
al_t app_link;
uint8_t app_screen;
uint8_t app_page = 0x40;
char app_fname[33];
char app_msg[SLS_MSG_LEN + 1];
uint8_t app_again;
uint16_t app_frames;
uint8_t app_list_page = 70;
uint8_t mb_file[NBNX_FILE_PAGES] = { 1, 2, 3 };
volatile uint8_t files_host_ctl[NBNX_HDR_LEN + 16];
uint8_t files_host_list[NBNX_FILE_PAGE];

#define HOME  "C:/NEXTBOX"
#define DIR   HOME "/SONGS"
#define SONG1 DIR "/SONG-001.nxb"
#define CFG   HOME "/SETTINGS.CFG"
#define TMP   DIR "/~SAVING.TMP"
#define TMPC  HOME "/~SETTING.TMP"
#define OLD   HOME "/SLOOP"           /* the folder of before: never read, written, listed or removed */
#define CTL   files_host_ctl

/* ---- the file area (farea.h), over files_host_ctl ---- */

static uint8_t area[NBNX_FILE_PAGES][NBNX_FILE_PAGE];
static uint8_t area_cur;

void fa_map(uint8_t i)
{
    area_cur = i;
}

uint8_t *fa_ptr(uint16_t off)
{
    fa_map((uint8_t)(off >> 13));
    return &area[area_cur][off & (NBNX_FILE_PAGE - 1)];
}

void fa_begin(void)
{
    CTL[NBNX_OFF_F_SEQ] |= 1;
    CTL[NBNX_OFF_F_WHO] = NBNX_FW_NONE;
}

static void fields(uint16_t len, uint32_t crc, uint8_t kind, uint8_t who)
{
    CTL[NBNX_OFF_F_LEN] = (uint8_t)len;
    CTL[NBNX_OFF_F_LEN + 1] = (uint8_t)(len >> 8);
    CTL[NBNX_OFF_F_CRC] = (uint8_t)crc;
    CTL[NBNX_OFF_F_CRC + 1] = (uint8_t)(crc >> 8);
    CTL[NBNX_OFF_F_CRC + 2] = (uint8_t)(crc >> 16);
    CTL[NBNX_OFF_F_CRC + 3] = (uint8_t)(crc >> 24);
    CTL[NBNX_OFF_F_KIND] = kind;
    CTL[NBNX_OFF_F_WHO] = who;
}

static void seq_even(void)
{
    uint8_t s = (uint8_t)((CTL[NBNX_OFF_F_SEQ] + 1) & 0xFE);

    CTL[NBNX_OFF_F_SEQ] = s ? s : 2;
}

static int n_fa_end;

void fa_end(uint16_t len, uint32_t crc, uint8_t kind)
{
    fields(len, crc, kind, NBNX_FW_NEXT);
    seq_even();
    n_fa_end++;
}

uint8_t fa_ready(uint16_t *len, uint32_t *crc, uint8_t *kind)
{
    uint8_t s = CTL[NBNX_OFF_F_SEQ];

    if (s == 0 || (s & 1) || CTL[NBNX_OFF_F_WHO] != NBNX_FW_PI)
        return 0;
    *len = (uint16_t)(CTL[NBNX_OFF_F_LEN] | CTL[NBNX_OFF_F_LEN + 1] << 8);
    *crc = (uint32_t)CTL[NBNX_OFF_F_CRC] | (uint32_t)CTL[NBNX_OFF_F_CRC + 1] << 8 |
           (uint32_t)CTL[NBNX_OFF_F_CRC + 2] << 16 | (uint32_t)CTL[NBNX_OFF_F_CRC + 3] << 24;
    *kind = CTL[NBNX_OFF_F_KIND];
    return 1;
}

static void area_put(const uint8_t *p, uint16_t n)
{
    uint16_t i;

    for (i = 0; i < n; i++)
        *fa_ptr(i) = p[i];
}

static void area_get(uint8_t *p, uint16_t n)
{
    uint16_t i;

    for (i = 0; i < n; i++)
        p[i] = *fa_ptr(i);
}

/* ---- the Pi ---- */

#define SONG_LEN 9000             /* across the first page boundary */
#define CFGI_LEN 6240
static uint8_t pi_song[SONG_LEN], pi_cfg[CFGI_LEN];
static uint8_t ops[256], args[256][5];
static int n_ops;
static uint8_t seq_sent, seq_acked;
static uint8_t pi_cmd = 0xFF, pi_arg, pi_phase;   /* the file job the Pi runs */
static uint8_t pi_take_res;                       /* SLF_R_* of the next take */
static uint8_t pi_dead;                           /* the Pi takes the commands but never answers them */
static uint8_t pi_cfg_bad;                        /* the Pi answers a settings make with SLF_R_NOROOM */
static uint8_t ring_full_a0, ring_full_n;         /* the ring refuses the next ring_full_n SLC_FILE ring_full_a0 */
static uint8_t taken[NBNX_FILE_MAX];
static uint16_t taken_len;
static uint8_t taken_kind;
static int n_taken;

uint8_t cr_send(uint8_t op, const uint8_t *a5)
{
    if (ring_full_n && op == SLC_FILE && a5[0] == ring_full_a0) {
        ring_full_n--;
        return 0;
    }
    ops[n_ops & 255] = op;
    memcpy(args[n_ops & 255], a5, 5);
    n_ops++;
    seq_sent = (uint8_t)(seq_sent + 1);
    if (!seq_sent)
        seq_sent = 1;
    if (pi_dead)
        return seq_sent;
    seq_acked = seq_sent;
    if (op == SLC_FILE) {
        switch (a5[0]) {
        case SLF_MAKE_SONG:
        case SLF_MAKE_CFG:
            if (app_view.song & SLS_G_FRESH)       /* a fresh engine has nothing to save: refused */
                break;
            /* fall through */
        case SLF_TAKE_SONG:
        case SLF_TAKE_CFG:
            pi_cmd = a5[0];
            pi_phase = 0;
            break;
        case SLF_SAVED:
            app_view.chg_saved = (uint16_t)(a5[1] | a5[2] << 8);
            break;
        case SLF_CFG_SAVED:
            app_view.cfg_saved = (uint16_t)(a5[1] | a5[2] << 8);
            break;
        }
    } else if (op == SLC_TOOL && a5[0] == SLT_NEWSONG) {
        app_view.chg++;
        app_view.song &= (uint8_t)~SLS_G_FRESH;
    }
    (void)pi_arg;
    return seq_sent;
}

uint8_t cr_done(uint8_t seq, uint8_t *status)
{
    *status = 0;
    return (uint8_t)(seq_acked - seq) < 128;
}

static int count_op(uint8_t op, uint8_t a0)
{
    int i, n = 0;

    for (i = 0; i < n_ops && i < 256; i++)
        if (ops[i] == op && args[i][0] == a0)
            n++;
    return n;
}

/* the index of the first command op a0, -1 none */
static int first_op(uint8_t op, uint8_t a0)
{
    int i;

    for (i = 0; i < n_ops && i < 256; i++)
        if (ops[i] == op && args[i][0] == a0)
            return i;
    return -1;
}

static void pi_step(void)
{
    uint8_t kind;
    uint16_t len;
    uint32_t crc;

    if (pi_cmd == 0xFF)
        return;
    kind = (pi_cmd == SLF_MAKE_SONG || pi_cmd == SLF_TAKE_SONG) ? SLF_K_SONG : SLF_K_CFG;
    if (pi_phase == 0) {
        app_view.job = (pi_cmd == SLF_MAKE_SONG || pi_cmd == SLF_MAKE_CFG) ? SLS_J_MAKING : SLS_J_TAKING;
        app_view.job_kind = kind;
        pi_phase = 1;
        return;
    }
    if (pi_cmd == SLF_MAKE_SONG || pi_cmd == SLF_MAKE_CFG) {
        len = kind == SLF_K_SONG ? SONG_LEN : CFGI_LEN;
        CTL[NBNX_OFF_F_SEQ] |= 1;
        area_put(kind == SLF_K_SONG ? pi_song : pi_cfg, len);
        fields(len, crc32_final(crc32_update(CRC32_INIT, kind == SLF_K_SONG ? pi_song : pi_cfg, len)), kind,
               NBNX_FW_PI);
        seq_even();
        app_view.job = SLS_J_MADE;
        app_view.job_res = kind == SLF_K_CFG && pi_cfg_bad ? SLF_R_NOROOM : SLF_R_OK;
        app_view.job_chg = kind == SLF_K_SONG ? app_view.chg : app_view.cfg_chg;
    } else {
        len = (uint16_t)(CTL[NBNX_OFF_F_LEN] | CTL[NBNX_OFF_F_LEN + 1] << 8);
        crc = (uint32_t)CTL[NBNX_OFF_F_CRC] | (uint32_t)CTL[NBNX_OFF_F_CRC + 1] << 8 |
              (uint32_t)CTL[NBNX_OFF_F_CRC + 2] << 16 | (uint32_t)CTL[NBNX_OFF_F_CRC + 3] << 24;
        area_get(taken, len);
        taken_len = len;
        taken_kind = CTL[NBNX_OFF_F_KIND];
        n_taken++;
        app_view.job = SLS_J_TAKEN;
        app_view.job_res = pi_take_res;
        if ((CTL[NBNX_OFF_F_SEQ] & 1) || CTL[NBNX_OFF_F_WHO] != NBNX_FW_NEXT || taken_kind != kind ||
            crc32_final(crc32_update(CRC32_INIT, taken, len)) != crc)
            app_view.job_res = SLF_R_BAD;
        if (app_view.job_res == SLF_R_OK) {
            if (kind == SLF_K_SONG)
                app_view.chg_saved = ++app_view.chg;
            else {
                app_view.cfg_saved = ++app_view.cfg_chg;
                memcpy(pi_cfg, taken, CFGI_LEN);   /* the sounds of the card are those of the Pi now */
            }
            app_view.song &= (uint8_t)~SLS_G_FRESH;
        }
    }
    pi_cmd = 0xFF;
}

/* ---- the frames ---- */

static act_t replayed[8];
static int n_replayed;

/* The Pi as sloop_edit.c: a fresh engine stops being fresh at its first counted change (song or settings), not
 * only at a take; the counters when it turned fresh */
static uint8_t was_fresh;
static uint16_t fresh_chg, fresh_cfg;

static void frame(void)
{
    uint8_t f = (app_view.song & SLS_G_FRESH) != 0;

    if (f && !was_fresh) {
        fresh_chg = app_view.chg;
        fresh_cfg = app_view.cfg_chg;
    } else if (f && (app_view.chg != fresh_chg || app_view.cfg_chg != fresh_cfg)) {
        app_view.song &= (uint8_t)~SLS_G_FRESH;
    }
    was_fresh = (app_view.song & SLS_G_FRESH) != 0;
    app_frames++;
    pi_step();
    files_frame();
    if (files_held.k != ACT_NONE) {
        if (n_replayed < 8)
            replayed[n_replayed] = files_held;
        n_replayed++;
        files_held.k = ACT_NONE;
    }
    app_link.attached = 0;
}

static void run(int n)
{
    while (n--)
        frame();
}

/* The corner shows s (files_cnr holds tiles: ASCII - 32, zeros after) */
static int cnr_is(const char *s)
{
    int i;

    for (i = 0; i < 6; i++)
        if ((uint8_t)files_cnr[i] != (*s ? (uint8_t)(*s++ - 32) : 0))
            return 0;
    return 1;
}

static int said(const char *m)
{
    int r = files_say && strcmp(app_msg, m) == 0;

    files_say = 0;
    return r;
}

/* ---- the card ---- */

static uint8_t old_song[700];

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* The last 12 bytes of an n-byte image: its CRC chunk, as nxb_make ends a song (the CRC of all before the chunk) */
static void seal(uint8_t *b, uint32_t n)
{
    memcpy(b + n - 12, "CRC ", 4);
    put32(b + n - 8, 4);
    put32(b + n - 4, crc32_final(crc32_update(CRC32_INIT, b, (uint16_t)(n - 12))));
}

/* SETTINGS.CFG as the Next writes it: the Pi image, OPTS, NAME, CRC */
static uint32_t make_cfg(uint8_t *b, uint8_t opts, const char *name)
{
    uint32_t n = CFGI_LEN, k = (uint32_t)strlen(name);

    memcpy(b, pi_cfg, CFGI_LEN);
    memcpy(b + n, "OPTS", 4);
    put32(b + n + 4, 1);
    b[n + 8] = opts;
    n += 9;
    memcpy(b + n, "NAME", 4);
    put32(b + n + 4, k);
    memcpy(b + n + 8, name, k);
    n += 8 + k;
    memcpy(b + n, "CRC ", 4);
    put32(b + n + 4, 4);
    put32(b + n + 8, crc32_final(crc32_update(CRC32_INIT, b, (uint16_t)n)));
    return n + 12;
}

static void card_cfg(uint8_t opts, const char *name)
{
    static uint8_t b[8000];

    esx_fake_put(CFG, b, make_cfg(b, opts, name));
}

static uint8_t same(const char *path, const uint8_t *p, uint32_t n)
{
    const uint8_t *d;
    uint32_t len;

    return esx_fake_get(path, &d, &len) && len == n && memcmp(d, p, n) == 0;
}

/* The listing index of name in the folder (F_READDIR calls before it), through the fake itself */
static uint16_t dirpos_of(const char *name)
{
    esx_regs_t r;
    uint8_t buf[300] = { 0 }, h;
    uint16_t i = 0, calls = esx_fake_calls;

    r.a = ESX_DRIVE_DEFAULT;
    r.ix = esx_host_ptr(DIR);
    r.bc = ESX_DIR_LFN << 8;
    esx_call(ESX_F_OPENDIR, &r);
    h = r.a;
    for (;;) {
        r.a = h;
        r.ix = esx_host_ptr(buf);
        esx_call(ESX_F_READDIR, &r);
        if (!r.a || strcmp((char *)buf + 1, name) == 0)
            break;
        i++;
    }
    r.a = h;
    esx_call(ESX_F_CLOSE, &r);
    esx_fake_calls = calls;
    return i;
}

/* Record i of the OPEN list page (open.h): the first 40 characters of name, its listing index */
static void list_rec(uint8_t i, const char *name)
{
    uint16_t off = (uint16_t)(1024 + 64 * i), n = (uint16_t)strlen(name), dp = dirpos_of(name);
    uint8_t *r = files_host_list + off;

    files_host_list[OL_IDX(i)] = (uint8_t)off;
    files_host_list[OL_IDX(i) + 1] = (uint8_t)(off >> 8);
    r[OLR_LEN] = (uint8_t)(n > 40 ? 40 : n);
    r[OLR_CUT] = n > 40;
    r[OLR_DIRPOS] = (uint8_t)dp;
    r[OLR_DIRPOS + 1] = (uint8_t)(dp >> 8);
    r[OLR_SEC] = 0x01;
    memcpy(r + OLR_NAME, name, n > 40 ? 40 : n);
}

/* Stopped, attached, saved; the folders, SETTINGS.CFG naming SONG-001 (autosave 10 S) and an old SONG-001.nxb;
 * files_start has run */
static void setup_bare(void)
{
    uint32_t i;

    esx_fake_reset();
    memset(&app_view, 0, sizeof app_view);
    memset(&app_link, 0, sizeof app_link);
    memset((void *)files_host_ctl, 0, sizeof files_host_ctl);
    seq_sent = seq_acked = 0;
    was_fresh = 0;
    memset(area, 0, sizeof area);
    memset(app_msg, 0, sizeof app_msg);
    app_link.pi_ok = app_link.linked = app_link.have = 1;
    app_view.chg = app_view.chg_saved = 3;
    app_view.cfg_chg = app_view.cfg_saved = 7;
    app_view.sec_live = app_view.sec_next = -1;
    app_screen = SCREEN_TRACKS;
    app_again = 0;
    mb_file[0] = 1;
    for (i = 0; i < SONG_LEN; i++)
        pi_song[i] = (uint8_t)(i * 7 + 1);
    memcpy(pi_song, "NXB1", 4);
    /* the settings image: NXC1 (16), UPB0 and UPB1 (3,000 each here), FAVS (192): 6,240 bytes */
    for (i = 0; i < CFGI_LEN; i++)
        pi_cfg[i] = (uint8_t)(i * 13 + 5);
    memcpy(pi_cfg, "NXC1", 4);
    put32(pi_cfg + 4, 16);
    memcpy(pi_cfg + 24, "UPB0", 4);
    put32(pi_cfg + 28, 3000);
    memcpy(pi_cfg + 3032, "UPB1", 4);
    put32(pi_cfg + 3036, 3000);
    memcpy(pi_cfg + 6040, "FAVS", 4);
    put32(pi_cfg + 6044, 192);
    seal(pi_song, SONG_LEN);
    for (i = 0; i < sizeof old_song; i++)
        old_song[i] = (uint8_t)(0xA5 ^ i);
    seal(old_song, sizeof old_song);
    n_ops = 0;
    pi_cmd = 0xFF;
    pi_take_res = SLF_R_OK;
    pi_dead = 0;
    pi_cfg_bad = 0;
    ring_full_n = 0;
    n_taken = 0;
    n_fa_end = 0;
    n_replayed = 0;
    files_say = 0;
    files_held.k = ACT_NONE;
    memset(files_host_list, 0, sizeof files_host_list);
}

static void setup(void)
{
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(1, "SONG-001");
    esx_fake_put(SONG1, old_song, sizeof old_song);
    files_start();
}

static void unsaved(void)
{
    app_view.chg = 5;
}

static void attach(uint8_t fresh)
{
    if (fresh)                                  /* nextboxd started: its counters at 0 */
        app_view.chg = app_view.chg_saved = app_view.cfg_chg = app_view.cfg_saved = 0;
    app_view.song = fresh ? SLS_G_FRESH : 0;
    app_link.attached = 1;
}

/* ---- saving ---- */

static void test_save_writes_file(void)
{
    int i, saw = 0;

    setup();
    unsaved();
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    for (i = 0; i < 200 && !count_op(SLC_FILE, SLF_SAVED); i++) {
        frame();
        if (cnr_is("SAVING"))
            saw = 1;
    }
    CHECK(saw);
    CHECK(cnr_is("SAVED"));
    run(20);
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(!esx_fake_exists(TMP));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    i = first_op(SLC_FILE, SLF_SAVED);
    CHECK(i >= 0 && args[i][1] == 5 && args[i][2] == 0);
    CHECK(!SL_UNSAVED(&app_view));
    CHECK(cnr_is("SAVED"));
    run(80);
    CHECK(cnr_is(""));
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);   /* the settings already name it */
    CHECK(esx_fake_open_handles() == 0);
}

static void test_save_makes_folders(void)
{
    setup_bare();
    files_start();
    unsaved();
    CHECK(files_title[0] == 0);
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(300);
    CHECK(esx_fake_exists("C:/NEXTBOX"));
    CHECK(esx_fake_exists(DIR));
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(esx_fake_exists(CFG));               /* the new name goes into the settings */
}

/* The settings file is in C:/NEXTBOX itself, the songs in SONGS: the paths of fname.h are those the tests see written */
static void test_paths(void)
{
    CHECK(strcmp(CFG, FN_HOME "/SETTINGS.CFG") == 0);
    CHECK(strcmp(DIR, FN_FOLDER) == 0);
    CHECK(strcmp(DIR "/", FN_DIR) == 0);
}

/* A settings write on a bare card makes C:/NEXTBOX alone; a song save after it makes SONGS */
static void test_settings_write_makes_only_nextbox_folder(void)
{
    setup_bare();
    files_start();
    app_view.cfg_chg++;
    CHECK(files_request(FJ_CFG, 0) == FR_STARTED);
    run(200);
    CHECK(esx_fake_exists(CFG));
    CHECK(!esx_fake_exists(TMPC));
    CHECK(!esx_fake_exists(DIR));
    CHECK(esx_fake_count(ESX_F_MKDIR) == 1);
    CHECK(count_op(SLC_FILE, SLF_CFG_SAVED) == 1);
    CHECK(!files_say);
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(300);
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(!files_say);
}

/* NEW SONG with no SONGS folder yet: SONG-001, no error, the folder not made for it */
static void test_new_song_without_songs_folder_is_001(void)
{
    setup_bare();
    esx_fake_mkdir(HOME);
    files_start();
    CHECK(files_request(FJ_NEW, 0) == FR_STARTED);
    run(300);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(!files_say);
    CHECK(esx_fake_exists(CFG));
    CHECK(!esx_fake_exists(DIR));
}

/* A card as an install leaves it: C:/NEXTBOX alone, no SONGS folder, no settings file. The Pi kept its song (not
 * fresh): the scan for the SONG-nnn finds no folder (F_OPENDIR: ESX_ENOTDIR on NextZXOS, ESX_ENOENT on esxDOS),
 * which is no error: SONG-001, and after 10 s with no key the autosave makes the folder and the file, SAVING in the
 * corner, never NO CARD */
static void fresh_install_autosave(uint8_t fresh)
{
    int i, saw = 0;

    setup_bare();
    esx_fake_mkdir(HOME);
    files_start();
    CHECK(files_title[0] == 0 && files_age == FILES_AGE_NONE);
    attach(fresh);
    run(300);
    CHECK(!files_say);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    unsaved();
    for (i = 0; i < 700 && !count_op(SLC_FILE, SLF_SAVED); i++) {
        frame();
        if (cnr_is("SAVING"))
            saw = 1;
    }
    CHECK(saw);
    CHECK(!files_say);
    CHECK(cnr_is("SAVED"));
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(!esx_fake_exists(TMP));
    CHECK(esx_fake_open_handles() == 0);
}

static void test_fresh_install_autosave_makes_songs(void)
{
    fresh_install_autosave(0);
    fresh_install_autosave(1);
}

/* esxDOS proper says ESX_ENOENT for the folder that is not there: no error either */
static void test_scan_enoent_is_no_folder_too(void)
{
    setup_bare();
    esx_fake_mkdir(HOME);
    files_start();
    esx_fake_fail_at(1, ESX_ENOENT);            /* the next call: the F_OPENDIR of the scan */
    CHECK(files_request(FJ_NEW, 0) == FR_STARTED);
    run(300);
    CHECK(esx_fake_count(ESX_F_OPENDIR) == 1);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(!files_say);
}

/* A card that does not answer the scan (any other error of F_OPENDIR) is still NO CARD, and the song gets no name:
 * a SONG-001 picked blind could replace the SONG-001 of a folder that only failed to open */
static void test_scan_error_is_no_card_and_names_nothing(void)
{
    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    esx_fake_put(SONG1, old_song, sizeof old_song);
    files_start();
    unsaved();
    esx_fake_fail_at(1, 6);                     /* F_OPENDIR: an I/O error */
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(300);
    CHECK(said("NO CARD"));
    CHECK(files_title[0] == 0);
    CHECK(same(SONG1, old_song, sizeof old_song));
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);
}

/* A new song whose scan meets a card error has no name: the title shows none, not the name of the song before */
static void test_new_song_scan_error_clears_title(void)
{
    setup();
    CHECK(strcmp(files_title, "SONG-001") == 0);
    esx_fake_fail_at(1, 6);                     /* the F_OPENDIR of the scan: an I/O error */
    CHECK(files_request(FJ_NEW, 0) == FR_STARTED);
    run(300);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(said("NO CARD"));
    CHECK(files_title[0] == 0 && files_age == FILES_AGE_NONE);
}

/* The entries of a folder (. and .. too), through the fake itself */
static uint16_t entries(const char *dir)
{
    esx_regs_t r;
    uint8_t buf[300] = { 0 }, h;
    uint16_t n = 0, calls = esx_fake_calls;

    r.a = ESX_DRIVE_DEFAULT;
    r.ix = esx_host_ptr(dir);
    r.bc = ESX_DIR_LFN << 8;
    if (esx_call(ESX_F_OPENDIR, &r))
        return 0xFFFF;
    h = r.a;
    for (;;) {
        r.a = h;
        r.ix = esx_host_ptr(buf);
        esx_call(ESX_F_READDIR, &r);
        if (!r.a)
            break;
        n++;
    }
    r.a = h;
    esx_call(ESX_F_CLOSE, &r);
    esx_fake_calls = calls;
    return n;
}

/* The folder of before (C:/NEXTBOX/SLOOP) is never read, written or removed: the settings there are not taken (a
 * fresh Pi gets a new SONG-001), its temp song is not recovered, and a save goes into SONGS */
static void test_old_sloop_folder_ignored(void)
{
    static uint8_t cfg[8000];
    uint32_t n;
    uint16_t k;

    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(OLD);
    n = make_cfg(cfg, 2, "OLD");
    esx_fake_put(OLD "/SETTINGS.CFG", cfg, n);
    esx_fake_put(OLD "/OLD.nxb", old_song, sizeof old_song);
    esx_fake_put(OLD "/~SAVING.TMP", pi_song, 100);
    k = entries(OLD);
    CHECK(k == 5);
    files_start();
    CHECK(files_title[0] == 0);
    attach(1);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 0 && count_op(SLC_FILE, SLF_TAKE_SONG) == 0);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(300);
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(esx_fake_exists(CFG));
    CHECK(same(OLD "/SETTINGS.CFG", cfg, n));
    CHECK(same(OLD "/OLD.nxb", old_song, sizeof old_song));
    CHECK(same(OLD "/~SAVING.TMP", pi_song, 100));
    CHECK(entries(OLD) == k);
    CHECK(!files_say);
}

/* The calls of a clean save: MKDIR, MKDIR, OPEN, WRITE x 18, CLOSE, UNLINK, RENAME (24) */
static uint16_t save_calls(void)
{
    uint16_t c;

    setup();
    unsaved();
    c = esx_fake_calls;
    files_request(FJ_SAVE, 0);
    run(200);
    CHECK(same(SONG1, pi_song, SONG_LEN));
    return (uint16_t)(esx_fake_calls - c);
}

static void test_save_fails_at_each_call(void)
{
    uint16_t n, total = save_calls();
    int ok;

    CHECK(total == 24);
    for (n = 1; n <= total; n++) {
        setup();
        unsaved();
        esx_fake_fail_at(n, 6);
        CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
        run(200);
        ok = same(SONG1, old_song, sizeof old_song);
        if (n == total) {                       /* the rename: the old file is gone, the temp file holds it */
            CHECK(!esx_fake_exists(SONG1));
            CHECK(same(TMP, pi_song, SONG_LEN));
            files_start();                      /* the next start takes it back */
            CHECK(same(SONG1, pi_song, SONG_LEN));
            CHECK(!esx_fake_exists(TMP));
        } else {
            if (!ok)
                printf("  call %u: the old file changed\n", n);
            CHECK(ok);
            CHECK(!esx_fake_exists(TMP));
        }
        CHECK(count_op(SLC_FILE, SLF_SAVED) == 0);
        CHECK(SL_UNSAVED(&app_view));
        CHECK(said(n <= 3 ? "NO CARD" : "SAVE ERROR"));
        CHECK(esx_fake_open_handles() == 0);
        CHECK(cnr_is(""));
    }
}

static void test_card_full_message(void)
{
    setup();
    unsaved();
    esx_fake_space(sizeof old_song + 8000 + 3000);   /* the cfg, the old file, and 3,000 more */
    files_request(FJ_SAVE, 0);
    run(200);
    CHECK(said("CARD FULL"));
    CHECK(same(SONG1, old_song, sizeof old_song));
    CHECK(!esx_fake_exists(TMP));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 0);
}

static void test_no_card_message(void)
{
    setup_bare();
    files_start();
    unsaved();
    esx_fake_fail_at(1, 14);                    /* the first call: no such device */
    files_request(FJ_SAVE, 0);
    run(200);
    CHECK(said("NO CARD"));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 0);
}

static void test_save_no_memory(void)
{
    setup();
    unsaved();
    mb_file[0] = 0xFF;
    CHECK(files_request(FJ_SAVE, 0) == FR_REFUSED);
    CHECK(said("NO MEMORY"));
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);
}

/* A MADE that lingers from an earlier job, with F_SEQ standing still, is not this save: SAVE ERROR after the wait */
static void test_save_stale_made_refused(void)
{
    setup();
    unsaved();
    app_view.job = SLS_J_MADE;
    app_view.job_kind = SLF_K_SONG;
    CTL[NBNX_OFF_F_SEQ] = 4;
    CTL[NBNX_OFF_F_WHO] = NBNX_FW_PI;
    CTL[NBNX_OFF_F_KIND] = SLF_K_SONG;
    pi_dead = 1;
    files_request(FJ_SAVE, 0);
    run(400);
    CHECK(said("SAVE ERROR"));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 0);
    CHECK(esx_fake_count(ESX_F_WRITE) == 0);
}

/* ---- coming back ---- */

static void test_recover_tmp_when_file_missing(void)
{
    static uint8_t b[8000];
    uint32_t n;

    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    n = make_cfg(b, 1, "MY TUNE");
    esx_fake_put(TMPC, b, n);                   /* SETTINGS.CFG missing, its temp file there */
    esx_fake_put(TMP, old_song, sizeof old_song);
    files_start();
    CHECK(same(CFG, b, n));
    CHECK(!esx_fake_exists(TMPC));
    CHECK(same(DIR "/MY TUNE.nxb", old_song, sizeof old_song));
    CHECK(!esx_fake_exists(TMP));
    CHECK(strcmp(files_title, "MY TUNE") == 0);
}

static void test_recover_tmp_removed_when_file_there(void)
{
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(1, "MY TUNE");
    esx_fake_put(DIR "/MY TUNE.nxb", old_song, sizeof old_song);
    esx_fake_put(TMP, pi_song, 100);
    esx_fake_put(TMPC, pi_song, 100);
    files_start();
    CHECK(same(DIR "/MY TUNE.nxb", old_song, sizeof old_song));
    CHECK(!esx_fake_exists(TMP));
    CHECK(!esx_fake_exists(TMPC));
    CHECK(esx_fake_exists(CFG));
}

static void test_start_fresh_loads_song_and_cfg(void)
{
    static uint8_t cfg[8000];
    uint32_t n;

    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    n = make_cfg(cfg, 2, "MY TUNE");
    esx_fake_put(CFG, cfg, n);
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    CHECK(strcmp(files_title, "MY TUNE") == 0);
    attach(1);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    CHECK(first_op(SLC_FILE, SLF_TAKE_CFG) < first_op(SLC_FILE, SLF_TAKE_SONG));
    CHECK(n_taken == 2);
    CHECK(taken_kind == SLF_K_SONG && taken_len == SONG_LEN && memcmp(taken, pi_song, SONG_LEN) == 0);
    CHECK(strcmp(files_title, "MY TUNE") == 0);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);   /* nothing new for the settings file */
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 0);
}

/* The settings image the Pi took is the whole file (the Pi skips OPTS, NAME and CRC) */
static void test_start_fresh_cfg_image(void)
{
    static uint8_t cfg[8000];
    uint32_t n;
    int i;

    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    n = make_cfg(cfg, 2, "GONE");
    esx_fake_put(CFG, cfg, n);
    files_start();
    attach(1);
    for (i = 0; i < 300 && n_taken == 0; i++)
        frame();
    CHECK(n_taken == 1 && taken_kind == SLF_K_CFG && taken_len == n && memcmp(taken, cfg, n) == 0);
}

/* nextboxd restarted quicker than the 3 s of NO PI: no attach is seen, but the state turns fresh; once */
static void test_fresh_without_attach(void)
{
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(2, "MY TUNE");
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    run(50);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 0);
    app_view.song = SLS_G_FRESH;
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    CHECK(!SL_FRESH(&app_view));
    app_view.song = SLS_G_FRESH;               /* fresh again (another restart): again */
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 2);
    pi_dead = 1;                               /* a Pi that never answers stays fresh: no second try meanwhile */
    app_view.song = SLS_G_FRESH;
    run(2000);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 3);
}

static void test_start_not_fresh_keeps_pi(void)
{
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(2, "MY TUNE");
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    attach(0);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);  /* the settings of the card again; the song of the Pi stays */
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 0);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 0);
    CHECK(n_fa_end == 1);
    CHECK(strcmp(files_title, "MY TUNE") == 0);
    /* the Pi settings counter shows a change the file lacks: the file is written once stopped */
    app_view.flags = SLS_F_PLAYING;
    app_view.cfg_chg++;
    run(50);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);
    app_view.flags = 0;
    run(100);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
    CHECK(count_op(SLC_FILE, SLF_CFG_SAVED) == 1);
    CHECK(!SL_CFG_UNSAVED(&app_view));
}

static void test_start_missing_song_new(void)
{
    const uint8_t *d;
    uint32_t len;

    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(1, "GONE");
    esx_fake_put(SONG1, old_song, sizeof old_song);
    files_start();
    attach(1);
    run(300);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 0);
    CHECK(strcmp(files_title, "SONG-002") == 0);
    CHECK(esx_fake_get(CFG, &d, &len) && memcmp(d + len - 12 - 8, "SONG-002", 8) == 0);
}

/* No settings file and a fresh Pi: a new song SONG-001, and the settings file made */
static void test_start_empty_card(void)
{
    setup_bare();
    files_start();
    attach(1);
    run(300);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(esx_fake_exists(CFG));
}

/* ---- opening ---- */

static void test_open_ok(void)
{
    const uint8_t *d;
    uint32_t len;

    setup();
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(3, "OTHER.nxb");
    CHECK(files_request(FJ_OPEN, 3) == FR_STARTED);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    CHECK(taken_len == SONG_LEN && memcmp(taken, pi_song, SONG_LEN) == 0);
    CHECK(strcmp(files_title, "OTHER") == 0);
    CHECK(esx_fake_get(CFG, &d, &len) && memcmp(d + len - 12 - 5, "OTHER", 5) == 0);
    CHECK(esx_fake_open_handles() == 0);
}

/* A fresh install with the release's song copied to the card and no settings file: autosave 10 S (files_opts 1), and
 * OPEN of HOUSE ONE.nxb leaves its name and FILES_AGE_FILE. tools/shots/shot_draw.c sets these three as this leaves
 * them (no file job runs in a shot) */
static void test_open_release_song_on_a_fresh_card(void)
{
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    esx_fake_put(DIR "/HOUSE ONE.nxb", pi_song, SONG_LEN);
    files_start();
    CHECK(files_opts == 1);
    list_rec(0, "HOUSE ONE.nxb");
    CHECK(files_request(FJ_OPEN, 0) == FR_STARTED);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    CHECK(strcmp(files_title, "HOUSE ONE") == 0 && files_title[9] == 0);
    CHECK(files_age == FILES_AGE_FILE && files_opts == 1);
}

static void test_open_bad_keeps_song(void)
{
    const uint8_t *d;
    uint32_t len;

    setup();
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(0, "OTHER.nxb");
    pi_take_res = SLF_R_BAD;
    files_request(FJ_OPEN, 0);
    run(300);
    CHECK(said("BAD FILE"));
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);
    CHECK(esx_fake_get(CFG, &d, &len) && memcmp(d + len - 12 - 8, "SONG-001", 8) == 0);
    setup();
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(0, "OTHER.nxb");
    pi_take_res = SLF_R_NEWER;
    files_request(FJ_OPEN, 0);
    run(300);
    CHECK(said("NEWER FILE"));
    CHECK(strcmp(files_title, "SONG-001") == 0);
}

static void test_open_too_big_refused_before_read(void)
{
    static uint8_t big[NBNX_FILE_MAX + 1];
    uint16_t reads;

    setup();
    esx_fake_put(DIR "/BIG.nxb", big, sizeof big);
    esx_fake_put(DIR "/TINY.nxb", big, 63);
    list_rec(0, "BIG.nxb");
    list_rec(1, "TINY.nxb");
    reads = esx_fake_count(ESX_F_READ);
    files_request(FJ_OPEN, 0);
    run(100);
    CHECK(said("BAD FILE"));
    CHECK(esx_fake_count(ESX_F_READ) == reads);
    files_request(FJ_OPEN, 1);
    run(100);
    CHECK(said("BAD FILE"));
    CHECK(esx_fake_count(ESX_F_READ) == reads);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 0);
    CHECK(esx_fake_open_handles() == 0);
}

static void test_open_long_name_by_dirpos(void)
{
    static const char LONG[] = "A VERY LONG NAME FROM A PC THAT GOES ON AND ON PAST FORTY CH.nxb";
    char path[300];
    const uint8_t *d;
    uint32_t len;

    setup();
    strcpy(path, DIR "/");
    strcat(path, LONG);
    esx_fake_put(path, pi_song, SONG_LEN);
    list_rec(0, LONG);
    files_request(FJ_OPEN, 0);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    CHECK(memcmp(files_title, LONG, 40) == 0 && files_title[40] == 0);
    /* the settings file names it in full */
    CHECK(esx_fake_get(CFG, &d, &len) && memcmp(d + len - 12 - (sizeof LONG - 5), LONG, sizeof LONG - 5) == 0);
}

/* Ruling R19: a record not cut must match the name at its dirpos in full, not only its start: a stale dirpos that
 * lands on A.nxb.old for the record A.nxb opens or deletes nothing (BAD FILE) */
static void test_find_exact_name_when_not_cut(void)
{
    uint8_t *r;
    uint16_t dp;

    setup();
    esx_fake_put(DIR "/A.nxb.old", pi_song, SONG_LEN);
    esx_fake_put(DIR "/A.nxb", pi_song, SONG_LEN);
    list_rec(0, "A.nxb");
    dp = dirpos_of("A.nxb.old");                  /* the list is stale: its dirpos is the neighbour */
    r = files_host_list + 1024;
    r[OLR_DIRPOS] = (uint8_t)dp;
    r[OLR_DIRPOS + 1] = (uint8_t)(dp >> 8);
    CHECK(files_request(FJ_OPEN, 0) == FR_STARTED);
    run(300);
    CHECK(said("BAD FILE"));
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 0);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(files_request(FJ_DELETE, 0) == FR_STARTED);
    run(50);
    CHECK(said("BAD FILE"));
    CHECK(esx_fake_exists(DIR "/A.nxb.old") && esx_fake_exists(DIR "/A.nxb"));
    CHECK(esx_fake_open_handles() == 0);
    /* the right dirpos still works */
    list_rec(0, "A.nxb");
    CHECK(files_request(FJ_DELETE, 0) == FR_STARTED);
    run(50);
    CHECK(!esx_fake_exists(DIR "/A.nxb") && esx_fake_exists(DIR "/A.nxb.old"));
}

/* ---- the play rule (spec 10.15, row 108) ---- */

static act_t key(act_kind_t k)
{
    act_t a;

    a.k = k;
    a.arg = 0;
    return a;
}

static void test_play_cancels_autosave(void)
{
    int i;

    setup();
    unsaved();
    for (i = 0; i < 700 && esx_fake_count(ESX_F_WRITE) == 0; i++)
        frame();
    CHECK(esx_fake_count(ESX_F_WRITE) > 0);
    CHECK(esx_fake_exists(TMP));
    CHECK(cnr_is("SAVING"));
    CHECK(files_hold(key(ACT_PLAY)) == 0);      /* the key goes through at once */
    app_view.flags = SLS_F_PLAYING;
    CHECK(!esx_fake_exists(TMP));
    CHECK(esx_fake_open_handles() == 0);
    run(100);
    CHECK(same(SONG1, old_song, sizeof old_song));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 0);
    CHECK(cnr_is(""));
    CHECK(SL_UNSAVED(&app_view));
    CHECK(n_replayed == 0);
    CHECK(!files_say);
}

/* SPACE while the load of OPEN runs waits, and plays once after it */
static void test_play_waits_for_open(void)
{
    int i;

    setup();
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(3, "OTHER.nxb");
    CHECK(files_request(FJ_OPEN, 3) == FR_STARTED);
    run(3);
    CHECK(files_hold(key(ACT_PLAY)) == 1);
    CHECK(n_replayed == 0);
    for (i = 0; i < 300 && n_replayed == 0; i++)
        frame();
    CHECK(n_taken == 1);
    CHECK(n_replayed == 1 && replayed[0].k == ACT_PLAY);
    run(50);
    CHECK(n_replayed == 1);
}

static void test_play_waits_for_manual_save(void)
{
    int i;

    setup();
    unsaved();
    files_request(FJ_SAVE, 0);
    run(3);
    CHECK(files_hold(key(ACT_PLAY)) == 1);
    CHECK(files_hold(key(ACT_PLAY)) == 1);      /* a second one while the first waits: dropped */
    for (i = 0; i < 200 && n_replayed == 0; i++)
        frame();
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    CHECK(n_replayed == 1 && replayed[0].k == ACT_PLAY);
    run(50);
    CHECK(n_replayed == 1);
    CHECK(files_hold(key(ACT_PLAY)) == 0);      /* no job: through */
    /* other keys are never held */
    setup();
    unsaved();
    files_request(FJ_SAVE, 0);
    run(3);
    CHECK(files_hold(key(ACT_TEMPO)) == 0);
}

/* Section keys and X (SONG REC) in the SAVE layer count as play keys */
static void test_save_layer_tiles(void)
{
    act_t a;

    setup();
    unsaved();
    app_screen = SCREEN_SAVE;
    files_request(FJ_SAVE, 0);
    run(3);
    a.k = ACT_TILE;
    a.arg = 2;                                  /* 3: section C */
    CHECK(files_hold(a) == 1);
    a.arg = 9;                                  /* S: SAVE, a file key: BUSY from files_request */
    CHECK(files_hold(a) == 0);
    app_screen = SCREEN_STEPS;                  /* the tiles of STEPS are steps */
    a.arg = 2;
    CHECK(files_hold(a) == 0);
}

/* No autosave while playing, with REC armed, on OPEN, with OFF, before the idle time, or when saved; one after it */
static void test_autosave_conditions(void)
{
    setup();
    unsaved();
    app_view.flags = SLS_F_PLAYING;
    run(700);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);

    setup();
    unsaved();
    app_view.rec = SLS_R_ARMED;
    run(700);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);

    setup();
    unsaved();
    app_screen = SCREEN_OPEN;
    run(700);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);

    setup();
    unsaved();
    run(495);
    app_again = 150;                            /* an AGAIN question open: 3 s more */
    run(100);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);
    run(100);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 1);

    setup();
    card_cfg(0, "SONG-001");                    /* OFF */
    files_start();
    unsaved();
    run(16000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);

    setup();
    run(700);                                   /* saved */
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);

    setup();
    app_link.pi_ok = 0;                         /* no Pi */
    unsaved();
    run(700);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);

    setup();
    unsaved();
    run(490);
    files_key(key(ACT_TEMPO));                  /* a key: the idle time starts again */
    run(490);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);
    run(20);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 1);
    run(200);
    CHECK(same(SONG1, pi_song, SONG_LEN));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    CHECK(!files_say);
    run(700);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 1);   /* saved now */
}

/* ---- requests ---- */

static void test_stop_first(void)
{
    setup();
    unsaved();
    app_view.flags = SLS_F_PLAYING;
    CHECK(files_request(FJ_SAVE, 0) == FR_REFUSED);
    CHECK(said("STOP FIRST"));
    app_view.flags = 0;
    app_view.rec = SLS_R_COUNT;
    CHECK(files_request(FJ_OPEN, 0) == FR_REFUSED);
    CHECK(said("STOP FIRST"));
    app_view.rec = SLS_R_FREE;
    CHECK(files_request(FJ_NEW, 0) == FR_REFUSED);
    CHECK(said("STOP FIRST"));
    app_view.rec = 0;
    app_link.pi_ok = 0;
    CHECK(files_request(FJ_SAVE, 0) == FR_REFUSED);
    CHECK(said("NO PI"));
    app_link.pi_ok = 1;
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    CHECK(files_request(FJ_SAVE, 0) == FR_REFUSED);
    CHECK(said("BUSY"));
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) <= 1);
}

static void test_settings_file_layout(void)
{
    const uint8_t *d;
    uint32_t len, n = CFGI_LEN;

    setup();
    app_view.cfg_chg = 9;
    CHECK(files_request(FJ_CFG, 0) == FR_STARTED);
    run(200);
    CHECK(esx_fake_get(CFG, &d, &len));
    CHECK(len == CFGI_LEN + 9 + 8 + 8 + 12);
    CHECK(memcmp(d, pi_cfg, CFGI_LEN) == 0);
    CHECK(memcmp(d + n, "OPTS", 4) == 0 && le32(d + n + 4) == 1 && d[n + 8] == 1);
    n += 9;
    CHECK(memcmp(d + n, "NAME", 4) == 0 && le32(d + n + 4) == 8 && memcmp(d + n + 8, "SONG-001", 8) == 0);
    n += 16;
    CHECK(memcmp(d + n, "CRC ", 4) == 0 && le32(d + n + 4) == 4);
    CHECK(le32(d + n + 8) == crc32_final(crc32_update(CRC32_INIT, d, (uint16_t)n)));
    CHECK(!esx_fake_exists(TMPC));
    CHECK(count_op(SLC_FILE, SLF_CFG_SAVED) == 1);
    CHECK(!SL_CFG_UNSAVED(&app_view));
    /* read back at the next start */
    files_start();
    CHECK(strcmp(files_title, "SONG-001") == 0);
}

static void test_new_song(void)
{
    setup();
    CHECK(files_request(FJ_NEW, 0) == FR_STARTED);
    run(300);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(strcmp(files_title, "SONG-002") == 0);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
}

static void test_delete_open_song_refused(void)
{
    setup();
    esx_fake_put(DIR "/OTHER.nxb", pi_song, 100);
    list_rec(0, "SONG-001.nxb");
    list_rec(1, "OTHER.nxb");
    CHECK(files_request(FJ_DELETE, 0) == FR_STARTED);
    run(50);
    CHECK(said("OPEN SONG"));
    CHECK(esx_fake_exists(SONG1));
    CHECK(files_request(FJ_DELETE, 1) == FR_STARTED);
    run(50);
    CHECK(!files_say);
    CHECK(!esx_fake_exists(DIR "/OTHER.nxb"));
    CHECK(esx_fake_exists(SONG1));
    CHECK(esx_fake_open_handles() == 0);
}

static void test_saveas_exists_then_force(void)
{
    setup();
    unsaved();
    esx_fake_put(DIR "/OTHER.nxb", old_song, 100);
    strcpy(app_fname, "other");
    CHECK(files_request(FJ_SAVEAS, 0) == FR_EXISTS);
    run(50);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 0);
    CHECK(same(DIR "/OTHER.nxb", old_song, 100));
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(files_request(FJ_SAVEAS_FORCE, 0) == FR_STARTED);
    run(300);
    CHECK(same(DIR "/other.nxb", pi_song, SONG_LEN));
    CHECK(same(SONG1, old_song, sizeof old_song));
    CHECK(strcmp(files_title, "other") == 0);
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);   /* the new name into the settings */
    /* its own name, another case: no question */
    strcpy(app_fname, "OTHER");
    CHECK(files_request(FJ_SAVEAS, 0) == FR_STARTED);
    run(300);
    /* a name typed wrong */
    strcpy(app_fname, " . ");
    CHECK(files_request(FJ_SAVEAS, 0) == FR_REFUSED);
    CHECK(said("NAME?"));
}

/* SAVE AS while the song has no name: the typed name, in the folder (no SONG-nnn scan over its path) */
static void test_saveas_no_name(void)
{
    setup_bare();
    files_start();
    unsaved();
    CHECK(files_title[0] == 0);
    strcpy(app_fname, "MINE");
    CHECK(files_request(FJ_SAVEAS, 0) == FR_STARTED);
    run(300);
    CHECK(same(DIR "/MINE.nxb", pi_song, SONG_LEN));
    CHECK(strcmp(files_title, "MINE") == 0);
    CHECK(!esx_fake_exists(SONG1));
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    strcpy(app_fname, "OTHER");                /* FORCE the same */
    setup_bare();
    files_start();
    unsaved();
    CHECK(files_request(FJ_SAVEAS_FORCE, 0) == FR_STARTED);
    run(300);
    CHECK(same(DIR "/OTHER.nxb", pi_song, SONG_LEN));
}

/* R16: while a come-back is pending a user save is BUSY (it would write the fresh empty song over the file) */
static void test_busy_during_comeback(void)
{
    setup();
    unsaved();
    attach(1);
    frame();
    CHECK(files_request(FJ_SAVE, 0) == FR_REFUSED);
    CHECK(said("BUSY"));
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
}

/* R17: the settings write files.c starts by itself gives way to a play key, and comes again later */
static void test_play_cancels_auto_cfg(void)
{
    int i;

    setup();
    app_view.cfg_chg++;
    for (i = 0; i < 100 && esx_fake_count(ESX_F_WRITE) == 0; i++)
        frame();
    CHECK(esx_fake_count(ESX_F_WRITE) > 0);
    CHECK(esx_fake_exists(TMPC));
    CHECK(files_hold(key(ACT_PLAY)) == 0);      /* through at once */
    app_view.flags = SLS_F_PLAYING;
    CHECK(!esx_fake_exists(TMPC));
    CHECK(esx_fake_open_handles() == 0);
    run(100);
    CHECK(count_op(SLC_FILE, SLF_CFG_SAVED) == 0);
    CHECK(SL_CFG_UNSAVED(&app_view));
    CHECK(!files_say);
    app_view.flags = 0;                         /* stopped: written now */
    run(100);
    CHECK(count_op(SLC_FILE, SLF_CFG_SAVED) == 1);
    CHECK(!SL_CFG_UNSAVED(&app_view));
    /* one asked for (FJ_CFG) holds the key */
    app_view.cfg_chg++;
    CHECK(files_request(FJ_CFG, 0) == FR_STARTED);
    run(3);
    CHECK(files_hold(key(ACT_PLAY)) == 1);
}

/* R18: a key held while the screen changed is dropped, not given back */
static void test_held_key_dropped_on_screen_change(void)
{
    setup();
    unsaved();
    files_request(FJ_SAVE, 0);
    run(3);
    CHECK(files_hold(key(ACT_PLAY)) == 1);
    app_screen = SCREEN_SAVE;
    run(200);
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    CHECK(n_replayed == 0);
}

/* FJ_CFG with a new autosave choice (FJ_CFG_OPTS, the FILE card): taken at once and written into OPTS; while
 * playing it is taken without a word, and the settings file follows by itself once stopped */
static void test_cfg_new_choice(void)
{
    const uint8_t *d;
    uint32_t len, n = CFGI_LEN;

    setup();
    CHECK(files_opts == 1);
    CHECK(files_request(FJ_CFG, FJ_CFG_OPTS(3)) == FR_STARTED && files_opts == 3);
    run(200);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
    CHECK(esx_fake_get(CFG, &d, &len) && memcmp(d + n, "OPTS", 4) == 0 && d[n + 8] == 3);
    files_start();
    CHECK(files_opts == 3);                     /* read back */
    app_view.flags = SLS_F_PLAYING;
    files_say = 0;
    CHECK(files_request(FJ_CFG, FJ_CFG_OPTS(0)) == FR_STARTED && files_opts == 0 && !files_say);
    run(50);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
    app_view.flags = 0;
    run(200);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 2);
    CHECK(esx_fake_get(CFG, &d, &len) && d[n + 8] == 0);
    run(200);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 2);
    /* a choice past 5 MIN changes nothing */
    CHECK(files_request(FJ_CFG, FJ_CFG_OPTS(5)) == FR_STARTED && files_opts == 0);
}

/* files_age, for the FILE card LAST: -- for a song read from its file, 0 at a save, a minute more each 3,000
 * frames (app_frames, across its wrap) up to FILES_AGE_MAX, NOT SAVED for a new song */
static void test_last_saved_age(void)
{
    int i;

    setup();
    CHECK(files_age == FILES_AGE_FILE);         /* SETTINGS.CFG names a song */
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    for (i = 0; i < 200 && !count_op(SLC_FILE, SLF_SAVED); i++)
        frame();
    CHECK(files_age == 0);
    run(2999);
    CHECK(files_age == 0);
    run(1);
    CHECK(files_age == 1);
    run(3000 * 5);
    CHECK(files_age == 6);
    for (i = 0; i < 260; i++)
        run(3000);
    CHECK(files_age == FILES_AGE_MAX);
    files_key(key(ACT_TEMPO));                  /* the idle time from here: no autosave of the new song yet */
    CHECK(files_request(FJ_NEW, 0) == FR_STARTED);
    run(300);
    CHECK(files_age == FILES_AGE_NONE);
    run(100);
    CHECK(files_age == FILES_AGE_NONE);
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(0, "OTHER.nxb");
    CHECK(files_request(FJ_OPEN, 0) == FR_STARTED);
    run(300);
    CHECK(strcmp(files_title, "OTHER") == 0 && files_age == FILES_AGE_FILE);
    /* no settings file: a new song, NOT SAVED */
    setup_bare();
    files_start();
    CHECK(files_age == FILES_AGE_NONE);
}

/* ---- the timing (files_tm, read by pidbg) ---- */

/* The longest esxDOS call is kept across the calls and the jobs of a run, with its function; each job has its time
 * from its start to its end; files_start clears them. The clock wraps (16 bits) in the middle of the first job. */
static void test_timing_longest_call_kept(void)
{
    int n;
    uint16_t t_save;

    setup();
    CHECK(files_tm.call_max == 0 && files_tm.job[FJ_SAVE] == 0);
    esx_fake_tick((uint16_t)(0x10000 - 100 - esx_host_clk()));
    esx_fake_cost(ESX_F_WRITE, 10);
    esx_fake_cost(ESX_F_RENAME, 50);
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    for (n = 0; n < 200 && !count_op(SLC_FILE, SLF_SAVED); n++) {
        esx_fake_tick(20);
        frame();
    }
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);
    CHECK(files_tm.call_max == 50 && files_tm.call_fn == ESX_F_RENAME && files_tm.call_st != 0);
    /* 18 writes of 9,000 bytes (512 a call, none across the page at 8,192), the rename, 20 ticks a frame */
    CHECK(files_tm.job[FJ_SAVE] == n * 20 + 18 * 10 + 50);
    t_save = files_tm.job[FJ_SAVE];
    /* a later job with shorter calls keeps the longest */
    esx_fake_cost(ESX_F_RENAME, 0);
    esx_fake_cost(ESX_F_READ, 30);
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(0, "OTHER.nxb");
    CHECK(files_request(FJ_OPEN, 0) == FR_STARTED);
    run(300);
    CHECK(strcmp(files_title, "OTHER") == 0);
    CHECK(files_tm.call_max == 50 && files_tm.call_fn == ESX_F_RENAME);
    CHECK(files_tm.job[FJ_OPEN] >= 18 * 30);
    CHECK(files_tm.job[FJ_SAVE] == t_save);
    /* a longer call in a later job: the new longest, kept over the shorter calls after it */
    esx_fake_cost(ESX_F_OPEN, 90);
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(300);
    CHECK(files_tm.call_max == 90 && files_tm.call_fn == ESX_F_OPEN);
    CHECK(files_tm.job[FJ_SAVE] >= 90 + 18 * 10);
    /* a new run */
    setup();
    CHECK(files_tm.call_max == 0 && files_tm.job[FJ_SAVE] == 0 && files_tm.job[FJ_OPEN] == 0);
}

/* ---- the name before the rename (final review, Important 1) ---- */

/* SETTINGS.CFG names name (its NAME chunk, just before the CRC chunk) */
static int cfg_names(const char *name)
{
    const uint8_t *d;
    uint32_t len, k = (uint32_t)strlen(name);

    return esx_fake_get(CFG, &d, &len) && len > 12 + 8 + k && memcmp(d + len - 12 - k - 8, "NAME", 4) == 0 &&
           le32(d + len - 12 - k - 4) == k && memcmp(d + len - 12 - k, name, k) == 0;
}

static uint8_t other_song[900];

static void put_other(void)
{
    uint32_t j;

    for (j = 0; j < sizeof other_song; j++)
        other_song[j] = (uint8_t)(j * 3 + 1);
    seal(other_song, sizeof other_song);
    esx_fake_put(DIR "/OTHER.nxb", other_song, sizeof other_song);
}

/* A SAVE AS that replaces another file, and the first save of a SONG-nnn the settings do not name yet: the settings
 * name the file before it is removed or made */
static void test_name_before_rename(void)
{
    int i, seen = 0;

    setup();
    unsaved();
    put_other();
    strcpy(app_fname, "OTHER");
    CHECK(files_request(FJ_SAVEAS_FORCE, 0) == FR_STARTED);
    for (i = 0; i < 400 && !seen; i++) {
        frame();
        if (!same(DIR "/OTHER.nxb", other_song, sizeof other_song)) {
            seen = 1;
            CHECK(cfg_names("OTHER"));
        }
    }
    CHECK(seen);
    run(100);
    CHECK(same(DIR "/OTHER.nxb", pi_song, SONG_LEN) && cfg_names("OTHER") && strcmp(files_title, "OTHER") == 0);
    CHECK(same(SONG1, old_song, sizeof old_song));
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);   /* once, before the rename */
    /* the first save of a SONG-nnn picked by the folder scan (the settings named none) */
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    esx_fake_put(SONG1, old_song, sizeof old_song);
    files_start();
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    for (i = 0, seen = 0; i < 400 && !seen; i++) {
        frame();
        if (esx_fake_exists(DIR "/SONG-002.nxb")) {
            seen = 1;
            CHECK(cfg_names("SONG-002"));
        }
    }
    CHECK(seen);
    run(100);
    CHECK(same(DIR "/SONG-002.nxb", pi_song, SONG_LEN) && strcmp(files_title, "SONG-002") == 0);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
}

/* A power cut after any frame of a SAVE AS that replaces OTHER, then the next start: OTHER is whole (its old bytes
 * or the new), the song the settings name has its file, SONG-001 is untouched, no temp file is left */
static void test_saveas_cut_at_each_frame(void)
{
    int k, ok, done = 0, cuts = 0, unlinked = 0;

    for (k = 1; !done && k < 400; k++) {
        setup();
        unsaved();
        put_other();
        strcpy(app_fname, "OTHER");
        CHECK(files_request(FJ_SAVEAS_FORCE, 0) == FR_STARTED);
        run(k);
        done = count_op(SLC_FILE, SLF_SAVED) == 1;
        if (!esx_fake_exists(DIR "/OTHER.nxb"))
            unlinked++;                         /* a cut between the unlink and the rename */
        files_start();                          /* the cut: the next start, on what the card holds */
        cuts++;
        ok = same(SONG1, old_song, sizeof old_song) && !esx_fake_exists(TMP) &&
             (same(DIR "/OTHER.nxb", other_song, sizeof other_song) ||
              same(DIR "/OTHER.nxb", pi_song, SONG_LEN)) &&
             (strcmp(files_title, "SONG-001") == 0 || strcmp(files_title, "OTHER") == 0);
        if (!ok)
            printf("  cut after frame %d: the title %s\n", k, files_title);
        CHECK(ok);
        if (same(DIR "/OTHER.nxb", pi_song, SONG_LEN))
            CHECK(strcmp(files_title, "OTHER") == 0);   /* the new bytes are the song that comes back */
    }
    CHECK(done && cuts > 30 && unlinked == 1);
}

/* At start a temp song cut short (its CRC chunk missing or wrong) never becomes the song file, a whole one does */
static void test_recover_checks_temp_crc(void)
{
    static uint8_t cut[SONG_LEN];

    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(1, "SONG-002");                    /* a new song, never saved: no file */
    esx_fake_put(SONG1, old_song, sizeof old_song);
    esx_fake_put(TMP, pi_song, 5000);           /* the write cut after 5,000 bytes */
    files_start();
    CHECK(!esx_fake_exists(TMP));
    CHECK(!esx_fake_exists(DIR "/SONG-002.nxb"));
    CHECK(strcmp(files_title, "SONG-002") == 0);
    CHECK(esx_fake_open_handles() == 0);
    memcpy(cut, pi_song, SONG_LEN);
    cut[4000] ^= 1;                             /* whole in length, a byte wrong */
    esx_fake_put(TMP, cut, SONG_LEN);
    files_start();
    CHECK(!esx_fake_exists(TMP) && !esx_fake_exists(DIR "/SONG-002.nxb"));
    esx_fake_put(TMP, pi_song, 40);             /* under the 64 bytes of a load */
    files_start();
    CHECK(!esx_fake_exists(TMP) && !esx_fake_exists(DIR "/SONG-002.nxb"));
    esx_fake_put(TMP, pi_song, SONG_LEN);       /* whole: it becomes the file */
    files_start();
    CHECK(!esx_fake_exists(TMP) && same(DIR "/SONG-002.nxb", pi_song, SONG_LEN));
    CHECK(!files_say);
    CHECK(same(SONG1, old_song, sizeof old_song));
}

/* SAVE AS whose settings write fails: the file is not replaced and the temp file goes; the song has the new name
 * (unsaved), so SONG-001 is never written again with its changes, and the settings follow by themselves later */
static void test_saveas_name_write_fails(void)
{
    int i;

    setup();
    unsaved();
    put_other();
    pi_cfg_bad = 1;
    strcpy(app_fname, "OTHER");
    CHECK(files_request(FJ_SAVEAS_FORCE, 0) == FR_STARTED);
    for (i = 0; i < 400 && !files_say; i++)
        frame();
    CHECK(said("SAVE ERROR"));
    CHECK(same(DIR "/OTHER.nxb", other_song, sizeof other_song));
    CHECK(!esx_fake_exists(TMP) && !esx_fake_exists(TMPC));
    CHECK(cfg_names("SONG-001") && strcmp(files_title, "OTHER") == 0);
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 0 && SL_UNSAVED(&app_view));
    CHECK(cnr_is(""));
    CHECK(esx_fake_open_handles() == 0);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
    files_start();                              /* a cut now: SONG-001 comes back, whole */
    CHECK(strcmp(files_title, "SONG-001") == 0 && same(SONG1, old_song, sizeof old_song));
}

/* OPEN of another song whose settings write fails: the settings file is written again by itself (after 10 s with
 * no key), not only after the next attach, so a restart of the app never gives the other song the old name */
static void test_failed_name_write_retried(void)
{
    int i;

    setup();
    esx_fake_put(DIR "/OTHER.nxb", pi_song, SONG_LEN);
    list_rec(0, "OTHER.nxb");
    pi_cfg_bad = 1;
    CHECK(files_request(FJ_OPEN, 0) == FR_STARTED);
    for (i = 0; i < 400 && !files_say; i++)
        frame();
    CHECK(said("SAVE ERROR"));
    CHECK(strcmp(files_title, "OTHER") == 0 && cfg_names("SONG-001"));
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
    pi_cfg_bad = 0;
    for (i = 0; i < 700 && !cfg_names("OTHER"); i++)
        frame();
    CHECK(cfg_names("OTHER"));
    CHECK(i > 490);                             /* not at once: after RETRY_FRAMES */
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 2);
    run(1000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 2);
    /* a settings change alone that failed is not retried by itself (as before) */
    setup();
    pi_cfg_bad = 1;
    app_view.cfg_chg++;
    run(400);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1 && said("SAVE ERROR"));
    pi_cfg_bad = 0;
    run(1000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
}

/* ---- the minors of the final review ---- */

/* Minor 3: no settings write while OPEN is on screen (its rename would move the folder places of OPEN's rows):
 * neither the one files.c starts by itself nor that of a come-back; it follows once OPEN closes */
static void test_no_cfg_write_on_open(void)
{
    setup();
    app_screen = SCREEN_OPEN;
    app_view.cfg_chg++;
    run(300);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);
    app_screen = SCREEN_TRACKS;
    run(200);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1 && !SL_CFG_UNSAVED(&app_view));
    /* a come-back to a fresh Pi whose song is missing, on OPEN: the new song, its name written after OPEN */
    setup_bare();
    esx_fake_mkdir("C:/NEXTBOX");
    esx_fake_mkdir(DIR);
    card_cfg(1, "GONE");
    esx_fake_put(SONG1, old_song, sizeof old_song);
    files_start();
    app_screen = SCREEN_OPEN;
    attach(1);
    run(300);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1 && strcmp(files_title, "SONG-002") == 0);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0 && cfg_names("GONE"));
    app_screen = SCREEN_TRACKS;
    run(200);
    CHECK(cfg_names("SONG-002"));
}

/* Minor 6: SLF_SAVED and SLF_CFG_SAVED are sent again while the ring is full, so a good save clears the dot */
static void test_saved_sent_when_ring_full(void)
{
    setup();
    unsaved();
    ring_full_a0 = SLF_SAVED;
    ring_full_n = 3;
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(200);
    CHECK(ring_full_n == 0 && count_op(SLC_FILE, SLF_SAVED) == 1);
    CHECK(!SL_UNSAVED(&app_view) && !files_say);
    run(700);
    CHECK(count_op(SLC_FILE, SLF_MAKE_SONG) == 1);   /* no autosave of a saved song */
    setup();
    app_view.cfg_chg++;
    ring_full_a0 = SLF_CFG_SAVED;
    ring_full_n = 2;
    CHECK(files_request(FJ_CFG, 0) == FR_STARTED);
    run(200);
    CHECK(ring_full_n == 0 && count_op(SLC_FILE, SLF_CFG_SAVED) == 1 && !SL_CFG_UNSAVED(&app_view));
}

/* D1: the settings write a play key cancelled does not start again in the frames before the state says playing */
static void test_cancelled_cfg_waits_for_state(void)
{
    int i;

    setup();
    app_view.cfg_chg++;
    for (i = 0; i < 100 && esx_fake_count(ESX_F_WRITE) == 0; i++)
        frame();
    CHECK(files_hold(key(ACT_PLAY)) == 0);
    run(3);                                     /* the state has not caught up yet: still stopped */
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1);
    app_view.flags = SLS_F_PLAYING;
    run(300);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 1 && !files_say);
    app_view.flags = 0;
    run(100);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 2 && !SL_CFG_UNSAVED(&app_view));
}

/* A song never saved (SONG-001, no file) still gets its settings written once they change */
static void test_cfg_written_for_unsaved_song(void)
{
    int n;

    setup_bare();
    esx_fake_mkdir(HOME);
    files_start();
    attach(0);
    run(300);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(!esx_fake_exists(SONG1));
    n = count_op(SLC_FILE, SLF_CFG_SAVED);
    app_view.cfg_chg++;
    run(300);
    CHECK(count_op(SLC_FILE, SLF_CFG_SAVED) == n + 1);
    CHECK(!SL_CFG_UNSAVED(&app_view));
    CHECK(!esx_fake_exists(SONG1));
}

/* No settings write before a fresh Pi took SETTINGS.CFG back, and none after a come-back that ended with no name */
static void test_cfg_write_waits_for_comeback(void)
{
    static uint8_t cfg[8000];
    uint32_t n;
    int i;

    /* (a) a HOME change before the Pi came back: the take first */
    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    esx_fake_put(CFG, cfg, make_cfg(cfg, 2, "MY TUNE"));
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    app_view.cfg_chg++;
    attach(1);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0 ||
          first_op(SLC_FILE, SLF_TAKE_CFG) < first_op(SLC_FILE, SLF_MAKE_CFG));
    /* (b) the read of SETTINGS.CFG fails, the song is missing, the scan fails: no name, and no write */
    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    n = make_cfg(cfg, 2, "MY TUNE");            /* autosave 30 S: the save of the new song names it */
    esx_fake_put(CFG, cfg, n);
    pi_cfg[100] ^= 0xFF;                        /* the sounds of the fresh Pi are not those of the card */
    files_start();
    esx_fake_fail_at(1, 6);                     /* the open of SETTINGS.CFG: an I/O error */
    attach(1);
    for (i = 0; i < 300 && count_op(SLC_TOOL, SLT_NEWSONG) != 1; i++)
        frame();
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    esx_fake_fail_at(1, 6);                     /* the F_OPENDIR of the scan */
    run(300);
    CHECK(said("NO CARD"));                     /* (the title still reads MY TUNE) */
    app_view.cfg_chg++;
    run(2000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 0);
    CHECK(same(CFG, cfg, n));
}

/* A SETTINGS.CFG the come-back cannot read (an I/O error, not a missing file) holds the sounds of the player: no
 * settings write replaces it for the rest of the run, by itself or by a SAVE */
static void test_cfg_unreadable_never_overwritten(void)
{
    static uint8_t cfg[8000];
    uint32_t n;

    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    n = make_cfg(cfg, 2, "MY TUNE");
    esx_fake_put(CFG, cfg, n);
    pi_cfg[100] ^= 0xFF;                        /* the sounds of the fresh Pi are not those of the card */
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    esx_fake_fail_at(1, 6);                     /* the open of SETTINGS.CFG by the come-back: an I/O error */
    attach(1);
    run(300);
    CHECK(said("LOAD ERROR"));
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 0);
    CHECK(count_op(SLC_FILE, SLF_TAKE_SONG) == 1);
    app_view.cfg_chg++;
    run(2000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);
    CHECK(same(CFG, cfg, n));
    unsaved();
    CHECK(files_request(FJ_SAVE, 0) == FR_STARTED);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_SAVED) == 1);  /* the song is saved, the settings are not */
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0);
    CHECK(same(CFG, cfg, n));
}

/* No SETTINGS.CFG on the card: the come-back goes on with the defaults, and the settings are written */
static void test_cfg_missing_still_defaults(void)
{
    int n;

    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    files_start();
    attach(1);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 0);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(!said("LOAD ERROR"));
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(esx_fake_exists(CFG));
    n = count_op(SLC_FILE, SLF_MAKE_CFG);
    app_view.cfg_chg++;
    run(2000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == n + 1);
    CHECK(!SL_CFG_UNSAVED(&app_view));
}

/* No C:/NEXTBOX folder, as NextZXOS answers it (ESX_ENOTDIR on the open of SETTINGS.CFG): no settings file, the
 * defaults, and the settings file written; not an unreadable one */
static void test_cfg_enotdir_is_missing(void)
{
    setup_bare();
    files_start();
    esx_fake_fail_at(1, ESX_ENOTDIR);           /* the open of SETTINGS.CFG by the come-back */
    attach(1);
    run(300);
    CHECK(!said("LOAD ERROR"));
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 0);
    CHECK(count_op(SLC_TOOL, SLT_NEWSONG) == 1);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(esx_fake_exists(CFG));
}

/* The file at path starts with the n bytes at p */
static uint8_t same_head(const char *path, const uint8_t *p, uint32_t n)
{
    const uint8_t *d;
    uint32_t len;

    return esx_fake_get(path, &d, &len) && len >= n && memcmp(d, p, n) == 0;
}

/* A change that reaches a fresh Pi before the come-back (a dial turned while it started: it is no longer fresh):
 * the come-back still gives it the settings of the card before any settings write, and its song, which is not
 * MY TUNE, is saved under a new name */
static void test_change_before_comeback_keeps_card(void)
{
    static uint8_t cfg[8000];
    uint32_t n;
    int i;

    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    n = make_cfg(cfg, 1, "MY TUNE");
    esx_fake_put(CFG, cfg, n);
    pi_cfg[100] ^= 0xFF;                        /* the sounds of the fresh Pi are not those of the card */
    esx_fake_put(DIR "/MY TUNE.nxb", old_song, sizeof old_song);
    files_start();
    attach(1);
    run(3);
    app_view.chg++;                             /* SLC_PARAM on the Pi: fresh goes (the fake as sloop_edit.c) */
    app_view.cfg_chg++;                         /* and a HOME change */
    run(2000);
    i = first_op(SLC_FILE, SLF_MAKE_CFG);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);
    CHECK(i < 0 || first_op(SLC_FILE, SLF_TAKE_CFG) < i);
    CHECK(same_head(CFG, cfg, CFGI_LEN));       /* the sounds of the card, whatever was written after */
    CHECK(same(DIR "/MY TUNE.nxb", old_song, sizeof old_song));
    CHECK(strcmp(files_title, "SONG-001") == 0 && esx_fake_exists(SONG1));
}

/* A come-back to a Pi that took or saved no song since it started drops the song name: the FILE card then reads
 * NOT SAVED for the new SONG-nnn, not the -- of a song read from its file */
static void test_dropped_name_reads_not_saved(void)
{
    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    card_cfg(0, "MY TUNE");                     /* autosave OFF: nothing saves the new name */
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    CHECK(files_age == FILES_AGE_FILE);
    app_view.chg_saved = 0;                     /* nextboxd ran on, but never took or saved a song */
    attach(0);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);
    CHECK(strcmp(files_title, "SONG-001") == 0);
    CHECK(files_age == FILES_AGE_NONE);
}

/* The come-back could not read SETTINGS.CFG; the app starts again while nextboxd runs on (not fresh): that come-back
 * gives the Pi the settings of the card before any settings write */
static void test_restart_after_unreadable_cfg(void)
{
    static uint8_t cfg[8000];
    uint32_t n;
    int i;

    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    n = make_cfg(cfg, 1, "MY TUNE");
    esx_fake_put(CFG, cfg, n);
    pi_cfg[100] ^= 0xFF;                        /* the sounds of the fresh Pi are not those of the card */
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    esx_fake_fail_at(1, 6);                     /* the open of SETTINGS.CFG by the come-back: an I/O error */
    attach(1);
    run(300);
    CHECK(said("LOAD ERROR"));
    app_view.cfg_chg++;                         /* a HOME change, never written in this run */
    run(2000);
    CHECK(count_op(SLC_FILE, SLF_MAKE_CFG) == 0 && same(CFG, cfg, n));
    files_start();                              /* the app again; nextboxd still runs */
    attach(0);
    app_view.cfg_chg++;
    run(2000);
    i = first_op(SLC_FILE, SLF_MAKE_CFG);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1);
    CHECK(i < 0 || first_op(SLC_FILE, SLF_TAKE_CFG) < i);
    CHECK(same_head(CFG, cfg, CFGI_LEN));
}

/* SPACE while the come-back to a Pi that is not fresh reads SETTINGS.CFG waits and plays once after it: the take is
 * never refused for a song that plays */
static void test_play_waits_for_keep_take(void)
{
    int i, n;

    setup_bare();
    esx_fake_mkdir(HOME);
    esx_fake_mkdir(DIR);
    card_cfg(1, "MY TUNE");
    esx_fake_put(DIR "/MY TUNE.nxb", pi_song, SONG_LEN);
    files_start();
    n = esx_fake_count(ESX_F_READ);
    attach(0);
    for (i = 0; i < 300 && esx_fake_count(ESX_F_READ) == n; i++)
        frame();
    CHECK(esx_fake_count(ESX_F_READ) > n);
    CHECK(files_hold(key(ACT_PLAY)) == 1);
    run(300);
    CHECK(count_op(SLC_FILE, SLF_TAKE_CFG) == 1 && !files_say);
    CHECK(n_replayed == 1 && replayed[0].k == ACT_PLAY);
}

int main(void)
{
    RUN(test_save_writes_file);
    RUN(test_save_makes_folders);
    RUN(test_paths);
    RUN(test_settings_write_makes_only_nextbox_folder);
    RUN(test_new_song_without_songs_folder_is_001);
    RUN(test_fresh_install_autosave_makes_songs);
    RUN(test_scan_enoent_is_no_folder_too);
    RUN(test_scan_error_is_no_card_and_names_nothing);
    RUN(test_new_song_scan_error_clears_title);
    RUN(test_old_sloop_folder_ignored);
    RUN(test_save_fails_at_each_call);
    RUN(test_card_full_message);
    RUN(test_no_card_message);
    RUN(test_save_no_memory);
    RUN(test_save_stale_made_refused);
    RUN(test_recover_tmp_when_file_missing);
    RUN(test_recover_tmp_removed_when_file_there);
    RUN(test_start_fresh_loads_song_and_cfg);
    RUN(test_start_fresh_cfg_image);
    RUN(test_fresh_without_attach);
    RUN(test_start_not_fresh_keeps_pi);
    RUN(test_start_missing_song_new);
    RUN(test_start_empty_card);
    RUN(test_open_ok);
    RUN(test_play_waits_for_open);
    RUN(test_open_release_song_on_a_fresh_card);
    RUN(test_open_bad_keeps_song);
    RUN(test_open_too_big_refused_before_read);
    RUN(test_open_long_name_by_dirpos);
    RUN(test_find_exact_name_when_not_cut);
    RUN(test_play_cancels_autosave);
    RUN(test_play_waits_for_manual_save);
    RUN(test_save_layer_tiles);
    RUN(test_autosave_conditions);
    RUN(test_stop_first);
    RUN(test_settings_file_layout);
    RUN(test_new_song);
    RUN(test_delete_open_song_refused);
    RUN(test_saveas_exists_then_force);
    RUN(test_saveas_no_name);
    RUN(test_busy_during_comeback);
    RUN(test_play_cancels_auto_cfg);
    RUN(test_held_key_dropped_on_screen_change);
    RUN(test_cfg_new_choice);
    RUN(test_last_saved_age);
    RUN(test_timing_longest_call_kept);
    RUN(test_name_before_rename);
    RUN(test_saveas_cut_at_each_frame);
    RUN(test_recover_checks_temp_crc);
    RUN(test_saveas_name_write_fails);
    RUN(test_failed_name_write_retried);
    RUN(test_no_cfg_write_on_open);
    RUN(test_saved_sent_when_ring_full);
    RUN(test_cancelled_cfg_waits_for_state);
    RUN(test_cfg_written_for_unsaved_song);
    RUN(test_cfg_write_waits_for_comeback);
    RUN(test_cfg_unreadable_never_overwritten);
    RUN(test_cfg_missing_still_defaults);
    RUN(test_cfg_enotdir_is_missing);
    RUN(test_change_before_comeback_keeps_card);
    RUN(test_dropped_name_reads_not_saved);
    RUN(test_restart_after_unreadable_cfg);
    RUN(test_play_waits_for_keep_take);
    T_DONE();
}
