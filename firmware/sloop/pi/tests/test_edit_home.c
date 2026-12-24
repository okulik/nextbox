/* SPDX-License-Identifier: GPL-3.0-only */
/* HOME on the Pi (sloop_page.c): the five settings the Next keeps (spec row 171: COLOR, FILTER RESO, STEP ADVANCE,
 * DRUM PREVIEW; and VOL), DEV MODE (the port role of the Pi, piusb.c: ON the link to a development computer, OFF
 * the stock host port that plays a USB sound card, a reboot to apply) and ABOUT as
 * HOME's page image, stepped as SLOOP's menu steps them (ui_menu.c:233 mi_set), COLOR in the state block (SLS_THEME),
 * FILTER RESO in the track filter (fx.c tflt_reso), VOL in the master level (fx.c song.master_q12), STEP ADVANCE in
 * the NOTES step entry (ui_input.c:747) and DRUM PREVIEW in DRUMS (ui_studio.c drum_hear, audition_step). Through
 * sloop_command, sloop_state and the key path, on the host core. Each test runs in a fresh process: SLOOP keeps
 * global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "nbnx.h"
#include "piusb.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_page.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint8_t g_seq;
static uint8_t slc(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4)
{
    uint8_t c[NBNX_CMD_LEN] = { g_seq++, op, a0, a1, a2, a3, a4, 0 };
    unsigned sum = NBNX_CMD_SUM_SEED;
    for (int i = 0; i < NBNX_CMD_LEN - 1; i++) sum += c[i];
    c[NBNX_CMD_LEN - 1] = (uint8_t)sum;
    return sloop_command(c);
}
#define LO(v) ((uint8_t)((uint16_t)(int16_t)(v) & 0xFF))
#define HI(v) ((uint8_t)((uint16_t)(int16_t)(v) >> 8))
#define EDIT_SET(f, v)   slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define EDIT_ADD(f, v)   slc(SLC_EDIT, (f), SLC_MODE_ADD, LO(v), HI(v), 0)
#define VIEW(v, g)       slc(SLC_VIEW, (v), (g), 0, 0, 0)
#define SEL(k)           slc(SLC_SELECT, (k), 0, 0, 0, 0)
#define GRID(i)          slc(SLC_GRID, (i), 0, 0, 0, 0)
#define HOME(i, s)       slc(SLC_PAGE, SLG_B_HOME, (i), (uint8_t)(int8_t)(s), 0, 0)
#define OK               NBNX_RS_OK
#define BAD              NBNX_RS_BADARG

#define P_TRANS (SL_P_SLEN - 1)                         /* SLOOP core.h: TRANSP just before SLEN */

/* HOME's values, card x 4 + place, as the image lays them out (global constraints: SCREEN, AUDIO, SEQ, SYSTEM) */
#define H_COLOR 0
#define H_FRESO 4
#define H_VOL   5
#define H_ADV   8
#define H_DPREV 9
#define H_ABOUT 12
#define H_USB   13                                          /* SYSTEM slot 1 (ABOUT is slot 0) */

/* DEV MODE's boot config and remount, faked per process (CHECK_FRESH forks, so getpid makes the file unique) */
static char g_usbcfg[64];
static int g_remount_ok = 1;

static int fake_remount(const char *opt)
{
    (void)opt;
    return g_remount_ok ? 0 : -1;
}

static void usbcfg(const char *text)
{
    snprintf(g_usbcfg, sizeof g_usbcfg, "/tmp/test_edit_home_usb_%d.cfg", (int)getpid());
    FILE *f = fopen(g_usbcfg, "w");
    if (!f) { printf("  cannot write %s\n", g_usbcfg); exit(1); }
    fputs(text, f);
    fclose(f);
    nb_usbrole_file(g_usbcfg);
    nb_usbrole_remount(fake_remount);
    nb_usbrole_reboot_delay(0);
}

static int usbcfg_has(const char *needle)
{
    char buf[256];
    FILE *f = fopen(g_usbcfg, "r");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, needle) != NULL;
}

