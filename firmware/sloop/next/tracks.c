/* SPDX-License-Identifier: GPL-3.0-only */
/* tracks: see tracks.h; the cells are those of layout.h. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * What is on the screen is remembered here (the c_* copies), so a part is drawn again only when what it shows
 * changed: a frame with a new playhead only moves the playhead cells and bar.beat. The expensive parts (a dial,
 * the BPM digits, the transport) are drawn into tile definitions of this screen, and only when their value
 * changed. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "tracks.h"
#include "../proto/sloop_cmd.h"
#include "sloop_bank.h"
#define SL_IDS_NO_LANES           /* the names only */
#include "sloop_ids.h"

/* The tiles of this screen (TL_COUNT and up) */
#define TL_NUM_DIM   163          /* + k: the number of track k in ART_FULL on ART_DIM (a track not selected) */
#define TL_SECT_DIM  167          /* + i: the section letter B + i in black on ART_DIM */
#define TL_PLAY      170          /* 3 x 2: the transport */
#define TL_BIG       176          /* + 4 i: the BPM digit i, 2 x 2 */
#define TL_DIAL(k)   (188 + 16 * (k))   /* 16 per dial: its 6 x 3 cells but the two at the bottom middle */
#define TL_END       252          /* 252..255 are free */

#define CH_0      48
#define CH_MINUS  45
#define CH_DOT    46
#define CH_PCT    37
#define CH_B      66
#define NONE      0xFF

static const char HELP[] = "SPACE PLAY  S+1..4 TRACK  , . SOUND  ; \" TEMPO  ARROWS DIALS  1 0 OCTAVE";
static const char *const DIAL_NAME[DIAL_N] = { "SWING", "LEVEL", "STEPS", "PAN" };

/* What is on the screen */
static uint8_t c_init;            /* the tiles that never change are defined, the dial ring is laid out */
static uint8_t c_sel, c_solo, c_play, c_click, c_dsel;
static int16_t c_bpm;
static int8_t c_pos[SL_NTRACKS];  /* the playhead drawn on each track, -1 none */
static int8_t c_hpos;             /* the step bar.beat and the beat lights show, -1 stopped, -2 not drawn */
static uint8_t c_up[SL_NTRACKS], c_len[SL_NTRACKS];   /* the tile of a step with a note, and the length, drawn */
static uint8_t c_fill[DIAL_N];    /* the lit part of each dial, NONE: not drawn */
static int16_t c_val[DIAL_N];
static const char *help_msg, *status_msg;
static uint8_t help_t;

/* ---- numbers ---- */

