/* SPDX-License-Identifier: GPL-3.0-only */
/* files: the file job (spec 10.5, 10.15, 10.18; approach A: the Z80 writes and reads the card through esxDOS,
 * esx_call, the Pi makes and takes the images in the file area). It has no screen: main calls files_frame once a
 * frame and reaches the jobs through app_file (main.c, resident), with SB_FILES mapped; no bank calls it directly
 * (no code calls between two banks).
 *
 * A job is a list of phases, one esxDOS call (or a short batch of folder reads) per frame:
 *   - a song save: SLC_FILE SLF_MAKE_SONG; MADE trusted only after MAKING or the ack of this request, F_SEQ moved
 *     since the request, F_WHO the Pi, the kind and the result right (else SAVE ERROR after a bounded wait); the
 *     folders made once a run; ~SAVING.TMP created, one F_WRITE of at most 512 bytes a frame (the CRC-32 of the
 *     image checked against the one of the Pi as it goes, before anything is renamed), closed; the old file
 *     removed, the temp file renamed to it; SLF_SAVED with the counter the image was made at; then the settings
 *     file when the settings changed or the name did;
 *   - the settings save: the same with SLF_MAKE_CFG, ~SETTING.TMP and SETTINGS.CFG, the Pi image followed by the
 *     OPTS, NAME and CRC chunks of the Next (the CRC over the whole file before it); SLF_CFG_SAVED;
 *   - a load: F_OPEN, F_FSTAT (over SLNX_FILE_MAX or under 64 bytes: BAD FILE before any read), fa_begin, F_READ of
 *     512 bytes a frame into the area, F_CLOSE, fa_end with the CRC-32, SLF_TAKE_SONG; TAKEN trusted only after
 *     TAKING was seen; OK takes the name, BAD FILE or NEWER FILE keep the song.
 * An error closes what is open and removes the temp file, but not once the old file is gone (the temp file holds
 * the song then, and the next start recovers it): SAVE ERROR, CARD FULL (no space, a short write), NO CARD (a folder
 * cannot be made or opened). The song stays unsaved.
 *
 * Start (files_start, after scr_init): the temp files of spec 10.5 recovered (~SETTING.TMP first), SETTINGS.CFG
 * read (its CRC checked; OPTS and NAME taken), then ~SAVING.TMP against the song it names. At each attach, once
 * stopped and a state is in: a fresh Pi gets the settings image (SLF_TAKE_CFG) and the song NAME (a missing or bad
 * file gives a new song, SLT_NEWSONG and the next SONG-nnn); a Pi that is not fresh keeps its song and settings,
 * the song keeps the name, and the settings file is written once stopped when the Pi counter says it changed.
 *
 * The variables of the job (the full name of the song, up to 255 bytes, and the path) are in the bank (files_ram.asm),
 * with the code and rodata (screens.h SB_FILES, bank 31, at most 8,192 bytes, mapcheck): MMU slot 7 is its window onto
 * a file page and the list page. What other banks and main read is resident: files_title, files_cnr, files_say,
 * files_held. Portable C: built by z88dk for the app and by cc for the host test (tests/test_files.c, with
 * tests/esx_fake.c). No apostrophes in this file (z88dk pragma pre-pass). */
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
#define FR_REFUSED 0              /* not started; the reason in app_msg (files_say) */
#define FR_STARTED 1
#define FR_EXISTS  2              /* FJ_SAVEAS: another file has the name */

#define FILES_SAVED_FRAMES 100    /* SAVED stays 2 s in the corner */

/* main.c (resident): the only way a bank reaches the file job. FJ_OPEN_SCREEN and FJ_SAVEAS_SCREEN open those
 * screens (FR_STARTED); any other job maps SB_FILES and gives files_request(job, arg), then shows the message the
 * job left (files_say) through the help line of the screen to show. The caller bank is mapped again before it
 * returns.
 * The contract of a caller: app_file maps back screen_cur, the bank screen_bank mapped last, which must be the bank
 * the caller runs from. So a bank calls nothing that maps another bank before app_file in the same key (no help()
 * of main, no screens_status, nothing that calls screen_map or screen_bank): its own entries only, as savel.c does
 * (it closes the layer by setting app_screen, then calls app_file, then returns). After app_file it may draw or
 * set its own state, but again maps nothing. */
uint8_t app_file(uint8_t job, uint16_t arg);

/* Resident, for the other banks and main */
extern char files_title[41];      /* the first 40 characters of the song name, zero padded */
extern char files_cnr[6];         /* the corner of the title line as tiles (scr_tiles_diff): SAVING, SAVED, or
                                     zeros (blank) */
extern uint8_t files_say;         /* 1: a message waits in app_msg; main shows it (help) and clears this */
extern act_t files_held;          /* a play key held during a job, given back at its end: main acts on it, then sets
                                     its k to ACT_NONE */
/* main.c */
extern char app_fname[33];        /* a typed name on its way to the job (SAVE AS: FJ_SAVEAS, FJ_SAVEAS_FORCE) */
extern char app_msg[];            /* the message on the screen (help keeps the pointer): SLS_MSG_LEN + 1 */
extern uint8_t app_again;         /* frames an AGAIN question stays open (a screen sets it; files_frame counts it
                                     down): no autosave meanwhile */
extern uint8_t app_page;          /* the mailbox page (MMU slot 1): esx_call maps it back */

/* Once, after scr_init, SB_FILES mapped: esx_call set up, the temp files recovered, SETTINGS.CFG read */
void files_start(void);
/* One step of the job, once per frame (main: after the state, before the keys); the autosave, the settings file and
 * coming back start here */
void files_frame(void);
/* Starts job with its arg: FR_*. Refused: STOP FIRST (playing, recording, REC armed, the count-in, a free take),
 * NO PI, BUSY (a job runs, or a come-back is pending after an attach), NO MEMORY (no file page, or no list page for
 * FJ_OPEN and FJ_DELETE), NAME? (FJ_SAVEAS). SAVE AS never scans for a SONG-nnn: it brings its own name. */
uint8_t files_request(uint8_t job, uint16_t arg);
/* Every key: the idle time of the autosave starts again; a play key cancels an autosave or a settings write that
 * files.c started by itself (spec 10.15, row 108; the settings write comes again once the conditions hold) */
void files_key(act_t a);
/* files_key, then 1 when a job holds key a back: a play key during a job asked through app_file, or the come-back
 * to a fresh Pi (a take refused while playing would make a new song of it); never during the autosave, the settings
 * write or the folder scan files.c starts itself. main gives it to act once the job ends (files_held), unless
 * app_screen changed meanwhile: then it is dropped. The play keys: ACT_PLAY, ACT_REC, and on the SAVE layer the
 * section tiles 1-4 and X (SONG REC). */
uint8_t files_hold(act_t a);

#endif
