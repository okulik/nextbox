/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP engine command and state hooks (engine.h): the command set of proto/sloop_cmd.h applied to
 * sloop_core, and the state block of proto/sloop_state.h read from it. Audio thread only, like sloop_core. */
#ifndef SLOOP_ENGINE_CMD_H
#define SLOOP_ENGINE_CMD_H
#include <stdint.h>

/* After core_init: the bank map, each sloop_bank.h row to its (engine, preset) by name. 0 ok, -1 if a row names
 * no preset of its engine (that row then reads as no sound). Once per process, from the engine init. */
int      sloop_cmd_init(void);
/* One command entry (seq, op, a0..a4, sum): an NBNX_RS_* code. */
uint8_t  sloop_command(const uint8_t cmd[8]);
/* The state block into buf, its version into *ver: SLS_LEN, or 0 if max < SLS_LEN. */
uint16_t sloop_state(uint8_t *buf, uint16_t max, uint8_t *ver);
/* The bulk hooks (engine.h). sloop_bulk_dirty: bit k = track k when its pattern digest differs from the last call
 * (the first call: all four); bit 4 when the page image differs from the last one built (built at most every 8th
 * call, and at the next call after SLC_PAGE, SLC_SELECT, SLC_SOUND or SLC_VIEW). sloop_bulk: slots 0..3 give the
 * pattern image (proto/sloop_pattern.h, SLP_VER), 0 if max is too small; slot 4 (SLG_SLOT) the page image of the view
 * (proto/sloop_page.h, SLG_VER): on SLV_PAGES of its button, on SLV_HOME of SLG_B_HOME, else 0; slots 5..7 give 0.
 * sloop_detached: stops the transport (the song is not left playing unheard) and lets go of the held steps and erase
 * keys (edit_detached), and ends the file job. */
uint8_t  sloop_bulk_dirty(void);
uint16_t sloop_bulk(uint8_t slot, uint8_t *buf, uint16_t max, uint8_t *ver);
void     sloop_detached(void);
/* The file hooks (engine.h), the file job of SLC_FILE (sloop_cmd.h, sloop_state.h SLS_JOB): sloop_file_poll hands the
 * image a MAKE made to the daemon (NB_FILE_SEND) or asks for the image of a TAKE (NB_FILE_TAKE); sloop_file_taken
 * applies it. sloop_detached ends a job MAKING or TAKING (IDLE). */
int      sloop_file_poll(uint8_t *buf, uint16_t max, uint16_t *len, uint8_t *kind);
void     sloop_file_taken(const uint8_t *buf, uint16_t len, uint8_t kind, int ok);
/* Bank row idx to its (engine, preset): 0 ok, -1 out of range or unresolved. */
int      sloop_bank_resolve(uint32_t idx, uint32_t *engine, uint32_t *preset);
/* The first bank row of (engine, preset), or SLS_SOUND_NONE. */
uint16_t sloop_bank_of(uint32_t engine, uint32_t preset);

#endif