static uint8_t g_s[SLS_LEN];
static const uint8_t *st(void)
{
    uint8_t ver = 0;
    memset(g_s, 0xEE, SLS_LEN);
    CHECK(sloop_state(g_s, SLS_LEN, &ver) == SLS_LEN);
    CHECK(ver == SLS_VER);
    return g_s;
}
static uint16_t u16(const uint8_t *b, int off) { return (uint16_t)(b[off] | b[off + 1] << 8); }
static int16_t val(int i) { return (int16_t)u16(st(), SLS_VAL(i)); }
static uint16_t chg(void) { return u16(st(), SLS_CHG); }
static uint16_t cfg_chg(void) { return u16(st(), SLS_CFG_CHG); }
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
static void setup(void) { core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2); }

static uint8_t img[SLG_MAX];
static uint16_t image(void)
{
    memset(img, 0xAA, sizeof img);
    return core_page_image(SLG_B_HOME, img, sizeof img);
}
static int field_is(const uint8_t *f, const char *s, size_t n)   /* s, NUL padded to n (no NUL at full length) */
{
    char w[16] = {0};
    memcpy(w, s, strlen(s));
    if (memcmp(f, w, n) == 0) return 1;
    printf("  field: '%.*s', expected '%s'\n", (int)n, (const char *)f, s);
    return 0;
}
static const uint8_t *value(uint8_t idx) { image(); return img + SLG_CARD(idx / 4) + SLG_C_VAL(idx % 4); }
static int text_is(uint8_t idx, const char *s) { return field_is(value(idx) + SLG_V_TEXT, s, SLG_TEXT_LEN); }

/* the pattern image of track k (proto/sloop_pattern.h): step i on, its notes */
static uint8_t g_pat[SLP_IMAGE_LEN];
static const uint8_t *stp(uint32_t k, uint32_t i)
{
    CHECK(core_pattern_image(k, g_pat, sizeof g_pat) == SLP_IMAGE_LEN);
    return g_pat + SLP_STEPS + SLP_STEP_LEN * i;
}
static int on(uint32_t k, uint32_t i) { const uint8_t *s = stp(k, i); return s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N]; }
/* a Next key on the selected track, pitch n down (1) or up (0) on the play layer at octave 0, then a block */
static void play(uint32_t n, uint32_t o)
{
    uint8_t e[4] = { o ? NBNX_EV_ON : NBNX_EV_OFF, (uint8_t)n, SLK_L_PLAY | 3 << SLK_OCT_SHIFT, 0 };
    sloop_event(e);
    blocks(1);
}

