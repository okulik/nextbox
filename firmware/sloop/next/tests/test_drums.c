/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of drums.c (DRUMS, spec 10.9) through the host screen (scr_host.c): the lanes, hits, ratchets, cursor,
 * playhead, markers and flashes of the grid from the state and the pattern copy PAT(3), the header, band, sheet and
 * dial groups at the cells of layout.h (LD_*); its keys (the groups, the GRID keys, the pads); drums_follow (NOTES
 * never on the drum track); that a small change writes only the cells that changed (O1); and the work of a full
 * draw. Built with vals.c, names.c, shared.c and applink.c (al_view). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../drums.h"
#include "../cards.h"
#include "../layout.h"
#include "../shared.h"
#include "../applink.h"
#include "../screens.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_pattern.h"
#include "sloop_ids.h"

/* What kbd.asm owns on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track = SLC_DRUMS, kbd_base = 48;
/* What main.c owns on the Next (screens.h): what the adapters of drums.c read */
sl_view_t app_view;
vals_t app_vals;
al_t app_link;
uint8_t app_screen;                   /* cards.c in the app */

static uint8_t ops[64], args[64][5];
static int n_ops;

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (n_ops < 64) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

/* DRUMS applied, length len, stopped: the pen lane HAT (4), the cursor on step 13 (12, empty), kit 13 BOOMBAP, the
 * values of the mockup (canvas B), an empty copy */
static sl_view_t drumsv(int16_t len)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].level = 100;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.trk[3].sound = 12;
    v.trk[3].slen = len;
    v.sel = 3;
    v.view = SLV_DRUMS;
    v.held_step = 0xFF;
    v.vals[0] = 4;                    /* GRID: SOUND HAT, STEP 13, no hit */
    v.vals[1] = 12;
    v.vals[4] = -1;                   /* SOUND: TUNE -1, DECAY +2 */
    v.vals[5] = 2;
    v.vals[6] = 12;                   /* KIT: 13, LEVEL 100 (78 %), REVERB 16 (12 %), PAN 0 */
    v.vals[7] = 100;
    v.vals[8] = 16;
    strcpy(v.txt[0], "HAT");
    strcpy(v.txt[1], "--");
    memset(PAT(3), 0, SLP_IMAGE_MAX);
    PAT(3)[SLP_TRACK] = 3;
    PAT(3)[SLP_FLAGS] = SLP_F_DRUMS;
    PAT(3)[SLP_LEN] = (uint8_t)len;
    for (k = 0; k < SLP_NLOCK; k++)
        PAT(3)[SLP_LOCKS + 4 * k] = SLP_LOCK_FREE;
    return v;
}

/* Lane l on at step j, level lv (SLP_LV_*), ratchet rat (0..3: x1..x4) */
static void hit(uint8_t j, uint8_t l, uint8_t lv, uint8_t rat)
{
    uint8_t *s = PAT(3) + SLP_STEPS + SLP_STEP_LEN * j;

    s[SLP_D_ON + (l >> 3)] |= (uint8_t)(1 << (l & 7));
    s[SLP_D_LVL + (l >> 2)] |= (uint8_t)(lv << (2 * (l & 3)));
    s[SLP_D_RAT + (l >> 2)] |= (uint8_t)(rat << (2 * (l & 3)));
}

static vals_t vl;

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    drums_open();
    n_ops = 0;
    drums_draw(v, &vl, SLD_ALL, 1, 0x0F);
}

