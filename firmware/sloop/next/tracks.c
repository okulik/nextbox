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
#include "names.h"
#include "shared.h"
#include "screens.h"
#include "files.h"                 /* files_title, files_cnr: the name and the corner */
#include "../proto/sloop_cmd.h"

/* The screen bank (screens.h SB_TRACKS): code and rodata; the data and BSS stay resident */
#ifdef __SDCC
#pragma codeseg BANK_24
#pragma constseg BANK_24
#endif

/* The tiles of this screen (TL_COUNT and up). The transport and the section letters come first: the REC screens
 * (rec.c) draw them too, and pool the tiles from TRK_POOL0 up (tracks.h). */
#define TL_PLAY      163          /* 3 x 2: the transport */
#define TL_SECT_DIM  169          /* + k: the letter of section k (A + k) in black on ART_DIM, its badge dim */
#define TL_NUM_DIM   TRK_POOL0    /* + k: the number of track k in ART_FULL on ART_DIM (a track not selected) */
#define TL_BIG       177          /* + 4 i: the BPM digit i, 2 x 2 */
#define TL_DIAL(k)   (189 + 16 * (k))   /* 16 per dial: its 6 x 3 cells but the two at the bottom middle */
#define TL_RECDISC   253          /* 2: the red disc while recording; 255 is free */

#define CH_DOT    46
#define CH_PCT    37
#define NONE      0xFF

static const char HELP[] = "SPACE PLAY  S+1..4 TRACK  , . SOUND  ; \" TEMPO  ARROWS DIALS  1 0 OCTAVE";
static const char *const DIAL_NAME[DIAL_N] = { "SWING", "LEVEL", "STEPS", "PAN" };

/* What is on the screen */
static uint8_t c_init;            /* the dial ring is laid out */
static uint8_t c_sel, c_solo, c_play, c_click, c_dsel;
static int16_t c_bpm;
static int8_t c_pos[SL_NTRACKS];  /* the playhead drawn on each track, -1 none */
static int8_t c_hpos;             /* the step bar.beat and the beat lights show, -1 stopped, -2 not drawn */
static uint8_t c_up[SL_NTRACKS], c_len[SL_NTRACKS];   /* the tile of a step with a note, and the length, drawn */
static uint8_t c_fill[DIAL_N];    /* the lit part of each dial, NONE: not drawn */
static int16_t c_val[DIAL_N];
static uint8_t c_rec;             /* the recording track marked, NONE */
static const char *help_msg, *status_msg, *help_dflt;
static uint8_t help_t, shown;     /* shown: this bank draws the key-help line (TRACKS or REC), until tracks_leave */

/* ---- numbers ---- */

