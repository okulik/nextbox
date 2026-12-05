# SLOOP on the Next: the memory map and the screen

This document records what the tilemap spike decided (`firmware/sloop/next/tilespike.c`, plan 2 task 13). It was
checked on the KS3 on 2026-12-05 (core 3.03.03, AlpineNext, pushed with `make run-next APP=tilespike`). The Z80 app
(`firmware/sloop/next/`) follows it, and `scr.c` implements the screen part.

## Decision: candidate (a), everything for the screen in bank 5

**The tilemap and the tile definitions both live in bank 5, and the mailbox moves to MMU slot 1.**

- Candidate (a) worked the first time it ran on the KS3, so candidate (b) was not tried. Candidate (b) would put
  the definitions in bank 7 through the bank 7 bit of NR 0x6E/0x6F.
- Why (a):
  - The CPU sees all of bank 5 at 0x4000-0x7FFF where the NEX loader maps it (slots 2 and 3), so the app draws
    without paging anything.
  - Bank 5 is in the FPGA block RAM (BRAM), which the tilemap reads from.
  - Bank 7 stays free.
- (b) is still the fallback if bank 5 runs out. Only page 14 (the first 8 KB of bank 7) is in BRAM, which is
  exactly the size of the definitions (256 tiles of 32 bytes).
- The platform change: `MB_SLOT` and `MB` in `platform/next/common/mailbox.h` can be overridden with `#ifndef`, and
  `mb_open` maps the page through `MB_SLOT`. The default is unchanged: slot 3, 0x6000.
  - With the default, the compiled `mailbox.c` is the same as before, apart from comments.
  - The platform apps spike, kbdtest and mbtest keep slot 3. After the change, spike ran with the mailbox in slot 3
    and `make smoke` passed.
  - The SLOOP app builds every file with `-DMB_SLOT=1` (`firmware/sloop/next/Makefile`).

## The map

| CPU address | MMU slot | Page | What |
| --- | --- | --- | --- |
| 0x0000-0x1FFF | 0 | ROM (0xFF) | ROM. Not called after `kbd_start`. |
| 0x2000-0x3FFF | 1 | the mailbox page (from NextZXOS) | **SLNX mailbox** (`MB` = 0x2000). It hides the upper half of the ROM. |
| 0x4000-0x53FF | 2 | 10 (bank 5) | **tilemap**: 80 x 32 cells x 2 bytes (tile, attribute) = 5,120 bytes |
| 0x5400-0x5FFF | 2 | 10 (bank 5) | **stack** (3 KB, SP starts at 0x6000) |
| 0x6000-0x7FFF | 3 | 11 (bank 5) | **tile definitions**: 256 tiles x 32 bytes (4 bits per pixel) = 8 KB |
| 0x8000-0xBFFF | 4, 5 | 4, 5 (bank 2) | app code, rodata, data, BSS (z88dk ORG 0x8000) |
| 0xC000-0xFDFC | 6, 7 | 0, 1 (bank 0) | app, continued |
| 0xFDFD-0xFF00 | 7 | 1 (bank 0) | IM2 jump (0xFDFD) and vector table (0xFE00-0xFF00), written by `kbd_start` |
| 0xFF01-0xFFFF | 7 | 1 (bank 0) | 255 bytes, free |

NR values the spike leaves set, read back from the Pi:

- MMU 0x50-0x57: `FF DD 0A 0B 04 05 00 01`. 0xDD (221) is the mailbox page, so NR 0x7F = 0xDD.
- NR 0x6B = 0xC0: tilemap on, 80 x 32, attributes, the first tilemap palette, 4-bit tiles, 256 tiles.
- NR 0x6C = 0x00.
- NR 0x6E = 0x00: the tilemap at bank 5 + 0x0000.
- NR 0x6F = 0x20: the definitions at bank 5 + 0x2000.
- NR 0x68 = 0x90: bit 7 (the ULA off) and bit 4 (from `kbd_start`).
- NR 0x4C = 0x0F: transparent index 15.
- NR 0x4A = 0x00: black fallback.
- NR 0x43 = 0x30.
- NR 0x2F/0x30/0x31 = 0: no scroll.
- The tilemap clip window is reset to full (0, 159, 0, 255).
- NR 0x07 = 0x03: 28 MHz.
- The interrupt registers are those of `kbd_start`: NR 0xC0 = 0x0C, NR 0xC4 = 0x80, NR 0xC5 = 0x01, I = 0xFE.
  CTC 0 runs at 1,003 ticks/s.

## The ULA and the ROM

