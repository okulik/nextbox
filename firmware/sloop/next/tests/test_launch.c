/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of launch.c (bank 35: the launch of a release, the side of SLOOP) and lscreen.c (bank 36: the texts of
 * spec 7 and the install screen), through the host screen (scr_host.c), each frame as main.c lframe makes it
 * (launch_frame, then lscreen_frame with its value; the status bar LV.status while that is not 0). The platform part,
 * nbboot.c, has its own test with a fake console, Pi and card (platform/next/tests/test_nbboot.c); here it is a
 * double of its API: nbb itself, and nbb_probe, nbb_choose, nbb_answer, nbb_begin and nbb_frame counting their calls,
 * which the tests answer by setting the fields of nbb as nbboot.c would. The files step (lfiles.c, bank 25) runs
 * against a double of nbfiles.c (nbf_begin, nbf_frame; nbfiles.c has its own test, platform/next/tests), which checks
 * that it runs only after NBB_OK and never in a frame with nbb_frame. The keys come through a fake UI ring
 * (kbd_ui_pop), the commands through a cr_send that counts SLC_REC. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "nbboot.h"
#include "nbfiles.h"
#include "mailbox.h"
#include "pages.h"
#include "nb_release.h"
#include "nextbox_pic.h"
#include "../../../../platform/proto/nbnx.h"
#include "../../../../platform/proto/nbver.h"
#include "../../proto/sloop_cmd.h"
#include "../keys.h"
#include "../applink.h"
#include "../launch.h"

/* ---- what main.c, kbd.asm, mailbox.c and pages_next.c own on the Next ---- */

uint8_t host_mb[8192];
uint8_t kbd_flags = KBD_F_NOTES;
volatile uint16_t kbd_ticks;
volatile uint8_t kbd_st[2 * KBD_ROWS];
al_t app_link;
uint8_t app_page = 77;
uint8_t app_list_page = 78;
uint8_t mb_bulk[2] = { 60, 61 };      /* mailbox.c: the two bulk pages of mb_open */
uint8_t mb_file[3] = { 62, 63, 64 };  /* and its three file pages */
uint16_t app_launch_ms;
uint8_t pg_banks[PG_NEX_BANKS];
const uint8_t *mb_nex_banks;
static uint16_t nr_last = 0xFFFF;
#define NR_LOG 64
static uint16_t nr_log[NR_LOG];       /* the first NR_LOG writes since fresh, and how many there were */
static int nr_n;
static int recs, cmds;

uint8_t cr_send(uint8_t op, const uint8_t *a5)
{
    cmds++;
    if (op == SLC_REC && a5[0] == 0)              /* SLR_TOGGLE */
        recs++;
    return 1;
}

void nr_write16(uint16_t reg_val)
{
    nr_last = reg_val;
    if (nr_n < NR_LOG)
        nr_log[nr_n] = reg_val;
    nr_n++;
}

static uint8_t ring[32];
static int ring_n, ring_i;

uint8_t kbd_ui_pop(void)
{
    return ring_i < ring_n ? ring[ring_i++] : 0xFF;
}

static void keys(int n, ...)
{
    va_list ap;

    va_start(ap, n);
    ring_n = ring_i = 0;
    while (n--)
        ring[ring_n++] = (uint8_t)va_arg(ap, int);
    va_end(ap);
}

/* ---- the double of nbfiles.c ---- */

static int tframe;                    /* lframe counts the frames */
static int nbf_begins, nbf_frames, nbf_left, nbf_live, nbf_at = -1;   /* nbf_at: the frame of the last nbf_frame */

void nbf_begin(void)
{
    nbf_begins++;
    CHECK(!nbf_live);
    CHECK(nbb.mode == NBB_M_START || nbb.mode == NBB_M_INSTALL);
    CHECK(nbb.step == NBB_S_DONE ||                                     /* NBB_OK, or connected before the line */
          (LV.ui == LV_LINKED && nbb.step < NBB_S_DONE && !nbb.lpos));
    nbf_live = 1;
}

/* NBF_DONE once nbf_left frames ran */
uint8_t nbf_frame(void)
{
    nbf_frames++;
    CHECK(nbf_live);                  /* only from nbf_begin to NBF_DONE */
    CHECK(nbf_at != tframe);          /* one a frame */
    nbf_at = tframe;
    if (nbf_left)
        nbf_left--;
    if (nbf_left)
        return NBF_RUN;
    nbf_live = 0;
    return NBF_DONE;
}

/* ---- the double of nbboot.c ---- */

nbb_t nbb;
static int probes, chooses, begins, frames, answer = -1;
static uint8_t probe_ret, choose_ret, frame_fb;
static const char *chosen;
static char dl_ver[NBPL_VER_LEN + 1], inst_ver[NBPL_VER_LEN + 1];   /* the versions in the two payload headers */
static int8_t ask_why;

uint8_t nbb_probe(uint8_t fd, const char *fwid, uint8_t *banks)
{
    probes++;
    nbb.fd = fd;
    memcpy(nbb.hdr + NBPL_H_VER, dl_ver, NBPL_VER_LEN);
    CHECK(!strcmp(fwid, NB_FWID) && !strcmp(NB_FWID, "fm1"));
    if (banks && probe_ret != NBB_NOBANKS)
        banks[0] = 0x42;              /* the table read: launch_mode points mb_nex_banks at it */
    return probe_ret;
}

uint8_t nbb_choose(const char *installed)
{
    chooses++;
    chosen = installed;
    memcpy(nbb.inst + NBPL_H_VER, inst_ver, NBPL_VER_LEN);   /* zeros: not a release */
    nbb.ask = ask_why;
    nbb.mode = choose_ret;
    return choose_ret;
}

void nbb_begin(void)
{
    CHECK(!nbf_live);                 /* no retry while the files step runs: it shares the handle */
    if (nbb.mode != NBB_M_START && nbb.mode != NBB_M_INSTALL)
        return;
    begins++;
    nbb.step = NBB_S_WAIT;
    nbb.err = nbb.warn = nbb.pct = nbb.secs = nbb.ro = 0;
}

void nbb_answer(uint8_t install)
{
    answer = install;
    if (nbb.mode != NBB_M_ASK)
        return;
    nbb.mode = install ? NBB_M_INSTALL : NBB_M_KEEP;
    nbb_begin();
}

/* NR 0x7F, the page nextboxd finds the mailbox by: mb_open publishes it (nr7f_n 0 then), nbboot.c again at NB-E0 */
static uint8_t nr7f;
static int nr7f_n;

void nbb_hw_nr7f(uint8_t page)
{
    nr7f = page;
    nr7f_n++;
}

static int next_step = -1;            /* the step the next nbb_frame goes to (-1: none), with next_warn */
static uint8_t next_warn;

uint8_t nbb_frame(uint8_t filebusy)
{
    frames++;
    frame_fb = filebusy;
    CHECK(!nbf_live && nbf_at != tframe);   /* never while the files step runs, nor in a frame of it */
    if (next_step >= 0) {
        nbb.step = (uint8_t)next_step;
        nbb.warn = next_warn;
        next_step = -1;
    }
    return nbb.step == NBB_S_DONE ? NBB_OK : nbb.step == NBB_S_FAIL ? NBB_FAIL : NBB_BUSY;
}

/* ---- helpers ---- */

static void clear(void)
{
    memset(host_ch, 0, sizeof host_ch);
    memset(host_pal, 0, sizeof host_pal);
    host_cells = 0;
}

/* The registers and Layer 2 of lpic.c (scr_host.c): the registers 0, the copper list empty, the install buffer all
 * L2_MARK (no line copied yet, nor cleared), the picture a pattern in which no line is one colour */
#define L2_MARK 0x5A

static void pic_fresh(void)
{
    int y, x;

    memset(host_reg, 0, sizeof host_reg);
    memset(host_cop, 0, sizeof host_cop);
    host_cop_starts = 0;
    memset(host_l2, L2_MARK, sizeof host_l2);
    for (y = 0; y < LPIC_LINES; y++)
        for (x = 0; x < 256; x++)
            host_pic[y][x] = (uint8_t)(y + 3 * x + 1);
}

static void fresh(void)
{
    memset(&nbb, 0xA5, sizeof nbb);                 /* bank 5 as the NEX loader left it: launch_mode clears both */
    memset(&LV, 0xA5, sizeof LV);
    memset(&app_link, 0, sizeof app_link);
    memset(host_mb, 0, sizeof host_mb);
    memset(pg_banks, 0, sizeof pg_banks);
    mb_nex_banks = 0;
    probes = chooses = begins = frames = recs = cmds = 0;
    nbf_begins = nbf_frames = nbf_live = 0;
    nbf_left = 1;                     /* the files step: done on its first frame, unless a test says more */
    nbf_at = -1;
    next_step = -1;
    next_warn = 0;
    answer = -1;
    probe_ret = NBB_REL;
    choose_ret = NBB_M_START;
    chosen = 0;
    memset(dl_ver, 0, sizeof dl_ver);
    memset(inst_ver, 0, sizeof inst_ver);
    ask_why = 0;
    kbd_flags = KBD_F_NOTES;
    kbd_ticks = 0;
    app_launch_ms = 0;
    nr_last = 0xFFFF;
    nr_n = 0;
    nr7f = 0;
    nr7f_n = 0;
    ring_n = ring_i = 0;
    host_mb[NBNX_OFF_FLAGS] = NBNX_FLAG_DEV;   /* as mb_open leaves it */
    app_page = 77;
    app_list_page = 78;
    mb_bulk[0] = 60;
    mb_bulk[1] = 61;
    mb_file[0] = 62;
    mb_file[1] = 63;
    mb_file[2] = 64;
    clear();
    pic_fresh();
}

/* The pages main takes after launch_mode, n of them (the others 0xFF: NextZXOS had none), as main.c does: the
 * first into LV.page[LAUNCH_REL - 1] */
static void pages(int n)
{
    int i;

    for (i = 0; i < LAUNCH_REL; i++)
        LV.page[LAUNCH_REL - 1 - i] = i < n ? (uint8_t)(100 + i) : 0xFF;
}

/* A release through launch_mode and its pages, then launch_choose with mode m */
static uint8_t release(uint8_t m)
{
    fresh();
    choose_ret = m;
    CHECK(launch_mode(3) == LAUNCH_REL);
    pages(LAUNCH_REL);
    return launch_choose();
}

/* The install screen (lscreen.c; its places are not in launch.h): every cell the transparent tile LS_TCLEAR but the
 * panel, rows LS_BOT - n to LS_BOT - 1 for a panel of n rows, cells LS_X to LS_X + LS_W - 1 (over the picture), the
 * lines from LS_X; at most LS_NMAX rows */
#define LS_TCLEAR 255
#define LS_X      8
#define LS_W      64
#define LS_TOP    4               /* the picture window: rows LS_TOP to LS_BOT - 1 */
#define LS_BOT    28
#define LS_NMAX   5
#define VLINE     "NEXTBOX " NB_VERSION_UC   /* the first line while it installs */
#define NR(r, v)  ((uint16_t)((v) << 8 | (r)))

/* The text of row y from x, the transparent cells as spaces, the trailing spaces cut */
static const char *rowtext(uint8_t y)
{
    static char b[SCR_W + 1];
    int n;

    memcpy(b, host_row(y), SCR_W);
    b[SCR_W] = 0;
    for (n = 0; n < SCR_W; n++)
        if (host_ch[y][n] == LS_TCLEAR)
            b[n] = ' ';
    for (n = SCR_W; n > 0 && b[n - 1] == ' '; n--)
        b[n - 1] = 0;
    return b;
}