/* -------------------------------------------------------------------------------------------- the image --- */
static uint64_t home_image_rows_body(void)
{
    static const char *const TITLE[4] = {"SCREEN", "AUDIO", "SEQ", "SYSTEM"};
    static const uint8_t NVALS[4] = {1, 2, 2, 2};
    usbcfg("dtoverlay=dwc2,dr_mode=peripheral\n");   /* DEV MODE shows the boot config: ON */
    setup();
    CHECK(image() == SLG_HDR + 4 * SLG_CARD_LEN);
    CHECK(img[SLG_H_VER] == SLG_VER && img[SLG_H_BTN] == SLG_B_HOME && img[SLG_H_NCARDS] == 4);
    for (uint32_t c = 0; c < 4; c++) {
        const uint8_t *cd = img + SLG_CARD(c);
        CHECK(field_is(cd + SLG_C_TITLE, TITLE[c], SLG_TITLE_LEN));
        CHECK(cd[SLG_C_NVALS] == NVALS[c] && cd[SLG_C_FLAGS] == 0 && cd[SLG_C_GRAPH] == SLG_GR_NONE);
        CHECK(cd[SLG_C_FAM] == SLG_B_HOME);                         /* (sloop_page.h: the button of HOME) */
        for (uint32_t i = 14; i < 16; i++) CHECK(cd[i] == 0);
        for (uint32_t i = 0; i < SLG_GDATA_LEN; i++) CHECK(cd[SLG_C_GDATA + i] == 0);
        for (uint32_t s = NVALS[c]; s < SLG_NVALS_MAX; s++) {   /* the places past nvals: empty, no text */
            const uint8_t *v = cd + SLG_C_VAL(s);
            CHECK(v[SLG_V_FLAGS] == SLG_VF_EMPTY);
            for (uint32_t i = 0; i < SLG_V_FLAGS; i++) CHECK(v[i] == 0);
        }
    }
    /* SLOOP's MI_NAME labels (ui_menu.c:17), mi_value's texts at SLOOP's defaults, no unit */
    CHECK(field_is(value(H_COLOR) + SLG_V_LABEL, "COLOR", SLG_LABEL_LEN) && text_is(H_COLOR, "MONO"));
    CHECK(field_is(value(H_FRESO) + SLG_V_LABEL, "FILTER RESO", SLG_LABEL_LEN) && text_is(H_FRESO, "OFF"));
    CHECK(field_is(value(H_VOL) + SLG_V_LABEL, "VOL", SLG_LABEL_LEN) && text_is(H_VOL, "100"));
    CHECK(field_is(value(H_ADV) + SLG_V_LABEL, "STEP ADVANCE", SLG_LABEL_LEN) && text_is(H_ADV, "ON"));
    CHECK(field_is(value(H_DPREV) + SLG_V_LABEL, "DRUM PREVIEW", SLG_LABEL_LEN) && text_is(H_DPREV, "OFF"));
    static const uint8_t ROW[5] = {H_COLOR, H_FRESO, H_VOL, H_ADV, H_DPREV};
    static const uint8_t TMAX[5] = {5, 3, 3, 3, 3};    /* the widest: GREEN AMBER; OFF (10); 100; OFF; OFF (no unit) */
    for (uint32_t r = 0; r < 5; r++)
        CHECK(value(ROW[r])[SLG_V_FLAGS] == TMAX[r] << SLG_VF_TMAX_SHIFT &&
              field_is(value(ROW[r]) + SLG_V_UNIT, "", SLG_UNIT_LEN));
    CHECK(field_is(value(H_ABOUT) + SLG_V_LABEL, "ABOUT", SLG_LABEL_LEN) && text_is(H_ABOUT, ""));
    CHECK(value(H_ABOUT)[SLG_V_FLAGS] == SLG_VF_ACTION && field_is(value(H_ABOUT) + SLG_V_UNIT, "", SLG_UNIT_LEN));
    CHECK(field_is(value(H_USB) + SLG_V_LABEL, "DEV MODE", SLG_LABEL_LEN) && text_is(H_USB, "ON"));
    CHECK(value(H_USB)[SLG_V_FLAGS] == 3 << SLG_VF_TMAX_SHIFT &&   /* ON and OFF: 3 wide, no unit */
          field_is(value(H_USB) + SLG_V_UNIT, "", SLG_UNIT_LEN));
    CHECK(core_home(0) == 4 && core_home(1) == 0 && core_home(2) == 0 && core_home(3) == 0 && core_home(4) == 100);
    CHECK(SEL(3) == OK && image() == SLG_HDR + 4 * SLG_CARD_LEN);   /* the same on the drum track */
    CHECK(img[SLG_H_TRACK] == 3 && img[SLG_H_FLAGS] == SLG_HF_DRUM && img[SLG_H_NCARDS] == 4);
    for (uint32_t k = 0; k < 12; k++) {               /* stepped both ways over every value: the same widths */
        for (uint32_t r = 0; r < 5; r++) CHECK(HOME(ROW[r], k < 6 ? 1 : -1) == OK);
        for (uint32_t r = 0; r < 5; r++) CHECK(value(ROW[r])[SLG_V_FLAGS] == TMAX[r] << SLG_VF_TMAX_SHIFT);
    }
    unlink(g_usbcfg);
    return fresh_ok();
}
static void test_home_image_rows(void) { CHECK_FRESH(home_image_rows_body); }

