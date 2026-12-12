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
int  edit_view(uint32_t view, uint32_t group);         /* SLC_VIEW: SLV_*, SLV_D_* or the page button */
int  edit_page(void);   /* the page image the view shows: SLV_PAGES its button, SLV_HOME SLG_B_HOME, else -1 */
int  edit_rec(uint32_t op);                            /* SLC_REC: SLR_* */
int  edit_field(uint32_t field, uint32_t mode, int32_t v);   /* SLC_EDIT: SLE_*, SLC_MODE_* */
int  edit_undo(uint32_t redo);                         /* SLC_UNDO: 0 undo, 1 redo */
int  edit_clear(uint32_t k);                           /* SLC_CLEAR: track 0..3 */
int  edit_step(uint32_t step, uint32_t down);          /* SLC_STEP: step 0..63, 1 down / 0 up */
int  edit_grid(uint32_t step);                         /* SLC_GRID: step 0..63 of the drum track */
int  edit_section(uint32_t op, uint32_t s, uint32_t ok);   /* SLC_SECTION: SLS_SEC_*, section 0..3, a2 (R12) */
int  edit_song(uint32_t op);                           /* SLC_SONG: SLG_* */
int  edit_tool(uint32_t op);                           /* SLC_TOOL: SLT_* */
int  edit_transport(uint32_t op);                      /* SLC_TRANSPORT: SLC_TR_* (song mode: EMPTY SECTION: REC) */

int  edit_user(uint32_t op, uint32_t k);               /* SLC_USER: SLU_*, the user slot 0..31 */
int  edit_fav(uint32_t add, uint32_t key);             /* SLC_FAV: 1 add, 0 remove; key: ui.c fav_key (0xFFFF none) */

/* The counters (spec 9.2, proto/sloop_state.h SLS_CHG .. SLS_CFG_SAVED, SLS_G_FRESH). edit_changed: the song changed;
 * edit_cfg_changed: the user sounds, favourites or HOME's settings changed; either clears fresh. edit_saved,
 * edit_cfg_saved: the counter the Next saved (SLF_SAVED, SLF_CFG_SAVED). edit_taken: a take applied (cfg 1: the
 * settings), a load: the counter moves and is saved, fresh goes. */
void     edit_changed(void);
void     edit_cfg_changed(void);
void     edit_saved(uint16_t chg);
void     edit_cfg_saved(uint16_t chg);
void     edit_taken(int cfg);
uint16_t edit_chg(void);
uint16_t edit_cfg_chg(void);
int      edit_fresh(void);                             /* 1 while fresh (SLS_G_FRESH) */
/* 1 while a file job may not start (spec 10.15): playing or a PLAY asked, REC armed, a track recording, the count-in
 * or a free take */
int      edit_busy(void);

/* The app detached: the held steps, a step entry and the erase keys let go, as a change of screen does, and every key
 * and hold key it held goes up (sloop_keys.c: the punch, the rolls and the throws end); the section taps of the SAVE
 * layer are dropped (the transport stops: no chain). */
void edit_detached(void);

/* A message for the state block: SLOOP's words, in capitals; an FM-1 button named in it becomes the Next key that
 * does the same (spec 10.6). Every call moves SLS_MSG_SEQ, even with the same text. */
void edit_msg(const char *s);

/* Once per frame, from sloop_state: SLOOP's one-shot flags become messages (as ui_draw does), then the version 2 and 3
 * fields (SLS_V2 .. SLS_LEN) are written into buf, which holds SLS_LEN bytes zeroed. */
void edit_state(uint8_t *buf);

#endif
