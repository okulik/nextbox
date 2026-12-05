/* SPDX-License-Identifier: GPL-3.0-only */
/* nextbox-sloop: the SLOOP app on the Next (plan 2). The engine runs on the Pi (nextboxd with the sloop engine);
 * this app talks to it through the SLNX mailbox: notes on the event ring (the keyboard ISR, kbd.h), commands on
 * the command ring (cmdring.h), the state on the state block (stread.h, model.h).
 *
 * Memory: docs/next-memory.md (the mailbox in MMU slot 1, the screen in bank 5, the stack at 0x5400-0x5FFF).
 * mb_open, then kbd_start, then scr_init; no ROM call after that.
 *
 * Each frame (20 kbd_ticks, 20 ms): APP_HB moves (nextboxd attaches to a live app only), the state block is read
 * and diffed with the last copy, the UI keys are handled (T15), and what changed is drawn again (T16; for now the
 * BPM and the four track names). SLC_NEW is sent once PI_HB moves, that is once nextboxd has attached: a command
 * written before the attach would be dropped by it. If PI_HB stands still for 3 s, or no state came within 3 s,
 * the key-help line says NO PI and the app keeps running; when PI_HB moves again (nextboxd attached once more),
 * the app forgets its copy of the state, sends SLC_NEW again and draws everything from the next state.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdint.h>
#include <string.h>
#include "kbd.h"
#include "mailbox.h"
#include "cmdring.h"
#include "stread.h"
#include "../../../platform/proto/slnx.h"
#include "../proto/sloop_cmd.h"
#include "scr.h"
#include "model.h"
#include "sloop_bank.h"
#include "sloop_ids.h"

/* The stack: bank 5 between the tilemap and the tile definitions (docs/next-memory.md) */
#pragma output REGISTER_SP = 0x6000
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0

#define FRAME_TICKS 20            /* kbd_ticks (1 ms) per frame */
#define NOPI_FRAMES 150           /* 3 s */
#define ROW_HEAD    0
#define ROW_TRACK0  4             /* track k on row ROW_TRACK0 + 5 k (docs/mockups/tracks.html) */
#define ROW_HELP    31
#define CH_MINUS    45
#define CH_0        48

static const char FWID[] = "sloop";
static const char HELP[] = "SLOOP   THE PIANO KEYS PLAY TRACK 1";
static const char NOPI[] = "NO PI: NEXTBOXD NOT RUNNING";
static const uint8_t NO_ARGS[5] = { 0, 0, 0, 0, 0 };

/* Public: the map names them, for a look through pidbg */
uint8_t app_page;
uint16_t app_frames;
uint8_t app_have;                 /* 1 once a state has been decoded since the start or the last re-attach */
uint8_t app_pi_ok;                /* PI_HB moved in the last 3 s */
uint8_t app_nopi;                 /* the NO PI message is on the key-help line */
uint8_t app_news;                 /* SLC_NEW commands sent */
sl_view_t app_view;               /* the last state */

static uint8_t st_buf[SLS_LEN];
static sl_view_t next_view;
static uint8_t new_pending, quiet, nostate;
static uint16_t pi_hb;

/* ---- drawing (a placeholder until the TRACKS screen, T16) ---- */