/* --------------------------------------------------------------------------------------------- COLOR --- */
/* mi_set: one palette a turn whatever its size, round both ways (no user theme on the Pi: the five built-in ones) */
static uint64_t color_steps_and_state_body(void)
{
    static const char *const NAME[5] = {"GREEN", "AMBER", "CYAN", "RED", "MONO"};
    setup();
    CHECK(st()[SLS_THEME] == 4);
    CHECK(HOME(H_COLOR, 1) == OK && text_is(H_COLOR, "GREEN") && st()[SLS_THEME] == 0);   /* MONO + 1: round */
    CHECK(HOME(H_COLOR, -1) == OK && text_is(H_COLOR, "MONO") && st()[SLS_THEME] == 4);
    CHECK(HOME(H_COLOR, -1) == OK && text_is(H_COLOR, "RED") && st()[SLS_THEME] == 3);
    CHECK(HOME(H_COLOR, 127) == OK && text_is(H_COLOR, "MONO") && st()[SLS_THEME] == 4);  /* one a turn */
    CHECK(HOME(H_COLOR, -127) == OK && text_is(H_COLOR, "RED") && st()[SLS_THEME] == 3);
    for (int i = 0; i < 5; i++) {
        CHECK(HOME(H_COLOR, 1) == OK);
        CHECK(st()[SLS_THEME] == (3 + i + 1) % 5 && text_is(H_COLOR, NAME[(3 + i + 1) % 5]));
        CHECK(core_home(0) == g_s[SLS_THEME]);
    }
    return fresh_ok();
}
static void test_color_steps_and_state(void) { CHECK_FRESH(color_steps_and_state_body); }

/* ------------------------------------------------------------------------------------------ FILTER RESO --- */
/* mi_set: 0 (OFF) .. 10, one a turn, stops at the ends; fx.c tflt_reso 40 + 7 a step */
static uint64_t freso_reaches_filter_body(void)
{
    setup();
    CHECK(core_tflt_reso() == 40);
    CHECK(HOME(H_FRESO, -1) == OK && text_is(H_FRESO, "OFF") && core_home(1) == 0);
    for (int i = 0; i < 5; i++) CHECK(HOME(H_FRESO, 1) == OK);
    CHECK(core_home(1) == 5 && text_is(H_FRESO, "5") && core_tflt_reso() == 40 + 5 * 7);
    CHECK(HOME(H_FRESO, 127) == OK && core_home(1) == 6);   /* one a turn */
    for (int i = 0; i < 6; i++) CHECK(HOME(H_FRESO, 1) == OK);
    CHECK(core_home(1) == 10 && text_is(H_FRESO, "10") && core_tflt_reso() == 110);
    CHECK(HOME(H_FRESO, -1) == OK && text_is(H_FRESO, "9") && core_tflt_reso() == 103);
    return fresh_ok();
}
static void test_freso_reaches_filter(void) { CHECK_FRESH(freso_reaches_filter_body); }

/* ------------------------------------------------------------------------------------------------- VOL --- */
/* 0 .. 100 in steps of 5, one step a turn, stops at the ends; the master level (fx.c song.master_q12) is the square
 * law of SLOOP's MASTER knob (main.c:283): 4096 at 100 (as preview.c sets it), 1024 at 50 */
static uint64_t vol_reaches_master_body(void)
{
    setup();
    CHECK(core_home(4) == 100 && core_master_q12() == 4096);
    CHECK(HOME(H_VOL, 1) == OK && text_is(H_VOL, "100") && core_master_q12() == 4096);   /* stops at 100 */
    CHECK(HOME(H_VOL, -1) == OK && text_is(H_VOL, "95") && core_home(4) == 95 && core_master_q12() == 3697);
    CHECK(HOME(H_VOL, -127) == OK && core_home(4) == 90);   /* one step a turn */
    for (int i = 0; i < 8; i++) CHECK(HOME(H_VOL, -1) == OK);
    CHECK(core_home(4) == 50 && text_is(H_VOL, "50") && core_master_q12() == 1024);
    for (int i = 0; i < 10; i++) CHECK(HOME(H_VOL, -1) == OK);
    CHECK(core_home(4) == 0 && text_is(H_VOL, "0") && core_master_q12() == 0);
    CHECK(HOME(H_VOL, -1) == OK && core_home(4) == 0);      /* stops at 0 */
    CHECK(HOME(H_VOL, 1) == OK && text_is(H_VOL, "5") && core_master_q12() == 10);
    core_init();                                         /* a second init keeps the level VOL gives */
    CHECK(core_home(4) == 5 && core_master_q12() == 10);
    return fresh_ok();
}
static void test_vol_reaches_master(void) { CHECK_FRESH(vol_reaches_master_body); }

