/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_draw: the screenshots of the manual, drawn by the app's own screen code (built for the host as its tests are:
 * next/app.mk SN_TESTS) with SLOOP's core behind it. `shot_draw DUMP SHOTS OUTDIR CORE NXB BLOCKS` writes
 * OUTDIR/<name>.rgb (shot_raster, raster.h) for each shot of the list SHOTS:
 *   - the core: CORE --serve NXB BLOCKS (shot_core.h shot_core_serve), the Pi of every shot. Each shot is a session of
 *     its own, from the moment of the song the dump DUMP holds (shot_core_dump), which the session must match;
 *   - the app: a fresh process a shot (a fork), so every shot starts as the app starts on the Next. Its frame is that
 *     of main.c (the state read, the REC screens following it, the link, the pattern copies, the keys, the launch,
 *     the draw, the pending values), each 20 ms of kbd_ticks; the dump is in the mailbox for the first state read,
 *     and after each frame the commands and key events of that frame go to the core, which plays on for the 20 ms of
 *     the frame, a period of nextboxd at a time (shot_core.h SHOT_RQ_PERIOD), and its states and bulk images land in
 *     the mailbox and the bulk pages in turn, the last for the next frame (applink.h, stread.h, pg_fetch);
 *   - the keys come through a double of the keyboard ISR (kbd.h): the UI ring, the held rows, and the note events of
 *     the piano and the pads to the core.
 * No file job runs (files.h): the song is the one the core opened, and the file job's names show it as after OPEN of
 * SHOT_SONG_NAME (the release's song on the card, esx_fake.h). Another job stops the shot.
 *
 * The list (shots.tsv): one shot a line, name TAB caption TAB script. A name is [a-z0-9-]+ and unique; a caption is
 * not empty. The script: steps apart by spaces, run in order after SHOT_SETTLE frames (the app linked, the first
 * state drawn), then SHOT_SETTLE frames more, then the screen is taken:
 *   KC_X        the key, as keys.h names it: down, a frame, up, a frame;
 *   SS+KC_X     with SYMBOL SHIFT held (S+), CS+KC_X with CAPS SHIFT held (C+);
 *   @down:KC_X  the key down (held until @up:KC_X), then a frame; @up:KC_X the key up, then a frame;
 *   @frames:N   N frames (1..9999);
 *   @enter:S    the entry of screen S that main calls on its key (where no key reaches S on the host): cards,
 *               steps, notes, drums, erase, save, song, open, saveas, punch, roll, key, mix, home;
 *   @launch:L   first in a script: the app starts as a release (launch.h, the picture in: LPIC_PICTURE) whose Pi
 *               loader (a double of nbboot.h) installs (install: the step CHECKING THE PI), sends nextboxd
 *               (sending: SENDING NEXTBOXD at 60 percent), has installed (installed), fails (failed: the Pi does not
 *               answer, NBB_E_NOUART), or starts and has the files step running (start, its copy never ends; splash:
 *               the same behind the splash, lpic.h lpic_splash_begin, which still shows); without it the app starts
 *               as a dev build, connected. An install checks the Pi in its first frame (the lead-in of the picture)
 *               and is at its step from the second; its script runs after 30 frames (not SHOT_SETTLE), so the lines
 *               due are shown (8 a frame). The frames of a shot are the same at each run, and lpic_frame starts the
 *               lead-in and the data bands afresh (LV.shown 0): the stripes are the same at each run. */
#ifndef SHOTS_SHOT_DRAW_H
#define SHOTS_SHOT_DRAW_H
#include <stdint.h>

#define SHOT_NAME_MAX    40
#define SHOT_CAPTION_MAX 200
#define SHOT_SCRIPT_MAX  1000
#define SHOT_MAX         80
#define SHOT_SETTLE      4        /* frames before the script and after it */

typedef struct {
    char name[SHOT_NAME_MAX + 1];
    char caption[SHOT_CAPTION_MAX + 1];
    char script[SHOT_SCRIPT_MAX + 1];
} shot_t;

/* The list at path into s (at most max shots): their count, or -1 with a message on stderr (a line without three
 * fields, a name not [a-z0-9-]+ or twice, an empty caption, a step shot_check refuses) */
int shot_load(const char *path, shot_t *s, int max);

/* The first step of script that is no step (a key keys.h does not name, an unknown @ step), as written; 0 when every
 * step is one */
const char *shot_check(const char *script);

/* The dump at dump into the mailbox to be, the picture (SHOT_PIC0 to 2) into host_pic, and the core started (core
 * --serve nxb blocks): 0, or -1 with a message */
int shot_begin(const char *dump, const char *core, const char *nxb, const char *blocks);

/* Shot s in this process (once a process: the app keeps its state in statics), the host screen drawn; 0, or -1 with
 * a message naming the shot (and the step that failed) */
int shot_run(const shot_t *s);

#endif