/* The text of row y from column LS_X, where the lines of the install screen start ("" for a blank row) */
static const char *line(uint8_t y)
{
    const char *r = rowtext(y);

    return strlen(r) > LS_X ? r + LS_X : "";
}

/* Line i of a panel of n rows */
static const char *pline(int n, int i)
{
    return line((uint8_t)(LS_BOT - n + i));
}

/* The style of line i of a panel of n rows (its first cell) */
static uint8_t ppal(int n, int i)
{
    return host_pal[LS_BOT - n + i][LS_X];
}

/* 1 when the screen is the panel of n rows and nothing else: tile LS_TCLEAR defined all transparent (index 15 in
 * every pixel), in every cell outside the panel; in the panel, glyphs only (the font on the style background) */
static int panel_ok(int n)
{
    int ok = 1, y, x, in;

    for (x = 0; x < 32; x++)
        ok &= host_tdef[LS_TCLEAR][x] == 0xFF;
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            in = y >= LS_BOT - n && y < LS_BOT && x >= LS_X && x < LS_X + LS_W;
            ok &= in ? host_ch[y][x] < TL_FIRST : host_ch[y][x] == LS_TCLEAR;
        }
    if (!ok)
        for (y = LS_BOT - LS_NMAX; y < LS_BOT; y++)
            printf("  panel %d, row %d: %s\n", n, y, rowtext((uint8_t)y));
    return ok;
}

/* 1 when the screen is the panel of n rows in a black picture window (no picture: the page guard failed): the
 * window, rows LS_TOP to LS_BOT - 1, cells LS_X to LS_X + LS_W - 1, glyphs only, every cell of it above the panel a
 * space in the style of the panel (black), every cell outside it LS_TCLEAR; the stripes show in the border only */
static int black_window_ok(int n)
{
    int ok = 1, y, x;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            if (y < LS_TOP || y >= LS_BOT || x < LS_X || x >= LS_X + LS_W)
                ok &= host_ch[y][x] == LS_TCLEAR;
            else if (y < LS_BOT - n)
                ok &= host_ch[y][x] == 0 && host_pal[y][x] == PAL_WHITE;
            else
                ok &= host_ch[y][x] < TL_FIRST;
        }
    if (!ok)
        for (y = LS_TOP; y < LS_BOT; y++)
            printf("  black window %d, row %d: %s\n", n, y, rowtext((uint8_t)y));
    return ok;
}

/* 1 when some row of the screen reads s (from its first non-space cell) */
static int shows(const char *s)
{
    uint8_t y;
    const char *r;

    for (y = 0; y < SCR_H; y++) {
        r = rowtext(y);
        while (*r == ' ')
            r++;
        if (!strcmp(r, s))
            return 1;
    }
    return 0;
}

/* 1 when some row of the screen holds s */
static int has(const char *s)
{
    uint8_t y;

    for (y = 0; y < SCR_H; y++)
        if (strstr(rowtext(y), s))
            return 1;
    return 0;
}

/* A frame of main.c lframe: the files step, the launch with what it gave, the screen; the value of the launch */
static uint8_t lframe(uint8_t filebusy)
{
    uint8_t r;

    tframe++;
    r = launch_frame(lfiles_frame(filebusy));
    lscreen_frame(r);
    return r;
}

/* A frame of the install screen: LAUNCH_BUSY while it stays (lframe LAUNCH_SHOWN), else its end */
static uint8_t iframe(void)
{
    uint8_t r = lframe(0);

    return r == LAUNCH_SHOWN ? LAUNCH_BUSY : r;
}

/* A frame of the main loop: what the status bar shows (main.c: LV.status while lframe is not 0) */
static const char *bg(uint8_t filebusy)
{
    return lframe(filebusy) ? LV.status : 0;
}

/* ---- the tests ---- */

/* A pushed app (no handle) is dev: nothing read from a file, no pages, no launch; a NEX without a payload of this
 * firmware is dev too, its bank table kept for mb_open; a release takes its pages */
static void test_pushed_release_is_dev(void)
{
    fresh();
    CHECK(launch_mode(0xFF) == LAUNCH_DEV);
    CHECK(probes == 0 && mb_nex_banks == 0);
    CHECK(launch_choose() == LAUNCH_NONE);
    CHECK(chooses == 0 && begins == 0);
    CHECK(host_mb[NBNX_OFF_FLAGS] & NBNX_FLAG_DEV);     /* still the dev flag of mb_open */
    CHECK(kbd_flags & KBD_F_NOTES);
    CHECK(lframe(0) == 0 && frames == 0);            /* the status bar as before: app_link.nopi */
    app_link.nopi = 1;
    CHECK(lframe(0) == 1);
    CHECK(!strcmp(bg(0), "NO PI: NEXTBOXD NOT RUNNING"));
    app_link.nopi = 0;
    CHECK(bg(0) == 0);
    CHECK(launch_enter() == 0 && recs == 0);            /* ENTER is REC: none before nextboxd attached once */
    app_link.linked = 1;
    CHECK(launch_enter() == 0 && recs == 1);
    CHECK(host_cells == 0);

    fresh();
    probe_ret = NBB_DEV;                                /* a dev build loaded by NextZXOS */
    CHECK(launch_mode(4) == LAUNCH_DEV && probes == 1 && nbb.fd == 4);
    CHECK(mb_nex_banks == pg_banks && pg_banks[0] == 0x42);
    CHECK(launch_choose() == LAUNCH_NONE && chooses == 0);

    CHECK(release(NBB_M_START) == LAUNCH_START);
    CHECK(launch_frame(0) != LAUNCH_SHOWN && host_cells == 0);   /* no install screen */
    CHECK(mb_nex_banks == pg_banks && nbb.fd == 3);
    CHECK(nbb.boot == 100 && nbb.nring == 4 && nbb.ring[0] == 101 && nbb.ring[3] == 104);
    CHECK(chooses == 1 && !strcmp(chosen, NB_INSTALL_NEX) && !strcmp(chosen, "C:/NEXTBOX/NEXTBOX.NEX"));
    CHECK(nbb.mb == 77);                                /* the mailbox page, for NR 0x7F after NB-E0 */
    CHECK(!(host_mb[NBNX_OFF_FLAGS] & NBNX_FLAG_DEV));  /* a release: not launched as dev */
}

/* A start shows TRACKS at once: no install screen, the notes on, the launch begun and run a step a frame in the
 * background, never during a file job's esxDOS call (filebusy passed on) */
static void test_start_shows_tracks_first(void)
{
    CHECK(release(NBB_M_START) == LAUNCH_START);
    CHECK(begins == 1 && nbb.step == NBB_S_WAIT);
    CHECK(kbd_flags & KBD_F_NOTES);
    lscreen_draw();                                     /* nothing of the install screen */
    CHECK(host_cells == 0);
    CHECK(lframe(1) >= 2 && frames == 1 && frame_fb == 1);
    CHECK(lframe(0) >= 2 && frames == 2 && frame_fb == 0);
    CHECK(host_cells == 0);
}

/* The status bar while the start runs: spec 7, the status column; 0 (as before) once connected */
static void test_status_texts(void)
{
    uint8_t t;

    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbb.secs = 42;
    CHECK(!strcmp(bg(0), "PI: WAITING FOR ALPINENEXT 42 S"));
    t = lframe(0);
    CHECK(t == lframe(0));                           /* nothing changed: the same tag, no new draw */
    nbb.secs = 43;
    CHECK(lframe(0) != t);
    nbb.step = NBB_S_CHECK;
    CHECK(!strcmp(bg(0), "PI: CHECKING THE PI"));
    nbb.step = NBB_S_SEND;
    nbb.pct = 45;
    CHECK(!strcmp(bg(0), "PI: SENDING NEXTBOXD 45 %"));   /* a repair */
    nbb.step = NBB_S_SAVE;
    CHECK(!strcmp(bg(0), "PI: SAVING ON THE PI CARD"));
    nbb.step = NBB_S_START;
    CHECK(!strcmp(bg(0), "PI: STARTING NEXTBOXD"));
    nbb.step = NBB_S_ATTACH;
    CHECK(!strcmp(bg(0), "PI: WAITING FOR NEXTBOXD"));
    nbb.step = NBB_S_DONE;                              /* attached; the link sees it this frame or the next */
    CHECK(!strcmp(bg(0), "PI: WAITING FOR NEXTBOXD"));
    app_link.pi_ok = 1;
    kbd_ticks = 3456;
    CHECK(lframe(0) == 0 && bg(0) == 0);
    CHECK(app_launch_ms == 3456);
    kbd_ticks = 9999;
    app_link.pi_ok = 0;                                 /* nextboxd went away later: NO PI as before */
    app_link.nopi = 1;
    CHECK(lframe(0) == 1 && app_launch_ms == 3456);
    {
        static const struct { uint8_t code; const char *s; } F[] = {
            { NBB_E_NOUART, "PI: NO ANSWER" }, { NBB_E_SPIOFF, "PI: SPI LINK OFF" },
            { NBB_E_NOMEM, "PI: NO MEMORY" }, { NBB_E_FILE, "PI: FILE ERROR" },
            { NBB_E_NOREPLY, "PI: STOPPED ANSWERING" }, { NBB_E_NOATTACH, "PI: NEXTBOXD DOES NOT ANSWER" },
            { NBB_E_NSTALL, "PI: TRANSFER STOPPED" }, { NBB_E_PY, "PI: LOADER FAILED E1" },
            { NBB_E_NOLZMA, "PI: NO PYTHON" }, { NBB_E_OLD, "PI: ALPINENEXT TOO OLD" },
            { NBB_E_SPI, "PI: CANNOT READ THE NEXT" }, { NBB_E_STALL, "PI: TRANSFER STOPPED" },
            { NBB_E_DAMAGED, "PI: NEXTBOXD DAMAGED" }, { NBB_E_START, "PI: NEXTBOXD DID NOT START" },
            { NBB_E_WRITE, "PI: CANNOT WRITE ITS CARD" }, { NBB_E_FORMAT, "PI: UNKNOWN FILE" },
            { NBB_E_PERSIST, "PI: NOT SAVED ON THE PI CARD" }, { 42, "PI: LOADER FAILED E42" },
            { 255, "PI: LOADER FAILED E255" },
        };
        char want[64];
        unsigned i;

        for (i = 0; i < sizeof F / sizeof F[0]; i++) {
            CHECK(release(NBB_M_START) == LAUNCH_START);
            nbb.step = NBB_S_FAIL;
            nbb.err = F[i].code;
            snprintf(want, sizeof want, "%s   ENTER RETRY", F[i].s);
            CHECK(!strcmp(bg(0), want));
            if (strcmp(bg(0), want))
                printf("  code %u: %s\n", F[i].code, bg(0));
            CHECK(frames == 0);                         /* failed: no step until ENTER */
            CHECK(strlen(want) < LV_STATUS);
        }
    }
}

/* Connected after NB-E10 (a repair in the RO overlay mode the Pi did not persist; nextboxd runs): the status bar says
 * PI: NOT SAVED ON THE PI CARD for LV_HOLD frames, once, then as before; a plain start says nothing */
static void test_start_not_saved_shows_once(void)
{
    int i, n = 0;
    const char *t;

    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbb.step = NBB_S_DONE;
    nbb.warn = NBB_E_PERSIST;
    CHECK(!strcmp(bg(0), "PI: WAITING FOR NEXTBOXD"));
    app_link.pi_ok = 1;
    for (i = 0; i < 2 * LV_HOLD; i++) {
        t = bg(0);
        if (t && !strcmp(t, "PI: NOT SAVED ON THE PI CARD"))
            n++;
        else
            CHECK(t == 0);
    }
    CHECK(n == LV_HOLD);
    CHECK(frames == 0 && launch_enter() == 0);          /* connected: ENTER is REC */
    app_link.pi_ok = 0;                                 /* lost later: ENTER starts again, the warning gone */
    app_link.nopi = 1;
    CHECK(launch_enter() == 1 && nbb.step == NBB_S_WAIT && LV.hold == 0);
    CHECK(release(NBB_M_START) == LAUNCH_START);        /* no NB-E10: nothing once connected */
    nbb.step = NBB_S_DONE;
    app_link.pi_ok = 1;
    CHECK(bg(0) == 0);
}