/* ----------------------------------------------------------------------------------------- STEP ADVANCE --- */
/* ui_input.c:747: ON, all let go moves the cursor on; OFF, it stays, and the next notes write the step again */
static uint64_t step_advance_off_keeps_step_body(void)
{
    setup();
    core_poly_sustain(0);
    core_set_param(0, P_TRANS, 0);                     /* (the power-on sound plays the keys two octaves down) */
    CHECK(VIEW(SLV_NOTES, 0) == OK && val(0) == 0);
    play(60, 1);
    play(60, 0);
    CHECK(on(0, 0) && val(0) == 1);                    /* ON: as before */
    CHECK(HOME(H_ADV, -1) == OK && text_is(H_ADV, "OFF") && core_home(2) == 1);
    play(62, 1);
    play(62, 0);
    CHECK(on(0, 1) && stp(0, 1)[SLP_S_NOTE] == 62 && val(0) == 1);   /* the key path: the cursor stays */
    play(64, 1);
    play(67, 1);
    play(64, 0);
    play(67, 0);
    CHECK(stp(0, 1)[SLP_S_N] == 2 && stp(0, 1)[SLP_S_NOTE] == 64 && stp(0, 1)[SLP_S_NOTE + 1] == 67);
    CHECK(val(0) == 1 && !on(0, 2));                   /* the step written again, a chord tried again */
    core_note(0, 65, 1);                               /* core_note (a MIDI keyboard, ed_entry): the same */
    core_note(0, 65, 0);
    CHECK(stp(0, 1)[SLP_S_N] == 1 && stp(0, 1)[SLP_S_NOTE] == 65 && val(0) == 1);
    CHECK(HOME(H_ADV, 1) == OK && text_is(H_ADV, "ON") && core_home(2) == 0);
    core_note(0, 69, 1);
    core_note(0, 69, 0);
    CHECK(stp(0, 1)[SLP_S_NOTE] == 69 && val(0) == 2);
    return fresh_ok();
}
static void test_step_advance_off_keeps_step(void) { CHECK_FRESH(step_advance_off_keeps_step_body); }

/* ----------------------------------------------------------------------------------------- DRUM PREVIEW --- */
/* ui_studio.c: ON, a DRUMS cursor move plays the step it lands on (audition_step), a sound picked plays its lane
 * (drum_hear, as the SEQ layer's pen_lane_move); OFF (SLOOP's default), silent */
static int heard(uint8_t *note)                        /* the drum track started a note in the blocks since */
{
    uint8_t n[4];
    blocks(4);
    uint32_t h = core_hits(n);
    *note = n[3];
    return (h >> 3) & 1u;
}
static uint64_t drum_preview_plays_lane_body(void)
{
    uint8_t note = 0;
    setup();
    CHECK(SEL(3) == OK && VIEW(SLV_DRUMS, SLV_D_GRID) == OK);
    CHECK(EDIT_SET(SLE_D_SOUND, 2) == OK && GRID(5) == OK);   /* a SNARE hit on step 5 */
    CHECK(!heard(&note));
    CHECK(EDIT_SET(SLE_D_STEP, 0) == OK && EDIT_ADD(SLE_D_STEP, 5) == OK && val(1) == 5);
    CHECK(!heard(&note));                              /* OFF: the cursor moves silently */
    CHECK(EDIT_ADD(SLE_D_SOUND, 1) == OK && !heard(&note));   /* and the sound */
    CHECK(EDIT_SET(SLE_D_SOUND, 2) == OK && !heard(&note));
    CHECK(HOME(H_DPREV, 1) == OK && text_is(H_DPREV, "ON") && core_home(3) == 1);
    CHECK(EDIT_ADD(SLE_D_STEP, -1) == OK && val(1) == 4 && !heard(&note));   /* an empty step: nothing to play */
    CHECK(EDIT_ADD(SLE_D_STEP, 1) == OK && val(1) == 5 && heard(&note) && note == core_lane_note(2));
    CHECK(EDIT_SET(SLE_D_STEP, 5) == OK && !heard(&note));    /* the cursor did not move */
    CHECK(EDIT_SET(SLE_D_STEP, 0) == OK && !heard(&note));
    CHECK(EDIT_SET(SLE_D_STEP, 5) == OK && heard(&note) && note == core_lane_note(2));
    CHECK(EDIT_ADD(SLE_D_SOUND, 1) == OK && heard(&note) && note == core_lane_note(3));   /* drum_hear */
    CHECK(EDIT_SET(SLE_D_SOUND, 3) == OK && !heard(&note));   /* the same sound: not again */
    CHECK(HOME(H_DPREV, -1) == OK && text_is(H_DPREV, "OFF") && core_home(3) == 0);
    CHECK(EDIT_SET(SLE_D_STEP, 0) == OK && EDIT_SET(SLE_D_STEP, 5) == OK && !heard(&note));
    CHECK(EDIT_ADD(SLE_D_SOUND, -1) == OK && !heard(&note));
    return fresh_ok();
}
static void test_drum_preview_plays_lane(void) { CHECK_FRESH(drum_preview_plays_lane_body); }