- **The ULA must be off** (NR 0x68 bit 7). Its pixel memory, 0x4000-0x57FF, is now the tilemap, and its
  attributes, 0x5800-0x5AFF, are in the stack area.
- The ULA interrupt was already off (`kbd_start`), and the tilemap covers the whole 320 x 256 display, borders
  included.
- **The ROM's system variables are gone while the app runs.**
  - 0x5B00-0x5CFF (the NextZXOS paging stubs, TSTACK and the system variables) and the BASIC area are inside the
    stack area and the tile definitions.
  - The mailbox in slot 1 also hides ROM 0x2000-0x3FFF. This is why the app builds with `-startup=31`: z88dk's
    terminal reads the ROM font at 0x3D00.
  - So no ROM or NextZXOS call is allowed after `mb_open`. That is the rule we already had ("no ROM calls after
    `kbd_start`").
  - `mb_open` with `MB_SLOT` < 2 turns interrupts off before it maps the page, so the ROM IM1 handler cannot run
    with half of the ROM hidden. `kbd_start` turns them back on in IM2.
  - The app calls `scr_init` after `kbd_start`.
- **Milestone 4 (file I/O) needs its own answer.** esxDOS or NextZXOS calls need the ROM in slots 0-1, IY =
  0x5C3A, the system variables and an IM1-compatible state. Two candidates:
  - (1) Copy 0x5B00-0x5CFF away before `scr_init`. Around each file call: switch the tilemap off, swap the copy
    back in, map ROM into slot 1, stop the CTC (`kbd_stop`), make the call, then undo all of it.
  - (2) Do the file I/O on the Pi side (SPI bulk pages) and leave NextZXOS out entirely.

## The stack

- `REGISTER_SP = 0x6000` (`#pragma output` in the app), so the stack area is 0x5400-0x5FFF.
- That is below 0xC000, as the NextZXOS IDE_BANK call in `mb_open` requires: +3DOS pages RAM 7 into
  0xC000-0xFFFF while it runs.
- Until then the area is the BASIC workspace, which nothing uses again. The few bytes `mb_open` pushes stay in
  0x5F00-0x5FFF, clear of the system variables at 0x5C00-0x5CBF.
- Measured: the spike paints 0x5400-0x5EFF after `kbd_start`. After all three screens had been drawn (keys 2, 3, 1,
  3, 2, 1), with the 1 kHz ISR and `kbd_decode` running, the paint was intact. **The stack stayed above 0x5F00,
  under 256 bytes deep.** SP is 0x5FFA in the main loop.
- **This depends on NextZXOS IDE_BANK not touching 0x5F00-0x5FFF during `mb_open`.** It held on the KS3 with
  NextZXOS as installed on 2026-12-05.
- **Fallback:** if a NextZXOS version does touch that area, go back to `REGISTER_SP = 0xBFE0`, as the platform
  apps use. The app's code, data and BSS must then end below about 0xBE00, leaving room for the stack below
  0xBFE0, so the app gets 16 KB instead of 32 KB.
- **The stack and the tilemap touch, and neither is guarded by hardware.**
  - A stack overflow runs down into the last rows of the tilemap (0x53FF and below). It is not harmless: the next
    redraw of those rows overwrites live stack frames, return addresses included, and the app crashes. Keep the
    stack shallow (measured: under 256 bytes).
  - The other way round, a cell written past row 31 would land in the stack. `scr_tile`, which every drawing call
    goes through, ignores any cell outside 80 x 32 (T14; `tests/test_scr.c` checks the same clip in `scr_host.c`).
- This leaves 0x8000-0xFDFC (32 KB less 515 bytes) to the app. A stack at the old 0xBFE0 would split that area in
  two.

## The app area and free memory

- Code, rodata, data and BSS run contiguously from 0x8000 (`tilespike.map`): `__BSS_END_tail` = 0xAEA1, so
  11,937 bytes.
  - Code: 0x80EA-0x9A4B (crt, our C, `kbd.asm`).
  - Rodata: 0x9A4C-0xAD78. It holds four 768-byte fonts (the default one and the three spike methods), 3,072
    bytes, which the app itself will not need.
- **Free for the app: 0xAEA1-0xFDFC = 20,316 bytes**, plus 255 bytes at 0xFF01-0xFFFF.
- The app itself (`nextbox-sloop.map`, T14 skeleton): `__BSS_END_tail` = 0xA6BD, so 9,917 bytes, and **0xA6BD-0xFDFC =
  22,336 bytes free**.
- After T15 (the key map, the dials, `keys.c` and `dials.c`): `__BSS_END_tail` = 0xAE5F, so 11,871 bytes, and
  **0xAE5F-0xFDFC = 20,382 bytes free**. `keys.c` is about 900 bytes (code, its tables and the 40-byte drum
  keymap), `dials.c` about 430.
  - `sloop_ids.h` has static tables, and z88dk keeps a copy in every file that includes it, even unused. A file
    defines `SL_IDS_NO_NAMES` (the engine and kit names) or `SL_IDS_NO_LANES` (`sl_lane_note`) before the include
    to leave out what it does not use.
- After T16 (the TRACKS screen, `tracks.c`): `__BSS_END_tail` = 0xD2DA, so 21,210 bytes, and **0xD2DA-0xFDFC =
  11,042 bytes free** (with the T16 fix round: the SOLO badge and the `scr_glyphs` bound).
  - `tracks.c` is about 6.9 KB of code, 2.7 KB of rodata and 1.3 KB of BSS. The rodata is mostly the name tables of
    `sloop_bank.h` and `sloop_ids.h`, which moved there from `main.c` (about 2.4 KB). The BSS is the dial ring
    layout (ring pixels sorted by angle, 765 bytes), the pointer bytes of each dial (320) and the screen copies.
  - `scr.c` grew by about 200 bytes (the direct-write `scr_fill` / `scr_text`, the glyph tiles).
  - `sloop_bank.h` still brings `slb_kind`, `slb_engine` and `slb_kind_name` (about 400 bytes) that TRACKS does not
    use; PRESETS (T17) will. A guard like the `SL_IDS_*` ones would drop them from a file that does not need them.
- After T17 (the page-card screen, `cards.c`, and `names.c`): `__BSS_END_tail` = 0xE2C0, so 25,280 bytes, and
  **0xE2C0-0xFDFC = 6,972 bytes free**.
  - `cards.c` is about 3.7 KB of code (GLOBAL, PRESETS, the status bar and the footer) and 160 bytes of rodata.
  - The name tables moved from `tracks.c` to `names.c` (2.4 KB of rodata, with accessor functions), so they are
    still in one translation unit; `cards.c` reaches them through `names.h`.
  - `sloop_bank.h` now has guards like `sloop_ids.h`: `SLB_NO_TABLES` (only `SLB_N` and `SLB_KINDS`) and
    `SLB_NO_ENGINE` (no `slb_engine`, 153 bytes; the app gets the engine from the state). `names.c` defines
    `SLB_NO_ENGINE`; the Pi engine includes it whole.
  - Savings not taken yet: `ring_pos` (255 bytes) could be temporary, `ptr_off` (320) recomputed from the fill,
    the uint32 divide in `dial_art` avoided, and data moved to bank 7.
- After T18 (the Kempston mouse, `mouse.c`): `__BSS_END_tail` = 0xE8A1, so 26,785 bytes, and **0xE8A1-0xFDFC =
  5,467 bytes free**. No saving above was needed.
  - `mouse.c` is about 1,065 bytes of code, 16 bytes of rodata (the arrow) and 17 bytes of BSS (a static copy of
    `mouse_t`: sdcc reaches a static struct in far fewer bytes than one through a pointer, which halved
    `mouse_move` from about 700 bytes); `main.c` grew by about 400 bytes (`app_mouse`, the hover, click, drag and
    wheel rules) and `cards.c` by `cards_frame`.
- After the O2 fixes (T19): `__BSS_END_tail` = 0xED6B, so 28,011 bytes, and **0xED6B-0xFDFC = 4,241 bytes free**.
  No saving above was needed.
  - The key auto-repeat (`keys_hold`, `keys_repeat` in `keys.c`, the repeat in `main.c` `keys`): 431 bytes, so
    0xEA50 and 5,036 bytes free after it.
  - The GLOBAL card at 4 x and 2 x (`big4`, `big2`, the quadrant and 2 x tiles in `def_tiles`, the centred
    `draw_val`): 795 bytes. sdcc makes `draw_val` alone about 490 bytes.

## The mouse pointer: a hardware sprite (T18)

- **The pointer is hardware sprite 0, not a tile.** Sprite patterns live in the FPGA sprite RAM, uploaded through
  port 0x5B, so the pointer costs no bank 5 space and no Z80 memory beyond the upload code and a 16-byte arrow
  (8 x 8, white with a black edge so it shows on the white frames too, in the top-left of the 16 x 16 pattern 0,
  8 bits per pixel, the rest transparent). Moving it is 5 port writes a frame, with no tilemap cell to save and
  restore. Bank 5 tiles 252..255 stay free.
- `mouse_init` (after `scr_init`) writes:
  - pattern 0, then the attributes of all 128 sprites with the visible bit clear (NextZXOS leaves NR 0x15 = 0x01,
    sprites on, so any stale attribute would otherwise show);
  - sprite palette 0 entries 0x00 black and 0xFF white (NR 0x43 = 0x20, then back to 0x30 as `scr.c` leaves it);
  - NR 0x4B = 0xE3, the sprite transparent index;
  - the sprite clip window (NR 0x1C bit 1, then NR 0x19 four times) to 0, 255, 0, 255;
  - **NR 0x15 = 0x03**: sprites visible, sprites over the border, layer order S L U, so sprites are over the
    tilemap (the tilemap is drawn with the ULA layer). Bit 5 is clear: no sprite clipping in over-border mode. The
    tilemap set-up of `scr.c` is not touched.
  - Read back from the Pi on the KS3 after the push: NR 0x15 0x03, NR 0x4B 0xE3, NR 0x6B 0xC0, NR 0x68 0x90.
- Sprite coordinates are the 320 x 256 of the tilemap, the border included, so the pointer x, y (`mouse_t`) is the
  sprite position and a cell is 4 x 8 sprite pixels.
- **When the pointer shows.** The brief rule, "the ports read 0xFF and do not change for 2 s: not plugged in", is
  kept, but the KS3 does not read 0xFF without a mouse: after a soft reset its ports read X 0x00, Y 0x00, buttons
  0x0F, and they do not change (checked 2026-12-05, NR 0x06 = 0xAC, NR 0x0A = 0x31). So the pointer is hidden
  from the start and shows from the first read that differs from the one before; 2 s of 0xFF hide it again.
- **The NEX holds banks 2 and 0 since T16** (the app passes 0xC000). It must stay below 0xFDFD (the IM2 jump).
  `mb_open` takes no data pointer above 0xC000: `FWID` is at 0xB86D, and `pg_banks` (BSS above 0xC000) is only
  touched between the NextZXOS calls, not while +3DOS has RAM 7 paged in at 0xC000. Checked on the KS3: `nxdev push`
  loads "banks 2,0" and the app attaches.
- **Bank 5**:
  - The tilemap and the definitions are fixed.
  - Tiles 0..95 are the glyphs and 96..162 the art of `scr.c` (`TL_*`, 67 tiles). Tiles 163..251 are the TRACKS
    screen own (`tracks.c`): the track numbers on their DIM boxes (4), the section letters B..D (3), the transport
    (6), the BPM digits (12) and the four dials (16 each). **Tiles 252..255 are free.** Another screen may define
    163..255 its own way (`scr_tiledef`); TRACKS defines all of its own again on each full draw (T17).
  - The page-card screen (`cards.c`, T17) defines, on each full draw, 163..170 (the card box: the white frame
    tiles in G3), 171 (the vertical rule, G1) and 172..173 (the status bar transport). Since the O2 fix it also
    defines 174..189, the 16 quadrant tiles of the 4 x values: at 4 x each 8 x 8 cell covers 2 x 2 pixels of the
    8 x 8 glyph, so one tile per 2 x 2 pattern draws any 4 x text, in ink 1 on 0, coloured by the text style. And
    190..249: the 15 characters of the labels and the units at 2 x (`BIG2`, 4 tiles each, `scr_glyph_big`). The
    tile cost no longer depends on the values. 250..255 are free while it shows.
  - The spike puts its EVEN and ODD fonts in tiles 139..254 (`ALT_BASE`, fixed at 139), over the newer art tiles;
    its screens draw only tiles up to 138. Two `#error` checks in `tilespike.c` keep the fonts after that art and
    below tile 256.
  - `scr_glyphs` never defines a tile past 255 (`SCR_GLYPHS_FIT` cuts n): tile 256 would be 0x8000, slot 2, the
    code of the app. (In T16 the spike fonts followed `TL_COUNT` and 23 tiles went to 0x8000-0x82DF.)
  - The stack has about 2.8 KB to spare.
- More memory: 8 KB pages from NextZXOS through `mb_open`'s allocator (`pages.h` rules), before `kbd_start`. Bank
  7 is free.

## The screen: text styles and art indices (`scr.h`)

- 80 x 32 cells, each a tile and an attribute. The attribute holds a 4-bit palette offset in bits 7..4; the mirror
  and rotate bits are not used yet.
- In 4-bit mode each palette offset has its own 16 colours.
- **Each offset is one text style.** Index 0 is its background and index 1 its ink.
  - The glyph tiles (0..95 = ASCII 32..127) draw ink 1 on 0, so inverse text is just another style.
  - The milestone-2 table (`SCR_STYLES_M2`, loaded by `scr_init`):

    | Offset | Name | Ink on background |
    | --- | --- | --- |
    | 0 | `PAL_WHITE` | white on black |
    | 1-4 | `PAL_T1..PAL_T4` | track full colour on black |
    | 5 | `PAL_G3` | G3 on black |
    | 6 | `PAL_G4` | G4 on black |
    | 7 | `PAL_RED` | red on black |
    | 8-11 | `PAL_INV_T1..PAL_INV_T4` | black on the track full colour |
    | 12 | `PAL_INV_WHITE` | black on white |
    | 13 | `PAL_REC` | white on red |
    | 14 | `PAL_HELP` | G3 on G1 |
    | 15 | `PAL_MSG` | white on G1 (spare, for messages) |

- **Art indices 2..15 mean the same in every style** (`ART_*`):
  - 2 black, 3 white, 4 red, 5 G1, 6 G2, 7 G3, 8 G4;
  - 9, 10, 11: the style's ramp. That is FULL, MID (two thirds) and DIM (one third) of its track for offsets 1-4
    and 8-11, and white, G4 and G2 in the others. So `TL_STEP_ON` drawn in `PAL_T2` is green;
  - 12-14 spare (black);
  - 15 the tilemap transparent index (NR 0x4C), which art never uses.
- **The style table is per screen.** `scr_styles(table)` loads 16 styles: all 256 entries of the first tilemap
  palette, through NR 0x40/0x44, 9 bits each. A later screen that needs other combinations loads its own table,
  for example white or a track colour on that track's DIM box, as the TRACKS track tile has it (inventory around
  lines 323 and 387).
