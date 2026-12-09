/* SPDX-License-Identifier: GPL-3.0-only */
/* files: the file job (spec 10.15, 10.18; approach A: the Z80 writes and reads the card through esxDOS, esx_call,
 * the Pi makes and takes the images in the file area). It has no screen: main calls files_frame once a frame and
 * reaches the jobs through app_file (main.c, resident), with SB_FILES mapped; no bank calls it directly (no code
 * calls between two banks). Plan 4 T9 gives it these entries, which do nothing yet, and the job and result values
 * (controller ruling R3), so app_file builds now; T12 fills them in.
 * The code, rodata and the variables of the job are in the bank SB_FILES (screens.h, bank 31), at most 8,192 bytes
 * (mapcheck): MMU slot 7 is its window onto a file page. files_title and app_fname are resident: other banks read
 * them. Portable C: built by z88dk for the app and by cc for the host test. No apostrophes in this file (z88dk
 * pragma pre-pass). */
#ifndef SLOOP_FILES_H
#define SLOOP_FILES_H
#include <stdint.h>
#include "keys.h"

/* The jobs (files_request, app_file) */
#define FJ_SAVE          1        /* the song into its own file */
#define FJ_SAVEAS        2        /* the song under the name in app_fname; FR_EXISTS when another file has it */
#define FJ_OPEN          3        /* arg: the OPEN list index of the file to load */
#define FJ_NEW           4        /* a new song, under the next free SONG-nnn */
#define FJ_CFG           5        /* the settings file */
#define FJ_DELETE        6        /* arg: the OPEN list index of the file to delete */
#define FJ_AUTO          7        /* the autosave */
#define FJ_OPEN_SCREEN   8        /* app_file only: opens OPEN */
#define FJ_SAVEAS_SCREEN 9        /* app_file only: opens SAVE AS */
#define FJ_SAVEAS_FORCE  10       /* the song under the name in app_fname, replacing a file without asking */

/* What files_request answers */
#define FR_REFUSED 0              /* not started; the reason went through the help line */
#define FR_STARTED 1
#define FR_EXISTS  2              /* FJ_SAVEAS: another file has the name */

/* main.c (resident): the only way a bank reaches the file job. FJ_OPEN_SCREEN and FJ_SAVEAS_SCREEN open those
 * screens (FR_STARTED); any other job maps SB_FILES and gives files_request(job, arg). The caller bank is mapped
 * again before it returns.
 * The contract of a caller: app_file maps back screen_cur, the bank screen_bank mapped last, which must be the bank
 * the caller runs from. So a bank calls nothing that maps another bank before app_file in the same key (no help()
 * of main, no screens_status, nothing that calls screen_map or screen_bank): its own entries only, as savel.c does
 * (it closes the layer by setting app_screen, then calls app_file, then returns). After app_file it may draw or
 * set its own state, but again maps nothing. */
uint8_t app_file(uint8_t job, uint16_t arg);

/* The current song: its name as the title shows it (40 characters at most) */
extern char files_title[41];
/* A typed name on its way to the job (SAVE AS: FJ_SAVEAS, FJ_SAVEAS_FORCE); main.c owns it */
extern char app_fname[33];

void files_start(void);
/* One step of the job, once per frame (main: after the state, before the keys) */
void files_frame(void);
/* Starts job with its arg: FR_* */
uint8_t files_request(uint8_t job, uint16_t arg);
/* Every key (the idle time of the autosave; a play key cancels an autosave) */
void files_key(act_t a);
/* 1 while a job holds key a back (main replays it once the job ends) */
uint8_t files_hold(act_t a);
/* The corner of the title line: SAVING, SAVED, or 0 */
const char *files_corner(void);

#endif
