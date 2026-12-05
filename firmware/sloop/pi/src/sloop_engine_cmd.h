/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP engine command and state hooks (engine.h): the command set of proto/sloop_cmd.h applied to
 * sloop_core, and the state block of proto/sloop_state.h read from it. Audio thread only, like sloop_core. */
#ifndef SLOOP_ENGINE_CMD_H
#define SLOOP_ENGINE_CMD_H
#include <stdint.h>

/* After core_init: the bank map, each sloop_bank.h row to its (engine, preset) by name. 0 ok, -1 if a row names
 * no preset of its engine (that row then reads as no sound). Once per process, from the engine init. */
int      sloop_cmd_init(void);
/* One command entry (seq, op, a0..a4, sum): an SLNX_RS_* code. */
uint8_t  sloop_command(const uint8_t cmd[8]);
/* The state block into buf, its version into *ver: SLS_LEN, or 0 if max < SLS_LEN. */
uint16_t sloop_state(uint8_t *buf, uint16_t max, uint8_t *ver);
/* Bank row idx to its (engine, preset): 0 ok, -1 out of range or unresolved. */
int      sloop_bank_resolve(uint32_t idx, uint32_t *engine, uint32_t *preset);
/* The first bank row of (engine, preset), or SLS_SOUND_NONE. */
uint16_t sloop_bank_of(uint32_t engine, uint32_t preset);

#endif