/* label then v, at (x, y) */
static void labelled(uint8_t x, uint8_t y, const char *label, int16_t v)
{
    char b[7];

    scr_text(x, y, label, PAL_G3);
    scr_text(x + 4, y, sh_int(b, v), PAL_G3);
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

/* Cell (x, y) of a ring round (cx, cy) pixels, radii ri..ro pixels across, in colour c, into the 32 bytes of d.
 * The geometry is in half pixels across and quarter pixels down, as the dial (below), so the ring is round on
 * the screen. Cells away from the ring are empty (the sums stay in 16 bits). The disc of the REC mark; rec.c
 * draws its discs a row of pixels at a time instead (ring), to the same pixels. */
static void ring_cell(uint8_t *d, uint8_t x, uint8_t y, int16_t cx, int16_t cy, uint8_t ro, uint8_t ri, uint8_t c)
{
    uint8_t px, py;
    int16_t X, Y;
    uint16_t r2, o2 = (uint16_t)(4 * ro * ro), i2 = (uint16_t)(4 * ri * ri);

    memset(d, 0, 32);
    for (py = 0; py < 8; py++) {
        Y = (int16_t)(4 * ((int16_t)(y * 8 + py) - cy) + 2);
        if (Y > 180 || Y < -180)
            continue;
        for (px = 0; px < 8; px++) {
            X = (int16_t)(2 * ((int16_t)(x * 8 + px) - cx) + 1);
            if (X > 180 || X < -180)
                continue;
            r2 = (uint16_t)(X * X) + (uint16_t)(Y * Y);
            if (r2 <= o2 && r2 >= i2)
                d[py * 4 + (px >> 1)] |= (px & 1) ? c : (uint8_t)(c << 4);
        }
    }
}

/* ---- the dials ----
 * A 270-degree ring as on the FM-1 (inventory W6), in 6 x 3 cells (48 x 24 pixels). The pixels of the 80-column
 * mode are twice as tall as wide, so the geometry is in units of half a pixel across and a quarter of a pixel
 * down: pixel (x, y) has its centre at X = 2 x - 47, Y = 4 y - 46, and a circle there is round on the screen.
 * The ring runs from the bottom left (lit first) round the top to the bottom right. Where a pixel lies along it
 * is a pseudo-angle 0..192 (the diamond angle, which grows with the angle, scaled to 64 per quarter turn), so no
 * trigonometry is needed. ring_init works it out once for every ring pixel and sorts them by it: the lit part is
 * then a run of ring_off, and a change of value recolours only the pixels between the old and the new fill.
 * The pointer stops short of the ring, so it is erased without touching it: drawn again in black from the old
 * fill, which gives the same bytes (plan 4 T9: no table of its bytes, 324 resident bytes back). */
#define R_OUT2   (40 * 40)        /* the ring: radius 40 (10 pixels down, 20 across) */
#define R_IN2    (28 * 28)        /* to 28 */
#define R_PTR    24               /* the pointer: from the hub to this radius */
#define ARC      192              /* the pseudo-angle of the far end */
#define RING_MAX 255              /* 8-bit counts (the ring has 242 pixels) */

static uint16_t ring_off[RING_MAX];   /* by pseudo-angle: the byte in the 16 tile definitions of a dial, bit 15
                                       * set for the low nibble (the right pixel) */
#ifdef __SDCC
extern uint8_t ring_at[ARC + 2];      /* the first pixel at pseudo-angle p or more: in bank 24 (tracks_ram.asm) */
#define TRACKS_RAM 194                /* the bytes of tracks_ram.asm: sizeof ring_at, checked here */
typedef char ring_fits[sizeof ring_at == TRACKS_RAM ? 1 : -1];
#else
static uint8_t ring_at[ARC + 2];
#endif
static uint8_t ring_n;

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

/* Once: the ring pixels, sorted by pseudo-angle (an insertion sort, as each one is found). The pseudo-angles are
 * needed only here, so they go into the tile definitions of dial 0 for the while (plan 4 T9: 255 resident bytes
 * back): tracks_prep calls this before any dial shows (main, after scr_init), and the first dial_art of each
 * dial clears all of its definitions. */
static void ring_init(void)
{
    uint8_t x, y, a, i, p, *ring_pos = scr_tiledef((uint8_t)TL_DIAL(0));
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

/* The pointer of a dial at fill, into its definitions d in the byte c (both pixels): from the centre along the
 * direction of the value (the inverse of ring_angle). Its direction (dx, dy) is in 64ths of a unit; a step moves
 * 2 dx / 256 of a pixel across and dy / 256 down. It goes on for tmax steps, the largest t with
 * t^2 (dx^2 + dy^2) <= (64 R_PTR)^2: 34 at most. The same fill gives the same bytes, so c 0 erases it. */
static void dial_ptr(uint8_t *d, uint8_t fill, uint8_t c)
{
    uint8_t f, t, tmax;
    int16_t dx, dy;
    uint16_t sx, sy, off, last, m;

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
    last = 0xFFFF;
    for (t = 0; t <= tmax; t++, sx += (uint16_t)(2 * dx), sy += (uint16_t)dy) {
        off = dial_off((uint8_t)(sx >> 8) & 0xFE, (uint8_t)(sy >> 8));   /* two pixels across: as thick as one down */
        if (off == 0xFFFF || off == last)
            continue;
        last = off;
        d[off & 0x7FFF] = c;
    }
}

/* Dial k with fill 0..ARC + 1 of its ring lit (ART_FULL, the rest ART_DIM), a white pointer and hub. The first
 * time (c_fill NONE) the whole dial; then only the ring pixels between the old and the new fill, and the pointer. */
static void dial_art(uint8_t k, uint8_t fill)
{
    uint8_t *d = scr_tiledef((uint8_t)TL_DIAL(k));
    uint8_t old = c_fill[k], x, y;   /* old: the fill on the screen, NONE at first */

    if (fill > ARC + 1)
        fill = (uint8_t)(ARC + 1);
    if (old == NONE) {
        memset(d, 0, 16 * 32);
        ring_paint(d, 0, ring_at[fill], ART_FULL);
        ring_paint(d, ring_at[fill], ring_n, ART_DIM);
    } else {
        if (fill > old)
            ring_paint(d, ring_at[old], ring_at[fill], ART_FULL);
        else
            ring_paint(d, ring_at[fill], ring_at[old], ART_DIM);
        dial_ptr(d, old, 0);                     /* the old pointer away */
    }
    dial_ptr(d, fill, (uint8_t)(ART_WHITE << 4 | ART_WHITE));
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
void trk_centred(uint8_t x, uint8_t y, const char *s, uint8_t pal)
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
            if (c_fill[k] == NONE)
                dial_place(k);                   /* the tiles go on the screen once their art is drawn */
            c_fill[k] = fill;
        }
        if (val != c_val[k]) {
            c_val[k] = val;
            s = sh_int(b, val);
            if (k == DIAL_SWING) {
                n = (uint8_t)strlen(s);
                s[n] = CH_PCT;
                s[n + 1] = 0;
            }
            scr_fill(LY_DIAL_CX(k) - 4, LY_DVALUE_Y, 8, 1, CH_SPACE, PAL_WHITE);
            trk_centred(LY_DIAL_CX(k), LY_DVALUE_Y, s, PAL_G4);
        }
    }
}