static void again(const sl_view_t *v, sl_diff_t diff)
{
    drums_draw(v, &vl, diff, 0, 0x0F);
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

/* The tile and the style of the grid cell of lane l, step j */
static uint8_t gtile(uint8_t l, uint8_t j)
{
    return host_ch[LD_LANE_Y + l][LD_STEP_X + j];
}

static uint8_t gpal(uint8_t l, uint8_t j)
{
    return host_pal[LD_LANE_Y + l][LD_STEP_X + j];
}

/* Pixel (x, y) of tile t as the screen defined it */
static uint8_t px(uint8_t t, uint8_t x, uint8_t y)
{
    uint8_t b = host_tdef[t][(y << 2) + (x >> 1)];

    return (x & 1) ? b & 0x0F : b >> 4;
}

static act_t act(act_kind_t k, int a)
{
    act_t r;

    r.k = k;
    r.arg = (int8_t)a;
    return r;
}

static uint8_t key(const sl_view_t *v, act_kind_t k, int a)
{
    return drums_key(act(k, a), v, &vl, SLC_DRUMS, fake_send);
}

/* ---- the grid ---- */

static void test_lanes_named(void)
{
    sl_view_t v = drumsv(64);
    static const char *const NAME[16] = {
        "KICK ", "KICK2", "SNARE", "CLAP ", "HAT  ", "OPEN ", "PEDAL", "RIM  ",
        "SNR 2", "TOM L", "TOM H", "CRASH", "RIDE ", "SHAKE", "CONGA", "BELL ",
    };
    uint8_t l;

    show(&v);
    for (l = 0; l < 16; l++) {
        CHECK(has(LD_LANE_Y + l, LD_NAME_X, NAME[l]));
        /* the pen lane (HAT) white with an orange marker, the others G3 with a G2 one */
        CHECK(host_pal[LD_LANE_Y + l][LD_NAME_X] == (l == 4 ? PAL_WHITE : PAL_G3));
        CHECK(host_ch[LD_LANE_Y + l][LD_MARK_X] == DT_MARK(l == 4, 0));
        CHECK(host_pal[LD_LANE_Y + l][LD_MARK_X] == PAL_T4);
    }
    CHECK(px(DT_MARK(1, 0), 1, 3) == ART_FULL && px(DT_MARK(0, 0), 1, 3) == ART_G2);
    /* another pen lane: the names and markers of the two lanes move */
    v.vals[0] = 2;
    again(&v, SLD_VALS);
    CHECK(host_pal[LD_LANE_Y + 2][LD_NAME_X] == PAL_WHITE && host_pal[LD_LANE_Y + 4][LD_NAME_X] == PAL_G3);
    CHECK(host_ch[LD_LANE_Y + 2][LD_MARK_X] == DT_MARK(1, 0) && host_ch[LD_LANE_Y + 4][LD_MARK_X] == DT_MARK(0, 0));
    /* the empty cells of the pen lane are G2, the others G1 */
    CHECK(gtile(2, 0) == DT_E2 && gtile(4, 0) == DT_E1);
    CHECK(px(DT_E1, 3, 3) == ART_G1 && px(DT_E2, 3, 3) == ART_G2);
}

static void test_hits_by_level(void)
{
    sl_view_t v = drumsv(64);

    hit(0, 0, SLP_LV_NORM, 0);
    hit(8, 2, SLP_LV_GHOST, 0);
    hit(9, 2, SLP_LV_SOFT, 0);
    hit(24, 3, SLP_LV_HARD, 0);
    show(&v);
    CHECK(gtile(0, 0) == DT_HIT(2, 0) && gtile(2, 8) == DT_HIT(0, 0) && gtile(2, 9) == DT_HIT(1, 0));
    CHECK(gtile(3, 24) == DT_HIT(3, 0));
    CHECK(gtile(1, 0) == DT_E1 && gtile(0, 1) == DT_E1);
    /* the fills: GHOST dim, SOFT mid, NORM orange (the ramp of the grid styles), HARD white */
    CHECK(px(DT_HIT(0, 0), 3, 3) == ART_DIM && px(DT_HIT(1, 0), 3, 3) == ART_MID);
    CHECK(px(DT_HIT(2, 0), 3, 3) == ART_FULL && px(DT_HIT(3, 0), 3, 3) == ART_WHITE);
    CHECK(host_styles[DS_CELL].full == C_T4 && host_styles[DS_CELL].mid == C_T4_MID);
    CHECK(host_styles[DS_CELL].dim == C_T4_DIM);
    /* the fill is on pixels 0..6 of rows 1..6; row 0, row 7 and pixel 7 are the edges */
    CHECK(px(DT_HIT(3, 0), 0, 1) == ART_WHITE && px(DT_HIT(3, 0), 6, 6) == ART_WHITE);
    CHECK(px(DT_HIT(3, 0), 7, 3) == ART_BG && px(DT_HIT(3, 0), 3, 0) == ART_INK && px(DT_HIT(3, 0), 3, 7) == ART_INK);
    /* past the length: black */
    v.trk[3].slen = 16;
    again(&v, SLD_TRK(3));
    CHECK(gtile(3, 24) == 0 && gpal(3, 24) == PAL_WHITE && gtile(0, 16) == 0);
    CHECK(gtile(0, 0) == DT_HIT(2, 0));
    /* no whole copy: no hits */
    v.trk[3].slen = 64;
    drums_draw(&v, &vl, SLD_TRK(3), 0, 0x07);
    CHECK(gtile(0, 0) == DT_E1 && gtile(3, 24) == DT_E1);
}

static void test_ratchet_notch(void)
{
    sl_view_t v = drumsv(64);
    uint8_t n;

    hit(30, 4, SLP_LV_NORM, 1);
    hit(62, 4, SLP_LV_HARD, 3);
    hit(61, 13, SLP_LV_GHOST, 2);
    show(&v);
    CHECK(gtile(4, 30) == DT_HIT(2, 1) && gtile(4, 62) == DT_HIT(3, 3) && gtile(13, 61) == DT_HIT(0, 2));
    /* a notch per extra hit, black on rows 1 and 2 at pixels 1, 3, 5 */
    for (n = 0; n < 4; n++) {
        CHECK(px(DT_HIT(2, n), 1, 1) == (n >= 1 ? ART_BLACK : ART_FULL));
        CHECK(px(DT_HIT(2, n), 3, 2) == (n >= 2 ? ART_BLACK : ART_FULL));
        CHECK(px(DT_HIT(2, n), 5, 1) == (n >= 3 ? ART_BLACK : ART_FULL));
        CHECK(px(DT_HIT(2, n), 2, 1) == ART_FULL && px(DT_HIT(2, n), 1, 3) == ART_FULL);
    }
}

static void test_cursor_lines(void)
{
    sl_view_t v = drumsv(64);
    uint16_t c;

    hit(12, 4, SLP_LV_SOFT, 0);
    show(&v);
    /* the cursor (HAT, step 13): its cell drawn in the cursor style, white ink on rows 0 and 7 */
    CHECK(gtile(4, 12) == DT_HIT(1, 0) && gpal(4, 12) == DS_CUR);
    CHECK(gpal(4, 11) == DS_CELL && gpal(3, 12) == DS_CELL && gpal(5, 12) == DS_CELL);
    CHECK(host_styles[DS_CUR].ink == C_WHITE && host_styles[DS_CELL].ink == C_BLACK);
    CHECK(host_styles[DS_CUR].bg == C_BLACK && host_styles[DS_CELLB].bg == C_G3 && host_styles[DS_CURB].bg == C_G3);
    CHECK(host_styles[DS_CURB].ink == C_WHITE && host_styles[DS_CELLB].ink == C_BLACK);
    /* the last cell of a group (15, 31, 47) has the group line as its background */
    CHECK(gpal(0, 15) == DS_CELLB && gpal(0, 31) == DS_CELLB && gpal(0, 47) == DS_CELLB);
    CHECK(gpal(0, 16) == DS_CELL && gpal(0, 63) == DS_CELL);
    /* the cursor moves to step 16 (a group line cell): two columns, two cells */
    v.vals[1] = 15;
    host_cells = 0;
    memset(&drums_work, 0, sizeof drums_work);
    again(&v, SLD_VALS);
    CHECK(gpal(4, 12) == DS_CELL && gpal(4, 15) == DS_CURB);
    CHECK(drums_work.cols == 2 && drums_work.fulls == 0);
    c = (uint16_t)host_cells;
    CHECK(c <= 2 + 4);                /* the two cells, and the STEP value */
    /* the view not applied yet (the state of another screen): no cursor, no pen lane */
    v.view = SLV_TRACKS;
    again(&v, SLD_VALS);
    CHECK(gpal(4, 15) == DS_CELLB && gtile(4, 0) == DT_E1);
}

/* The playhead lifts the empty cells of its column; a step writes two columns only */
static void test_playhead(void)
{
    sl_view_t v = drumsv(64);

    hit(21, 0, SLP_LV_NORM, 0);
    show(&v);
    v.flags = SLS_F_PLAYING;
    v.trk[3].pos = 21;
    memset(&drums_work, 0, sizeof drums_work);
    again(&v, SLD_HEAD | SLD_POS);
    CHECK(gtile(1, 21) == DT_E2 && gtile(0, 21) == DT_HIT(2, 0) && gtile(1, 20) == DT_E1);
    CHECK(drums_work.cols == 1);
    v.trk[3].pos = 22;
    memset(&drums_work, 0, sizeof drums_work);
    host_cells = 0;
    again(&v, SLD_POS);
    CHECK(gtile(1, 21) == DT_E1 && gtile(1, 22) == DT_E2);
    CHECK(drums_work.cols == 2);
    CHECK(host_cells <= 2 * 16 + 8);  /* two columns, bar.beat and the beat lights */
    /* nothing new: nothing written */
    host_cells = 0;
    again(&v, 0);
    CHECK(host_cells == 0);
}

static void test_changed_marker(void)
{
    sl_view_t v = drumsv(64);

    PAT(3)[SLP_TUNE + 2] = (uint8_t)-1;
    PAT(3)[SLP_DECAY + 13] = 2;
    show(&v);
    CHECK(host_ch[LD_LANE_Y + 2][LD_MARK_X] == DT_MARK(0, 1) && host_ch[LD_LANE_Y + 13][LD_MARK_X] == DT_MARK(0, 1));
    CHECK(host_ch[LD_LANE_Y + 3][LD_MARK_X] == DT_MARK(0, 0));
    CHECK(px(DT_MARK(0, 1), 6, 1) == ART_FULL && px(DT_MARK(0, 0), 6, 1) == ART_BG);
    /* the pen lane changed: orange marker and square */
    v.vals[0] = 13;
    again(&v, SLD_VALS);
    CHECK(host_ch[LD_LANE_Y + 13][LD_MARK_X] == DT_MARK(1, 1));
    /* back to the kit: a new copy takes the square away */
    PAT(3)[SLP_TUNE + 2] = 0;
    again(&v, SLD_PAT(3));
    CHECK(host_ch[LD_LANE_Y + 2][LD_MARK_X] == DT_MARK(0, 0));
}

/* ---- the header, band, sheet and dials ---- */

static void test_header_and_band(void)
{
    sl_view_t v = drumsv(64);

    show(&v);
    /* the kit style as the title, right-aligned, orange */
    CHECK(has(LY_TITLE_Y, 73, "HIP HOP") && host_pal[LY_TITLE_Y][73] == PAL_T4);
    CHECK(has(LY_BPM_UNIT_Y, LY_BPM_UNIT_X, "BPM") && has(LY_SONG_Y, LY_SONG_X, "SONG"));
    CHECK(host_glyph[DT_BPM] == 57 && host_glyph[DT_BPM + 4] == 50);   /* 9, 2 */
    /* the kit tile and number, the name at 2 x, the words, the page, the track */
    CHECK(has(LD_BAND_Y, 1, "13") && host_pal[LD_BAND_Y][1] == PAL_INV_T4 && host_pal[LD_BAND_Y + 1][0] == PAL_INV_T4);
    CHECK(host_ch[LD_BAND_Y][LD_KNAME_X] == DT_KIT && host_glyph[DT_KIT] == 66 && host_glyph[DT_KIT + 4 * 5] == 65);
    CHECK(has(LD_BAND_Y, LD_WORDS_X, "GRID  KIT  SOUND"));
    CHECK(has(LD_BAND_Y + 1, LD_WORDS_X, "PAGE 1/4"));
    CHECK(has(LD_BAND_Y, LD_TRACK_X, "TRACK") && has(LD_BAND_Y, LD_TTILE_X, " 4 "));
    CHECK(has(LD_BAND_Y, LD_TNAME_X, "DRUMS"));
    /* the page on the rule: white over steps 1-16 */
    CHECK(host_ch[LD_BRULE_Y][LD_STEP_X] == DT_RULEW && host_ch[LD_BRULE_Y][LD_STEP_X + 15] == DT_RULEW);
    CHECK(host_ch[LD_BRULE_Y][LD_STEP_X + 16] == TL_RULE && host_ch[LD_BRULE_Y][0] == TL_RULE);
    /* another kit: the title, the number and the name */
    v.trk[3].sound = 5;
    again(&v, SLD_TRK(3));
    CHECK(has(LY_TITLE_Y, 73, "HIP HOP") && has(LD_BAND_Y, 2, "6 "));
    CHECK(host_glyph[DT_KIT] == 56 && host_ch[LD_BAND_Y][LD_KNAME_X + 6] == 0);   /* 808 */
    v.trk[3].sound = 22;
    again(&v, SLD_TRK(3));
    CHECK(has(LY_TITLE_Y, 69, "DRUM & BASS") && has(LD_BAND_Y, 1, "23"));
    /* REC while recording */
    v.rec = SLS_R_REC;
    again(&v, SLD_REC);
    CHECK(has(LD_REC_Y, LD_REC_X, "REC") && host_pal[LD_REC_Y][LD_REC_X] == PAL_RED);
    /* the shared tiles of REC (rec.c redefines them) are never drawn */
    {
        uint8_t x, y;

        for (y = 0; y < SCR_H; y++)
            for (x = 0; x < SCR_W; x++)
                CHECK(host_ch[y][x] < TL_RING_0 || host_ch[y][x] > TL_RING_7);
    }
}

static void test_values(void)
{
    sl_view_t v = drumsv(64);

    show(&v);
    /* labels and values, centred in their frames */
    CHECK(has(LD_GTITLE_Y, LD_GRP_X(0) + 1, "GRID") && has(LD_GTITLE_Y, LD_GRP_X(1) + 1, "KIT"));
    CHECK(has(LD_GTITLE_Y, LD_GRP_X(2) + 1, "SOUND"));
    CHECK(host_pal[LD_GTITLE_Y][LD_GRP_X(0) + 1] == PAL_WHITE && host_pal[LD_GTITLE_Y][LD_GRP_X(1) + 1] == PAL_G3);
    CHECK(has(LD_DLABEL_Y, LD_DVAL_X(0) + 1, "SOUND") && has(LD_DVALUE_Y, LD_DVAL_X(0) + 2, "HAT"));
    CHECK(has(LD_DLABEL_Y, LD_DVAL_X(1) + 1, "STEP") && has(LD_DVALUE_Y, LD_DVAL_X(1) + 2, "13"));
    CHECK(has(LD_DVALUE_Y, LD_DVAL_X(2) + 2, "--") && has(LD_DVALUE_Y, LD_DVAL_X(3) + 2, "--"));
    CHECK(has(LD_DLABEL_Y, LD_DVAL_X(6) + 1, "REVERB") && has(LD_DVALUE_Y, LD_DVAL_X(6) + 3, "12"));
    CHECK(has(LD_DVALUE_Y, LD_DVAL_X(4) + 2, "13") && has(LD_DVALUE_Y, LD_DVAL_X(5) + 2, "78"));
    CHECK(has(LD_DVALUE_Y, LD_DVAL_X(7) + 3, "0"));
    CHECK(has(LD_DVALUE_Y, LD_DVAL_X(9) + 2, "-1") && has(LD_DVALUE_Y, LD_DVAL_X(10) + 2, "+2"));
    /* the frame on SOUND (the first of GRID), its value white */
    CHECK(host_ch[LD_DFRAME_Y0][LD_DVAL_X(0)] == TL_FRAME_TL && host_ch[LD_DFRAME_Y1][LD_DVAL_X(0) + 6] == TL_FRAME_BR);
    CHECK(host_pal[LD_DVALUE_Y][LD_DVAL_X(0) + 2] == PAL_WHITE && host_pal[LD_DVALUE_Y][LD_DVAL_X(1) + 2] == PAL_G4);
    /* the sheet */
    CHECK(has(LD_SFRAME_Y(0) + 1, LD_SHEET_X + 1, "RATCHET") && has(LD_SFRAME_Y(0) + 2, LD_SHEET_X + 1, "--"));
    CHECK(has(LD_SFRAME_Y(1) + 2, LD_SHEET_X + 1, "0") && has(LD_SFRAME_Y(2) + 2, LD_SHEET_X + 1, "NORMAL"));
    CHECK(has(LD_SFRAME_Y(3) + 2, LD_SHEET_X + 1, "< >") && has(LD_SFRAME_Y(5) + 1, LD_SHEET_X + 1, "DELETE"));
    /* a hit under the cursor: HIT ON, LEVEL, RATCHET */
    v.vals[2] = 1;
    v.vals[3] = 3;
    v.vals[10] = 1;
    v.vals[11] = -5;
    v.vals[12] = 2;
    again(&v, SLD_VALS);
    CHECK(has(LD_DVALUE_Y, LD_DVAL_X(2) + 2, "ON") && has(LD_DVALUE_Y, LD_DVAL_X(3) + 1, "HARD"));
    CHECK(has(LD_SFRAME_Y(0) + 2, LD_SHEET_X + 1, "X2") && has(LD_SFRAME_Y(1) + 2, LD_SHEET_X + 1, "-5"));
    CHECK(has(LD_SFRAME_Y(2) + 2, LD_SHEET_X + 1, "NO FILL"));
    CHECK(!drums_work.over);
    /* the frame walks: DOWN to STEP, the frame of SOUND goes */
    key(&v, ACT_DIAL_NEXT, 0);
    again(&v, 0);
    CHECK(host_ch[LD_DFRAME_Y0][LD_DVAL_X(1)] == TL_FRAME_TL && host_ch[LD_DFRAME_Y0][LD_DVAL_X(0) + 1] == 0);
    CHECK(host_ch[LD_DFRAME_Y0][LD_DVAL_X(1) + 6] == TL_FRAME_TR);
    /* onto the sheet: its frame */
    vl.sel = DV_SHEET + 2;
    again(&v, 0);
    CHECK(host_ch[LD_SFRAME_Y(2)][LD_SHEET_X] == TL_FRAME_TL);
    CHECK(host_ch[LD_SFRAME_Y(2) + 3][LD_SHEET_X + 8] == TL_FRAME_BR);
    CHECK(host_ch[LD_DFRAME_Y0][LD_DVAL_X(1)] == 0);
}

/* ---- the keys ---- */

static void test_group_cycle_sends_view(void)
{
    sl_view_t v = drumsv(64);
    static const uint8_t G[4] = { SLV_D_KIT, SLV_D_SOUND, SLV_D_GRID, SLV_D_KIT };
    uint8_t i;

    show(&v);
    app_link.send = fake_send;
    app_link.linked = 1;
    al_view(&app_link, SLV_DRUMS, SLV_D_GRID);
    CHECK(drums_group == SLV_D_GRID && vl.sel == 0);
    for (i = 0; i < 4; i++) {
        n_ops = 0;
        CHECK(key(&v, ACT_PAGES, i == 3 ? LET_E : LET_S) == 1);
        CHECK(drums_group == G[i] && vl.sel == 4 * G[i]);
        CHECK(n_ops == 1 && ops[0] == SLC_VIEW && args[0][0] == SLV_DRUMS && args[0][1] == G[i]);
        again(&v, 0);
        CHECK(host_pal[LD_GTITLE_Y][LD_GRP_X(G[i]) + 1] == PAL_WHITE);
    }
    CHECK(DRUMS_KL(SLV_D_GRID) == KL_TILES && DRUMS_KL(SLV_D_KIT) == (KL_PADS | KL_NOTES));
    CHECK(DRUMS_KL(SLV_D_SOUND) == (KL_PADS | KL_NOTES));
    /* the frame walking into another group sends it too: UP from KIT (4) to GRID LEVEL (3), then to the sheet */
    n_ops = 0;
    key(&v, ACT_DIAL_PREV, 0);
    CHECK(vl.sel == 3 && drums_group == SLV_D_GRID && n_ops == 1 && args[0][1] == SLV_D_GRID);
    n_ops = 0;
    for (i = 0; i < 4; i++)
        key(&v, ACT_DIAL_PREV, 0);
    CHECK(vl.sel == DV_N - 1 && drums_group == SLV_D_GRID && n_ops == 0);   /* the sheet is GRID */
    /* the help line says what the keys do */
    again(&v, 0);
    CHECK(has(LD_HELP_Y, 1, "KEYS: STEPS OF HAT"));
    key(&v, ACT_PAGES, LET_S);
    again(&v, 0);
    CHECK(has(LD_HELP_Y, 1, "KEYS: PLAY THE PADS"));
    key(&v, ACT_PAGES, LET_S);
    again(&v, 0);
    CHECK(has(LD_HELP_Y, 1, "KEYS: PLAY AND PICK THE SOUND"));
    /* other C+ letters go to main */
    CHECK(key(&v, ACT_PAGES, LET_G) == 0);
    app_link.linked = 0;
}

static void test_grid_tile_sends_grid(void)
{
    sl_view_t v = drumsv(48);

    show(&v);
    CHECK(drums_group == SLV_D_GRID);
    drums_page = 0;
    n_ops = 0;
    CHECK(key(&v, ACT_TILE, 5) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_GRID && args[0][0] == 5);
    n_ops = 0;
    key(&v, ACT_TILE, 5 | 0x80);       /* the up: nothing */
    CHECK(n_ops == 0);
    CHECK(key(&v, ACT_PAGE, 2) == 1 && drums_page == 2);
    key(&v, ACT_TILE, 3);
    CHECK(n_ops == 1 && args[0][0] == 35);
    again(&v, 0);
    CHECK(has(LD_BAND_Y + 1, LD_WORDS_X, "PAGE 3/3"));
    CHECK(host_ch[LD_BRULE_Y][LD_STEP_X + 32] == DT_RULEW && host_ch[LD_BRULE_Y][LD_STEP_X] == TL_RULE);
    /* past the length (48): no page 4, no step */
    CHECK(key(&v, ACT_PAGE, 3) == 1 && drums_page == 2);
    v.trk[3].slen = 40;
    n_ops = 0;
    key(&v, ACT_TILE, 8);
    CHECK(n_ops == 0);
    /* a shorter pattern: its last page */
    v.trk[3].slen = 16;
    again(&v, SLD_TRK(3));
    CHECK(drums_page == 0 && has(LD_BAND_Y + 1, LD_WORDS_X, "PAGE 1/1"));
    CHECK(host_ch[LD_BRULE_Y][LD_STEP_X] == DT_RULEW && host_ch[LD_BRULE_Y][LD_STEP_X + 32] == TL_RULE);
    v.trk[3].slen = 48;
    /* in KIT the keys are pads: no SLC_GRID, no page */
    drums_page = 0;
    key(&v, ACT_PAGES, LET_S);
    n_ops = 0;
    key(&v, ACT_TILE, 5);
    key(&v, ACT_PAGE, 1);
    CHECK(n_ops == 0 && drums_page == 0);
}

static void test_sound_pad_picks(void)
{
    sl_view_t v = drumsv(64);
    uint8_t f;

    show(&v);
    key(&v, ACT_PAGES, LET_S);         /* KIT: a pad flashes its name, nothing goes */
    n_ops = 0;
    key(&v, ACT_TILE, 0);
    CHECK(n_ops == 0 && (drums_lit & 1));
    again(&v, 0);
    CHECK(host_pal[LD_LANE_Y][LD_NAME_X] == PAL_INV_T4 && host_pal[LD_LANE_Y][LD_NAME_X + 4] == PAL_INV_T4);
    key(&v, ACT_PAGES, LET_S);         /* SOUND: a pad picks the sound and flashes */
    n_ops = 0;
    key(&v, ACT_TILE, 6);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_D_SOUND && args[0][1] == SLC_MODE_SET);
    CHECK(args[0][2] == 6 && args[0][3] == 0 && ((drums_lit >> 6) & 1));
    n_ops = 0;
    key(&v, ACT_DOUBLE, 9);            /* the double block too; an up neither picks nor flashes */
    key(&v, ACT_TILE, 3 | 0x80);
    CHECK(n_ops == 1 && args[0][2] == 9 && ((drums_lit >> 9) & 1) && !((drums_lit >> 3) & 1));
    /* they flash for DRUMS_FLASH_FRAMES draws (100 ms), then the names are back */
    for (f = 0; f < DRUMS_FLASH_FRAMES; f++) {
        again(&v, 0);
        CHECK(host_pal[LD_LANE_Y + 6][LD_NAME_X] == PAL_INV_T4);
    }
    CHECK(drums_lit == 0);
    again(&v, 0);
    CHECK(host_pal[LD_LANE_Y + 6][LD_NAME_X] == PAL_G3);
    CHECK(host_pal[LD_LANE_Y + 4][LD_NAME_X] == PAL_WHITE);
}