- Colours are the inventory 1.3 values as RGB333, round(c x 7 / 255) per channel. The palette read back from the
  KS3 matches the table.
  - The rounding is coarse at the dark end: G1 (26,26,30) becomes (1,1,1), that is 36,36,36, and G2 becomes
    (1,1,2).
- The art tiles (`TL_*`):
  - BLOCK, HALF_LOW, PLAYHEAD, the eight quarter-ring positions and RING_OFF, the white FRAME corners and edges,
    RULE, LIGHT_RED/OFF/WHITE, and SOLID + i (index i over the whole cell).
  - Steps (T16): a step cell is 6 x 11 pixels over two rows, `TL_STEP_ON/MID/OFF/G3` above and `TL_STEP_*_LO` below.
    G3 is drawn in `ART_G3`, so it is G3 in any style (the drum track, a silent track).
  - Level bars (T16): BAR_ON (`ART_FULL`), BAR_G3, BAR_OFF, and `TL_BAR_P(n)` / `TL_BAR_G3_P(n)` filled n pixels of
    8, so a 5-cell bar shows 40 steps.
  - The frame top on a rule row (T16): `TL_FRAME_RTL/RT/RTR` turn the rule white over the selected dial.
- **Dials (T16).** A 270-degree ring drawn into 16 tiles per dial (6 x 3 cells but the two at the bottom middle),
  round on the screen: the geometry works in half pixels across and quarter pixels down. Each ring pixel gets a
  pseudo-angle once (the diamond angle, no trigonometry), sorted, so a value change recolours only the pixels
  between the old and the new value. The pointer stops at the inner edge and its bytes are remembered, so moving it
  never touches the ring. The single-tile quarter rings of T13 (`TL_RING_*`) are no longer used by the app.