/* ENTER while not connected: the retry from the console step after a failure (and after a connection was lost);
 * while the start runs it is taken and does nothing */
static void test_enter_retries_when_not_connected(void)
{
    CHECK(release(NBB_M_START) == LAUNCH_START && begins == 1);
    app_link.linked = 1;                                /* attached once, the link lost since */
    CHECK(launch_enter() == 1 && begins == 1 && recs == 0);   /* running: nothing, no REC */
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOUART;
    lframe(0);
    CHECK(launch_enter() == 1 && begins == 2 && nbb.step == NBB_S_WAIT);
    CHECK(!strcmp(bg(0), "PI: WAITING FOR ALPINENEXT 0 S"));
    nbb.step = NBB_S_DONE;
    app_link.pi_ok = 1;
    lframe(0);                                       /* connected; the files step begins */
    lframe(0);                                       /* and ends (one frame here: test_no_overlap) */
    app_link.pi_ok = 0;                                 /* and lost again */
    CHECK(launch_enter() == 1 && begins == 3 && nbb.step == NBB_S_WAIT);
    CHECK(lframe(0) >= 2 && frames > 0);             /* the launch text again */
}

/* The DEV MODE flip (applink.h): the Pi reboots to apply the new port role, so with the flip pending and the Pi gone
 * the launch begins again on its own at the first due (AL_FLIP_FIRST frames from the step), then every
 * AL_FLIP_EVERY from the last. launch_bg counts the frames (one a lframe here; al_frame belongs to main, not the
 * test) and clears the flip: a re-attach (nextboxd is back), or no NO PI within AL_FLIP_GIVEUP frames (the set
 * failed or changed nothing). A due is taken only when the gates pass: not attached, not mid launch (L_MID), not
 * from LV_BREAK (BREAK means no retry), not in dev, not while the files step runs. ENTER still retries by hand */
static void test_usb_flip_relaunches_on_its_own(void)
{
    CHECK(release(NBB_M_START) == LAUNCH_START && begins == 1);
    nbb.step = NBB_S_DONE;                              /* the first launch completed */
    app_link.pi_ok = app_link.linked = 1;
    lframe(0);                                          /* connected: LV_LINKED, the files step begins */
    lframe(0);                                          /* and ends (one frame here) */
    CHECK(LV.ui == LV_LINKED && LV.files == LV_F_DONE);
    /* the counting and the two clears */
    app_link.usb_flip = 1;                              /* the step was sent (home.c step) */
    app_link.flip_at = 0;
    lframe(0);
    lframe(0);
    CHECK(app_link.usb_flip == 3 && begins == 1);       /* the Pi still up: the count grows, no retry */
    app_link.usb_flip = AL_FLIP_GIVEUP - 1;
    lframe(0);
    CHECK(app_link.usb_flip == AL_FLIP_GIVEUP);         /* no NO PI yet */
    lframe(0);
    CHECK(app_link.usb_flip == 0);                      /* cleared: the flip did not take the Pi down */
    app_link.usb_flip = 100;
    app_link.attached = 1;                              /* the re-attach frame (al_frame sets it in main) */
    lframe(0);
    CHECK(app_link.usb_flip == 0);                      /* cleared: nextboxd is back */
    app_link.attached = 0;
    /* the due: first at AL_FLIP_FIRST frames from the step, then every AL_FLIP_EVERY from the last */
    app_link.pi_ok = 0;                                 /* the flip: the Pi reboots, nextboxd gone */
    app_link.nopi = 1;
    app_link.usb_flip = AL_FLIP_FIRST - 2;             /* not yet due (the frame counts one more) */
    lframe(0);
    CHECK(app_link.usb_flip == AL_FLIP_FIRST - 1 && begins == 1 && LV.ui == LV_LINKED);   /* NO PI as before */
    lframe(0);                                          /* due: the launch begins again on its own */
    CHECK(begins == 2 && nbb.step == NBB_S_WAIT && LV.ui == LV_START);
    CHECK(!strcmp(bg(0), "PI: WAITING FOR ALPINENEXT 0 S"));
    nbb.step = NBB_S_FAIL;                              /* the attempt fails (the Pi still booting) */
    nbb.err = NBB_E_NOUART;
    lframe(0);
    app_link.usb_flip = AL_FLIP_FIRST + AL_FLIP_EVERY - 2;   /* one frame short of the next due */
    lframe(0);
    CHECK(begins == 2);                                 /* not yet */
    lframe(0);                                          /* due again */
    CHECK(begins == 3 && nbb.step == NBB_S_WAIT);
    /* the gates */
    nbb.step = NBB_S_DONE;
    app_link.pi_ok = 1;
    app_link.nopi = 0;
    lframe(0);                                          /* connected again: LV_LINKED */
    CHECK(LV.ui == LV_LINKED && app_link.usb_flip == 0);   /* the flip is over (cleared: no NO PI) */
    app_link.nopi = 1;                                  /* NO PI shown while attached: no retry */
    app_link.usb_flip = AL_FLIP_FIRST + 2 * AL_FLIP_EVERY;
    app_link.flip_at = 0;
    CHECK(lframe(0) == 1 && begins == 3);
    app_link.pi_ok = 0;                                 /* lost, mid launch (L_MID): no retry */
    nbb.step = NBB_S_CHECK;
    nbb.lpos = 100;
    lframe(0);
    CHECK(begins == 3);
    nbb.lpos = 0;
    nbb.step = NBB_S_FAIL;
    LV.ui = LV_BREAK;                                   /* BREAK means no retry */
    CHECK(lframe(0) == 1 && begins == 3);
    LV.ui = LV_LINKED;                                  /* back: the due is taken now */
    lframe(0);
    CHECK(begins == 4 && nbb.step == NBB_S_WAIT);
    fresh();                                            /* dev: no launch at all */
    CHECK(launch_mode(0xFF) == LAUNCH_DEV && launch_choose() == LAUNCH_NONE);
    app_link.nopi = 1;
    app_link.usb_flip = AL_FLIP_FIRST;
    app_link.flip_at = 0;
    CHECK(lframe(0) == 1 && begins == 0);
}

/* The ring of the DEV MODE flip in the status line (lscreen.c), as the DELETE ring (hold.h): while the flip is
 * pending and the Pi is gone and no attempt runs, launch_bg retags as the wait goes on (2 + the cells, a cell
 * every 512 frames) and the ring fills with solid squares; an attempt running shows the launch texts instead,
 * and the ring goes when the flip is cleared (the attach) */
static void test_usb_flip_bar(void)
{
    CHECK(release(NBB_M_START) == LAUNCH_START && begins == 1);
    nbb.step = NBB_S_DONE;
    app_link.pi_ok = app_link.linked = 1;
    lframe(0);                                          /* connected: LV_LINKED, the files step begins */
    lframe(0);                                          /* and ends */
    CHECK(LV.ui == LV_LINKED && LV.files == LV_F_DONE);
    app_link.pi_ok = 0;                                 /* the flip: the Pi reboots, nextboxd gone */
    app_link.nopi = 1;
    app_link.usb_flip = 1;                              /* the step was sent (home.c usb_send) */
    app_link.flip_at = 1;                               /* kept in sync: no attempt is due in this test */
    CHECK(lframe(0) == 2);                              /* the ring tag: 2 + the cells filled */
    CHECK(!strcmp(bg(0), "PI REBOOTING  [-------------]"));
    app_link.usb_flip = 511;                            /* a cell every 512 frames (the frame counts one) */
    app_link.flip_at = 511;
    CHECK(lframe(0) == 3);
    CHECK(!strcmp(bg(0), "PI REBOOTING  [\x7f------------]"));
    app_link.usb_flip = 5 * 512 - 1;
    app_link.flip_at = 5 * 512 - 1;
    CHECK(lframe(0) == 7);
    CHECK(!strcmp(bg(0), "PI REBOOTING  [\x7f\x7f\x7f\x7f\x7f--------]"));
    app_link.usb_flip = 13 * 512 - 1;                   /* full at 13 cells */
    app_link.flip_at = 13 * 512 - 1;
    CHECK(lframe(0) == 15);
    CHECK(!strcmp(bg(0), "PI REBOOTING  [\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f]"));
    app_link.usb_flip = 0xFFFF;                         /* past the end: full, the tag caps at 129 */
    app_link.flip_at = 0xFFFF;
    CHECK(lframe(0) == 129);
    CHECK(!strcmp(bg(0), "PI REBOOTING  [\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f]"));
    LV.ui = LV_START;                                   /* an attempt running: the launch texts take over */
    nbb.step = NBB_S_WAIT;
    app_link.usb_flip = 3000;
    app_link.flip_at = 3000;
    CHECK(!strcmp(bg(0), "PI: WAITING FOR ALPINENEXT 0 S"));
    LV.ui = LV_LINKED;                                  /* the attach: the flip is cleared, the ring goes */
    nbb.step = NBB_S_DONE;
    app_link.pi_ok = 1;
    app_link.nopi = 0;
    app_link.usb_flip = 0;                              /* as al_frame leaves it on the attach */
    CHECK(lframe(0) == 0 && bg(0) == 0);
}

/* Connected while the stage-1 line goes out (a release nextboxd that ran already attaches once APP_HB moves, maybe
 * mid-line): the launch goes on, with no status text, to NBB_S_DONE or NBB_S_FAIL (the loader answers NB-E0 when
 * ours runs), so no half-typed line stays in the shell for the CR of a later nbb_begin to run; ENTER while it does is
 * taken and does nothing. NB-E10 on the way: PI: NOT SAVED ON THE PI CARD once. Connected before the line began (no
 * line byte typed, nbb.lpos 0): no more steps, as before. */
