/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP page image: the cards of one sound page button (ENV, LFO, FX, SEL, EDIT, ARP, GLO, HOME) for the
 * selected track, as the Pi engine writes it into bulk slot SLG_SLOT and the Next app draws it (spec 10.20).
 * Shared by the Z80 app (z88dk) and the Pi engine: plain C, no includes, and no apostrophes anywhere in this file.
 *
 * Layout version SLG_VER, SLG_HDR + SLG_CARD_LEN x ncards bytes (at most 1,016). An 8-byte header, then the cards
 * in SLOOP page table order (params.c PAGES), a family after another on a screen of two (SLG_SCREEN). Every text is
 * in capitals and NUL padded; a text that fills its field has no NUL. Bytes marked zero are written as zero. */
#ifndef SLOOP_PAGE_H
#define SLOOP_PAGE_H

#define SLG_VER       1
#define SLG_SLOT      4         /* bulk slot 4, the first of the second bulk page */
#define SLG_MAX       1024

/* the buttons */
#define SLG_B_ENV     0
#define SLG_B_LFO     1
#define SLG_B_FX      2
#define SLG_B_SEL     3
#define SLG_B_EDIT    4
#define SLG_B_ARP     5
#define SLG_B_GLO     6
#define SLG_B_HOME    7
#define SLG_B_N       8
/* The screens (owner, O2 of plan 5b): ENV and LFO share one, SEL and ARP one. Each of the two buttons gives the image
 * of the whole screen, the pages of its first family then those of its second, byte for byte the same (SLG_H_BTN is
 * the first: SLG_SCREEN); every other button is a screen of its own. SLG_SECOND: the second family of a screen,
 * SLG_B_N for none. */
#define SLG_SCREEN(b) ((b) == SLG_B_LFO ? SLG_B_ENV : (b) == SLG_B_ARP ? SLG_B_SEL : (b))
#define SLG_SECOND(b) ((b) == SLG_B_ENV ? SLG_B_LFO : (b) == SLG_B_SEL ? SLG_B_ARP : SLG_B_N)

/* header */
#define SLG_H_VER     0         /* u8: SLG_VER */
#define SLG_H_BTN     1         /* u8: SLG_B_*, the screen (SLG_SCREEN) */
#define SLG_H_TRACK   2         /* u8: the selected track 0..3 */
#define SLG_H_ENGINE  3         /* u8: as SLS_T_ENGINE (sloop_state.h), SLS_ENGINE_DRUMS on the drum track */
#define SLG_H_NCARDS  4         /* u8: 0..SLG_NCARDS_MAX */
#define SLG_H_FLAGS   5         /* u8: SLG_HF_* */
#define SLG_HF_DRUM   0x01      /* the drum track is selected */
#define SLG_HDR       8         /* 6..7 zero */
#define SLG_NCARDS_MAX 7

/* card c */
#define SLG_CARD_LEN  144
#define SLG_CARD(c)   (SLG_HDR + SLG_CARD_LEN * (c))
#define SLG_C_TITLE   0         /* char[10]: EDIT 1 and EDIT 2 carry the engine page title */
#define SLG_TITLE_LEN 10
#define SLG_C_NVALS   10        /* u8: 1..4, the places up to the last value */
#define SLG_C_FLAGS   11        /* u8: SLG_CF_* */
#define SLG_CF_GLOBAL 0x01      /* a value of the song, not of the track */
#define SLG_CF_JOIN   0x02      /* the page continues the card before it (ENV DEST, LFO 2, INSERT 2, SEL 2, VOICE 2, */
                                /* TEXTURE 2, ARP 2): the Next draws its values as the second row of that card, */
                                /* under its title, and not its graph (owner, O2) */
#define SLG_C_GRAPH   12        /* u8: SLG_GR_* */
#define SLG_C_FAM     13        /* u8: the SLG_B_* of the family of the page (ENV DEST: SLG_B_ENV), HOME SLG_B_HOME: */
                                /* the page key of the family frames and cycles its cards; 14..15 zero */
#define SLG_NVALS_MAX 4
#define SLG_VAL_LEN   24
#define SLG_C_VAL(i)  (16 + SLG_VAL_LEN * (i))
#define SLG_C_GDATA   112       /* u8[32]: the graph numbers (below) */
#define SLG_GDATA_LEN 32

/* value i, offsets from SLG_C_VAL(i) */
#define SLG_V_LABEL   0         /* char[12] */
#define SLG_LABEL_LEN 12
#define SLG_V_TEXT    12        /* char[7]: the value as SLOOP param_format writes it */
#define SLG_TEXT_LEN  7
#define SLG_V_UNIT    19        /* char[4]: its unit, MS S HZ KHZ DB ST BPM STEP % */
#define SLG_UNIT_LEN  4
#define SLG_V_FLAGS   23        /* u8: SLG_VF_*, and the widths below */
#define SLG_VF_EMPTY  0x01      /* an empty place (SLOOP 0xFF slot, a place past nvals, GLO DRUMS CH4): no texts */
#define SLG_VF_ACTION 0x02      /* an action row (HOME ABOUT) */
/* The widest text and the widest unit the value can show over its whole range (param_format over min..max, so a
 * name list name by name; on HOME the names of the setting). The Next sizes the place of the value by them, not by
 * the text shown now, so a value keeps one size while it is stepped (owner, O2 of plan 5b): it never jumps between
 * big and medium. Both 0: widths not known (an older Pi), the Next sizes by the texts shown. */
#define SLG_VF_TMAX_SHIFT 2
#define SLG_VF_TMAX_MASK  0x1C  /* bits 2..4: the widest text, 0..SLG_TEXT_LEN */
#define SLG_VF_UMAX_SHIFT 5
#define SLG_VF_UMAX_MASK  0xE0  /* bits 5..7: the widest unit, 0..SLG_UNIT_LEN */

/* the graphs and their gdata */
#define SLG_GR_NONE    0        /* zero */
#define SLG_GR_CURVE   1        /* 32 heights 0..63, left to right: the ADSR (ENV), the wave (LFO, LFO 2) */
#define SLG_GR_BARS    2        /* [0] n (4), [1..n] heights 0..63: the four sends (FX) */
#define SLG_GR_PATTERN 3        /* [0..1] the 16-step mask, LE (bit i: step i on); [2] the step playing or 0xFF; */
                                /* [3] the mode (0 OFF, 1 GATE, 2 STUT); [4] DEPTH 0..127 (SLICER) */
#define SLG_GR_SCALE   4        /* [0..1] the 12-note mask, LE (bit n: n semitones above C); [2] ROOT 0..11 (SEL) */
#define SLG_CURVE_TOP  63

/* The HOME rows the app names, as SLC_PAGE takes them (card x 4 + place). DEV MODE is on the SYSTEM card, place 1
 * (ABOUT is place 0), ON or OFF: stepping it flips the USB port of the Pi between the link to a development computer
 * (ON) and the stock host port that plays a USB sound card (OFF) (platform/pi/src/piusb.c), which reboots the Pi
 * to apply it, so the app marks the flip (applink.h usb_flip) and begins the launch again on its own. */
#define SLG_HOME_USB   13

#endif
