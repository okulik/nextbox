/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit state on the Pi (Deviation 3): a port of SLOOP's UI logic (ui.c, ui_input.c, ui_studio.c, ui_layers.c,
 * ui_draw.c) for the ops of proto/sloop_cmd.h. sloop_edit.c is compiled inside sloop_core.c (it includes it after
 * SLOOP's preview.c) so it reaches seq.c's statics; module.mk never compiles it alone. Audio thread only, like
 * sloop_core. Each call returns 0, or -1 for an argument out of range (nothing changed). */
#ifndef SLOOP_EDIT_H
#define SLOOP_EDIT_H
#include <stdint.h>

int  edit_select(uint32_t k);                          /* SLC_SELECT: track 0..3, the solos stay */
int  edit_solo(uint32_t mask);                         /* SLC_SOLO: bit k solos track k */
int  edit_view(uint32_t view, uint32_t group);         /* SLC_VIEW: SLV_*, SLV_D_* */
int  edit_rec(uint32_t op);                            /* SLC_REC: SLR_* */
int  edit_field(uint32_t field, uint32_t mode, int32_t v);   /* SLC_EDIT: SLE_*, SLC_MODE_* */
int  edit_undo(uint32_t redo);                         /* SLC_UNDO: 0 undo, 1 redo */
int  edit_clear(uint32_t k);                           /* SLC_CLEAR: track 0..3 */
int  edit_step(uint32_t step, uint32_t down);          /* SLC_STEP: step 0..63, 1 down / 0 up */
int  edit_grid(uint32_t step);                         /* SLC_GRID: step 0..63 of the drum track */
int  edit_erase(uint32_t kind, uint32_t n, uint32_t down);   /* SLC_ERASE: SLX_*, a note or lane, 1 down / 0 up */
int  edit_section(uint32_t op, uint32_t s, uint32_t ok);   /* SLC_SECTION: SLS_SEC_*, the section 0..3, STORE confirmed */
int  edit_song(uint32_t op);                           /* SLC_SONG: SLG_* */
int  edit_tool(uint32_t op);                           /* SLC_TOOL: SLT_* */
int  edit_transport(uint32_t op);                      /* SLC_TRANSPORT: SLC_TR_* (song mode: EMPTY SECTION: REC) */

/* The app detached: the held steps, a step entry and the erase keys let go, as a change of screen does; the section
 * taps of the SAVE layer are dropped (the transport stops: no chain). */
void edit_detached(void);

/* A message for the state block: SLOOP's words, in capitals; an FM-1 button named in it becomes the Next key that
 * does the same (spec 10.6). Every call moves SLS_MSG_SEQ, even with the same text. */
void edit_msg(const char *s);

/* Once per frame, from sloop_state: SLOOP's one-shot flags become messages (as ui_draw does), then the version 2 and 3
 * fields (SLS_V2 .. SLS_LEN) are written into buf, which holds SLS_LEN bytes zeroed. */
void edit_state(uint8_t *buf);

#endif