/* LEFT / RIGHT on the values; the sheet ops; BREAK; the keys main handles */
static void test_value_keys(void)
{
    sl_view_t v = drumsv(64);

    show(&v);
    key(&v, ACT_DIAL_CHANGE, 1);       /* SOUND: SLE_D_SOUND, coalesced in vl */
    CHECK(vl.pend == 1 && vl.pid == SLE_D_SOUND);
    vl.pend = 0;
    vl.sel = DV_KIT;
    key(&v, ACT_DIAL_CHANGE, 1);       /* KIT: SLC_SOUND */
    CHECK(vl.pend == 1 && vl.pkind == VK_SOUND);
    vl.pend = 0;
    vl.sel = DV_KIT + 3;               /* PAN */
    key(&v, ACT_DIAL_CHANGE, -10);
    CHECK(vl.pend == -10 && vl.pkind == VK_PARAM && vl.pid == SL_P_PAN);
    vl.pend = 0;
    vl.sel = DV_MOVE;
    n_ops = 0;
    key(&v, ACT_DIAL_CHANGE, -1);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_D_MOVE && args[0][2] == 0xFF && args[0][3] == 0xFF);
    vl.sel = DV_COPY;
    n_ops = 0;
    key(&v, ACT_DIAL_CHANGE, 1);
    key(&v, ACT_DIAL_CHANGE, -1);      /* LEFT: nothing */
    CHECK(n_ops == 1 && args[0][0] == SLE_D_COPY);
    vl.sel = DV_DELETE;
    n_ops = 0;
    key(&v, ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 1 && args[0][0] == SLE_D_DELETE);
    /* through the row: a repeat on KIT, COPY or DELETE does nothing, on PAN it steps */
    app_link.send = fake_send;
    memcpy(&app_view, &v, sizeof v);
    memcpy(&app_vals, &vl, sizeof vl);
    n_ops = 0;
    CHECK(drums_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && n_ops == 0);
    app_vals.sel = DV_KIT;
    app_vals.pend = 0;
    CHECK(drums_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && app_vals.pend == 0);
    app_vals.sel = DV_KIT + 3;
    CHECK(drums_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && app_vals.pend == 1);
    /* comma, full stop (the kit), S+1 (a track), Space: main */
    CHECK(key(&v, ACT_SOUND, 1) == 0 && key(&v, ACT_TRACK, 0) == 0 && key(&v, ACT_PLAY, 0) == 0);
    CHECK(key(&v, ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
}

/* The screen follows the selected track (Task 14 ruling): NOTES never on the drum track, DRUMS never on a synth one */
static void test_follow(void)
{
    app_screen = SCREEN_NOTES;
    drums_group = SLV_D_SOUND;
    CHECK(drums_follow(1) == 0 && app_screen == SCREEN_NOTES);
    CHECK(drums_follow(SLC_DRUMS) == 1 && app_screen == SCREEN_DRUMS && drums_group == SLV_D_GRID);
    CHECK(drums_follow(SLC_DRUMS) == 0 && app_screen == SCREEN_DRUMS);
    CHECK(drums_follow(0) == 1 && app_screen == SCREEN_TRACKS);
    CHECK(drums_follow(SLC_DRUMS) == 0 && app_screen == SCREEN_TRACKS);
    app_screen = SCREEN_STEPS;
    CHECK(drums_follow(2) == 0 && drums_follow(SLC_DRUMS) == 0 && app_screen == SCREEN_STEPS);
}

/* The switch: the clear, then the styles, then the cells (O1); the leave clears in its colours, then M2 */
static void test_switch_and_leave(void)
{
    sl_view_t v = drumsv(64);
    uint8_t x, y, n = 0;

    scr_init();
    for (y = 0; y < SCR_H; y++)
        memset(host_ch[y], 0x21, SCR_W);       /* the screen before */
    host_cells = 0;
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    drums_open();
    drums_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(host_styles != scr_styles_m2 && host_styles_cells == SCR_W * SCR_H);
    drums_status("NO PI");
    CHECK(has(LD_HELP_Y, 1, "NO PI"));
    drums_status(0);
    drums_help("UNDO");
    CHECK(has(LD_HELP_Y, 1, "UNDO") && host_pal[LD_HELP_Y][1] == PAL_MSG);
    drums_leave();
    CHECK(host_styles == scr_styles_m2);
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] != 0;
    CHECK(n == 0);
    /* gone: a message does not draw over the next screen */
    drums_help("UNDO");
    CHECK(!has(LD_HELP_Y, 1, "UNDO"));
    drums_help(0);
}

