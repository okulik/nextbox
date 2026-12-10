/* SPDX-License-Identifier: GPL-3.0-only */
/* erase: the ERASE layer (spec 10.10, docs/mockups/m3-edit.html, inventory 2.3; SLOOP ui_layers.c:757
 * layer_screen_draw LY_ERASE), drawn through scr.h at the cells of layout.h (LE_*, with LS_* for the header and the
 * dials, as STEPS has them). You erase with the key that plays the note:
 *   - a synth track: the Next piano rows as the keys sit (lower Z S X D C V G B H N J M, upper Q 2 W 3 E R 5 T 6 Y
 *     7 U: the 24 keys of kbd_map), each tile with its key letter and the note it plays at the current octave
 *     (kbd_base), the black keys over the white ones; UPPER ROW and the octave, LOWER ROW, at the right;
 *   - the drum track: the 4 x 4 pad block (1 2 3 4 / Q W E R / A S D F / Z X C V) with the SLOOP lane short names
 *     (gen_ids, SL_IDS_LANE_SHORT), and at the right what the double block (5-8 T-I G-K B-M) does;
 *   - as SLOOP: a note or sound in the pattern has white text and a red top band; a held key is a red tile; in MUTE
 *     mode (drums, SLS_ER_MUTE) a muted sound (SLS_DMUTE) is a red tile with OFF, and nothing else is marked;
 *   - the header: ERASE at 2 x in red, the sub line (MUTE: KEY = SOUND in MUTE mode; else EDIT: UNDO  C+EDIT: REDO
 *     while SLS_UNDO bit 0 is set; else AS IT PLAYS while playing, EVERY STEP stopped), the transport, bar.beat,
 *     the tempo and the track;
 *   - the dials SHIFT, LENGTH and TRANSP (TRANSP blank on the drum track), label and value in the white frame;
 *   - the key-help line, with the messages (ERASED, UNDO ...) and NO PI over it for 1.5 s.
 * The layer sends no erase command (plan 5a T6): its keys go to the Pi as key events with the layer SLK_L_ERASE
 * (keys.h lmap, keys_flags; sloop_cmd.h), and the Pi runs the SLOOP erase. The held keys are those whose down came
 * as a UI code (ACT_PIANO, ACT_TILE), each let go at its up or when kbd_held no longer shows it; the marks come from
 * the pattern copy PAT(sel), drawn only while its pat_ok bit is set (applink.h).
 *
 * Text styles: the layer loads its own table (scr_styles) right after the clear of its full draw, before any cell:
 * the milestone 2 table but for PE_* (below). It does not depend on the track, so a track change recolours nothing.
 * erase_leave clears the screen and loads scr_styles_m2 again when the layer goes (O1, as steps.h). Its tiles (ET_*,
 * from TL_COUNT) are defined by each full draw.
 *
 * Drawing: every part is drawn from the state through scr_tiles_diff, so a frame writes only the cells that changed
 * (O1): a key down writes its own tile, a playhead step bar.beat. The only full draw (a clear screen) is the switch
 * to the layer; a track change between a synth track and the drum track clears the key area (rows LE_AREA_Y0 ..
 * LE_AREA_Y1) once, as everything there changes (tests/test_erase.c test_full_draw_work).
 *
 * The code and rodata are in the screen bank SB_LAYERS (screens.h), with steps.c; so are its variables (erase_ram.asm
 * on the Next): only bank 26 code reads them, always with the bank mapped. Portable C: built by z88dk for the app
 * and by cc for the host test (tests/test_erase.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_ERASE_H
#define SLOOP_ERASE_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"
#include "scr.h"
#include "../proto/sloop_cmd.h"

/* The text styles of the layer (the others are those of scr.h: PAL_WHITE and PAL_G3 for the text of a black key,
 * PAL_REC white on red for OFF) */
#define PE_OFF  1                 /* G3 on G1: a white key or pad with nothing in the pattern */
#define PE_ON   2                 /* white on G1: in the pattern */
#define PE_KEY  3                 /* G3 on G1: the key letter (the mockup G2 is too dim on the KS3) */
#define PE_BKEY 4                 /* G3 on black: the key letter of a black key */
#define PE_HELD 12                /* black on red: a held key, the name of a muted sound */

/* Its tiles, from TL_COUNT (163). A white key or pad: the band row (the red band on the top 2 pixel rows), its last
 * cell the right edge (2 pixels black); the bottom row (2 pixel rows black). A black key: a G2 outline, 1 pixel. */