static void test_linked_mid_line_goes_on_to_the_end(void)
{
    int i, n = 0;
    const char *t;

    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbb.step = NBB_S_CHECK;
    nbb.lpos = 100;                                     /* part of the line typed */
    CHECK(bg(0) != 0 && frames == 1);
    app_link.pi_ok = app_link.linked = 1;
    CHECK(bg(1) == 0 && frames == 2 && frame_fb == 1);  /* connected: no text, the steps go on, filebusy passed */
    CHECK(bg(0) == 0 && frames == 3);
    CHECK(launch_enter() == 0 && recs == 1);            /* connected: ENTER is REC */
    app_link.pi_ok = 0;                                 /* lost meanwhile: NO PI, ENTER does not begin again */
    app_link.nopi = 1;
    CHECK(launch_enter() == 1 && begins == 1);
    CHECK(lframe(0) == 1 && frames == 4);
    app_link.pi_ok = 1;
    app_link.nopi = 0;
    next_step = NBB_S_DONE;                             /* NB-E0, the heartbeat moved */
    CHECK(bg(0) == 0 && frames == 5 && nbb.step == NBB_S_DONE);
    CHECK(bg(0) == 0 && frames == 5);                   /* done: no more steps; the files step begins */
    CHECK(bg(0) == 0 && frames == 5 && LV.files == LV_F_DONE);   /* and ends (one frame here) */
    app_link.pi_ok = 0;
    app_link.nopi = 1;
    CHECK(launch_enter() == 1 && begins == 2 && nbb.step == NBB_S_WAIT);   /* done: ENTER begins again */

    /* a failure on the way: no text either; ENTER after the link went begins again */
    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbb.step = NBB_S_SEND;
    nbb.lpos = 380;
    app_link.pi_ok = 1;
    CHECK(bg(0) == 0 && frames == 1);
    next_step = NBB_S_FAIL;
    nbb.err = NBB_E_NOREPLY;
    CHECK(bg(0) == 0 && frames == 2);
    CHECK(bg(0) == 0 && frames == 2);
    app_link.pi_ok = 0;
    app_link.nopi = 1;
    CHECK(launch_enter() == 1 && begins == 2);

    /* NB-E10 while connected: the warning once, for LV_HOLD frames */
    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbb.step = NBB_S_START;
    nbb.lpos = 380;
    app_link.pi_ok = 1;
    CHECK(bg(0) == 0 && frames == 1);
    next_step = NBB_S_DONE;
    next_warn = NBB_E_PERSIST;
    for (i = 0; i < 2 * LV_HOLD; i++) {
        t = bg(0);
        if (t && !strcmp(t, "PI: NOT SAVED ON THE PI CARD"))
            n++;
        else
            CHECK(t == 0);
    }
    CHECK(n == LV_HOLD && frames == 2);

    /* connected before the line began: no more steps */
    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbb.step = NBB_S_CHECK;
    nbb.lpos = 0;
    app_link.pi_ok = 1;
    CHECK(bg(0) == 0 && bg(0) == 0 && frames == 0);
    CHECK(bg(0) == 0 && frames == 0 && LV.files == LV_F_DONE);   /* the files step ran (one frame here) */
    app_link.pi_ok = 0;
    app_link.nopi = 1;
    CHECK(launch_enter() == 1 && begins == 2);          /* lost: ENTER begins again */
}

/* ENTER while connected is REC as before; and in dev */
static void test_enter_is_rec_when_connected(void)
{
    CHECK(release(NBB_M_START) == LAUNCH_START);
    app_link.pi_ok = app_link.linked = 1;               /* the dev service or ours already ran */
    CHECK(launch_enter() == 0 && begins == 1 && recs == 1 && cmds == 1);
    CHECK(lframe(0) == 0 && frames == 0);               /* connected: no more steps */
    CHECK(launch_enter() == 0 && recs == 2);
    fresh();
    CHECK(launch_mode(0xFF) == LAUNCH_DEV);
    app_link.linked = 1;
    CHECK(launch_choose() == LAUNCH_NONE && launch_enter() == 0 && recs == 1);
    app_link.linked = 0;                                /* not attached yet: nothing goes (main.c send) */
    CHECK(launch_enter() == 0 && recs == 1);
}

/* The install screen while it runs: a panel of 3 rows, NEXTBOX and the version, the step, then the RO line only in
 * the RO overlay mode during STATE 7 (else blank); the notes off while it shows */
static void test_install_step_texts(void)
{
    static const struct { uint8_t step, pct, secs; const char *s; } S[] = {
        { NBB_S_WAIT, 0, 42, "WAITING FOR THE PI 42 S" },
        { NBB_S_CHECK, 0, 0, "CHECKING THE PI" },
        { NBB_S_SEND, 45, 0, "SENDING NEXTBOXD 45 %" },
        { NBB_S_SEND, 100, 0, "SENDING NEXTBOXD 100 %" },
        { NBB_S_SAVE, 0, 0, "SAVING ON THE PI CARD" },
        { NBB_S_START, 0, 0, "STARTING NEXTBOXD" },
        { NBB_S_ATTACH, 0, 0, "WAITING FOR NEXTBOXD" },
        { NBB_S_COPY, 40, 0, "COPYING TO C:/NEXTBOX/NEXTBOX.NEX 40 %" },
    };
    unsigned i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    CHECK(begins == 1 && !(kbd_flags & KBD_F_NOTES));
    CHECK(iframe() == LAUNCH_BUSY && frames == 1 && frame_fb == 0);
    CHECK(panel_ok(3));
    CHECK(!strcmp(pline(3, 0), VLINE) && !strcmp(pline(3, 1), "WAITING FOR THE PI 0 S") && !strcmp(pline(3, 2), ""));
    CHECK(ppal(3, 0) == PAL_WHITE && ppal(3, 1) == PAL_G4);
    for (i = 0; i < sizeof S / sizeof S[0]; i++) {
        nbb.step = S[i].step;
        nbb.pct = S[i].pct;
        nbb.secs = S[i].secs;
        CHECK(iframe() == LAUNCH_BUSY);
        CHECK(panel_ok(3) && !strcmp(pline(3, 0), VLINE) && !strcmp(pline(3, 1), S[i].s));
        if (!shows(S[i].s))
            printf("  step %u: %s\n", S[i].step, S[i].s);
        CHECK(!has("ALPINENEXT SAVES"));
        CHECK(!has("ENTER"));
    }
    nbb.step = NBB_S_SAVE;
    nbb.ro = 1;                                         /* the Pi in RO overlay mode, STATE 7 */
    iframe();
    CHECK(shows("SAVING ON THE PI CARD"));
    CHECK(panel_ok(3) && !strcmp(pline(3, 2), "ALPINENEXT SAVES ALL ITS PENDING CHANGES TO ITS CARD"));
    CHECK(ppal(3, 2) == PAL_G4);
    nbb.step = NBB_S_START;                             /* past STATE 7: the line goes */
    iframe();
    CHECK(!has("ALPINENEXT SAVES"));
    clear();
    iframe();                                           /* nothing changed: nothing drawn */
    CHECK(host_cells == 0);
    CHECK(!(kbd_flags & KBD_F_NOTES));
}

/* A failure on the install screen: both lines of spec 7 for each code, and ENTER TRY AGAIN, BREAK GO ON, in a panel
 * of 3 rows; every code shows its lines whole within the 64 cells of the panel */
static void test_install_failure_texts(void)
{
    static const struct { uint8_t code; const char *a, *b; } F[] = {
        { NBB_E_NOUART, "THE PI DOES NOT ANSWER", "IS THE PI FITTED, WITH ALPINENEXT ON ITS CARD?" },
        { NBB_E_SPIOFF, "THE PI SPI LINK IS OFF", "THIS CORE MAY HAVE NO PI SPI LINK: SEE SUPPORTED.MD" },
        { NBB_E_NOMEM, "NOT ENOUGH MEMORY", "NEXTZXOS HAS NO 8K PAGE FREE" },
        { NBB_E_FILE, "CANNOT READ OR WRITE THE .NEX FILE", "COPY THE DOWNLOAD TO THE CARD AGAIN" },
        { NBB_E_NOREPLY, "THE PI STOPPED ANSWERING", 0 },
        { NBB_E_NOATTACH, "NEXTBOXD DOES NOT ANSWER", "ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI" },
        { NBB_E_NSTALL, "THE TRANSFER STOPPED", 0 },
        { NBB_E_PY, "THE PI LOADER FAILED (E1)", 0 },
        { NBB_E_NOLZMA, "THE PI HAS NO PYTHON WITH SPIDEV AND LZMA", 0 },
        { NBB_E_OLD, "ALPINENEXT IS TOO OLD", "NEXTBOX NEEDS ALPINENEXT 0.5.9 OR NEWER" },
        { NBB_E_SPI, "THE PI CANNOT READ THE NEXT OVER SPI", 0 },
        { NBB_E_STALL, "THE TRANSFER STOPPED", 0 },
        { NBB_E_DAMAGED, "NEXTBOXD ARRIVED DAMAGED", "IF IT HAPPENS AGAIN, COPY THE DOWNLOAD AGAIN" },
        { NBB_E_START, "NEXTBOXD DID NOT START", "ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI" },
        { NBB_E_WRITE, "THE PI CANNOT WRITE ITS CARD", 0 },
        { NBB_E_FORMAT, "THE PI LOADER DOES NOT KNOW THIS FILE", 0 },
        { NBB_E_PERSIST, "ALPINENEXT COULD NOT SAVE TO ITS CARD", "NEXTBOXD RUNS UNTIL THE PI RESTARTS" },
        { 42, "THE PI LOADER FAILED (E42)", 0 },
        { 200, "THE PI LOADER FAILED (E200)", 0 },
    };
    char a[64];
    const char *wa, *wb;
    unsigned i, c;

    for (c = 1; c < 256; c++) {                         /* every code: those of the table, the others E<n> */
        snprintf(a, sizeof a, "THE PI LOADER FAILED (E%u)", c);
        wa = a;
        wb = "";
        for (i = 0; i < sizeof F / sizeof F[0]; i++)
            if (F[i].code == c) {
                wa = F[i].a;
                wb = F[i].b ? F[i].b : "";
            }
        CHECK(strlen(wa) <= LS_W && strlen(wb) <= LS_W);
        CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
        iframe();
        nbb.step = NBB_S_FAIL;
        nbb.err = (uint8_t)c;
        CHECK(iframe() == LAUNCH_BUSY);
        CHECK(panel_ok(3) && !strcmp(pline(3, 0), wa) && !strcmp(pline(3, 1), wb));
        CHECK(ppal(3, 0) == PAL_RED && ppal(3, 1) == PAL_G4 && ppal(3, 2) == PAL_G4);
        CHECK(!strcmp(pline(3, 2), "ENTER TRY AGAIN   BREAK GO ON WITHOUT THE PI"));
        if (strcmp(pline(3, 0), wa))
            printf("  code %u: %s\n", c, wa);
        CHECK(!shows(VLINE) && !has("WAITING FOR"));
        CHECK(frames == 1);                             /* failed: no more steps */
    }
    /* no boot page from NextZXOS: NOT ENOUGH MEMORY before any step, again on ENTER */
    fresh();
    choose_ret = NBB_M_INSTALL;
    CHECK(launch_mode(3) == LAUNCH_REL);
    pages(0);
    CHECK(launch_choose() == LAUNCH_INSTALL && begins == 0);
    iframe();
    CHECK(shows("NOT ENOUGH MEMORY") && frames == 0);
    keys(1, KC_ENTER);
    iframe();
    CHECK(shows("NOT ENOUGH MEMORY") && begins == 0);
    /* its own NEX unreadable after its bank table (nbb_probe: NBB_E_FILE): the failure shows, the table used */
    fresh();
    probe_ret = NBB_E_FILE;
    CHECK(launch_mode(3) == LAUNCH_REL && mb_nex_banks == pg_banks && pg_banks[0] == 0x42);
    pages(LAUNCH_REL);
    CHECK(launch_choose() == LAUNCH_INSTALL && chooses == 0 && begins == 0);
    iframe();
    CHECK(shows("CANNOT READ OR WRITE THE .NEX FILE") && nbb.err == NBB_E_FILE);
    /* not even its NEX header (NBB_NOBANKS): the same failure, the bank table not used (mb_open takes NR 0x7F) */
    fresh();
    probe_ret = NBB_NOBANKS;
    CHECK(launch_mode(3) == LAUNCH_REL && mb_nex_banks == 0);
    pages(LAUNCH_REL);
    CHECK(launch_choose() == LAUNCH_INSTALL && chooses == 0 && begins == 0);
    iframe();
    CHECK(shows("CANNOT READ OR WRITE THE .NEX FILE") && shows("COPY THE DOWNLOAD TO THE CARD AGAIN"));
    CHECK(shows("BREAK GO ON WITHOUT THE PI") && !has("TRY AGAIN"));   /* nothing to try again: BREAK only */
    CHECK(!(host_mb[NBNX_OFF_FLAGS] & NBNX_FLAG_DEV));
    clear();
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_BUSY && begins == 0 && frames == 0 && host_cells == 0);   /* ENTER: nothing */
    CHECK(nbb.step == NBB_S_FAIL && nbb.err == NBB_E_FILE);
    nbb.boot = 0xFF;                                    /* not even with no boot page (no NOT ENOUGH MEMORY) */
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_BUSY && nbb.err == NBB_E_FILE);
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON);
}