/* v in decimal into b (at least 7 bytes); returns the start */
static char *int_str(char *b, int16_t v)
{
    uint8_t i = 6;
    uint16_t u = v < 0 ? (uint16_t)0 - (uint16_t)v : (uint16_t)v;

    b[6] = 0;
    do {
        b[--i] = (char)(CH_0 + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        b[--i] = CH_MINUS;
    return b + i;
}

/* label then v, at (x, y) */
static void labelled(uint8_t x, uint8_t y, const char *label, int16_t v)
{
    char b[7];

    scr_text(x, y, label, PAL_G3);
    scr_text(x + 4, y, int_str(b, v), PAL_G3);
}

static int16_t clamp(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* A level 0..127 as SLOOP shows it, 0..100 */
static int16_t pct(int16_t level)
{
    return (int16_t)((uint16_t)clamp(level, 0, 127) * 100 / 127);
}

/* ---- the dials ----
 * A 270-degree ring as on the FM-1 (inventory W6), in 6 x 3 cells (48 x 24 pixels). The pixels of the 80-column
 * mode are twice as tall as wide, so the geometry is in units of half a pixel across and a quarter of a pixel
 * down: pixel (x, y) has its centre at X = 2 x - 47, Y = 4 y - 46, and a circle there is round on the screen.
 * The ring runs from the bottom left (lit first) round the top to the bottom right. Where a pixel lies along it
 * is a pseudo-angle 0..192 (the diamond angle, which grows with the angle, scaled to 64 per quarter turn), so no
 * trigonometry is needed. ring_init works it out once for every ring pixel and sorts them by it: the lit part is
 * then a run of ring_off, and a change of value recolours only the pixels between the old and the new fill.
 * The pointer stops short of the ring, so it is erased (its bytes remembered in ptr_off) without touching it. */
#define R_OUT2   (40 * 40)        /* the ring: radius 40 (10 pixels down, 20 across) */
#define R_IN2    (28 * 28)        /* to 28 */
#define R_PTR    24               /* the pointer: from the hub to this radius */
#define ARC      192              /* the pseudo-angle of the far end */
#define RING_MAX 255              /* 8-bit counts (the ring has 242 pixels) */
#define PTR_MAX  40

static uint16_t ring_off[RING_MAX];   /* by pseudo-angle: the byte in the 16 tile definitions of a dial, bit 15 */
static uint8_t ring_pos[RING_MAX];    /* set for the low nibble (the right pixel); and the pseudo-angle */
static uint8_t ring_at[ARC + 2];      /* the first pixel at pseudo-angle p or more */
static uint8_t ring_n;
static uint16_t ptr_off[DIAL_N][PTR_MAX];   /* the bytes of the pointer drawn on each dial */
static uint8_t ptr_n[DIAL_N];

/* The tile of each of the 6 x 3 cells, from TL_DIAL(k): the two at the bottom middle stay empty (the gap of the
 * ring is there), so a dial takes 16 tiles. */
static const uint8_t DIAL_SLOT[18] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, NONE, NONE, 14, 15 };

/* The byte offset of pixel (x, y) in the tile definitions of a dial, bit 15 for the low nibble, or 0xFFFF */
static uint16_t dial_off(uint8_t x, uint8_t y)
{
    uint8_t s = DIAL_SLOT[(y >> 3) * 6 + (x >> 3)];

    if (s == NONE)
        return 0xFFFF;
    return (uint16_t)(s * 32 + (y & 7) * 4 + ((x & 7) >> 1)) | ((x & 1) ? 0x8000 : 0);
}

/* The pseudo-angle of (X, Y) along the ring, 0 at its start; above ARC is the gap at the bottom */
static uint8_t ring_angle(int16_t X, int16_t Y)
{
    int16_t ax = X < 0 ? -X : X, ay = Y < 0 ? -Y : Y, s = ax + ay;
    uint8_t d;

    /* the diamond angle with y up, 64 per quarter, 0 to the right, counter-clockwise */
    if (Y <= 0)
        d = X >= 0 ? (uint8_t)(64 * ay / s) : (uint8_t)(64 + 64 * ax / s);
    else
        d = X < 0 ? (uint8_t)(128 + 64 * ay / s) : (uint8_t)(192 + 64 * ax / s);
    return (uint8_t)(160 - d);    /* the start (down left) is 160; the ring runs clockwise */
}

/* Once: the ring pixels, sorted by pseudo-angle (an insertion sort, as each one is found) */
static void ring_init(void)
{
    uint8_t x, y, a, i, p;
    int16_t X, Y, r2;
    uint16_t off;

    ring_n = 0;
    for (y = 0; y < 24; y++)
        for (x = 0; x < 48; x++) {
            X = 2 * (int16_t)x - 47;
            Y = 4 * (int16_t)y - 46;
            r2 = X * X + Y * Y;
            off = dial_off(x, y);
            if (r2 < R_IN2 || r2 > R_OUT2 || off == 0xFFFF || ring_n >= RING_MAX)
                continue;
            a = ring_angle(X, Y);
            if (a > ARC)
                continue;
            for (i = ring_n; i && ring_pos[i - 1] > a; i--) {
                ring_off[i] = ring_off[i - 1];
                ring_pos[i] = ring_pos[i - 1];
            }
            ring_off[i] = off;
            ring_pos[i] = a;
            ring_n++;
        }
    for (p = 0, i = 0; p <= ARC + 1; p++) {
        while (i < ring_n && ring_pos[i] < p)
            i++;
        ring_at[p] = i;
    }
}

/* Ring pixels i0..i1 - 1 of the dial at d in colour c */
static void ring_paint(uint8_t *d, uint8_t i0, uint8_t i1, uint8_t c)
{
    const uint16_t *o = ring_off + i0;
    uint8_t n = (uint8_t)(i1 - i0), *p, hi = (uint8_t)(c << 4);
    uint16_t off;

    if (i1 <= i0)
        return;
    for (; n; n--) {
        off = *o++;
        p = d + (off & 0x7FFF);
        *p = (off & 0x8000) ? (uint8_t)((*p & 0xF0) | c) : (uint8_t)((*p & 0x0F) | hi);
    }
}

/* Dial k with fill 0..ARC + 1 of its ring lit (ART_FULL, the rest ART_DIM), a white pointer and hub. The first
 * time (c_fill NONE) the whole dial; then only the ring pixels between the old and the new fill, and the pointer. */
static void dial_art(uint8_t k, uint8_t fill)
{
    uint8_t *d = scr_tiledef((uint8_t)TL_DIAL(k));
    uint8_t old = c_fill[k], f, x, y, t, tmax, i, n;   /* old: the fill on the screen, NONE at first */
    int16_t dx, dy;
    uint16_t sx, sy, off, last, m;

    if (fill > ARC + 1)
        fill = (uint8_t)(ARC + 1);
    if (old == NONE) {
        memset(d, 0, 16 * 32);
        ring_paint(d, 0, ring_at[fill], ART_FULL);
        ring_paint(d, ring_at[fill], ring_n, ART_DIM);
        ptr_n[k] = 0;
    } else if (fill > old) {
        ring_paint(d, ring_at[old], ring_at[fill], ART_FULL);
    } else {
        ring_paint(d, ring_at[fill], ring_at[old], ART_DIM);
    }
    for (i = 0; i < ptr_n[k]; i++)
        d[ptr_off[k][i]] = 0;
    /* the pointer: from the centre along the direction of the value (the inverse of ring_angle). Its direction
     * (dx, dy) is in 64ths of a unit; a step moves 2 dx / 256 of a pixel across and dy / 256 down. It goes on for
     * tmax steps, the largest t with t^2 (dx^2 + dy^2) <= (64 R_PTR)^2. */
    t = (uint8_t)(160 - (fill > ARC ? ARC : fill));
    f = t & 63;
    switch (t >> 6) {
    case 0:  dx = 64 - f; dy = -(int16_t)f; break;
    case 1:  dx = -(int16_t)f; dy = -(int16_t)(64 - f); break;
    case 2:  dx = -(int16_t)(64 - f); dy = f; break;
    default: dx = f; dy = 64 - f; break;
    }
    m = (uint16_t)(dx * dx + dy * dy);                     /* 2048 .. 4096 */
    m = (uint16_t)((uint32_t)(64 * R_PTR) * (64 * R_PTR) / m);   /* tmax^2 at most: 576 .. 1152 */
    for (tmax = 0; (uint16_t)(tmax + 1) * (uint8_t)(tmax + 1) <= m; tmax++)
        ;
    sx = 24 * 256;
    sy = 12 * 256;
    n = 0;
    last = 0xFFFF;
    for (t = 0; t <= tmax && n < PTR_MAX; t++, sx += (uint16_t)(2 * dx), sy += (uint16_t)dy) {
        off = dial_off((uint8_t)(sx >> 8) & 0xFE, (uint8_t)(sy >> 8));   /* two pixels across: as thick as one down */
        if (off == 0xFFFF || off == last)
            continue;
        last = off;
        off &= 0x7FFF;
        d[off] = (uint8_t)(ART_WHITE << 4 | ART_WHITE);
        ptr_off[k][n++] = off;
    }
    ptr_n[k] = n;
    /* the hub, 8 pixels across and 4 down round the centre (24, 12) */
    for (y = 10; y < 14; y++)
        for (x = (y == 10 || y == 13) ? 22 : 20; x < ((y == 10 || y == 13) ? 26 : 28); x += 2)
            d[dial_off(x, y) & 0x7FFF] = (uint8_t)(ART_WHITE << 4 | ART_WHITE);
}

/* The dial tiles of dial k on the screen, in its track colour */
static void dial_place(uint8_t k)
{
    uint8_t i, s;

    for (i = 0; i < 18; i++) {
        s = DIAL_SLOT[i];
        if (s == NONE)
            scr_put(LY_DIAL_X(k) + i % 6, LY_DIAL_Y + i / 6, CH_SPACE, PAL_WHITE);
        else
            scr_tile(LY_DIAL_X(k) + i % 6, LY_DIAL_Y + i / 6, (uint8_t)(TL_DIAL(k) + s), PAL_T(k));
    }
}

/* s centred on the left edge of column x */
static void centred(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    scr_text(x - (uint8_t)(strlen(s) >> 1), y, s, pal);
}

/* The silent tracks: muted, level 0, or another track soloed (SLOOP trk_silent and its level check) */
static uint8_t silent(const sl_view_t *v, uint8_t k)
{
    const sl_track_t *t = &v->trk[k];

    return (t->flags & SLS_TF_MUTE) || t->level <= 0 || (v->solo && !((v->solo >> k) & 1));
}

/* The four dials, each drawn again when its value changed (SLOOP te_dials and studio_tracks_draw) */
static void draw_dials(const sl_view_t *v)
{
    const sl_track_t *t = &v->trk[v->sel & 3];
    uint8_t k, fill, n;
    int16_t val;
    char b[8], *s;

    for (k = 0; k < DIAL_N; k++) {
        switch (k) {
        case DIAL_SWING:
            val = clamp(v->swing, 0, 100);
            fill = (uint8_t)((uint16_t)val * (ARC + 1) / 100);
            break;
        case DIAL_LEVEL:
            val = (t->flags & SLS_TF_MUTE) ? 0 : clamp(t->level, 0, 127);
            fill = (uint8_t)((uint16_t)val * (ARC + 1) / 127);
            val = pct(val);
            break;
        case DIAL_STEPS:
            val = clamp(t->slen, 1, 64);
            fill = (uint8_t)((uint16_t)(val - 1) * (ARC + 1) / 63);
            break;
        default:
            val = clamp(t->pan, -64, 63);
            fill = (uint8_t)((uint16_t)(val + 64) * (ARC + 1) / 127);
            break;
        }
        if (fill != c_fill[k]) {
            dial_art(k, fill);                   /* from c_fill, the fill on the screen */
            c_fill[k] = fill;
        }
        if (val != c_val[k]) {
            c_val[k] = val;
            s = int_str(b, val);
            if (k == DIAL_SWING) {
                n = (uint8_t)strlen(s);
                s[n] = CH_PCT;
                s[n + 1] = 0;
            }
            scr_fill(LY_DIAL_CX(k) - 4, LY_DVALUE_Y, 8, 1, CH_SPACE, PAL_WHITE);
            centred(LY_DIAL_CX(k), LY_DVALUE_Y, s, PAL_G4);
        }
    }
}

/* The white frame round dial k (on), or the rule and blanks again (off) */
static void draw_frame(uint8_t k, uint8_t on)
{
    uint8_t x0 = LY_FRAME_X0(k), x1 = LY_FRAME_X1(k), x, y;

    for (x = x0; x <= x1; x++) {
        scr_tile(x, LY_DRULE_Y, on ? (x == x0 ? TL_FRAME_RTL : x == x1 ? TL_FRAME_RTR : TL_FRAME_RT) : TL_RULE,
                 PAL_WHITE);
        if (on)
            scr_tile(x, LY_FRAME_Y1, x == x0 ? TL_FRAME_BL : x == x1 ? TL_FRAME_BR : TL_FRAME_B, PAL_WHITE);
        else
            scr_put(x, LY_FRAME_Y1, CH_SPACE, PAL_WHITE);
    }
    for (y = LY_DIAL_Y; y < LY_FRAME_Y1; y++) {
        if (on) {
            scr_tile(x0, y, TL_FRAME_L, PAL_WHITE);
            scr_tile(x1, y, TL_FRAME_R, PAL_WHITE);
        } else {
            scr_put(x0, y, CH_SPACE, PAL_WHITE);
            scr_put(x1, y, CH_SPACE, PAL_WHITE);
        }
    }
}

/* ---- the header ---- */

static void draw_bpm(int16_t bpm)
{
    char b[7], *s = int_str(b, clamp(bpm, 0, 999));
    uint8_t i, x;

    for (i = 0; s[i]; i++) {
        x = LY_BPM_X + 2 * i;
        scr_glyph_big((uint8_t)(TL_BIG + 4 * i), (uint8_t)s[i], ART_INK, ART_BG);
        scr_tile(x, LY_BPM_Y, (uint8_t)(TL_BIG + 4 * i), PAL_G4);
        scr_tile(x + 1, LY_BPM_Y, (uint8_t)(TL_BIG + 4 * i + 1), PAL_G4);
        scr_tile(x, LY_BPM_Y + 1, (uint8_t)(TL_BIG + 4 * i + 2), PAL_G4);
        scr_tile(x + 1, LY_BPM_Y + 1, (uint8_t)(TL_BIG + 4 * i + 3), PAL_G4);
    }
    scr_fill(LY_BPM_X + 2 * i, LY_BPM_Y, LY_BPM_W - 2 * i, 2, CH_SPACE, PAL_WHITE);
}

/* The transport, 24 x 16 pixels: a white triangle when playing, a G3 square when stopped (inventory W5). Each
 * span starts on an even pixel, so it is written a byte (two pixels) at a time. */
static void draw_transport(uint8_t playing)
{
    uint8_t x, y, w, r, c = playing ? (uint8_t)(ART_WHITE << 4 | ART_WHITE) : (uint8_t)(ART_G3 << 4 | ART_G3);
    uint8_t *row;

    memset(scr_tiledef(TL_PLAY), 0, 6 * 32);
    for (y = 1; y < 15; y++) {
        if (playing) {
            r = y - 1;
            w = (uint8_t)(2 + 3 * (r < 7 ? r : 13 - r)) & 0xFE;   /* 2 .. 20 pixels, the tip in the middle */
        } else {
            w = (y >= 2 && y <= 13) ? 20 : 0;
        }
        row = scr_tiledef((uint8_t)(TL_PLAY + (y >> 3) * LY_TRANSPORT_W)) + (y & 7) * 4;
        for (x = 2; x < 2 + w; x += 2)
            row[(x >> 3) * 32 + ((x & 7) >> 1)] = c;
    }
    for (y = 0; y < LY_TRANSPORT_H; y++)
        for (x = 0; x < LY_TRANSPORT_W; x++)
            scr_tile(LY_TRANSPORT_X + x, LY_TRANSPORT_Y + y, (uint8_t)(TL_PLAY + y * LY_TRANSPORT_W + x), PAL_WHITE);
}

/* bar.beat of the selected track and the beat lights: pos -1 when stopped */
static void draw_barbeat(int8_t pos)
{
    char b[7], *s;
    uint8_t k, beat = pos < 0 ? NONE : (uint8_t)((pos >> 2) & 3);

    scr_fill(LY_BARBEAT_X, LY_BARBEAT_Y, LY_BARBEAT_W, 1, CH_SPACE, PAL_WHITE);
    if (pos < 0) {
        scr_text(LY_BARBEAT_X, LY_BARBEAT_Y, "LOOP", PAL_G3);
    } else {
        s = int_str(b, (int16_t)(pos >> 4) + 1);
        scr_text(LY_BARBEAT_X, LY_BARBEAT_Y, s, PAL_WHITE);
        k = LY_BARBEAT_X + (uint8_t)strlen(s);
        scr_put(k, LY_BARBEAT_Y, CH_DOT, PAL_WHITE);
        scr_put(k + 1, LY_BARBEAT_Y, (uint8_t)(CH_1 + beat), PAL_WHITE);
    }
    for (k = 0; k < 4; k++)
        scr_tile(LY_BEAT_X + LY_BEAT_DX * k, LY_BEAT_Y,
                 k != beat ? TL_LIGHT_OFF : k ? TL_LIGHT_WHITE : TL_LIGHT_RED, PAL_WHITE);
}

static void draw_head(const sl_view_t *v)
{
    uint8_t play = v->flags & SLS_F_PLAYING;

    if (v->bpm != c_bpm) {
        c_bpm = v->bpm;
        draw_bpm(v->bpm);
    }
    if (play != c_play) {
        c_play = play;
        draw_transport(play);
    }
    if (v->click != c_click) {
        c_click = v->click;
        if (v->click)
            scr_text(LY_CLICK_X, LY_CLICK_Y, "CLICK", PAL_G3);
        else
            scr_fill(LY_CLICK_X, LY_CLICK_Y, 5, 1, CH_SPACE, PAL_WHITE);
    }
    if (v->solo)
        scr_text(LY_SOLO_X, LY_SOLO_Y, "SOLO", PAL_WHITE);
    else
        scr_fill(LY_SOLO_X, LY_SOLO_Y, 4, 1, CH_SPACE, PAL_WHITE);
}

/* ---- the track rows ---- */

static const char *sound_name(uint8_t k, const sl_track_t *t)
{
    if (k == SLC_DRUMS)
        return t->sound < SL_NKITS ? sl_kit_name[t->sound] : "?";
    return t->sound < SLB_N ? slb_name[t->sound] : "?";
}

/* The tile, the names, LVL / PAN / LEN, the badge and the level bar of track k */
static void draw_track(const sl_view_t *v, uint8_t k)
{
    const sl_track_t *t = &v->trk[k];
    const char *s = sound_name(k, t);
    uint8_t y = LY_TRK_Y(k), on = k == v->sel, mute = silent(v, k), x, n, i;
    int16_t px;

    if (on) {
        scr_fill(LY_TILE_X, y, LY_TILE_W, LY_TRK_H, CH_SPACE, PAL_INV_T(k));
        scr_put(LY_NUM_X, y + LY_NUM_DY, (uint8_t)(CH_1 + k), PAL_INV_T(k));
    } else {
        for (i = 0; i < LY_TILE_W * LY_TRK_H; i++)
            scr_tile(LY_TILE_X + (i & 3), y + (i >> 2), (uint8_t)(TL_SOLID + ART_DIM), PAL_T(k));
        scr_tile(LY_NUM_X, y + LY_NUM_DY, (uint8_t)(TL_NUM_DIM + k), PAL_T(k));
    }
    scr_fill(LY_NAME_X, y, SCR_W - LY_NAME_X, 1, CH_SPACE, PAL_WHITE);
    scr_text(LY_NAME_X, y, s, on ? PAL_WHITE : PAL_G4);
    x = LY_NAME_X + 1 + (uint8_t)strlen(s);
    if (k == SLC_DRUMS)
        scr_text(x, y, "DRUMS", on ? PAL_T(k) : PAL_G3);
    else if (t->engine < SL_NENGINES)
        scr_text(x, y, sl_engine_name[t->engine], on ? PAL_T(k) : PAL_G3);
    labelled(LY_LVL_X, y, "LVL", pct(t->level));
    labelled(LY_PAN_X, y, "PAN", t->pan);
    labelled(LY_LEN_X, y, "LEN", t->slen);
    if ((v->solo >> k) & 1) {
        scr_fill(LY_BADGE_X, y, LY_BADGE_W, 1, CH_SPACE, PAL_INV_WHITE);   /* black on white (inventory 2.1) */
        scr_text(LY_BADGE_X + 1, y, "SOLO", PAL_INV_WHITE);
    } else if (mute)
        scr_text(LY_BADGE_X + 1, y, "MUTE", PAL_G3);
    /* the level bar: 40 pixels, filled to the level in the track colour (selected) or G3; empty when silent */
    px = mute ? 0 : (int16_t)((uint16_t)clamp(t->level, 0, 127) * 40 / 127);
    for (i = 0; i < LY_LBAR_W; i++) {
        n = (uint8_t)clamp(px - 8 * i, 0, 8);
        scr_tile(LY_LBAR_X + i, y + LY_LBAR_DY,
                 n == 0 ? TL_BAR_OFF : n == 8 ? (on ? TL_BAR_ON : TL_BAR_G3) :
                 (uint8_t)(on ? TL_BAR_P(n) : TL_BAR_G3_P(n)), PAL_T(k));
    }
}

/* The tile of a step with a note on track k (the upper part) */
static uint8_t step_tile(const sl_view_t *v, uint8_t k)
{
    if (silent(v, k) || (k == SLC_DRUMS && k != v->sel))
        return TL_STEP_G3;
    return k == v->sel ? TL_STEP_ON : TL_STEP_MID;
}

/* The 64 steps of track k, in two rows; blank beyond the length. With look_only (a track field changed, not
 * the steps), only if the tile or the length differ from what is drawn. */
static void draw_steps(const sl_view_t *v, uint8_t k, uint8_t look_only)
{
    const sl_track_t *t = &v->trk[k];
    uint8_t y = LY_TRK_Y(k) + LY_STEP_DY, j, x, len = (uint8_t)clamp(t->slen, 0, 64), pal = PAL_T(k);
    uint8_t up = step_tile(v, k), lo, bits = 0;

    if (look_only && up == c_up[k] && len == c_len[k])
        return;
    c_up[k] = up;
    c_len[k] = len;
    lo = up == TL_STEP_G3 ? TL_STEP_G3_LO : up == TL_STEP_ON ? TL_STEP_ON_LO : TL_STEP_MID_LO;
    x = LY_STEP_X(0);
    for (j = 0; j < 64; j++, x++, bits >>= 1) {
        if ((j & 15) == 0 && j)
            x++;                                     /* the gap between the groups */
        if ((j & 7) == 0)
            bits = t->occ[j >> 3];
        if (j >= len) {
            scr_put(x, y, CH_SPACE, PAL_WHITE);
            scr_put(x, y + 1, CH_SPACE, PAL_WHITE);
        } else if (bits & 1) {
            scr_tile(x, y, up, pal);
            scr_tile(x, y + 1, lo, pal);
        } else {
            scr_tile(x, y, TL_STEP_OFF, pal);
            scr_tile(x, y + 1, TL_STEP_OFF_LO, pal);
        }
    }
}

/* The playheads that moved, and bar.beat with the beat lights when the step of the selected track moved */
static void draw_playheads(const sl_view_t *v)
{
    uint8_t k, y;
    int8_t p;

    for (k = 0; k < SL_NTRACKS; k++) {
        p = v->trk[k].pos;
        if (p >= 64)
            p = -1;
        if (p == c_pos[k])
            continue;
        y = LY_TRK_Y(k) + LY_PLAYHEAD_DY;
        if (c_pos[k] >= 0)
            scr_put(LY_STEP_X(c_pos[k]), y, CH_SPACE, PAL_WHITE);
        if (p >= 0)
            scr_tile(LY_STEP_X(p), y, TL_PLAYHEAD, PAL_WHITE);
        c_pos[k] = p;
    }
    p = v->sel < SL_NTRACKS ? c_pos[v->sel] : -1;
    if (p != c_hpos) {
        c_hpos = p;
        draw_barbeat(p);
    }
}

/* ---- the key-help line ---- */

static void draw_help(void)
{
    scr_fill(0, LY_HELP_Y, SCR_W, 1, CH_SPACE, PAL_HELP);
    if (help_t)
        scr_text(1, LY_HELP_Y, help_msg, PAL_MSG);
    else if (status_msg)
        scr_text(1, LY_HELP_Y, status_msg, PAL_MSG);
    else
        scr_text(1, LY_HELP_Y, HELP, PAL_HELP);
}

void tracks_help(const char *msg)
{
    help_msg = msg;
    help_t = msg ? TRACKS_HELP_FRAMES : 0;
    draw_help();
}

void tracks_status(const char *msg)
{
    status_msg = msg;
    draw_help();
}

/* ---- the whole screen ---- */

/* The tiles that never change, and the ring layout */
static void init_tiles(void)
{
    uint8_t k;

    for (k = 0; k < SL_NTRACKS; k++)
        scr_glyph_art((uint8_t)(TL_NUM_DIM + k), (uint8_t)(CH_1 + k), ART_FULL, ART_DIM);
    for (k = 0; k < 3; k++)
        scr_glyph_art((uint8_t)(TL_SECT_DIM + k), (uint8_t)(CH_B + k), ART_BLACK, ART_DIM);
    ring_init();
    c_init = 1;
}

/* What needs no state: the labels, the rules, the section badges, the dial labels, the key-help line */
static void draw_static(void)
{
    uint8_t k, x;

    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_text(LY_BPM_UNIT_X, LY_BPM_UNIT_Y, "BPM", PAL_G3);
    scr_text(LY_SONG_X, LY_SONG_Y, "SONG", PAL_G3);
    /* the sections: A is the one playing (milestone 2 has no song), B..D on their DIM boxes */
    scr_put(LY_SECT_X, LY_SECT_Y, CH_SPACE, PAL_INV_T(0));
    scr_put(LY_SECT_X + 1, LY_SECT_Y, CH_A, PAL_INV_T(0));
    for (k = 1; k < 4; k++) {
        scr_tile(LY_SECT_X + LY_SECT_DX * k, LY_SECT_Y, (uint8_t)(TL_SOLID + ART_DIM), PAL_T(k));
        scr_tile(LY_SECT_X + LY_SECT_DX * k + 1, LY_SECT_Y, (uint8_t)(TL_SECT_DIM + k - 1), PAL_T(k));
    }
    scr_text(LY_TITLE_X, LY_TITLE_Y, "TRACKS", PAL_G3);
    for (x = 0; x < SCR_W; x++) {
        scr_tile(x, LY_RULE_Y, TL_RULE, PAL_WHITE);
        scr_tile(x, LY_DRULE_Y, TL_RULE, PAL_WHITE);
    }
    for (k = 0; k < DIAL_N; k++) {
        dial_place(k);
        centred(LY_DIAL_CX(k), LY_DLABEL_Y, DIAL_NAME[k], PAL_G3);
    }
    draw_help();
}

void tracks_draw(const sl_view_t *v, const dials_t *d, uint16_t diff, uint8_t full)
{
    uint8_t k;

    if (full) {
        if (!c_init)
            init_tiles();
        draw_static();
        c_sel = c_solo = c_play = c_click = c_dsel = NONE;
        c_bpm = -1;
        c_hpos = -2;
        memset(c_pos, 0xFF, sizeof c_pos);   /* -1: no playhead on the clear screen */
        memset(c_fill, NONE, sizeof c_fill);
        memset(c_up, NONE, sizeof c_up);
        for (k = 0; k < DIAL_N; k++)
            c_val[k] = -999;
        diff = SLD_ALL;
    }
    if (help_t && !--help_t)
        draw_help();
    if (d->sel != c_dsel) {
        if (c_dsel < DIAL_N)
            draw_frame(c_dsel, 0);
        c_dsel = d->sel & (DIAL_N - 1);
        draw_frame(c_dsel, 1);
    }
    if (!v || !diff)
        return;
    if (diff & SLD_HEAD) {
        if (v->sel != c_sel || v->solo != c_solo) {   /* the colours and the badges of every row */
            c_sel = v->sel;
            c_solo = v->solo;
            diff |= SLD_POS;
            for (k = 0; k < SL_NTRACKS; k++)
                diff |= SLD_TRK(k);                  /* the steps follow if their tile changed */
        }
        draw_head(v);
    }
    for (k = 0; k < SL_NTRACKS; k++) {
        if (diff & SLD_TRK(k))
            draw_track(v, k);
        if (diff & (SLD_TRK(k) | SLD_STEPS(k)))      /* the length and the mute are track fields */
            draw_steps(v, k, !(diff & SLD_STEPS(k)));
    }
    if (diff & SLD_POS)
        draw_playheads(v);
    if (diff & (SLD_HEAD | SLD_TRK(v->sel & 3)))
        draw_dials(v);
}