/* The white frame round dial k (on), or the rule and blanks again (off) */
void trk_frame(uint8_t k, uint8_t on)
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

/* s in large characters of 2 x 2 cells at (x, y) (rows y and y + 1), drawn in the tiles from tile on (4 per
 * character, defined here) in text style pal, then blank to w cells (it was sh_big of the shared page, back here
 * since TRACKS is its only user: plan 3 task 12) */
static void big(uint8_t x, uint8_t y, const char *s, uint8_t w, uint8_t tile, uint8_t pal)
{
    for (; *s && w >= 2; s++, x += 2, w -= 2, tile += 4) {
        scr_glyph_big(tile, (uint8_t)*s, ART_INK, ART_BG);
        scr_tile(x, y, tile, pal);
        scr_tile(x + 1, y, (uint8_t)(tile + 1), pal);
        scr_tile(x, y + 1, (uint8_t)(tile + 2), pal);
        scr_tile(x + 1, y + 1, (uint8_t)(tile + 3), pal);
    }
    scr_fill(x, y, w, 2, CH_SPACE, PAL_WHITE);
}

static void draw_bpm(int16_t bpm)
{
    char b[7];

    big(LY_BPM_X, LY_BPM_Y, sh_int(b, clamp(bpm, 0, 999)), LY_BPM_W, TL_BIG, PAL_G4);
}

/* The transport, 24 x 16 pixels: a white triangle when playing, a G3 square when stopped (inventory W5). Each
 * span starts on an even pixel, so it is written a byte (two pixels) at a time. */