/* INSTALLED: FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX, ENTER GO ON; ENTER goes on to TRACKS, connected, the notes on;
 * a later ENTER while connected is REC */
static void test_install_enter_goes_on(void)
{
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    kbd_ticks = 1234;
    nbb.step = NBB_S_DONE;
    nbb.pct = 100;
    CHECK(iframe() == LAUNCH_BUSY);
    CHECK(shows("INSTALLED") && shows("FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX") && shows("ENTER GO ON"));
    CHECK(!has("ALPINENEXT COULD NOT"));
    CHECK(app_launch_ms == 1234);                       /* the attach, before the copy (here at once) */
    keys(3, KC_BREAK, KC_SPACE, KC_ENTER | KC_REL);     /* BREAK, other keys and releases do nothing here */
    CHECK(iframe() == LAUNCH_BUSY && (kbd_flags & KBD_F_NOTES) == 0);
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_DONE);
    CHECK(kbd_flags & KBD_F_NOTES);
    app_link.pi_ok = 1;
    CHECK(lframe(0) == 0 && launch_enter() == 0);
    app_link.pi_ok = 0;                                 /* later lost: ENTER starts the installed one */
    CHECK(launch_enter() == 1 && nbb.mode == NBB_M_START && nbb.step == NBB_S_WAIT);
    /* the Pi did not persist (RO mode, code 10): installed, nextboxd runs until the Pi restarts */
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    nbb.step = NBB_S_DONE;
    nbb.warn = NBB_E_PERSIST;
    iframe();
    CHECK(shows("INSTALLED") && shows("ALPINENEXT COULD NOT SAVE TO ITS CARD") &&
          shows("NEXTBOXD RUNS UNTIL THE PI RESTARTS"));
}

/* BREAK on a failure: TRACKS without the Pi (NO PI as before); ENTER tries again from the console, and on TRACKS
 * ENTER runs the launch again in the background (its text on the status bar), never with the files step */
static void test_install_break_then_enter_retries(void)
{
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOUART;
    iframe();
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_BUSY && begins == 2 && nbb.step == NBB_S_WAIT);
    CHECK(shows(VLINE) && !has("TRY AGAIN"));
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOATTACH;
    iframe();
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON);
    CHECK(kbd_flags & KBD_F_NOTES);
    CHECK(LV.ui == LV_BREAK);
    app_link.nopi = app_link.linked = 1;                /* linked: a REC would count */
    CHECK(lframe(0) == 1);                              /* NO PI */
    CHECK(launch_enter() == 1 && begins == 3 && LV.ui == LV_START && recs == 0);
    CHECK(!strcmp(bg(0), "PI: WAITING FOR ALPINENEXT 0 S"));   /* the status bar, not the install screen */
    nbb.step = NBB_S_DONE;                              /* the retry ended well: still no files step */
    lframe(0);
    lframe(0);
    CHECK(nbf_begins == 0);
    app_link.pi_ok = 1;                                 /* connected, then lost: ENTER starts the installed pair */
    lframe(0);
    CHECK(LV.ui == LV_LINKED);
    app_link.pi_ok = 0;
    CHECK(launch_enter() == 1 && begins == 4 && nbb.mode == NBB_M_START);
}

/* ENTER again while the retry after BREAK runs: no second launch, no REC; once it failed, a new retry; dev: REC */
static void test_enter_after_break_retries_once(void)
{
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOATTACH;
    iframe();
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON && LV.ui == LV_BREAK);
    app_link.nopi = app_link.linked = 1;
    CHECK(launch_enter() == 1 && begins == 2 && LV.ui == LV_START);
    lframe(0);
    CHECK(launch_enter() == 1 && begins == 2 && recs == 0);   /* it runs: nothing */
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOATTACH;
    lframe(0);
    CHECK(launch_enter() == 1 && begins == 3 && recs == 0 && nbb.step == NBB_S_WAIT);   /* failed: once more */
    CHECK(launch_enter() == 1 && begins == 3 && recs == 0);
    lframe(0);
    CHECK(nbf_begins == 0);
    fresh();                                            /* dev: LV_OFF, linked: ENTER is REC */
    CHECK(launch_mode(0xFF) == LAUNCH_DEV && launch_choose() == LAUNCH_NONE);
    app_link.linked = 1;
    CHECK(LV.ui == LV_OFF && launch_enter() == 0 && recs == 1);
}

/* The question (row 244): both versions in capitals, cut at 24 characters, and the reason, in a panel of 4 rows; the
 * key line as one row when it fits the 64 cells of the panel, else on two rows (ENTER, then BREAK) in a panel of 5 */
static void test_ask_texts(void)
{
    static const char *dl = "v0.6.0-12-gabcdef1-dirty-and-on";   /* 31 characters: cut at 24 */
    char inst_l[] = "v0.7.1";

    fresh();
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, dl, strlen(dl));
    memcpy(inst_ver, inst_l, strlen(inst_l));
    ask_why = NBV_LOWER;
    CHECK(launch_mode(3) == LAUNCH_REL);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK && begins == 0 && !(kbd_flags & KBD_F_NOTES));
    CHECK(iframe() == LAUNCH_BUSY && frames == 0);      /* nothing runs until the answer */
    CHECK(shows("C:/NEXTBOX/NEXTBOX.NEX HAS V0.7.1"));
    CHECK(shows("THIS FILE IS V0.6.0-12-GABCDEF1-DIRTY"));
    CHECK(shows("IT IS OLDER") && !has("ORDER"));
    CHECK(shows("ENTER INSTALL V0.6.0-12-GABCDEF1-DIRTY   BREAK KEEP V0.7.1"));
    CHECK(!shows(VLINE));
    CHECK(panel_ok(4) && !strcmp(pline(4, 0), "C:/NEXTBOX/NEXTBOX.NEX HAS V0.7.1"));
    CHECK(!strcmp(pline(4, 1), "THIS FILE IS V0.6.0-12-GABCDEF1-DIRTY") && !strcmp(pline(4, 2), "IT IS OLDER"));
    CHECK(!strcmp(pline(4, 3), "ENTER INSTALL V0.6.0-12-GABCDEF1-DIRTY   BREAK KEEP V0.7.1"));
    CHECK(ppal(4, 0) == PAL_WHITE && ppal(4, 1) == PAL_WHITE && ppal(4, 2) == PAL_G4 && ppal(4, 3) == PAL_G4);

    fresh();                                            /* both LV_VER long: the keys on two rows, whole */
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, dl, strlen(dl));
    memcpy(inst_ver, "v0.7.1-99-g1234567-dirty", LV_VER);
    ask_why = NBV_LOWER;
    launch_mode(3);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
    CHECK(panel_ok(5) && !strcmp(pline(5, 0), "C:/NEXTBOX/NEXTBOX.NEX HAS V0.7.1-99-G1234567-DIRTY"));
    CHECK(!strcmp(pline(5, 1), "THIS FILE IS V0.6.0-12-GABCDEF1-DIRTY") && !strcmp(pline(5, 2), "IT IS OLDER"));
    CHECK(!strcmp(pline(5, 3), "ENTER INSTALL V0.6.0-12-GABCDEF1-DIRTY"));
    CHECK(!strcmp(pline(5, 4), "BREAK KEEP V0.7.1-99-G1234567-DIRTY"));
    CHECK(ppal(5, 3) == PAL_G4 && ppal(5, 4) == PAL_G4);
    keys(1, KC_ENTER);                                  /* the install: the panel of 5 rows shrinks to 3 */
    CHECK(iframe() == LAUNCH_BUSY && panel_ok(3) && !strcmp(pline(3, 0), VLINE));

    fresh();                                            /* the same, then BREAK: NOTHING CHANGED in 2 rows */
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, dl, strlen(dl));
    memcpy(inst_ver, "v0.7.1-99-g1234567-dirty", LV_VER);
    ask_why = NBV_LOWER;
    launch_mode(3);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
    CHECK(panel_ok(5));
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_BUSY && panel_ok(2));

    fresh();
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, "v0.6.0", 6);
    memcpy(inst_ver, "8fdef97-dirty", 13);
    ask_why = NBV_UNKNOWN;
    launch_mode(3);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
    CHECK(shows("C:/NEXTBOX/NEXTBOX.NEX HAS 8FDEF97-DIRTY") && shows("THIS FILE IS V0.6.0"));
    CHECK(shows("THEIR ORDER IS UNKNOWN") && !has("OLDER"));
    CHECK(shows("ENTER INSTALL V0.6.0   BREAK KEEP 8FDEF97-DIRTY"));
    CHECK(panel_ok(4) && !strcmp(pline(4, 3), "ENTER INSTALL V0.6.0   BREAK KEEP 8FDEF97-DIRTY"));   /* one row */

    /* the installed file is no release (its header copy all zeros) */
    fresh();
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, "v0.6.0", 6);
    ask_why = NBV_UNKNOWN;
    launch_mode(3);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
    CHECK(shows("C:/NEXTBOX/NEXTBOX.NEX HAS NO VERSION") && shows("THEIR ORDER IS UNKNOWN"));
    CHECK(shows("ENTER INSTALL V0.6.0   BREAK KEEP IT"));
}

static void ask(void)
{
    fresh();
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, "v0.6.0", 6);
    memcpy(inst_ver, "v0.7.0", 6);
    ask_why = NBV_LOWER;
    launch_mode(3);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
}

/* ENTER on the question: nbb_answer(1), the install begins on the same screen */
static void test_ask_enter_installs(void)
{
    ask();
    keys(2, KC_SPACE, KC_1);                            /* other keys: nothing */
    CHECK(iframe() == LAUNCH_BUSY && answer == -1 && begins == 0);
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_BUSY);
    CHECK(answer == 1 && nbb.mode == NBB_M_INSTALL && begins == 1);
    CHECK(shows(VLINE) && shows("WAITING FOR THE PI 0 S") && !has("OLDER"));
    CHECK(panel_ok(3));                                 /* the panel of 4 rows shrinks to 3 */
    CHECK(iframe() == LAUNCH_BUSY && frames >= 1);
}

/* BREAK on the question: nbb_answer(0), nothing begins or runs (nothing is written to either card), NOTHING
 * CHANGED; its release does nothing; the next key soft-resets the Next (NR 0x02 = 1) */
static void test_ask_break_writes_nothing(void)
{
    int n;

    ask();
    n = nr_n;
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_BUSY);
    CHECK(answer == 0 && nbb.mode == NBB_M_KEEP && begins == 0 && frames == 0);
    CHECK(shows("NOTHING CHANGED. START C:/NEXTBOX/NEXTBOX.NEX") && shows("ANY KEY RESTARTS THE NEXT"));
    CHECK(!has("ENTER INSTALL") && !has("OLDER"));
    CHECK(panel_ok(2) && !strcmp(pline(2, 0), "NOTHING CHANGED. START C:/NEXTBOX/NEXTBOX.NEX"));
    CHECK(!strcmp(pline(2, 1), "ANY KEY RESTARTS THE NEXT") && ppal(2, 0) == PAL_WHITE && ppal(2, 1) == PAL_G4);
    keys(1, KC_BREAK | KC_REL);
    CHECK(iframe() == LAUNCH_BUSY && nr_n == n);       /* no reset */
    CHECK(iframe() == LAUNCH_BUSY && frames == 0);
    keys(1, KC_Q);
    CHECK(iframe() == LAUNCH_RESET);
    CHECK(nr_n == n + 1 && nr_last == NR(0x02, 1));   /* NR 0x02 = 1: on the Next it never returns */
    CHECK(frames == 0 && begins == 0);
}