/* ------------------------------------------------------------------------------------------ the counters --- */
static uint64_t home_change_marks_cfg_body(void)
{
    setup();
    uint16_t c = chg(), cc = cfg_chg();
    uint32_t d = core_state_digest();
    CHECK(HOME(H_COLOR, 1) == OK && cfg_chg() == cc + 1);
    CHECK(HOME(H_FRESO, 1) == OK && cfg_chg() == cc + 2);
    CHECK(HOME(H_ADV, -1) == OK && cfg_chg() == cc + 3);
    CHECK(HOME(H_DPREV, 1) == OK && cfg_chg() == cc + 4);
    CHECK(HOME(H_VOL, 1) == OK && cfg_chg() == cc + 4);      /* already 100: nothing changed, not counted */
    CHECK(HOME(H_VOL, -1) == OK && cfg_chg() == cc + 5);
    CHECK(chg() == c && core_state_digest() == d);     /* the settings, not the song */
    CHECK(!(st()[SLS_SONG] & SLS_G_FRESH));
    CHECK(HOME(H_ADV, -1) == OK && HOME(H_DPREV, 1) == OK);   /* already so: nothing changed, not counted */
    CHECK(HOME(H_FRESO, -1) == OK && HOME(H_FRESO, -1) == OK && core_home(1) == 0);
    CHECK(HOME(H_FRESO, -1) == OK && cfg_chg() == cc + 6);
    return fresh_ok();
}
static void test_home_change_marks_cfg(void) { CHECK_FRESH(home_change_marks_cfg_body); }

/* SLC_PAGE: an action row (ABOUT, SLG_VF_ACTION), an empty place, a place past the cards, steps 0 or -128: BADARG,
 * nothing changes */
static uint64_t home_about_badarg_body(void)
{
    static uint8_t before[SLG_MAX];
    setup();
    uint16_t n = image(), cc = cfg_chg(), c = chg();
    memcpy(before, img, n);
    CHECK(HOME(H_ABOUT, 1) == BAD && HOME(H_ABOUT, -1) == BAD);
    CHECK(HOME(1, 1) == BAD && HOME(H_DPREV + 1, 1) == BAD && HOME(H_USB + 1, 1) == BAD);   /* empty places */
    CHECK(HOME(16, 1) == BAD && HOME(0xFF, 1) == BAD);                                         /* past the cards */
    CHECK(HOME(H_COLOR, 0) == BAD && HOME(H_COLOR, -128) == BAD);
    CHECK(image() == n && memcmp(img, before, n) == 0);
    CHECK(cfg_chg() == cc && chg() == c && st()[SLS_THEME] == 4);
    return fresh_ok();
}
static void test_home_about_badarg(void) { CHECK_FRESH(home_about_badarg_body); }

/* ------------------------------------------------------------------------------------ the DEV MODE row --- */
/* DEV MODE (SYSTEM slot 1) shows the boot config (piusb.c, faked file and remount here): ON when a dtoverlay=dwc2
 * line is in force as a peripheral, the link to a development computer; OFF without one, the stock host port that
 * plays a USB sound card. Right sets ON, left OFF. A set writes the file and schedules the reboot
 * (nb_usbrole_reboot_due); setting the configured value again only re-schedules; setting the value the Pi booted
 * with cancels the pending reboot; a failed remount writes nothing and answers BADARG. */