void trk_transport(uint8_t playing)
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
void trk_barbeat(int8_t pos)
{
    char b[7], *s;
    uint8_t k, beat = pos < 0 ? NONE : (uint8_t)((pos >> 2) & 3);

    scr_fill(LY_BARBEAT_X, LY_BARBEAT_Y, LY_BARBEAT_W, 1, CH_SPACE, PAL_WHITE);
    if (pos < 0) {
        scr_text(LY_BARBEAT_X, LY_BARBEAT_Y, "LOOP", PAL_G3);
    } else {
        s = sh_int(b, (int16_t)(pos >> 4) + 1);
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
        trk_transport(play);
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

/* The tile, the names, LVL / PAN / LEN, the badge and the level bar of track k */
static void draw_track(const sl_view_t *v, uint8_t k)
{
    const sl_track_t *t = &v->trk[k];
    const char *s = nm_sound(k, t->sound), *e = nm_engine(t->engine);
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
    else if (e)
        scr_text(x, y, e, on ? PAL_T(k) : PAL_G3);
    labelled(LY_LVL_X, y, "LVL", pct(t->level));
    labelled(LY_PAN_X, y, "PAN", t->pan);
    labelled(LY_LEN_X, y, "LEN", t->slen);
    if (k == c_rec) {                                                      /* white on red (tracks.html) */
        scr_fill(LY_BADGE_X, y, LY_BADGE_W, 1, CH_SPACE, PAL_REC);
        scr_text(LY_BADGE_X + 2, y, "REC", PAL_REC);
    } else if ((v->solo >> k) & 1) {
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
        trk_barbeat(p);
    }
}

/* ---- the key-help line ---- */

static void draw_help(void)
{
    if (!shown)
        return;
    scr_fill(0, LY_HELP_Y, SCR_W, 1, CH_SPACE, PAL_HELP);
    if (help_t)
        scr_text(1, LY_HELP_Y, help_msg, PAL_MSG);
    else if (status_msg)
        scr_text(1, LY_HELP_Y, status_msg, PAL_MSG);
    else
        scr_text(1, LY_HELP_Y, help_dflt, PAL_HELP);
}

void trk_help_on(const char *dflt)
{
    help_dflt = dflt;
    shown = 1;
    draw_help();
}

void trk_help_tick(void)
{
    if (help_t && !--help_t)
        draw_help();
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

void tracks_leave(void)
{
    shown = 0;
    help_t = 0;
}

/* ---- the whole screen ---- */

/* The section badges: the one playing lit (a space and its letter in black on the track colour), the others on
 * their DIM boxes. Lit: the song entry playing while the order runs, else the live section; none with no state or
 * none live. For rec.c too. A badge is one diff call of two cells; the pair is static and v comes in HL, so
 * the function needs no frame (bank 24 has the fewest bytes). */
void trk_head_sect(const sl_view_t *v) __z88dk_fastcall
{
    static uint8_t t[2];
    uint8_t k, lit = NONE, p;

    if (v) {
        lit = (uint8_t)v->sec_live;           /* -1 (none) is no k */
        if ((v->song & SLS_G_SONGRUN) && v->song_pos < 16)
            lit = v->song_e[v->song_pos][0] & 3;
    }
    for (k = 0; k < 4; k++) {
        t[0] = (uint8_t)(TL_SOLID + ART_DIM);
        t[1] = (uint8_t)(TL_SECT_DIM + k);
        p = PAL_T(k);
        if (k == lit) {
            t[0] = 0;
            t[1] = (uint8_t)(CH_A - CH_SPACE + k);
            p = PAL_INV_T(k);
        }
        scr_tiles_diff((uint8_t)(LY_SECT_X + LY_SECT_DX * k), LY_SECT_Y, t, 2, p);
    }
}

/* The header parts that need no state, on the cleared screen: BPM, SONG, the section badges (their letters
 * defined again, none lit), the rule under the header. For rec.c too. */
void trk_head_static(void)
{
    uint8_t k;

    for (k = 0; k < 4; k++)
        scr_glyph_art((uint8_t)(TL_SECT_DIM + k), (uint8_t)(CH_A + k), ART_BLACK, ART_DIM);
    scr_text(LY_BPM_UNIT_X, LY_BPM_UNIT_Y, "BPM", PAL_G3);
    scr_text(LY_SONG_X, LY_SONG_Y, "SONG", PAL_G3);
    trk_head_sect(0);
    scr_tfill(0, LY_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
}

/* What needs no state: the labels, the rules, the section badges, the dial labels, the key-help line; and the
 * tiles of this screen that never change (another screen may have used them). The dial cells stay blank: their
 * tiles may still hold what another screen defined there (the cards), so draw_dials places them only once it
 * has drawn the rings, which needs a state (the debris of Plan 2, carried). */
static void draw_static(void)
{
    uint8_t k;

    for (k = 0; k < SL_NTRACKS; k++)
        scr_glyph_art((uint8_t)(TL_NUM_DIM + k), (uint8_t)(CH_1 + k), ART_FULL, ART_DIM);
    for (k = 0; k < 2; k++)                      /* the recording disc, 7 pixels round the left edge of its 2nd cell */
        ring_cell(scr_tiledef((uint8_t)(TL_RECDISC + k)), (uint8_t)(LY_RECDISC_X + k), LY_REC_Y,
                  8 * (LY_RECDISC_X + 1), 8 * LY_REC_Y + 4, 7, 0, ART_RED);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    trk_head_static();
    scr_text(LY_TITLE_X, LY_TITLE_Y, "TRACKS", PAL_G3);
    scr_tfill(0, LY_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    for (k = 0; k < DIAL_N; k++)
        trk_centred(LY_DIAL_CX(k), LY_DLABEL_Y, DIAL_NAME[k], PAL_G3);
    trk_help_on(HELP);
}

/* REC and the disc in the header while track r records (NONE: not recording) */
static void draw_recmark(uint8_t r)
{
    if (r == NONE) {
        scr_fill(LY_REC_X, LY_REC_Y, LY_RECDISC_X + 2 - LY_REC_X, 1, CH_SPACE, PAL_WHITE);
    } else {
        scr_text(LY_REC_X, LY_REC_Y, "REC", PAL_RED);
        scr_tile(LY_RECDISC_X, LY_REC_Y, TL_RECDISC, PAL_WHITE);
        scr_tile(LY_RECDISC_X + 1, LY_REC_Y, (uint8_t)(TL_RECDISC + 1), PAL_WHITE);
    }
}

/* The song name under SONG after the unsaved dot, and the corner left of the title (files.h, resident): each frame,
 * scr_tiles_diff writes only the cells that changed */
static void draw_file(const sl_view_t *v)
{
    uint8_t b[LY_FNAME_W], i, c;

    b[0] = v && SL_UNSAVED(v) ? TL_LIGHT_WHITE : 0;
    b[1] = 0;
    for (i = 2; i < LY_FNAME_W; i++) {
        c = (uint8_t)files_title[i - 2];
        b[i] = c > CH_SPACE && c < 128 ? (uint8_t)(c - CH_SPACE) : 0;   /* the glyph of c is tile c - 32 */
    }
    scr_tiles_diff(LY_FNAME_X, LY_FNAME_Y, b, LY_FNAME_W, PAL_G4);
    scr_tiles_diff(LY_CNR_X, LY_CNR_Y, (const uint8_t *)files_cnr, sizeof files_cnr, PAL_WHITE);
}

void tracks_prep(void)
{
    if (!c_init) {
        ring_init();
        c_init = 1;
    }
}

void tracks_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t k;

    if (full) {
        draw_static();
        tracks_prep();                           /* main did it already (tracks.h) */
        c_sel = c_solo = c_play = c_click = c_dsel = c_rec = NONE;
        c_bpm = -1;
        c_hpos = -2;
        memset(c_pos, 0xFF, sizeof c_pos);   /* -1: no playhead on the clear screen */
        memset(c_fill, NONE, sizeof c_fill);
        memset(c_up, NONE, sizeof c_up);
        for (k = 0; k < DIAL_N; k++)
            c_val[k] = -999;
        diff = SLD_ALL;
    }
    trk_help_tick();
    draw_file(v);
    if (app_dials.sel != c_dsel) {
        if (c_dsel < DIAL_N)
            trk_frame(c_dsel, 0);
        c_dsel = app_dials.sel & (DIAL_N - 1);
        trk_frame(c_dsel, 1);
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
    if (diff & SLD_REC) {
        k = (v->rec & SLS_R_REC) ? (uint8_t)(v->rec_trk & 3) : NONE;
        if (k != c_rec) {                        /* the header mark, and the badges of every row */
            c_rec = k;
            draw_recmark(k);
            diff |= SLD_TRK(0) | SLD_TRK(1) | SLD_TRK(2) | SLD_TRK(3);
        }
    }
    for (k = 0; k < SL_NTRACKS; k++) {
        if (diff & SLD_TRK(k))
            draw_track(v, k);
        if (diff & (SLD_TRK(k) | SLD_STEPS(k)))      /* the length and the mute are track fields */
            draw_steps(v, k, !(diff & SLD_STEPS(k)));
    }
    if (diff & SLD_POS)
        draw_playheads(v);
    if (diff & SLD_SONG)
        trk_head_sect(v);
    if (diff & (SLD_HEAD | SLD_TRK(v->sel & 3)))
        draw_dials(v);
}

/* ---- its row of screen_tab (screens.h) ---- */

uint8_t tracks_tab_key(act_t a, uint8_t rep)
{
    (void)a;
    (void)rep;
    return 0;
}