/* Nothing attaches before the launch decides (KS3 step 7.6: a running release nextboxd attached while the question
 * was up): a release that shows the install screen takes NR 0x7F back (0xFF) in launch_choose, before APP_HB first
 * moves. The install publishes it again at NB-E0 or NB-E10 (nbboot.c, as before); the question and KEEP never; a
 * start and the dev path keep what mb_open wrote; BREAK on a failure (TRACKS without the Pi) publishes it once the
 * loader ran (it stops a nextboxd of another version), else not. */
static void test_nr7f_published_when_decided(void)
{
    fresh();                                            /* dev: mb_open publishes, nothing taken back */
    CHECK(launch_mode(0xFF) == LAUNCH_DEV && launch_choose() == LAUNCH_NONE);
    lframe(0);
    CHECK(nr7f_n == 0);
    CHECK(release(NBB_M_START) == LAUNCH_START);        /* a start: attachable at once (a running one links) */
    lframe(0);
    CHECK(nr7f_n == 0);
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* an install: not until its own attach point */
    CHECK(nr7f_n == 1 && nr7f == 0xFF);
    iframe();
    nbb.step = NBB_S_SEND;
    iframe();
    CHECK(nr7f_n == 1 && nr7f == 0xFF);
    nbb.step = NBB_S_DONE;                              /* NB-E0 wrote it (nbboot.c); launch.c writes nothing more */
    iframe();
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_DONE && nr7f_n == 1);
    CHECK(release(NBB_M_ASK) == LAUNCH_ASK);            /* the question: not while it is up */
    CHECK(nr7f_n == 1 && nr7f == 0xFF);
    iframe();
    keys(1, KC_BREAK);                                  /* KEEP: never */
    iframe();
    keys(1, KC_Q);
    CHECK(iframe() == LAUNCH_RESET && nr7f_n == 1 && nr7f == 0xFF);
    CHECK(release(NBB_M_ASK) == LAUNCH_ASK);            /* ENTER: the install, still not before NB-E0 */
    iframe();
    keys(1, KC_ENTER);
    iframe();
    CHECK(nbb.mode == NBB_M_INSTALL && nr7f_n == 1 && nr7f == 0xFF);
    nbb.step = NBB_S_FAIL;                              /* a failure after the loader ran, then BREAK: TRACKS, */
    nbb.err = NBB_E_NOATTACH;                           /* attachable (the loader stopped any other nextboxd) */
    nbb.st = NBB_ST_DONE;
    iframe();
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON && nr7f_n == 2 && nr7f == 77);
    CHECK(LV.ui == LV_BREAK && launch_enter() == 1);   /* ENTER on TRACKS retries the install */
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* a failure as soon as the loader ran (STATE 1): the same */
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_FORMAT;
    nbb.st = NBB_ST_RUN;
    iframe();
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON && nr7f_n == 2 && nr7f == 77);
    CHECK(LV.ui == LV_BREAK && launch_enter() == 1);   /* ENTER on TRACKS retries the install */
    {
        /* before the loader ran (no STATE seen): a release nextboxd of another version may still run, so BREAK
         * leaves NR 0x7F at 0xFF: TRACKS without the Pi, nothing attaches */
        static const uint8_t E[] = { NBB_E_NOUART, NBB_E_SPIOFF, NBB_E_NOMEM, NBB_E_FILE, NBB_E_NOREPLY };
        unsigned i;

        for (i = 0; i < sizeof E; i++) {
            CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
            nbb.step = NBB_S_FAIL;
            nbb.err = E[i];
            nbb.st = 0;
            iframe();
            keys(1, KC_BREAK);
            CHECK(iframe() == LAUNCH_GO_ON && nr7f_n == 1 && nr7f == 0xFF);
            CHECK(LV.ui == LV_BREAK && (kbd_flags & KBD_F_NOTES));
            app_link.nopi = 1;
            CHECK(lframe(0) == 1 && launch_enter() == 1);   /* NO PI, ENTER retries the install */
        }
    }
    fresh();                                            /* the own NEX unreadable: the same, nothing attaches */
    probe_ret = NBB_E_FILE;
    CHECK(launch_mode(3) == LAUNCH_REL);
    pages(LAUNCH_REL);
    CHECK(launch_choose() == LAUNCH_INSTALL && nr7f_n == 1 && nr7f == 0xFF);
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON && nr7f_n == 1 && nr7f == 0xFF);
    CHECK(LV.ui == LV_OFF);
    app_link.nopi = app_link.linked = 1;
    CHECK(lframe(0) == 1 && launch_enter() == 0 && recs == 1 && begins == 0);   /* NO PI, ENTER is REC */
}

/* The first frame of an install: tile LS_TCLEAR defined all transparent, every cell but the panel of 3 rows that tile
 * (Layer 2 and the border show through), NEXTBOX and the version first; no header, no SLOOP; no tilemap palette
 * written (lpic.c writes its registers apart: host_reg) */
static void test_install_panel(void)
{
    memset(host_tdef[LS_TCLEAR], 0, 32);
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    CHECK(iframe() == LAUNCH_BUSY);
    CHECK(panel_ok(3) && !strcmp(pline(3, 0), VLINE) && !strcmp(pline(3, 1), "WAITING FOR THE PI 0 S"));
    CHECK(!has("VERSION") && !has("SLOOP"));
    CHECK(nr_n == 0);
}

/* The copper list of the last frame (host_cop, to its HALT): 1 when every MOVE writes NR 0x4A with a or b, every
 * other instruction is a WAIT, and both colours are there (a == b: one colour) */
static int cop_colours(uint8_t a, uint8_t b)
{
    int i, sa = 0, sb = 0;
    uint16_t c;

    for (i = 0; i < LPIC_COP_MAX && host_cop[i] != LPIC_HALT; i++) {
        c = host_cop[i];
        if (c & 0x8000)
            continue;
        if (c == LPIC_MOVE(a))
            sa = 1;
        else if (c == LPIC_MOVE(b))
            sb = 1;
        else
            return 0;
    }
    return i < LPIC_COP_MAX && sa && (sb || a == b);
}

/* 1 when the install buffer holds the first n lines of the 48K order (lpic_line) as the picture has them and every
 * other line all in the darkest colour of the picture */
static int l2_lines(int n)
{
    uint8_t d = lpic_dark(), y;
    int i, x, ok = 1;

    for (i = 0; i < LPIC_LINES; i++) {
        y = lpic_line((uint8_t)i);
        if (i < n) {
            ok &= !memcmp(host_l2[y], host_pic[y], 256);
        } else {
            for (x = 0; x < 256; x++)
                ok &= host_l2[y][x] == d;
        }
    }
    return ok;
}

/* 1 when no byte of the install buffer was written (pic_fresh: all L2_MARK) */
static int l2_untouched(void)
{
    const uint8_t *p = &host_l2[0][0];
    size_t i;

    for (i = 0; i < sizeof host_l2; i++)
        if (p[i] != L2_MARK)
            return 0;
    return 1;
}

/* The display while the install screen shows: the tilemap over Layer 2 and no sprites (NR 0x15 = 0x08), Layer 2 on
 * from the install buffer (banks 9 to 11) with the colours of the picture, the buffer dark from the first frame; the
 * lead-in stripes (red and cyan) in the copper, started once, on a whole list */
static void test_install_display(void)
{
    int i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL && LV.shown == 0);
    iframe();
    CHECK(LV.shown == 1);
    CHECK(host_reg[0x15] == 0x08 && host_reg[0x69] == 0x80 && host_reg[0x12] == LPIC_L2BANK);
    for (i = 0; i < NB_PIC_NCOL; i++)
        CHECK(host_l2pal[i] == NB_PIC_RGB[i]);
    CHECK(l2_lines(0));
    CHECK(host_cop_starts == 1 && host_cop_start_ok && host_reg[0x62] == 0xC0);
    CHECK(cop_colours(LPIC_C_RED, LPIC_C_CYAN));
    for (i = 0; i < 10; i++)
        iframe();
    CHECK(host_cop_starts == 1 && cop_colours(LPIC_C_RED, LPIC_C_CYAN) && l2_lines(0));
}

/* The panel of each state, and nothing outside it: the question (4 rows), NOTHING CHANGED (2), the install (3), a
 * failure (3), INSTALLED (3, or 5 with the lines of NB-E10); the rows above a panel that shrinks go back to
 * LS_TCLEAR. The question and NOTHING CHANGED show no Layer 2 and a black border. */
static void test_panel_on_every_install_screen(void)
{
    ask();                                              /* IT IS OLDER */
    CHECK(panel_ok(4) && !strcmp(pline(4, 2), "IT IS OLDER"));
    CHECK(host_reg[0x15] == 0x08 && host_reg[0x69] == 0 && cop_colours(LPIC_C_BLACK, LPIC_C_BLACK));
    CHECK(l2_untouched());
    keys(1, KC_BREAK);                                  /* NOTHING CHANGED */
    CHECK(iframe() == LAUNCH_BUSY && panel_ok(2));
    CHECK(!strcmp(pline(2, 0), "NOTHING CHANGED. START C:/NEXTBOX/NEXTBOX.NEX"));
    CHECK(host_reg[0x69] == 0 && cop_colours(LPIC_C_BLACK, LPIC_C_BLACK) && l2_untouched());

    fresh();                                            /* THEIR ORDER IS UNKNOWN */
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, "v0.6.0", 6);
    ask_why = NBV_UNKNOWN;
    launch_mode(3);
    pages(2);
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
    CHECK(panel_ok(4) && !strcmp(pline(4, 2), "THEIR ORDER IS UNKNOWN"));
    keys(1, KC_ENTER);                                  /* the install on the same screen */
    CHECK(iframe() == LAUNCH_BUSY && panel_ok(3) && !strcmp(pline(3, 0), VLINE));

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* a failure */
    iframe();
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOATTACH;
    iframe();
    CHECK(panel_ok(3) && !strcmp(pline(3, 0), "NEXTBOXD DOES NOT ANSWER"));
    CHECK(!strcmp(pline(3, 1), "ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI"));

    fresh();                                            /* a failure first: its own NEX unreadable */
    probe_ret = NBB_E_FILE;
    launch_mode(3);
    pages(LAUNCH_REL);
    CHECK(launch_choose() == LAUNCH_INSTALL);
    iframe();
    CHECK(panel_ok(3) && !strcmp(pline(3, 0), "CANNOT READ OR WRITE THE .NEX FILE"));
    CHECK(!strcmp(pline(3, 2), "BREAK GO ON WITHOUT THE PI"));

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* INSTALLED */
    iframe();
    nbb.step = NBB_S_DONE;
    iframe();
    CHECK(panel_ok(3) && !strcmp(pline(3, 0), "INSTALLED"));
    CHECK(!strcmp(pline(3, 1), "FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX") && !strcmp(pline(3, 2), "ENTER GO ON"));
    CHECK(ppal(3, 0) == PAL_WHITE && ppal(3, 1) == PAL_G4 && ppal(3, 2) == PAL_G4);

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* INSTALLED after NB-E10 */
    iframe();
    nbb.step = NBB_S_DONE;
    nbb.warn = NBB_E_PERSIST;
    iframe();
    CHECK(panel_ok(5) && !strcmp(pline(5, 0), "INSTALLED"));
    CHECK(!strcmp(pline(5, 1), "FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX"));
    CHECK(!strcmp(pline(5, 2), "ALPINENEXT COULD NOT SAVE TO ITS CARD"));
    CHECK(!strcmp(pline(5, 3), "NEXTBOXD RUNS UNTIL THE PI RESTARTS"));
    CHECK(!strcmp(pline(5, 4), "ENTER GO ON"));
    CHECK(ppal(5, 2) == PAL_G4 && ppal(5, 3) == PAL_G4);
}