static uint64_t usb_row_flips_boot_role_body(void)
{
    usbcfg("dtoverlay=dwc2,dr_mode=peripheral\n");
    setup();
    CHECK(field_is(value(H_USB) + SLG_V_LABEL, "DEV MODE", SLG_LABEL_LEN) && text_is(H_USB, "ON"));
    CHECK(HOME(H_USB, -1) == OK && text_is(H_USB, "OFF"));                  /* left: OFF, the line commented out */
    CHECK(usbcfg_has("#dtoverlay=dwc2") && nb_usbrole_get() == NB_USBROLE_CARD && nb_usbrole_reboot_due());
    CHECK(HOME(H_USB, -1) == OK && nb_usbrole_reboot_due());                 /* already OFF: re-schedules only */
    CHECK(HOME(H_USB, 1) == OK && text_is(H_USB, "ON"));                     /* right: the booted ON again */
    CHECK(!usbcfg_has("#dtoverlay") && usbcfg_has("dtoverlay=dwc2,dr_mode=peripheral") && !nb_usbrole_reboot_due());
    g_remount_ok = 0;
    CHECK(HOME(H_USB, -1) == BAD && text_is(H_USB, "ON"));                   /* the remount fails: nothing written */
    CHECK(!usbcfg_has("#dtoverlay") && !nb_usbrole_reboot_due());
    unlink(g_usbcfg);
    return fresh_ok();
}
static void test_usb_row_flips_boot_role(void) { CHECK_FRESH(usb_row_flips_boot_role_body); }

/* A stock Pi has no dtoverlay=dwc2 line: DEV MODE shows OFF, and ON appends the line (and schedules the reboot) */
static uint64_t usb_row_on_stock_pi_body(void)
{
    usbcfg("dtoverlay=disable-bt\ndtoverlay=specnext-dac\n");
    setup();
    CHECK(image() == SLG_HDR + 4 * SLG_CARD_LEN && img[SLG_CARD(3) + SLG_C_NVALS] == 2);
    CHECK(field_is(value(H_USB) + SLG_V_LABEL, "DEV MODE", SLG_LABEL_LEN) && text_is(H_USB, "OFF"));
    CHECK(HOME(H_USB, -1) == OK && !usbcfg_has("dwc2") && !nb_usbrole_reboot_due());   /* OFF already */
    CHECK(HOME(H_USB, 1) == OK && text_is(H_USB, "ON") && nb_usbrole_reboot_due());
    CHECK(usbcfg_has("specnext-dac\n[all]\ndtoverlay=dwc2,dr_mode=peripheral\n"));
    unlink(g_usbcfg);
    return fresh_ok();
}
static void test_usb_row_on_stock_pi(void) { CHECK_FRESH(usb_row_on_stock_pi_body); }

/* Not on a Pi (no boot config to read, the emulator's nextboxd): no DEV MODE row, SYSTEM shows ABOUT alone, and a
 * step there is refused as an empty place is */
static uint64_t usb_row_hidden_off_the_pi_body(void)
{
    usbcfg("dtoverlay=dwc2,dr_mode=peripheral\n");
    unlink(g_usbcfg);
    setup();
    CHECK(image() == SLG_HDR + 4 * SLG_CARD_LEN && img[SLG_CARD(3) + SLG_C_NVALS] == 1);
    CHECK(value(H_USB)[SLG_V_FLAGS] == SLG_VF_EMPTY && field_is(value(H_USB) + SLG_V_LABEL, "", SLG_LABEL_LEN));
    CHECK(field_is(value(H_ABOUT) + SLG_V_LABEL, "ABOUT", SLG_LABEL_LEN));
    CHECK(HOME(H_USB, 1) == BAD && HOME(H_USB, -1) == BAD && !nb_usbrole_reboot_due());
    return fresh_ok();
}
static void test_usb_row_hidden_off_the_pi(void) { CHECK_FRESH(usb_row_hidden_off_the_pi_body); }

int main(void)
{
    RUN(test_home_image_rows);
    RUN(test_color_steps_and_state);
    RUN(test_freso_reaches_filter);
    RUN(test_vol_reaches_master);
    RUN(test_step_advance_off_keeps_step);
    RUN(test_drum_preview_plays_lane);
    RUN(test_home_change_marks_cfg);
    RUN(test_home_about_badarg);
    RUN(test_usb_row_flips_boot_role);
    RUN(test_usb_row_on_stock_pi);
    RUN(test_usb_row_hidden_off_the_pi);
    T_DONE();
}