## The font

- `tools/gen_nextfont.py` reduces SLOOP's Terminus Bold 8 x 16 (`ter-u16b.bdf`) to 8 x 8 by one of three
  methods:
  - `or`: each row is the OR of a row pair;
  - `even`: rows 0, 2, 4, ...;
  - `odd`: rows 1, 3, 5, ....
- It writes `$(GEN)/sloop_font8.h` (`sl_font8[96][8]`, ASCII 32..127) for `FONT_METHOD`, which defaults to `or`.
  It also writes the three methods under their own names for the spike.
- **The method: OR (owner O1, 2026-12-05).** The owner compared the three on the TV (tilespike screen 1) and chose
  OR. `FONT_METHOD` defaults to `or` in `module.mk`. At the same checkpoint the owner confirmed that the whole
  80 x 32 screen fits with nothing cut off, and that the colours of screens 2 and 3 look right.

## Open items

- **TRACKS (done in T16, without a per-screen style table).** The track number of an unselected track is a glyph
  tile drawn in `ART_FULL` on `ART_DIM` (`scr_glyph_art`); the level bars of unselected tracks use `TL_BAR_G3`;
  the dials are drawn (above). The tilespike screen 2 is not updated: it draws the redefined step and bar tiles
  in its old cells.
- **File I/O (milestone 4).** See "The ULA and the ROM" above.