/* The picture loads in the 48K order with the transfer: nothing while the Pi is checked (red and cyan stripes), the
 * lines due at the percentage of SENDING NEXTBOXD (blue and yellow stripes), at most 8 a frame, all of them from
 * SAVING on; INSTALLED keeps them, the border black */
static void test_install_reveal(void)
{
    int i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    nbb.step = NBB_S_CHECK;
    iframe();
    iframe();
    CHECK(l2_lines(0) && cop_colours(LPIC_C_RED, LPIC_C_CYAN));
    nbb.step = NBB_S_SEND;
    nbb.pct = 0;
    iframe();
    CHECK(l2_lines(0) && cop_colours(LPIC_C_BLUE, LPIC_C_YELLOW));
    nbb.pct = 50;
    iframe();
    CHECK(l2_lines(8));                                 /* 8 a frame */
    iframe();
    CHECK(l2_lines(16));
    for (i = 0; i < 20; i++)
        iframe();
    CHECK(l2_lines(lpic_due(50)) && lpic_due(50) == 96);
    CHECK(cop_colours(LPIC_C_BLUE, LPIC_C_YELLOW));
    nbb.step = NBB_S_SAVE;
    for (i = 0; i < 12; i++)
        iframe();
    CHECK(l2_lines(LPIC_LINES) && cop_colours(LPIC_C_BLUE, LPIC_C_YELLOW));
    nbb.step = NBB_S_DONE;
    iframe();
    CHECK(l2_lines(LPIC_LINES) && cop_colours(LPIC_C_BLACK, LPIC_C_BLACK) && host_reg[0x69] == 0x80);
}

/* The tape sound follows the stripes on AY 1, tone A: the leader tone (period LPIC_AY_LEAD) with the red and cyan
 * bands, the data warble (LPIC_AY_ONE or LPIC_AY_ZERO, both heard) with the blue and yellow ones, silence with the
 * black border; the end of the screen leaves it silent */
static void test_install_sound(void)
{
    int i, one = 0, zero = 0;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    nbb.step = NBB_S_CHECK;
    iframe();
    CHECK(host_ay[8] == LPIC_AY_VOL && host_ay[7] == 0x3E && host_ay[0] == LPIC_AY_LEAD && host_ay[1] == 0);
    nbb.step = NBB_S_SEND;
    nbb.pct = 30;
    for (i = 0; i < 40; i++) {
        iframe();
        CHECK(host_ay[8] == LPIC_AY_VOL && host_ay[1] == 0);
        CHECK(host_ay[0] == LPIC_AY_ONE || host_ay[0] == LPIC_AY_ZERO);
        one += host_ay[0] == LPIC_AY_ONE;
        zero += host_ay[0] == LPIC_AY_ZERO;
    }
    CHECK(one && zero);
    nbb.step = NBB_S_DONE;
    iframe();
    CHECK(host_ay[8] == 0);
    host_ay[8] = 0x55;
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_DONE);
    CHECK(host_ay[8] == 0 && host_ay[7] == 0x3F);
}

/* A failure keeps what was loaded, the border black; ENTER (the retry, from the console step) clears the picture
 * and loads it from its first line again */
static void test_install_retry_starts_dark(void)
{
    int i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    nbb.step = NBB_S_SEND;
    nbb.pct = 30;
    for (i = 0; i < 20; i++)
        iframe();
    CHECK(l2_lines(lpic_due(30)));
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOREPLY;
    for (i = 0; i < 5; i++)
        iframe();
    CHECK(l2_lines(lpic_due(30)) && cop_colours(LPIC_C_BLACK, LPIC_C_BLACK) && host_reg[0x69] == 0x80);
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_BUSY && nbb.step == NBB_S_WAIT && begins == 2);
    CHECK(l2_lines(0) && cop_colours(LPIC_C_RED, LPIC_C_CYAN));
    nbb.step = NBB_S_SEND;
    nbb.pct = 10;
    for (i = 0; i < 5; i++)
        iframe();
    CHECK(l2_lines(lpic_due(10)));                      /* from the first line: the count began at 0 again */
}

/* COPYING TO the card counts its own percentage from 0: the picture stays whole */
static void test_install_copy_keeps_the_picture(void)
{
    int i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    nbb.step = NBB_S_SAVE;
    for (i = 0; i < 30; i++)
        iframe();
    CHECK(l2_lines(LPIC_LINES));
    nbb.step = NBB_S_COPY;
    nbb.pct = 0;
    for (i = 0; i < 5; i++)
        iframe();
    CHECK(l2_lines(LPIC_LINES) && shows("COPYING TO C:/NEXTBOX/NEXTBOX.NEX 0 %"));
}

/* A page of the launch (LV.page), the mailbox page (app_page), the OPEN list page (app_list_page), a bulk page
 * (mb_bulk) or a file page (mb_file) in banks 9 to 11 (pages 18 to 23): no Layer 2 at all, the install buffer never
 * written; the picture window black from the first frame, the stripes in the border only, and the texts as usual */
static void test_install_no_picture_over_a_page(void)
{
    static const uint8_t P[] = { 18, 20, 23 };
    unsigned k, w;
    int i, ok;

    for (w = 0; w < 8; w++)
        for (k = 0; k < sizeof P; k++) {
            CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
            if (w == 0)
                LV.page[1] = P[k];
            else if (w == 1)
                app_page = P[k];
            else if (w == 2)
                app_list_page = P[k];
            else if (w < 5)
                mb_bulk[w - 3] = P[k];
            else
                mb_file[w - 5] = P[k];
            ok = 1;
            iframe();
            ok &= host_reg[0x69] == 0 && cop_colours(LPIC_C_RED, LPIC_C_CYAN) && black_window_ok(3);
            nbb.step = NBB_S_SEND;
            nbb.pct = 50;
            for (i = 0; i < 20; i++) {
                iframe();
                ok &= host_reg[0x69] == 0;
            }
            ok &= cop_colours(LPIC_C_BLUE, LPIC_C_YELLOW);
            nbb.step = NBB_S_SAVE;
            for (i = 0; i < 30; i++)
                iframe();
            ok &= host_reg[0x69] == 0;
            CHECK(ok && l2_untouched());
            CHECK(black_window_ok(3) && !strcmp(pline(3, 0), VLINE) && !strcmp(pline(3, 1), "SAVING ON THE PI CARD"));
        }
    fresh();                                            /* the question, then the install: the window stays black */
    choose_ret = NBB_M_ASK;
    memcpy(dl_ver, "v0.6.0", 6);
    memcpy(inst_ver, "v0.7.0", 6);
    ask_why = NBV_LOWER;
    launch_mode(3);
    pages(2);
    app_page = 19;
    CHECK(launch_choose() == LAUNCH_ASK);
    iframe();
    CHECK(black_window_ok(4) && !strcmp(pline(4, 2), "IT IS OLDER") && host_reg[0x69] == 0);
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_BUSY && black_window_ok(3) && !strcmp(pline(3, 0), VLINE));
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* 17 and 24, and none (0xFF): the picture shows */
    LV.page[0] = 17;
    LV.page[2] = 24;
    LV.page[3] = 0xFF;
    mb_bulk[0] = 0xFF;
    mb_bulk[1] = 24;
    mb_file[0] = 0xFF;
    mb_file[2] = 17;
    iframe();
    CHECK(host_reg[0x69] == 0x80 && l2_lines(0));
}

/* No SLOOP on any install screen: each step (and the RO line), each failure code, the question, NOTHING CHANGED,
 * INSTALLED (and its NB-E10 lines) */
static void test_no_sloop_on_any_install_screen(void)
{
    static const uint8_t S[] = { NBB_S_WAIT, NBB_S_CHECK, NBB_S_SEND, NBB_S_SAVE, NBB_S_START, NBB_S_ATTACH,
                                 NBB_S_COPY };
    unsigned i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    CHECK(!has("SLOOP"));
    nbb.ro = 1;
    for (i = 0; i < sizeof S; i++) {
        nbb.step = S[i];
        iframe();
        CHECK(!has("SLOOP"));
    }
    for (i = 1; i < 256; i++) {
        CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
        iframe();
        nbb.step = NBB_S_FAIL;
        nbb.err = (uint8_t)i;
        iframe();
        CHECK(!has("SLOOP"));
    }
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    nbb.step = NBB_S_DONE;
    nbb.warn = NBB_E_PERSIST;
    iframe();
    CHECK(shows("INSTALLED") && !has("SLOOP"));
    ask();
    CHECK(!has("SLOOP"));
    keys(1, KC_BREAK);
    iframe();
    CHECK(shows("ANY KEY RESTARTS THE NEXT") && !has("SLOOP"));
}

/* The registers the install screen set, as the app has them without it: Layer 2 off, the copper stopped, the fallback
 * colour black, the layers as before (NR 0x15 = 0x03: sprites on and over the border) */
static int display_restored(void)
{
    return host_reg[0x69] == 0 && host_reg[0x62] == 0 && host_reg[0x4A] == 0 && host_reg[0x15] == 0x03 &&
           LV.shown == 0;
}

/* ENTER on INSTALLED: the frame that ends the screen restores the display, once; TRACKS then draws in full */
static void test_display_restored_after_install_done(void)
{
    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    nbb.step = NBB_S_DONE;
    iframe();
    host_reg[0x4A] = 0x55;                              /* as the copper leaves it */
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_DONE);
    CHECK(display_restored());
    host_reg[0x15] = 0x77;
    lframe(0);
    CHECK(host_reg[0x15] == 0x77);                      /* once */
}

/* BREAK on a failure: the same; a start (no install screen) and dev never touch the display */
static void test_display_restored_after_go_on(void)
{
    int i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    iframe();
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOUART;
    iframe();
    host_reg[0x4A] = 0x55;
    CHECK(host_reg[0x69] == 0x80 && host_reg[0x62] == 0xC0 && host_reg[0x15] == 0x08);
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON && LV.ui == LV_BREAK);
    CHECK(display_restored());
    host_reg[0x15] = 0x77;
    lframe(0);
    CHECK(host_reg[0x15] == 0x77);

    CHECK(release(NBB_M_START) == LAUNCH_START);
    for (i = 0; i < 5; i++)
        lframe(0);
    nbb.step = NBB_S_FAIL;
    nbb.err = NBB_E_NOUART;
    lframe(0);
    CHECK(nr_n == 0 && host_reg[0x15] == 0 && host_cop_starts == 0 && LV.shown == 0);
    fresh();
    CHECK(launch_mode(0xFF) == LAUNCH_DEV && launch_choose() == LAUNCH_NONE);
    lframe(0);
    CHECK(nr_n == 0 && host_reg[0x15] == 0 && host_cop_starts == 0 && LV.shown == 0);
}

/* ---- the files step (lfiles.c) ---- */

/* A frame of the main loop as main.c makes it: the file job (files_frame; job: one runs this frame) only while the
 * files step does not run, then lframe with what it gave. jobs: the frames a file job ran. */
static int jobs;

static uint8_t mframe(uint8_t job)
{
    uint8_t n = 0;

    if (!LAUNCH_FILES_RUN) {
        n = job;
        jobs += job;
    }
    return lframe(n);
}