/* No state yet: the frames, labels and help only */
static void test_no_state(void)
{
    scr_init();
    memset(&vl, 0, sizeof vl);
    drums_open();
    drums_draw(0, &vl, 0, 1, 0);
    CHECK(has(LD_DLABEL_Y, LD_DVAL_X(0) + 1, "SOUND") && has(LD_HELP_Y, 1, "KEYS: STEPS OF"));
    CHECK(host_ch[LD_DFRAME_Y0][LD_DVAL_X(0)] == TL_FRAME_TL);
}

/* The work of a full draw, busy and playing (the KS3 time is estimated from it in task-15-report.md) */
static void test_full_draw_work(void)
{
    sl_view_t v = drumsv(64);
    uint8_t j, l;

    for (j = 0; j < 64; j++)
        for (l = 0; l < 16; l += 3)
            hit(j, l, (uint8_t)((j + l) & 3), (uint8_t)(j & 3));
    v.flags = SLS_F_PLAYING;
    v.trk[3].pos = 9;
    scr_init();
    memset(&vl, 0, sizeof vl);
    drums_open();
    memset(&drums_work, 0, sizeof drums_work);
    host_calls = host_cells = 0;
    drums_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(drums_work.fulls == 1 && drums_work.cols == 64);
    CHECK(host_calls <= 400);
    CHECK(host_cells <= 4600);
    CHECK(DT_END <= 256);
    CHECK(!drums_work.over);
}