/* v in decimal at (x, y); returns the column after it */
static uint8_t put_int(uint8_t x, uint8_t y, int16_t v, uint8_t pal)
{
    char b[7];
    uint8_t i = 6;
    uint16_t u = v < 0 ? (uint16_t)0 - (uint16_t)v : (uint16_t)v;

    b[6] = 0;
    do {
        b[--i] = (char)(CH_0 + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        b[--i] = CH_MINUS;
    scr_text(x, y, b + i, pal);
    return x + 6 - i;
}

static void draw_head(void)
{
    uint8_t x;

    scr_fill(0, ROW_HEAD, 12, 1, CH_SPACE, PAL_WHITE);
    x = put_int(0, ROW_HEAD, app_view.bpm, PAL_WHITE);
    scr_text(x + 1, ROW_HEAD, "BPM", PAL_G3);
}

static const char *sound_name(uint8_t k, const sl_track_t *t)
{
    if (k == SLC_DRUMS)
        return t->sound < SL_NKITS ? sl_kit_name[t->sound] : "?";
    return t->sound < SLB_N ? slb_name[t->sound] : "?";
}

static void draw_track(uint8_t k)
{
    const sl_track_t *t = &app_view.trk[k];
    const char *s = sound_name(k, t);
    uint8_t y = ROW_TRACK0 + 5 * k;

    scr_put(1, y, CH_1 + k, PAL_T(k));
    scr_fill(5, y, 35, 1, CH_SPACE, PAL_WHITE);
    scr_text(5, y, s, PAL_T(k));
    if (k == SLC_DRUMS)
        scr_text(6 + (uint8_t)strlen(s), y, "DRUMS", PAL_G3);
    else if (t->engine < SL_NENGINES)
        scr_text(6 + (uint8_t)strlen(s), y, sl_engine_name[t->engine], PAL_G3);
}

static void draw_help(void)
{
    scr_fill(0, ROW_HELP, SCR_W, 1, CH_SPACE, PAL_HELP);
    if (app_nopi)
        scr_text(1, ROW_HELP, NOPI, PAL_MSG);
    else
        scr_text(1, ROW_HELP, HELP, PAL_HELP);
}

static void draw(uint16_t diff)
{
    uint8_t k;

    if (diff & SLD_HEAD)
        draw_head();
    for (k = 0; k < SL_NTRACKS; k++)
        if (diff & SLD_TRK(k))
            draw_track(k);
}

/* ---- keys (T15) ---- */

static void key(uint8_t code)
{
    (void)code;
}

/* ---- the link ---- */

/* PI_HB moves every 10 ms while nextboxd is attached, and only then */
static void watch_pi(void)
{
    uint16_t hb = MB[SLNX_OFF_PI_HB] | (uint16_t)MB[SLNX_OFF_PI_HB + 1] << 8;

    if (hb != pi_hb) {
        pi_hb = hb;
        quiet = 0;
        if (!app_pi_ok) {          /* (re-)attached: a new project, drawn in full from the next state */
            app_pi_ok = 1;
            app_have = 0;
            nostate = 0;
            new_pending = 1;
            st_forget();
        }
    } else if (quiet < 255 && ++quiet >= NOPI_FRAMES)
        app_pi_ok = 0;
    if (!app_have && nostate < 255)
        nostate++;
}

static void read_state(void)
{
    uint16_t len, diff;
    uint8_t ver;

    len = st_read(st_buf, sizeof st_buf, &ver);
    if (len == 0 || !sl_decode(st_buf, len, ver, &next_view))
        return;
    diff = app_have ? sl_diff(&app_view, &next_view) : SLD_ALL;
    memcpy(&app_view, &next_view, sizeof app_view);
    app_have = 1;
    draw(diff);
}

static void send_new(void)
{
    if (new_pending && app_pi_ok && cr_free() > 0 && cr_send(SLC_NEW, NO_ARGS)) {
        new_pending = 0;
        app_news++;
    }
}

static void frame_wait(void)
{
    static uint8_t t0;

    while ((uint8_t)(*(volatile uint8_t *)&kbd_ticks - t0) < FRAME_TICKS)
        ;
    t0 = *(volatile uint8_t *)&kbd_ticks;
}

int main(void)
{
    uint8_t k, nopi;

    app_page = mb_open(FWID);
    if (app_page == 0xFF) {
        z80_outp(0xFE, 2);       /* red border: NextZXOS gave no page */
        for (;;)
            ;
    }
    /* mb_open clears the header, not the state block: a page used before may hold an old state */
    MB[SLNX_OFF_STATE_SEQ] = 0;
    MB[SLNX_OFF_STATE_LEN] = 0;
    MB[SLNX_OFF_STATE_LEN + 1] = 0;
    MB[SLNX_OFF_STATE_VER] = 0;
    nr_write(0x07, 0x03);        /* 28 MHz */
    kbd_fe = 0;                  /* border black */
    kbd_track = 0;
    kbd_keymap = kbd_map;
    kbd_flags = KBD_F_NOTES;
    kbd_start();
    scr_init();
    draw_help();

    for (;;) {
        frame_wait();
        app_frames++;
        MB[SLNX_OFF_APP_HB] = (uint8_t)app_frames;
        MB[SLNX_OFF_APP_HB + 1] = (uint8_t)(app_frames >> 8);
        watch_pi();
        read_state();
        while ((k = kbd_ui_pop()) != 0xFF)
            key(k);
        nopi = quiet >= NOPI_FRAMES || (!app_have && nostate >= NOPI_FRAMES);
        if (nopi != app_nopi) {
            app_nopi = nopi;
            draw_help();
        }
        send_new();
    }
}