/* An install that ends NBB_OK: nbf_begin on the first frame after the one whose nbb_frame got there (the INSTALLED
 * screen; no file call in it), then nbf_frame once a frame until NBF_DONE, on the install screen and on after ENTER;
 * then never again. Nothing in the steps before, and nothing after a failure. The install screen shows nothing of
 * the step. */
static void test_launch_runs_files_on_install(void)
{
    int i;

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);
    nbf_left = 4;
    for (i = NBB_S_WAIT; i < NBB_S_DONE; i++) {        /* each step before NBB_OK: nothing */
        nbb.step = (uint8_t)i;
        CHECK(iframe() == LAUNCH_BUSY);
    }
    CHECK(nbf_begins == 0 && !LAUNCH_FILES_RUN && LV.files == LV_F_NONE);
    next_step = NBB_S_DONE;                             /* this nbb_frame ends it */
    CHECK(iframe() == LAUNCH_BUSY && nbb.step == NBB_S_DONE && nbf_begins == 0);
    CHECK(iframe() == LAUNCH_BUSY && nbf_begins == 1 && nbf_frames == 0 && LAUNCH_FILES_RUN);
    CHECK(shows("INSTALLED") && shows("ENTER GO ON"));
    CHECK(iframe() == LAUNCH_BUSY && nbf_frames == 1);
    keys(1, KC_ENTER);
    CHECK(iframe() == LAUNCH_DONE && nbf_frames == 2 && LAUNCH_FILES_RUN);
    app_link.pi_ok = 1;
    CHECK(lframe(0) == 0 && nbf_frames == 3 && LAUNCH_FILES_RUN);
    CHECK(lframe(0) == 0 && nbf_frames == 4 && !LAUNCH_FILES_RUN && LV.files == LV_F_DONE);
    for (i = 0; i < 20; i++)
        lframe(0);
    CHECK(nbf_begins == 1 && nbf_frames == 4);

    CHECK(release(NBB_M_INSTALL) == LAUNCH_INSTALL);    /* a failure, then BREAK: never */
    iframe();
    next_step = NBB_S_FAIL;
    nbb.err = NBB_E_NOATTACH;
    iframe();
    iframe();
    keys(1, KC_BREAK);
    CHECK(iframe() == LAUNCH_GO_ON);
    for (i = 0; i < 20; i++)
        lframe(0);
    CHECK(nbf_begins == 0 && LV.files == LV_F_DONE);   /* not in this run: a retry runs no files step either */
}

/* A start that ends NBB_OK (the same version run again, the song deleted since): the same, in the background, the
 * status bar as before. Not while the start runs, and not after it failed. A start connected to a nextboxd that ran
 * already, before its line began, runs no more frames: the step runs then too (the same version run again while its
 * nextboxd still runs); one connected mid-line waits for the end of the line. */
static void test_launch_runs_files_on_start(void)
{
    int i;

    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbf_left = 3;
    for (i = NBB_S_WAIT; i < NBB_S_ATTACH; i++) {
        nbb.step = (uint8_t)i;
        lframe(0);
    }
    CHECK(nbf_begins == 0 && frames == NBB_S_ATTACH - NBB_S_WAIT);
    next_step = NBB_S_DONE;
    CHECK(!strcmp(bg(0), "PI: WAITING FOR NEXTBOXD") && nbf_begins == 0);
    app_link.pi_ok = 1;
    CHECK(bg(0) == 0 && nbf_begins == 1 && nbf_frames == 0 && LAUNCH_FILES_RUN);
    CHECK(bg(0) == 0 && nbf_frames == 1);
    CHECK(bg(0) == 0 && nbf_frames == 2 && LAUNCH_FILES_RUN);
    CHECK(bg(0) == 0 && nbf_frames == 3 && !LAUNCH_FILES_RUN && LV.files == LV_F_DONE);
    for (i = 0; i < 20; i++)
        lframe(0);
    CHECK(nbf_begins == 1 && nbf_frames == 3);
    app_link.pi_ok = 0;                                 /* lost later: the retry runs to NBB_OK again, no files */
    app_link.nopi = 1;
    CHECK(launch_enter() == 1 && nbb.step == NBB_S_WAIT);
    next_step = NBB_S_DONE;
    lframe(0);
    for (i = 0; i < 5; i++)
        lframe(0);
    CHECK(nbb.step == NBB_S_DONE && nbf_begins == 1);

    CHECK(release(NBB_M_START) == LAUNCH_START);        /* failed: never, nor after ENTER while it fails */
    next_step = NBB_S_FAIL;
    nbb.err = NBB_E_NOUART;
    for (i = 0; i < 10; i++)
        lframe(0);
    CHECK(nbb.step == NBB_S_FAIL && nbf_begins == 0);
    app_link.pi_ok = 1;                                 /* then a nextboxd that ran already attaches: no line byte */
    for (i = 0; i < 10; i++)                            /* was typed (lpos 0), but the start failed: never */
        lframe(0);
    CHECK(LV.ui == LV_LINKED && nbb.step == NBB_S_FAIL && !nbb.lpos && nbf_begins == 0);

    CHECK(release(NBB_M_START) == LAUNCH_START);        /* connected before the line: the start stops short */
    lframe(0);                                          /* a CR, no line byte */
    app_link.pi_ok = 1;
    CHECK(lframe(0) == 0 && LV.ui == LV_LINKED && nbf_begins == 0);   /* the frame it connects in: not yet */
    CHECK(lframe(0) == 0 && nbf_begins == 1 && LAUNCH_FILES_RUN);
    for (i = 0; i < 10; i++)
        lframe(0);
    CHECK(nbb.step == NBB_S_WAIT && frames == 1 && nbf_frames == 1 && LV.files == LV_F_DONE);

    CHECK(release(NBB_M_START) == LAUNCH_START);        /* connected mid-line: at the end of it, not before */
    nbb.step = NBB_S_CHECK;
    nbb.lpos = 10;
    lframe(0);
    app_link.pi_ok = 1;
    for (i = 0; i < 5; i++)
        lframe(0);
    CHECK(LV.ui == LV_LINKED && frames == 6 && nbf_begins == 0);
    next_step = NBB_S_DONE;
    lframe(0);
    CHECK(frames == 7 && nbf_begins == 0);
    lframe(0);
    CHECK(frames == 7 && nbf_begins == 1);
    CHECK(release(NBB_M_START) == LAUNCH_START);        /* connected mid-line, then a failure: never */
    nbb.step = NBB_S_CHECK;
    nbb.lpos = 10;
    app_link.pi_ok = 1;
    lframe(0);
    next_step = NBB_S_FAIL;
    for (i = 0; i < 10; i++)
        lframe(0);
    CHECK(nbb.step == NBB_S_FAIL && nbf_begins == 0);
}

/* NBB_M_KEEP (BREAK on the question): never, even with nbb.step at NBB_S_DONE; nor in dev */
static void test_launch_no_files_on_keep(void)
{
    int i;

    ask();
    keys(1, KC_BREAK);
    iframe();
    CHECK(nbb.mode == NBB_M_KEEP && LV.ui == LV_KEPT);
    for (i = 0; i < 10; i++)
        iframe();
    nbb.step = NBB_S_DONE;
    for (i = 0; i < 10; i++)
        iframe();
    CHECK(nbf_begins == 0 && LV.files == LV_F_NONE);

    fresh();                                            /* dev */
    CHECK(launch_mode(0xFF) == LAUNCH_DEV && launch_choose() == LAUNCH_NONE);
    nbb.step = NBB_S_DONE;
    for (i = 0; i < 10; i++)
        lframe(0);
    CHECK(nbf_begins == 0);
}

/* No file job runs from nbf_begin to NBF_DONE, and the step waits for one that runs: it begins on the first frame
 * with no job (main: files_frame 0), main runs no files_frame while it runs, launch_frame gets filebusy 1 in its
 * frames, and ENTER makes no retry of the launch (nbb_begin) then, though not connected */
static void test_no_overlap(void)
{
    int i, j;

    CHECK(release(NBB_M_START) == LAUNCH_START);
    nbf_left = 5;
    jobs = 0;
    next_step = NBB_S_DONE;
    mframe(0);
    app_link.pi_ok = 1;
    for (i = 0; i < 6; i++)                             /* the come-back to the Pi runs: the step waits */
        mframe(1);
    CHECK(jobs == 6 && nbf_begins == 0 && !LAUNCH_FILES_RUN);
    mframe(0);                                          /* the job ended: begun */
    CHECK(nbf_begins == 1 && LAUNCH_FILES_RUN);
    j = jobs;
    app_link.pi_ok = 0;                                 /* lost meanwhile: ENTER is no retry until it ends */
    app_link.nopi = 1;
    for (i = 0; i < 4; i++) {
        mframe(1);                                      /* a job would run: held off */
        CHECK(launch_enter() == 1 && begins == 1 && nbb.step == NBB_S_DONE);
    }
    CHECK(jobs == j && nbf_frames == 4 && LAUNCH_FILES_RUN);
    mframe(1);
    CHECK(jobs == j && nbf_frames == 5 && !LAUNCH_FILES_RUN);   /* NBF_DONE */
    mframe(1);
    CHECK(jobs == j + 1);                               /* the job runs again */
    CHECK(launch_enter() == 1 && begins == 2 && nbb.step == NBB_S_WAIT);   /* and ENTER retries */
    i = frames;
    lframe(0);
    CHECK(frames == i + 1 && frame_fb == 0);

    CHECK(release(NBB_M_START) == LAUNCH_START);        /* the launch sees filebusy in a frame of the step */
    nbf_left = 3;
    next_step = NBB_S_DONE;
    lframe(0);
    app_link.pi_ok = 1;
    lframe(0);
    CHECK(LAUNCH_FILES_RUN);
    for (i = 0; i < 3; i++) {                           /* each a frame of its own (tframe) */
        tframe++;
        CHECK(lfiles_frame((uint8_t)(i & 1)) == 1);
    }
    CHECK(!LAUNCH_FILES_RUN && nbf_frames == 3);
    CHECK(lfiles_frame(0) == 0 && lfiles_frame(1) == 1 && nbf_frames == 3);   /* done: filebusy as given */
}

int main(void)
{
    RUN(test_pushed_release_is_dev);
    RUN(test_start_shows_tracks_first);
    RUN(test_status_texts);
    RUN(test_start_not_saved_shows_once);
    RUN(test_enter_retries_when_not_connected);
    RUN(test_usb_flip_relaunches_on_its_own);
    RUN(test_usb_flip_bar);
    RUN(test_enter_is_rec_when_connected);
    RUN(test_linked_mid_line_goes_on_to_the_end);
    RUN(test_install_step_texts);
    RUN(test_install_failure_texts);
    RUN(test_install_enter_goes_on);
    RUN(test_install_break_then_enter_retries);
    RUN(test_enter_after_break_retries_once);
    RUN(test_ask_texts);
    RUN(test_ask_enter_installs);
    RUN(test_ask_break_writes_nothing);
    RUN(test_nr7f_published_when_decided);
    RUN(test_install_panel);
    RUN(test_install_display);
    RUN(test_panel_on_every_install_screen);
    RUN(test_install_reveal);
    RUN(test_install_sound);
    RUN(test_install_retry_starts_dark);
    RUN(test_install_copy_keeps_the_picture);
    RUN(test_install_no_picture_over_a_page);
    RUN(test_no_sloop_on_any_install_screen);
    RUN(test_display_restored_after_install_done);
    RUN(test_display_restored_after_go_on);
    RUN(test_launch_runs_files_on_install);
    RUN(test_launch_runs_files_on_start);
    RUN(test_launch_no_files_on_keep);
    RUN(test_no_overlap);
    T_DONE();
}