/* The section badges (item 8), all in the track style (styles 9 and 10 are the grid here): k lit, the ART_FULL box
 * and a tile of its letter in black on ART_FULL; or dim, the DIM box and a tile of its letter on DIM */
static int sect_lit(uint8_t k)
{
    uint8_t x = (uint8_t)(LY_SECT_X + LY_SECT_DX * k), t = host_ch[LY_SECT_Y][x + 1];

    return host_ch[LY_SECT_Y][x] == TL_SOLID + ART_FULL && host_pal[LY_SECT_Y][x] == PAL_T(k)
        && t >= TL_COUNT && host_glyph[t] == CH_A + k && (host_tdef[t][0] >> 4) == ART_FULL
        && host_pal[LY_SECT_Y][x + 1] == PAL_T(k);
}

static int sect_dim(uint8_t k)
{
    uint8_t x = (uint8_t)(LY_SECT_X + LY_SECT_DX * k), t = host_ch[LY_SECT_Y][x + 1];

    return host_ch[LY_SECT_Y][x] == TL_SOLID + ART_DIM && host_pal[LY_SECT_Y][x] == PAL_T(k)
        && t >= TL_COUNT && host_glyph[t] == CH_A + k && (host_tdef[t][0] >> 4) == ART_DIM
        && host_pal[LY_SECT_Y][x + 1] == PAL_T(k);
}

/* DRUMS lights the section playing as TRACKS does: the song entry while the order runs, else sec_live */
static void test_lit_section(void)
{
    sl_view_t v = drumsv(16);

    v.song = SLS_G_SONGRUN;
    v.song_pos = 2;
    v.song_e[2][0] = 2;
    show(&v);
    CHECK(sect_lit(2) && sect_dim(0) && sect_dim(1) && sect_dim(3));
    v.song = 0;
    v.sec_live = 1;
    again(&v, SLD_SONG);
    CHECK(sect_lit(1) && sect_dim(0) && sect_dim(2) && sect_dim(3));
}

int main(void)
{
    RUN(test_lanes_named);
    RUN(test_hits_by_level);
    RUN(test_ratchet_notch);
    RUN(test_cursor_lines);
    RUN(test_playhead);
    RUN(test_changed_marker);
    RUN(test_header_and_band);
    RUN(test_values);
    RUN(test_group_cycle_sends_view);
    RUN(test_grid_tile_sends_grid);
    RUN(test_sound_pad_picks);
    RUN(test_value_keys);
    RUN(test_follow);
    RUN(test_switch_and_leave);
    RUN(test_no_state);
    RUN(test_full_draw_work);
    RUN(test_lit_section);
    T_DONE();
}