#define ET_BAND      ((uint8_t)163)                    /* the red band */
#define ET_EDGE(b)   ((uint8_t)(164 + (b)))            /* the right edge, b 1 with the band */
#define ET_BOT       ((uint8_t)166)                    /* the bottom row */
#define ET_BOT_EDGE  ((uint8_t)167)                    /* and its corner */
#define ET_BTL(b)    ((uint8_t)(168 + (b)))            /* a black key: its top row (b 1: the band) */
#define ET_BT(b)     ((uint8_t)(170 + (b)))
#define ET_BTR(b)    ((uint8_t)(172 + (b)))
#define ET_BL        ((uint8_t)174)                    /* its sides */
#define ET_BR        ((uint8_t)175)
#define ET_BBL       ((uint8_t)176)                    /* its bottom row */
#define ET_BB        ((uint8_t)177)
#define ET_BBR       ((uint8_t)178)
#define ET_VRULE     ((uint8_t)179)                    /* the rule before the panel of the drum track */
#define ET_PLAY      ((uint8_t)180)                    /* 2 tiles: the transport playing, then 2 stopped */
#define ET_TITLE     ((uint8_t)184)                    /* 4 per character: ERASE at 2 x */
#define ET_END       (184 + 4 * 5)                     /* the first tile not used (204) */

#define ERASE_HELP_FRAMES 75      /* a message shows 1.5 s */
#define ERASE_NKEYS       24      /* the piano keys (kbd_map): key i plays kbd_base + i */

/* The keys of the layer for the selected track (keys_layer, keys.h): the piano on a synth track, the pads on the drum
 * track, with the notes on (the ISR sends the keys). Main sets it at every switch and key while ERASE shows, so it
 * follows a track change. */
#define ERASE_KL(track) (((track) == SLC_DRUMS ? KL_PADS : KL_PIANO) | KL_NOTES)

/* S+E (ACT_LAYER with LET_E) on another screen: app_screen becomes SCREEN_ERASE, steps_from (steps.h) that screen
 * (not another layer: then it stays). Main sends SLC_VIEW SLV_ERASE at the switch, sets the layer keys (ERASE_KL) and
 * draws the layer in full. */
void erase_open(void);

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*erase_send_t)(uint8_t op, const uint8_t *a5);

/* A key on SCREEN_ERASE (before main handles it); v the state, vl the values (set to the table of the layer here,
 * vals.h), track the selected track (kbd_track). Returns 1 when it used the key, 0 for main to handle it.
 *   No key sends anything here: the ISR sends them (the Pi erases, mutes, and turns MUTE mode on or off).
 *   ACT_PIANO (a synth track): the key of the note held (marked red) until its up.
 *   ACT_TILE (the drum track, the pads): the pad held until its up; in MUTE mode (SLS_ER_MUTE) a down marks nothing.
 *   ACT_DOUBLE: nothing (the Pi turns MUTE mode on or off: keys.h lmap).
 *   A held key that kbd_held no longer shows (its up code was lost) is let go at the next key, and at the next
 *       frame (erase_tab_draw).
 *   1 and 0 (ACT_OCT_DN, ACT_OCT_UP): 0, main changes the octave (a held key keeps its mark: its up comes at the
 *       new octave, the same key).
 *   UP / DOWN walk the dials (SHIFT, LENGTH, TRANSP; the drum track SHIFT, LENGTH); LEFT / RIGHT send SLC_EDIT
 *       {SLE_E_SHIFT, SLE_E_LENGTH or SLE_E_TRANSP, SLC_MODE_ADD, -1 or 1}, one step a key by its sign (the Pi takes
 *       -1 or 1 only).
 *   S+E or BREAK: app_screen steps_from, the origin of the layers (steps.h; main sends that view; the Pi lets go
 *       of the keys).
 *   Another track (S+1..4, or the state): the held keys are forgotten.
 * Space, Enter, EDIT, DELETE, S+1..4 and the rest: 0, main. */
uint8_t erase_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, erase_send_t send);

/* Call it once per frame while app_screen is SCREEN_ERASE. full: drawn from scratch (main sets it on the switch);
 * v may be 0 (no state yet): the keys of kbd_track unmarked, the labels and help only. Otherwise diff (sl_diff, with
 * SLD_PAT from al_slots) says what changed; ok is pat_ok of the link (applink.h). The white frame on vl->sel. */
void erase_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok);

/* Its row of screen_tab (screens.h): erase_draw and erase_key with the state, the values, pat_ok, the track and send
 * of main (app_view, app_vals, app_link.pat_ok, kbd_track, app_link.send). The draw first gives the lost ups (above).
 * A repeated LEFT or RIGHT on LENGTH does nothing (rep 1: x2 or a half each key, not a run of them); it returns 1. */
void erase_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t erase_tab_key(act_t a, uint8_t rep);

/* The layer goes (main, on the switch away, before the next screen draws): the clear while its colours are still
 * loaded, then scr_styles_m2 again (O1). */
void erase_leave(void);

/* A message on the key-help line for 1.5 s (ERASED, NOT YET, the clear ring); 0 takes it away. And one that stays
 * until erase_status(0) (NO PI). Drawn only while the layer shows (from its full draw to erase_leave). */
void erase_help(const char *msg);
void erase_status(const char *msg);

#ifndef __SDCC
/* Host only (tests/test_erase.c): fulls the full draws, tiles the key tiles drawn (a synth pass 24, drums 16), areas
 * the clears of the key area; over set when a text did not fit its field. */
typedef struct {
    uint16_t fulls, tiles, areas;
    uint8_t over;
} erase_work_t;
extern erase_work_t erase_work;
#endif

#endif
