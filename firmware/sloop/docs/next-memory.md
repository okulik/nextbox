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

The SLOOP app since plan 3 task 10 (banked screens, below):

| CPU address | MMU slot | Page | What |
| --- | --- | --- | --- |
| 0x0000-0x0FFF | 0 | 56 (bank 28, lower half) | **shared page**, code and rodata (`PAGE_56`, org 0x0000): `names.c`, `shared.c`. Mapped by `shared_map` after `kbd_start`; the ROM before. |
| 0x1000-0x1FFF | 0 | 56 | the four **pattern copies**, 1,024 bytes each (`shared.h` `PAT(k)`) |
| 0x2000-0x3FFF | 1 | the mailbox page (from NextZXOS) | **SLNX mailbox** (`MB` = 0x2000). It hides the upper half of the ROM. |
| 0x4000-0x53FF | 2 | 10 (bank 5) | **tilemap**: 80 x 32 cells x 2 bytes (tile, attribute) = 5,120 bytes |
| 0x5400-0x547F | 2 | 10 (bank 5) | **the launch block** `LV` (`launch.h` `lv_t`, plan 6 task 6): what bank 35 shows and bank 36 draws |
| 0x5480-0x560F | 2 | 10 (bank 5) | **`nbb`**, the state of the launch (`nbboot.h`, 400 bytes; `launch.c`: `nbb` is the `nbb_t` at `NBB_ADDR`) |
| 0x5610-0x5FFF | 2 | 10 (bank 5) | **stack** (SP starts at 0x6000), with the IM2 jump at 0x5757 and the IM2 vector table at 0x5800-0x5900 inside it |
| 0x6000-0x7FFF | 3 | 11 (bank 5) | **tile definitions**: 256 tiles x 32 bytes (4 bits per pixel) = 8 KB |
| 0x8000-0xBEFF | 4, 5 | 4, 5 (bank 2) | **resident**: app code, rodata, data, BSS (z88dk ORG 0x8000); the build fails past 0xBF00 |
| 0xBF00-0xBFFF | 5 | 5 (bank 2) | 256 bytes of margin |
| 0xC000-0xFFFF | 6, 7 | 2 n, 2 n + 1 (bank n) | **screen window**: the bank of the screen being called, n = 24..27 and 29..36 (`screens.h`) |

Before task 10 (plan 2) slots 6 and 7 held bank 0, the app continued there up to 0xFDFC, and the IM2 jump and
table were at 0xFDFD and 0xFE00-0xFF00; slot 0 kept the ROM.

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

The SLOOP app differs from the spike since plan 3 task 10: NR 0x50 = 56 (the shared page), NR 0x56/0x57 = the
screen bank (48/49 on TRACKS, 50/51 on the page cards), and I = 0x58.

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
- **File I/O (milestone 4): esxDOS calls work from the running app with only ROM 3 in slots 0 and 1.**
  This is the one exception to "no ROM call after `mb_open`", and it goes only through `esx_call`
  (`platform/next/common/esx.{asm,h}`). Plan 4 task 1 settled it with the `filespike` app on the KS3
  (2026-12-09, pushed with `make run-next APP=filespike`, nextboxd attached, read back with `make filecheck`).
  - **What a call needs.** `esx_call` sets FILE BUSY, turns interrupts off, masks the CTC interrupt (NR 0xC5 = 0),
    selects ROM 3 (NR 0x8E = 0x03, see below), maps the ROM into slots 0 and 1 (NR 0x50 = NR 0x51 = 0xFF), does
    `RST 0x08` with the function code after it, then restores NR 0x8E, maps the app's pages back (`esx_mmu0`,
    `esx_mmu1`), restores NR 0xC5 and interrupts, and clears FILE BUSY. The pointer argument goes in IX, not HL
    (HL is only for dot commands). `esx_call` is 193 bytes of code and 14 of data and BSS.
  - **What it does not need.** The candidate (1) of the design (swapping the system variables 0x5B00-0x5CFF back
    in, IY = 0x5C3A, stopping the CTC, the tilemap off) is not needed, and the tilemap stays on.
    - In the normal `filespike` build that area was simply left as NextZXOS left it (the stack stays above
      0x5F00 and the IM2 table is at 0x5757-0x5900), so that build shows nothing about it.
    - **The test build `filespike-sysvars` shows it.** It fills 0x5B00-0x5CFF (the NextZXOS paging stubs, TSTACK
      and the system variables) with a pattern before the calls, and after each call checks it and fills it
      again. Every step passed, and **the area was unchanged after all 96 calls**. So esxDOS works with that area
      overwritten, and it does not write there. App data or stack in 0x5B00-0x5CFF is safe across `esx_call`.
    - The same build painted the free stack from 0x5D00 to 24 bytes below the SP of main (0x5FDD). The lowest
      byte written there was 0x5FB8, about 72 bytes under 0x6000, for the app, its ISR and esxDOS together. So a
      call adds almost nothing to the stack depth.
  - **ROM 3 must be the ROM selected, so `esx_call` selects it.** The DivMMC entry point at 0x0008 maps esxDOS in
    only when the 48K BASIC ROM is there (NR 0xB8 = 0x82, NR 0xB9 = 0x00 on the KS3).
    - NR 0x8E (nextreg.txt of the core): bits 1-0 the ROM, bit 2 the paging mode (0 = normal), and on a write
      bit 3 = 0 leaves the RAM bank alone (mmu6, mmu7, ports 0x7FFD and 0xDFFD). A write acts like a paging port
      write, so it also sets mmu0 = mmu1 = 0xFF (ports.txt).
    - So `esx_call` reads NR 0x8E, writes 0x03 (normal paging, ROM 3, bank unchanged), and after the call writes
      the old value back with bit 3 clear, then maps the app pages.
    - The dev launcher leaves ROM 3 selected (NR 0x8E = 0x7B). The test build `filespike-rom0` selects ROM 0
      first (NR 0x8E = 0x78). It passed too, with NR 0x8E unchanged after every call.
  - **The spike's run** (`filecheck`, folders already there): every step ok (mkdir of `C:/NEXTBOX` and
    `C:/NEXTBOX/SPIKE`; create, 40 writes of 512 bytes, close; read back and compare, size exact; rename, list
    with long names, delete), 96 calls, the tilemap, the tile definitions and NR 0x68, 0x6B, 0x50-0x57, 0x8E unchanged
    after every call, nextboxd attached all along with no detach, and `make smoke` passed after it.
  - **The longest call measured: 77 ms**, a mkdir that made the folder (the first run, on a card without
    `C:/NEXTBOX`; 76 ms again when the spike first made `C:/NEXTBOX/SPIKE`). Otherwise: create 52 ms, rename 63 ms, unlink 22 ms, opendir 10 ms, close 8 ms, write 7 ms
    (512 bytes), read 2 ms, readdir 2 ms. Writing 20,480 bytes took 1.4 s and reading them 1.4 s, at one call per
    frame with the spike's screen check (about 19 ms) after each.
  - **The FILE BUSY timeout stays 3 s** (`MB_FBUSY_TIMEOUT_US`): the longest call is far under 1.5 s.
  - **No clock:** `M_GETDATE` returns carry on the KS3.
  - The call times come from CTC channels 1-3 counting channel 0 (kbd_ticks stops during a call).
  - The owner had not yet looked at the screen during a run when this was written (checkpoint O1). The spike
    checks the screen memory and registers after each call, so a flash during the call itself would not show
    there.

## The stack

- `REGISTER_SP = 0x6000` (`#pragma output` in the app). The stack grows down from 0x6000 through the free space to the
  IM2 table (0x5800-0x5900) and the IM2 jump (0x5757); under them, since plan 6 task 6, are `nbb` (0x5480-0x560F)
  and the launch block `LV` (0x5400-0x547F), then the tilemap (up to 0x53FF). So the room of the stack proper is
  0x5901-0x5FFF, about 1.8 KB.
- That is below 0xC000, as the NextZXOS IDE_BANK call in `mb_open` requires: +3DOS pages RAM 7 into
  0xC000-0xFFFF while it runs.
- Until then the area is the BASIC workspace, which nothing uses again. The few bytes `mb_open` pushes stay in
  0x5F00-0x5FFF, clear of the system variables at 0x5C00-0x5CBF.
- Measured: the spike paints 0x5400-0x5EFF after `kbd_start`. After all three screens had been drawn (keys 2, 3, 1,
  3, 2, 1), with the 1 kHz ISR and `kbd_decode` running, the paint was intact. SP is 0x5FFA in the main loop.
- **Measured again with the SLOOP app (plan 3 T13, on the KS3): 0x5D00-0x5EFF painted, the lowest stack write was
  at 0x5EFB after STEPS, about 260 bytes deep.** NOTES, DRUMS and ERASE were not painted. The margin to the IM2
  table (which ends at 0x5900) is still about 1.5 KB (0x5900-0x5EFA, 1,531 bytes).
- **This depends on NextZXOS IDE_BANK not touching 0x5F00-0x5FFF during `mb_open`.** It held on the KS3 with
  NextZXOS as installed on 2026-12-05.
- **Fallback:** if a NextZXOS version does touch that area, go back to `REGISTER_SP = 0xBFE0`, as the platform
  apps use. The app's code, data and BSS must then end below about 0xBE00, leaving room for the stack below
  0xBFE0, so the app gets 16 KB instead of 32 KB.
- **Nothing guards the stack in hardware.**
  - A stack overflow runs first into the IM2 table (0x5800-0x5900) and the IM2 jump (0x5757): the next keyboard
    interrupt then jumps through a return address, and the app crashes. Past them it would overwrite `nbb`
    (0x5480-0x560F) and the launch block `LV` (0x5400-0x547F), then the last rows of the tilemap (0x53FF and below),
    whose next redraw would overwrite live stack frames. Keep the stack shallow (measured: about 260 bytes after
    STEPS, plan 3 T13, against about 1.8 KB to the IM2 table).
  - The other way round, a cell written past row 31 would land in the stack. `scr_tile`, which every drawing call
    goes through, ignores any cell outside 80 x 32 (T14; `tests/test_scr.c` checks the same clip in `scr_host.c`).
- This leaves 0x8000-0xBEFF resident to the app, and the screen banks in the window at 0xC000 (plan 3 task 10).
  A stack at the old 0xBFE0 would leave no margin under the window.
- The IM2 jump (0x5757) and table (0x5800-0x5900) are in this area too, since task 10: they are far below the
  measured depth (the lowest stack write was 0x5EFB, after STEPS), and the paint of the spike covered
  0x5400-0x5EFF. `nbb` and `LV` (plan 6 task 6) are under the IM2 jump; `launch.c` checks at build time that
  `NBB_ADDR + NBB_RAM` stays at or under it (`LV_END`, which must be kbd.asm's jump for `KBD_IM2_I`) and `launch.h`
  that `LV` ends at or before `NBB_ADDR`.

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

- After plan 3 task 10 (banked screens, next section): `__BSS_END_tail` = 0xB6F6, so 14,070 bytes resident, and
  **0xB6F6-0xBF00 = 2,058 bytes free** under the limit. Before it, in plan 3 after task 9, the app ran to 0xEE30.

- After plan 3 task 11 (the v3 link, state v2, the values, the DELETE hold, the layer keys): `__BSS_END_tail` =
  0xB96D, so **1,427 bytes free** under the limit, and the shared page ends at 0x0FB9, **71 bytes free**.
  - `model.c` (`sl_decode`, `sl_diff`) moved to bank 27 (`SB_MODEL` = `SB_DRUMS`, 2,277 bytes): the version 2 decode
    and diff made it 2.3 KB, and only `main.c` `read_state` calls it, which maps the bank first. The views
    (`app_view`, its next copy, about 210 bytes each) and `st_buf` (228) stay resident.
  - `applink.c` (714 bytes) and `vals.c` (412) are in the shared page: `al_slots` runs while the bulk page is in
    slot 6, where the banks are, and every screen bank calls `vals_*`. Both work on a static copy of their struct
    (copied in and out with `ldir`), which sdcc reaches in far fewer bytes than a struct through a pointer: about
    160 bytes less for `applink.c`.
  - `hold.c` (`hold_tick`, `hold_text`, about 280 bytes) and `bulk.c` (`bk_copy`, 172) are resident: the page had no
    room left for them, and only resident code and the page call them.
  - `keys.c` grew by about 330 bytes (`keys_layer` and the layer actions), `main.c` by the undo, the DELETE hold,
    the messages and the pattern copy, less the old link code.
  - The shared page is nearly full. Room for later tasks: `vals.c` (412) can move resident, and the names of
    `names.c` (2.5 KB of rodata) are the largest item in the page.

- After plan 3 task 12 (the REC screens): `__BSS_END_tail` = 0xBA54, so **1,196 bytes free** under the limit, and
  the shared page ends at 0x0F3E, **194 bytes free**. Bank 24 holds 14,208 bytes, **2,176 free**.
  - `rec.c` (REC READY, COUNT-IN, FREE TAKE) is in bank 24 with `tracks.c`, whose header helpers it calls (`trk_*`,
    same bank): about 7 KB of code and rodata. Its variables are resident: about 30 bytes, and 84 for a checksum
    of each pool tile (below), so a full draw compares a cell with the tiles of the same checksum only.
  - The shared page went 38 bytes past 0x0FFF with the T11 review fixes (`vals_step` sends the pending sum before
    another value takes the frame; `al_view` sends `SLC_VIEW` at once). `sh_big` (214 bytes) moved back into
    `tracks.c` (`big`, static): TRACKS is its only user, and the page is for what more than one bank calls. No
    documented remedy (`vals.c` resident, the names) was needed.
  - `main.c` grew by about 150 bytes: `rec_follow` with each state, `rec_key`, ENTER as `SLC_REC`, `SLC_VIEW` at
    the switch.
  - **Tiles**: the REC screens draw their large text, discs and red frame through a pool of the tiles 172..255
    (84), each cell made once and shared by the cells that look the same (`rec.c`). The fullest REC screen
    (REC READY with START COUNT) takes 77, COUNT-IN 64, FREE TAKE 73 (with the tempo running through every
    digit it runs out, and the next frame draws in full from an empty pool). There was no room left for the dial
    rings (16 tiles each): the REC dials are their label and value, with the white frame.
- After the task 12 fix round (O1: the REC full draw took 521 ms, the heartbeat stood still past
  `MB_HB_TIMEOUT_US` and nextboxd detached): `__BSS_END_tail` = 0xBC2A, so **726 bytes free** under the limit; the
  shared page is unchanged (**194 free**). Bank 24 holds 15,910 bytes, **474 free**.
  - A REC full draw is now 1.46 to 1.59 M T-states in z88dk-ticks (the zsdcc build, z80n), 60 to 80 ms on the KS3
    by the rates of O1 (TRACKS: 2.42 M in 91 ms; the REC frame: 10.4 to 11.8 M in 521 ms). The text is looked up by
    its font bits before it is drawn, the discs a row of pixels at a time, and a row of cells is one call.
  - Resident, 470 bytes more: `scr_tiles` and `scr_tfill` (a row, a block of one tile; `scr_fill` calls
    `scr_tfill`, with an LDIR fill for a clear screen), 211 bytes of code and 45 of `memset_callee`; in `rec.c`
    the hash of the text tiles (`gh`, 128) and the high byte of their font bits (`gkh`, 84; the low byte shares
    the array of the disc checksums), the frame tiles (7).
  - Bank 24, 1,702 bytes more: `rec.c` `ring` (the discs by rows, 991 bytes, against 195 that called
    `trk_ring_cell`, now `tracks.c` `ring_cell` again, static), the text cells (`big`, `glyph`, `glyph_new`, the
    table `EXP`) and `renew`. Bank 26 is still empty, for a later move.
  - **Tiles**: a full draw takes 68 (COUNT-IN) to 77 (REC READY with START COUNT, FREE TAKE) of the 84. The
    numbers that change (the BPM, the bars and tempo of a free take) take the end of the pool; when it runs out,
    that end alone is emptied and the numbers drawn again, so a tempo change never draws in full.
- After the second task 12 fix round (O1: on REC READY, START COUNT to NOTE flickered the whole screen, as another
  text drew in full): `__BSS_END_tail` = 0xBC2E, **722 bytes free** (4 bytes: `p_lin`, `p_end`, `s0`, `sn`);
  bank 24 holds 16,226 bytes, **158 free** (316 more: `relook`, `lines`, `rehash`).
  - The pool has a third part, after the title: 25 tiles for the three lines of REC READY (START COUNT takes 25,
    NOTE 19, FREE 17), so the numbers always have 244..255 (12, a BPM of 3 digits). Another text (START, or
    MODE on an empty project) blanks the old lines and draws the new ones into that part, 0.45 to 0.50 M
    T-states; the numbers do not look up those tiles, nor the lines the numbers, so no cell on screen changes
    its tile while it is drawn again. Only another REC screen (and the switch to REC) draws in full.
  - Since the S and B of the font were drawn by hand (task 13 fix round 2), each text takes one tile more (COUNT
    26, NOTE 20, FREE 18): the lines have 26 tiles and the numbers 245..255, 11, the most any BPM of 3 digits
    takes (each shares a cell with REC READY or with itself; test_pool_fits tries all 1,000).
- After the third task 12 fix round (O1: the DELETE ring came only at 0.7 s): `__BSS_END_tail` = 0xBC3F, **705
  bytes free** (17 bytes: `hold_line`, what an event shows, moved out of `main.c` `del` so the host test covers it;
  `hold_tick` is 10 bytes smaller). The ring shows from the press and fills in solid squares (code 127).
- After the fourth task 12 fix round (O1: the bar was replaced by `TRACK n CLEARED` one square short, and read as
  late): no change in size (705 bytes free resident). The fill steps each 143 ms (`HOLD_STEP_MS`, 2000 / 14
  rounded up), so the 13th square comes at 1859 ms and the bar is full on screen for seven frames before the clear
  at 2000 ms; a 14th step (2002 ms) never comes, so `hold_tick` needs no clamp.
- After plan 3 task 13 (the SEQ layer, STEPS, `steps.c` in bank 26): `__BSS_END_tail` = 0xBDA3, **349 bytes
  free** resident (356 bytes: 248 of `main.c` code for the layer, 95 of `scr_tiles_diff` in `scr.c`, 33 of
  `steps.c` BSS; `steps.c` has its own `cat` so no library `strcat` goes resident). The shared page ends at
  0x0F9B, **101 bytes free** (92: the `pat_ok` mask of `al_slots`, the SLE_H_CLEAR tap of `al_delete`). Bank 26
  holds 8,328 bytes, **8,056 free** for the ERASE layer; bank 24 16,208 bytes, 176 free. A full draw of the layer
  (64 notes, locks, nudges, a step held, playing) is 1.47 M T-states (z88dk-ticks): 55 ms at the TRACKS rate of
  O1, 74 ms by the slowest REC rate. A pattern copy taken again is 0.55 M (the 64 tiles, each writing only the
  cells that changed: `scr_tiles_diff`), a playhead step 0.04 M, a dial value 0.14 M.
- Plan 3 task 13G (the app font is unscii-8, "The font" below): its glyphs use rows 0..6, so the REC pool texts
  take other tile counts: the title REC READY 21 (18 in OR), the lines START COUNT 23, NOTE 18, FREE 20 (26, 20,
  18), COUNT-IN 31 (32), FREE TAKE 40 (38).
  - So the 8 tiles of the red frame and the rule left the pool (fix round 1): they are tiles 102..109, the
    single-tile quarter rings (`TL_RING_*`), which no screen of the app draws since T13 (`def_art` still makes
    them at `scr_init`, for the spike; REC defines them again on each full draw, while no cell shows them). The
    pool keeps the discs, the text and the numbers: REC READY the donut 22, the title 21, the lines 23
    (`P_LINES`), the numbers 238..255 (18; a BPM takes at most 12: 145, 154, 415, 451, 514, 541); COUNT-IN the
    disc 19, the text 31, the numbers 34; FREE TAKE the disc 15, the text 40, the numbers 227..255 (29; the BPM,
    the bars and the tempo of a take take at most 25 together, as with the header 709, the take 246 and 8 bars).
    The pool never runs out on any look (tests/test_rec.c `test_pool_fits`: every BPM of the header and of the
    take, every number exact). The lines and the numbers still do not look up each other's tiles, so another
    text draws only the lines and a tempo only the numbers, as before.
  - The full draws do the same work as before (the same calls and cells, the glyphs within 1 of the OR font,
    fewer hash steps). Resident BSS is 7 bytes smaller (`fr`, the frame tiles, is gone).
- After plan 3 task 14A (the screen table, `screentab.c`): `__BSS_END_tail` = 0xBCA9, **599 bytes free** resident
  (229 more than the 370 at 107d809). `main.c` reached each screen by if/else chains on `app_screen` /
  `app_shown` in `help`, `act`, `draw`, the bank of the screen shown and the NO PI status, a branch per screen in
  each; now one resident row per screen (`screen_tab`, 11 bytes: the bank and the entries `draw`, `key`, `help`,
  `status`, `leave`), so the NOTES, DRUMS and ERASE screens of T14-T16 cost a row and their own bank code. Where a
  screen needs more than the row passes, its entry is an adapter in its own bank that reads the resident state of
  `main.c` (`cards_tab_*`, `steps_tab_*`, `rec_tab_key`, 28 to 52 bytes each); bank 24 is the fullest, so
  `tracks_draw` and `rec_draw` take the row arguments themselves and read `app_dials` / `app_vals`. Bank 24 holds
  16,174 bytes, **210 free** (34 bytes more); bank 25 4,791 (80 more), bank 26 8,495 (90 more). The shared page
  is unchanged (94 free).
- After plan 3 task 14 (NOTES and PATTERN, `notes.c` in bank 25; bank 29 since its fix round 1, below):
  `__BSS_END_tail` = 0xBD38, **456 bytes free** resident (143 fewer than after 14A: the screen row, the NOTES state in BSS, about 60 bytes, `c_rb` the empty
  roll column and `c_tr` its note rows among them; `scr_col_diff`, and `scr_tiles_diff` now in assembly, smaller
  than the C was). Bank 25 holds 16,314 bytes, **70 free**: `notes.c` is 11.5 KB (`notes_draw` 2.1 KB, `art`
  1.2 KB). Banks 24, 26, 27 and the shared page are unchanged.
  - The tiles of NOTES are 163..255 (`notes.h` `NT_*`), defined on each full draw (`art`, 0.42 M T-states).
  - The roll is drawn a column at a time: the notes of a column are those of the note chain over its step, found by
    walking back over the TIEs, so a column costs about 16 k T-states however busy the pattern is. A column goes
    out through `scr_col_diff` (resident, assembly): 15 cells down, each written only if it changed.
  - Times (z88dk-ticks, 64 steps of three notes, playing; ms at the TRACKS rate of 26.6 T-states a microsecond /
    the slowest REC rate of 19.9): the full draw 2.14 M (80 / 107 ms), with an empty copy, stopped, 1.61 M (61 /
    81 ms); scroll 0.87 M, zoom 0.93 M, the copy taken again 0.97 M (each the roll, 33 to 49 ms); a cursor move
    0.21 M (the columns of the two notes and their names), a playhead step 0.06 M (two columns and the cap), a
    sheet value 0.13 M, the frame walk 0.14 M, leaving 0.20 M, an idle frame 0.013 M.
  - Fix round 1 of task 14: `notes.c` moved to its own bank, **29** (`SB_NOTES`, pages 58, 59; bank 28 is the
    shared page), as bank 25 had 70 bytes free and GLO and PRESETS share it. Main maps it for C+S (`ACT_PAGES`:
    `notes_open` in bank 29, the other letters `cards_open` in bank 25), so no call goes from one bank to the other.
    After it: resident 0xBD4B, **437 bytes free** (19 fewer: the two branches in main); bank 25 4,791 bytes,
    11,593 free (as after 14A); bank 29 11,410 bytes, **4,974 free**.
- At plan 3 task 17 (milestone 3, df8dada, 2026-12-08), mapcheck's free bytes: **resident 242**, `PAGE_56` 94,
  `BANK_24` 210, `BANK_25` 11,593, `BANK_26` 68, `BANK_27` 5,646, `BANK_29` 4,974 (table in "Banked screens").
  DRUMS (task 15) went into bank 27 with `model.c`, ERASE (task 16) into bank 26 with `steps.c`, which has 68 bytes
  left. The resident area has 242 bytes free, so a new screen costs its row and its keys there and nothing more.
- Plan 4 task 7 grew the state buffer (`st_buf[SLS_LEN]`, `SLS_LEN` 292, state v3): **7 bytes free** resident at
  5f68689, built with the SLNX v4 mailbox (`mb_file[3]`).
- **Plan 4 task 9: the room for milestone 4.** The candidates of the plan, in its order, measured by mapcheck after
  each:
  1. **The TRACKS dial tables** (`tracks.c`): **7 -> 586 bytes free (579 back)**, and bank 24 went from 210 to 431
     free (221 bytes less code).
     - `ring_pos` (255) was only needed by `ring_init` to sort the ring pixels: it now lives for that while in the
       tile definitions of dial 0, which `ring_init` borrows. `tracks_draw` calls it after the clear of its first full
       draw, when no cell shows a dial tile, and the first `dial_art` of each dial clears all its definitions.
     - `ptr_off` (320) and `ptr_n` (4): the pointer of a dial is drawn from its fill alone, so `dial_ptr` draws the
       old one again in black (byte 0) to erase it, instead of remembering its bytes. The ring is never touched (the
       pointer stops at radius 24, the ring starts at 28), as before. tmax is 34 at most, so the old cap of 40
       bytes never applied.
  2. **Variables used by one bank only, moved into it**, as `erase.c`'s were (zsdcc has no bssseg, so the bytes are
     reserved in an assembly file of the bank section):
     - `st_buf` (292) and `next_view` (204), the state read and its decode: `model_ram.asm` (`SECTION BANK_27`,
       `model_buf`, `model_next`). `main.c` `read_state` maps bank 27 first, then `st_read` writes `model_buf`,
       `sl_decode` and `sl_diff` (bank 27) read it, and the result is copied to the resident `app_view`. Nothing
       else uses them. **586 -> 1,091 bytes free (505 back: 496 of data, 9 of code)**; bank 27 5,646 -> 5,150 free.
       `main.c` checks with a typedef that `SLS_LEN` and `sl_view_t` fit the reserved 292 and 204 bytes.
     - `ring_at` (194) of `tracks.c`: `tracks_ram.asm` (`SECTION BANK_24`). **1,091 -> 1,285 bytes free (194
       back)**; bank 24 431 -> 237 free.
  3. Rodata used by one bank only: not needed.
  - **1,285 bytes free before any milestone 4 code** (plan: at least 1,000).
- **After the rows of plan 4 task 9** (the screens, the key modes, the DELETE taps, the file job hooks):
  **660 bytes free** resident (625 more):
  - `keys.c` +285 (the text and list modes: `text_of` 117, the mode test in `keys_action` about 125, the
    character table 41). sdcc returns `act_t` through a copy, so each early return of `keys_action` is about 15
    bytes;
  - `main.c` +186 code (`app_file` about 90, `deltap`, the O branches of `act`, the key mode table `SCREEN_KL`
    and the `files_frame` call), +33 BSS (`app_fname`), +11 rodata;
  - `screentab.c` +55 (four rows of 12 bytes and a flags byte in each of the 11);
  - `files_title` 41 (a variable of `files.c`, resident as all C data); `screen_cur` (1, `screens.c`, the bank
    mapped last, which `app_file` maps back) and its store.
  - Still to come resident in milestone 4: `esx_call` (193 bytes of code and 14 of data, Plan 4 task 1),
    `files_hold` and `files_key` calls, `app_list_page`.
- At plan 4 task 9, mapcheck's free bytes: **resident 660**, `PAGE_56` 80, `BANK_24` 237, `BANK_25` 11,582,
  `BANK_26` 68, `BANK_27` 5,150, `BANK_29` 4,974, `BANK_30` 16,366, `BANK_31` 8,186 (of 8,192), `BANK_32` 8,174
  (of 8,192).

## Banked screens (plan 3 task 10)

Milestone 3 adds REC, NOTES, the steps and erase layers and DRUMS, which do not fit in 0x8000-0xFDFC. So the
screens moved out of the resident area into 16 KB banks seen through a window, and what more than one of them
needs moved to a shared page.

- **The screen window**: MMU slots 6 and 7, 0xC000-0xFFFF. Each screen group is a z88dk `BANK_n` section (org
  0xC000), placed by `#pragma codeseg BANK_n` and `#pragma constseg BANK_n` in its file (under `#ifdef __SDCC`).
  Only code and rodata move; the data and BSS of the screen files stay resident.

  The table is as mapcheck printed it at milestone 3 (df8dada, 2026-12-08; the Free column is the 16,384-byte bank
  less what the section holds):

  | Bank | Pages | `screens.h` | What | Bytes | Free |
  | --- | --- | --- | --- | --- | --- |
  | 24 | 48, 49 | `SB_TRACKS` | `tracks.c` (TRACKS) and `rec.c` (REC) | 16,174 | 210 |
  | 25 | 50, 51 | `SB_CARDS` | `cards.c` (GLO, PRESETS) | 4,791 | 11,593 |
  | 26 | 52, 53 | `SB_LAYERS` | `steps.c` (the SEQ layer, STEPS) and `erase.c` with its variables (ERASE) | 16,316 | 68 |
  | 27 | 54, 55 | `SB_DRUMS` | `drums.c` (DRUMS) and `model.c` (`SB_MODEL`) | 10,738 | 5,646 |
  | 29 | 58, 59 | `SB_NOTES` | `notes.c` (NOTES and PATTERN); bank 28 is the shared page | 11,410 | 4,974 |

  Plan 4 task 9 laid the banks out: bank 24 also holds `ring_at` of `tracks.c` (`tracks_ram.asm`), bank 27 the
  state buffers (`model_ram.asm`), and three banks are new. Banks 31 and 32 hold at most 8,192 bytes (code, rodata
  and their variables; mapcheck): MMU slot 7 is their data window (a file page for `files.c`, the list page for
  `open.c`), so only slot 6 holds them. The figures are mapcheck at the end of milestone 4, after the fixes of the
  final review (the table "Milestone 4 at its end" below has the rest; at task 9 banks 31 and 32 were still empty).

  | Bank | Pages | `screens.h` | What | Bytes | Free |
  | --- | --- | --- | --- | --- | --- |
  | 24 | 48, 49 | `SB_TRACKS` | `tracks.c` and its `ring_at`, `rec.c` | 16,300 | 84 |
  | 25 | 50, 51 | `SB_CARDS` | `cards.c` (with SAVE's pages) | 7,465 | 8,919 |
  | 26 | 52, 53 | `SB_LAYERS` | `steps.c`, `erase.c` with its variables | 16,316 | 68 |
  | 27 | 54, 55 | `SB_DRUMS` | `drums.c`, `model.c` and the state buffers | 11,783 | 4,601 |
  | 29 | 58, 59 | `SB_NOTES` | `notes.c` | 11,410 | 4,974 |
  | 30 | 60, 61 | `SB_SONG` | `savel.c` (the SAVE layer), `song.c` (SONG), their variables (`song_ram.asm`, 17 bytes; plan 4 task 11) | 6,418 | 9,966 |
  | 31 | 62, 63 | `SB_FILES` | `files.c` (the file job, no screen) with its variables and `files_tm`, the platform `farea.c` | 8,135 | 57 of 8,192 |
  | 32 | 64, 65 | `SB_OPEN` | `open.c` (OPEN), `saveas.c` (SAVE AS), their variables | 7,628 | 564 of 8,192 |

  Plan 4 task 13: bank 32 holds `open.c` (OPEN, with its copies of `fn_up` and `fn_eq`) and its variables
  (`open_ram.asm`, 324 bytes: the esxDOS registers, the list state and a 288-byte buffer for a folder entry, a path or
  a header); **5,932 bytes, 2,260 free** for `saveas.c` (task 14). The list page is one more 8 KB page from
  `mb_alloc_page`, taken in `main.c` after `mb_open` and before `kbd_start` (`app_list_page`, 0 when NextZXOS has
  none: OPEN then says NO MEMORY); `open.c` maps it into slot 7 at each use. Resident at task 13: 274 bytes free
  (the allocation, 14 bytes). The library `memmove`, `memcmp` and `strcat` are resident when linked (96 bytes for
  the three): bank code avoids them. Bank 31 at the task 13 fix round (ruling R19): 7,488 bytes, 704 free.

  Plan 4 task 14: `saveas.c` joins bank 32 (with its copies of `fn_up` and `fn_ok`: `FN_OK_ONLY` in `fname.h`) and
  its variables (`saveas_ram` in `open_ram.asm`, 12 bytes); it uses the header, the fields and the list of `open.c`
  through `open.h` (the same bank), and edits the name in the resident `app_fname` itself. **Bank 32: 7,628 bytes,
  564 free** (SAVE AS took 1,696). Resident unchanged: 274 bytes free.

  **OPEN's list work per frame** (task 13 fix round). The list is built in steps, one a frame (`open_list_step`):
  the folder opened; up to 8 folder entries (or up to the first name cut at 40, whose header is read there); or up
  to 12 records sorted (binary insertion). A full page is 156 names of 40 characters or 255 of 21 (510 bytes of
  index, 9 + the name a record), so the worst cases measured are 156 names with a 36-character common prefix and
  252 with a 17-character one (252 = 21 full steps of 12), each in the reverse of the name order (every insert shifts
  the whole sorted part) and scattered. Measured with z88dk-ticks (`-mz80n -b standard`) on the real `open.c` (only
  its two section pragmas taken out) with stubs for what it calls; T-states, and ms at 28 MHz with no wait states:

  | Work | Worst T-states | ms |
  | --- | --- | --- |
  | The blocking Shell sort before the fix (156 x 40, scattered) | 47,102,264 | 1,682 |
  | One sort step, 12 records (156 x 40, reversed) | 1,123,432 | 40.1 |
  | One sort step, 12 records (252 x 21, reversed) | 997,706 | 35.6 |
  | The whole stepped sort (255 x 21, reversed; 22 steps) | 13,424,571 | 479 in all |
  | One read step, 8 entries of 40 characters, CPU only (with the cost of the fake entries) | 406,114 | 14.5 |

  esxDOS time comes on top in the read and header frames and was not measured here: from the plan 4 task 1 spike,
  readdir 1-2 ms a call (so a read step about 25-30 ms in all), opendir 10 ms, a read 1-2 ms, a close 6-8 ms; the
  open of an existing file by its long name was not measured (the create was 46-52 ms, an upper bound for it), so a
  header frame (open, read 24 bytes, close) and a read step that ends on a name cut at 40 are estimated at under
  about 60 and 90 ms.

  **Measured on the KS3 (plan 4 task 16)**, with 13 songs of 32-character names in the folder (12 made by SAVE AS for
  the run, deleted through OPEN after it) and `SETTINGS.CFG`, timing each frame of the app from the Pi (its heartbeat
  through pidbg, ±20 ms; a frame is 20 ms of `kbd_ticks`, which stop during an esxDOS call, plus the calls): OPEN
  listed the 13 in 1.2–1.4 s; the longest frame while it read and sorted the folder was 35–50 ms, and while it read
  the headers of the rows on screen 57–68 ms. So a read step costs at most about 30 ms of esxDOS time and a header
  frame (open, read, close) about 40–50 ms, inside the estimates. No name was cut at 40 (SAVE AS makes at most 32
  characters), so that case stays an estimate.

  **Timed by files.c itself (plan 4 task 16, fix round).** The figures above, and the frame and job times first
  recorded at task 16 (spec row 122), are the Pi-side bound: the app's heartbeat polled through pidbg, ±20 ms.
  files.c now times its own calls and jobs into `files_tm` (files.h `files_tm_t`, 34 bytes in bank 31 after
  `files_ram`, never resident) in ticks of CTC channel 0 (1,003.4 Hz, 0.9966 ms), which CTC channels 1 and 2 count
  as a 16-bit counter while interrupts are off, as the spike did. It times files.c's own calls only: OPEN and SAVE AS
  read the folder and the headers through `esx_call` itself (`open.c`), untimed. `make filesmoke` reads and prints it. One run on the
  KS3 (folders there, `SONG-001` and `SETTINGS.CFG` on the card), and the come-back after a nextboxd restart:

  | What files.c timed | Ticks | Time |
  | --- | --- | --- |
  | The longest esxDOS call of files.c since the app started | 68 | 67.8 ms, a rename (`F_RENAME`, step RENAME) |
  | SAVE, the whole job (19,200 bytes; from the key to its end) | 1,453–1,501 | 1.45–1.50 s |
  | OPEN, the whole job (the folder read to the entry, the load, the settings write for the new name) | 1,940 | 1.93 s |
  | NEW SONG (the folder scan, the settings write) | 853 | 0.85 s |
  | The come-back to a fresh Pi (the settings file and the song read and taken) | 1,551 | 1.55 s |
  | The settings file read at start | 245 | 0.24 s |

  The longest call in the app (68 ms) is under the spike's 77 ms, a mkdir that made the folder, which the app does
  only on a card without `C:/NEXTBOX/SLOOP`.

- **Milestone 4 at its end (plan 4 task 16)**, mapcheck:

  | Part | Bytes | Free |
  | --- | --- | --- |
  | resident (0x8000-0xBE1B, limit 0xBF00) | | 229 |
  | `PAGE_56` (0x0000-0x0FB0) | | 80 |
  | `BANK_24` TRACKS, REC | 16,300 | 84 |
  | `BANK_25` the cards, SAVE's pages | 7,465 | 8,919 |
  | `BANK_26` STEPS, ERASE | 16,316 | 68 |
  | `BANK_27` DRUMS, the model | 11,783 | 4,601 |
  | `BANK_29` NOTES | 11,410 | 4,974 |
  | `BANK_30` the SAVE layer, SONG | 6,418 | 9,966 |
  | `BANK_31` the file job (of 8,192) | 8,135 | 57 |
  | `BANK_32` OPEN, SAVE AS (of 8,192) | 7,628 | 564 |

  Resident went from 249 to 229 bytes at task 16: `mb_alloc_page` (platform `mailbox.c`) now maps the ROM back into
  the mailbox slot for its NextZXOS call. With the mailbox in slot 1 (this app) the call had run into the mailbox page
  over the upper half of the ROM and never returned, so the app hung at start; tasks 13 to 15, which allocate the list
  page with it, had not run on the KS3. It maps the mailbox page back after the call and leaves interrupts off, as
  `mb_open` does. `BANK_31` went from 555 to 294 bytes free in the fix round of task 16: `files_tm` (34 bytes) and
  the code that times the calls and jobs; and from 294 to 57 in the fixes of the final review (spec rows 128-137):
  the settings named before a song file is replaced, the temp song checked at start, SLF_SAVED sent again while the
  ring is full, and the settings write kept off OPEN. Those fixes shrank some code of their own to fit (the SLF_* of
  a kind by arithmetic, the CRC chunk checked once for the settings and the temp song). The tight parts are the
  resident area, banks 24, 26, 31 and 32, and the shared page.

  **Free bytes at milestone 3 (df8dada):** resident 242 (under 0xBF00), `PAGE_56` 94 (below 0x1000), `BANK_24`
  210, `BANK_25` 11,593, `BANK_26` 68, `BANK_27` 5,646, `BANK_29` 4,974. The tight ones are the resident area (242),
  `BANK_26` (68), `PAGE_56` (94) and `BANK_24` (210). Ruling: when ERASE or the next screen needs room in bank 26,
  ERASE moves to its own bank, as NOTES went to bank 29.

- **Milestone 5a (plan 5a task 9, 00ede84, 2026-12-10)**, mapcheck:

  | Part | Bytes | Free |
  | --- | --- | --- |
  | resident (0x8000-0xBE2E, limit 0xBF00) | | 210 |
  | `PAGE_56` (0x0000-0x0FB0) | | 80 |
  | `BANK_24` TRACKS, REC | 16,300 | 84 |
  | `BANK_25` the cards, SAVE's pages | 7,465 | 8,919 |
  | `BANK_26` STEPS, ERASE | 15,991 | 393 |
  | `BANK_27` DRUMS, the model, the layer map (`lmap.c`) | 12,178 | 4,206 |
  | `BANK_29` NOTES | 11,410 | 4,974 |
  | `BANK_30` SAVE layer, SONG, PUNCH, MIX, ROLL, KEY, the keybed | 16,221 | 163 |
  | `BANK_31` the file job (of 8,192) | 8,135 | 57 |
  | `BANK_32` OPEN, SAVE AS (of 8,192) | 7,628 | 564 |

  Resident went from 229 to 210 bytes: the key events' flags byte (`kbd.asm`, `main.c`) and the four layer rows in
  `screentab.c`. `BANK_26` has 325 bytes more free: ERASE no longer sends its own commands, its keys go to the Pi as
  key events. The four
  layer screens filled `BANK_30` (9,966 -> 163 free); the next screen goes to bank 27 or a new bank.

  **The CPU and latency with punches and rolls (task 9, KS3, the demo playing):** `make perfcheck`, twice, render CPU
  per phase:

  | Phase | Average | Max |
  | --- | --- | --- |
  | the demo alone (10 s) | 37.3 % | 40.1 % |
  | a PUNCH key held (5 s) | 38.7 % | 39.6 % |
  | the same with both throws held (5 s) | 38.7 % | 39.8 % |
  | a ROLL of two pads (10 s) | 45.4-45.6 % | 47.8 % |

  No xruns, no dropped events. `make latency`, key tick to DAC: with smoke playing notes, average 7.5 ms and worst
  9.7 ms (25 samples); during perfcheck's punches and rolls, average 7.6 ms and worst 9.8 ms (34 samples). With
  scan 1 ms and debounce 2 ms the worst is 12.8 ms end to end, under the 15 ms gate; the average is 0.5-0.6 ms
  above row 65's 7.0 ms. `key_to_dac_us_max` since nextboxd started: 8,763 µs.

  **Full draws of the layer screens (O2, `app_full_ms` read from the Pi during the owner's run):** PUNCH 42–43 ms,
  ROLL 42 ms, KEY 39–47 ms, MIX 35–36 ms; TRACKS 79–91 ms and REC 58–60 ms as before. The largest partial draw on the
  layer screens was 17 ms; on TRACKS just after REC closed a take, 55–56 ms.

- **Plan 5b task 4 (the generic card screen)**: `pages.c` (`SB_PAGES`) goes to bank 33 with its variables
  (`pages_ram`, 48 bytes, in the section: zero at start); its buffers are at fixed addresses in the second page of the
  bank, slot 7, 0xF500-0xFF0A (`pages_ram.asm`): the image `pages_img` and the image drawn `pages_old` (1,024 each), the
  line (80 cells of tile and style), the graph columns, the tall glyph cache (`pages_tall`, `pages_pair`) and the seq
  of `pg_fetch` (`pages_seq`). `pg_fetch` (`applink.c`, the shared page, in assembly, 55 bytes: zsdcc made 141 of it)
  maps the second bulk page into slot 6 while it copies into slot 7, and the first page of the screen bank back after
  it. The section stayed within 8,192 bytes (mapcheck) in the app build; the canned build (`PAGES_CANNED=1`) took it
  to 9,219, which mapcheck allowed there up to the buffers (`--limit 33=13568`). mapcheck after the fix round of the
  O1 changes: resident 209 free (210 at milestone 5a: `pages_btn`), `PAGE_56` 0x0000-0x0FE7, 25 free (80 before),
  `BANK_33` 7,684 bytes, 508 free.
  - Speed (O1): the first version made every row of the screen from scratch, a call a cell, and took 160 to 230 ms a
    full draw on the KS3 at O1 (FX 3.9 M T-states in z88dk-ticks with the tall font). Each part (a quarter, a graph,
    the borders) now works out its layout once and writes a row in one call (`row_diff`: `scr_col_diff` across, in
    bank 33 since only the page screens call it; since the T6 fix round in `tiletext.h`, below); `def_rows` (the tile definitions, also each half of a tall glyph) is
    in assembly. An image that differs only in some values or graph data draws only those quarters and graphs
    (`pages_old`). Full draws on the KS3 (canned images): ENV 61, FX 74, EDIT 61, GLO 60 ms (z88dk-ticks: 1.68,
    2.21, 1.79, 1.75 M); a frame with a change of one value 10 to 11 ms (0.20-0.23 M), of which the status bar and
    the footer, drawn every frame, 0.10 M.
  - The tall glyph cache keeps its pairs (row 174: a tile still shown is never defined as another character). A pair
    is freed only when a new character finds none free: then a mark and sweep over the layouts of the image being
    drawn frees the pairs of the characters it no longer needs, whose cells change anyway. A full draw after another
    screen defines the kept pairs again (their tiles may have been used meanwhile).
  - zsdcc lessons: byte arithmetic that promotes to int (a product or a sum compared with a byte) costs a shift loop
    and a signed compare, so it is cast to `uint8_t`; a chain of `if`/`else` on one value hits warning 110 as a switch
    does, so the graph kinds go through a table of functions; a banked address stored in a local or added to in line
    is split into bytes (the trap below), so such addresses come from small functions (`cols`, `canned_at`), and the
    buffers at fixed addresses have none. The platform also has a `pages.c`, so `build/next/pages.c.lis` after an app
    build is the platform one; compile the app file apart for its listing.
- **`screen_bank(bank)`** (`screens.c`, resident) writes NR 0x56 = 2 bank and NR 0x57 = 2 bank + 1 with `nextreg`
  instructions (`ZXN_WRITE_MMU6/7`), so the ISR may come at any point. `main.c` maps the bank of a screen before
  every call into it: in `draw` (the screen shown, last in each frame, and `tracks_leave` on the switch), `act`
  (`cards_key`, `cards_open`), `help`, `point` (the mouse) and the NO PI status (both screens). So pidbg reads
  NR 0x56/0x57 = 48/49 while TRACKS shows and 50/51 on the page cards. Since task 14A it does so through the
  screen table (`screens.h`, `screentab.c`, resident): `screen_map(s)` maps the bank of row s and returns the row,
  and main calls the entry of the row (`draw`, `key`, `help`, `leave`); `screens_status` maps each row in turn
  for its `status`. A pointer of a row points into the bank of the row and is called only while it is mapped.
  What stays outside the table, as per-screen behaviour: `rec_follow` (REC follows the state), `tracks_leave` when
  the new screen is of another bank than TRACKS, `point` (the card or the TRACKS dials), `cards_open` and
  `steps_open` (the keys of TRACKS).
- **The shared page**: `PAGE_56` (page 56, the lower half of bank 28), org 0x0000 (`#pragma output CRT_ORG_PAGE_56 =
  0x380000` in `main.c`; z88dk defaults to org 0xC000). `shared_map` (`screens.c`: the page cannot map itself)
  writes NR 0x50 = 56 right after `kbd_start` and the page stays in slot 0. It holds `names.c` (the name tables,
  2.4 KB of rodata) and `shared.c` (`sh_int` and `sh_big`, which were `tracks_int` and `tracks_big`): 0x0000-0x0B4E,
  **1,202 bytes free** below 0x1000, where the four pattern copies start (`PAT(k)`, 0x1000-0x1FFF).
- **The rules**: no code calls from one bank into another (a bank calls resident code and the shared page only),
  and the shared page calls resident code only. Checked on this build from the listings: the calls out of
  `tracks.c` and `cards.c` go to their own bank, the page, or resident code.
- **IM2**: `kbd_start` takes the table page from `KBD_IM2_I`. The SLOOP app builds with `-DKBD_IM2_I=0x58
  -Ca-DKBD_IM2_I=0x58` (the C flag and the assembler flag: with the C flag alone `kbd.asm` silently keeps 0xFE).
  The map shows `IM2_TABLE` = 0x5800 and `IM2_JP` = 0x5757, and the listing `ld a, 0x58` before `ld i, a`. Both
  are in the stack area of bank 5, below the measured stack depth (0x5EFB, after STEPS). The platform apps and the
  tilespike keep 0xFE.
- **The NMI**: with RAM in slot 0, an NMI (the NMI button) jumps to 0x0066 in the shared page, into the name
  tables of `names.c` (data run as code). Before, it went into the ROM, whose NMI handling needs the system
  variables the app has overwritten (above), and crashed there. So nothing is lost: an NMI was already fatal.
- **The NEX** holds banks 2, 24 to 29 (appmake prints "Bank 24, 210 tail bytes free" and so on; the header bank
  table, offset 18, has a 1 for each, checked on the task 14 fix round 1 build).
- **The banks of the NEX against runtime pages**: the mailbox and the two bulk pages come from the NextZXOS
  allocator (`mb_alloc`, `next/common/mailbox.c`), which refuses any page `pg_ok` rejects (`pages.c`): with the
  dev launcher, the pages 2b, 2b + 1 of every bank b set in the bank table of the NEX header (`pg_dev_banks` reads
  the launcher copy). And `nxdev push` (`platform/tools/nxdev/push.py` `check_banks`) refuses a NEX with a bank
  over the dev page. Both take the bank list from the NEX itself, so a new bank (29) is covered with no change.
- **Plan 5b task 5 (the page screens live)**: bank 33's code may grow past 8,192 bytes, up to its buffers at 0xF500
  in its second page (controller ruling): `pg_fetch` maps the second bulk page into slot 6, so slot 7 stays bank 33's
  second page while the screen runs, and nothing else maps slot 7 under it. mapcheck's limit for `BANK_33` is now
  13,568 bytes (0xF500 - 0xC000) in every build, so the app build needs no `--limit`. The section is 9,082 bytes, so
  `pages_draw` (which calls `pg_fetch`), `pages_tab_key`, `pages_leave`, the stubs of HOME and ABOUT and `pages_ram`
  (the variables) sit above 0xE000, in slot 7; checked on the KS3 with a temporary build that opened each page
  screen without keys: `pg_fetch` copied the real images (ENV, LFO, FX with 7 and 6 cards, SEL, EDIT with 5 and 4,
  ARP, GLO), the frame and the steps worked, and the app ran on. GLO left `cards.c` (its GLOBAL card, `big2`, the
  `BIG2` tiles, `big4`, `gval`, `cards_frame`, `cards_btn`): `BANK_25` 7,465 -> 5,405 bytes.
  - Resident: 209 -> 107 bytes free (102 used, of the 120 allowed): the three `screen_tab` rows (36), `pages_from`
    (1), `sl_view_t.theme` (1; `model_next` in bank 27 already had room: 267 of 272 bytes), `SCREEN_KL` three
    entries longer (3) and the key routing in `main.c` (the page keys, `pages_follow` after each key, the view with
    `pages_btn`, S+BREAK HOME, the mouse on a page screen, the `DRUM TRACK` text); `keys_ready` and the mouse path
    of the cards got smaller.
  - mapcheck: resident 107 free, `PAGE_56` 25, `BANK_24` 84, `BANK_25` 10,979, `BANK_26` 375 and `BANK_30` 154 (18
    and 9 fewer: `SCREEN_IS_LAYER` now stops at MIX), `BANK_27` 4,149 (57 fewer: the theme, the layer table of
    `lmap.c`), `BANK_29` 4,974, `BANK_31` 57,
    `BANK_32` 564, `BANK_33` 9,082 bytes (4,486 free of 13,568).
  - Draw times on the KS3 (the real images, `app_draw_ms`: the first image of a page screen draws the frame after
    the switch, so it shows as a draw, not in `app_full_ms`): ENV 63, LFO 73, FX 85 (82 on the drum track, 6 cards),
    SEL 78, EDIT 76 (62 with 4 cards), ARP 57, GLO 75 ms; a step of a value 6 to 27 ms (with its curve). SEL took 98
    ms before `key_col` (the scale graph) found its key with two divisions in place of up to twelve.
- **Plan 5b task 6 (HOME, ABOUT, the logo, COLOR)**: `home.c` (`SB_HOME`) goes to bank 34, treated as bank 33
  (controller ruling, in place of the plan's 8,192): its variables (`home_ram`, 40 bytes) in the section, its image
  (`home_img`, 600 bytes: HOME's is 584) and line (160) and the seq of `pg_fetch` at fixed addresses from 0xFC00 in
  its second page (`home_ram.asm`, to 0xFEF9), so mapcheck's limit for `BANK_34` is 15,360 bytes (0xFC00 - 0xC000).
  `pg_fetch` copies into slot 7 with the bulk page in slot 6 as for bank 33. The logo is `$(GEN)/nextbox_logo.h`
  (`tools/gen_logo.py` from `docs/logo/nextbox-64x32.txt`: 32 tiles, 5 colours). `theme.h` is a static header with
  no variables, so `cards.c`, `pages.c` and `home.c` each have their own copy of `theme_styles` and the ramps in
  their bank (`cards.c` includes it after its pragmas).
  - Resident: 107 -> 103 bytes free (4 used): `c_theme` of `cards.c` (1: its BSS is resident) and the S+BREAK route
    to `home_open` in `main.c`; the two `screen_tab` rows changed bank and entries, no size, and `SCREEN_KL` has
    the two entries. The dead GLOBAL branch of `mouse.c` `layout_hit` was not needed then; the final review removed
    it (`layout_hit` now takes no screen, TRACKS only; the `LC_VFRAME_*`, `LC_HIT_VAL_*` and quarter macros of
    `layout.h` went with it): resident 103 -> 213 bytes free.
  - mapcheck: resident 103 free, `PAGE_56` 25 (no change), `BANK_25` 5,405 -> 5,876 bytes (`theme_styles`, the
    titles and labels by theme, `cards_leave`), `BANK_33` 9,082 -> 9,450 (`theme_styles`; the stubs of HOME and
    ABOUT went), `BANK_34` 5,500 bytes (9,860 free of 15,360); the other banks as after task 5.
  - Draw times on the KS3 (a temporary build timed `home_tab_draw` itself; never committed): HOME's first draw (the
    styles, the tiles, every row) 47 to 50 ms, a new tab, row or value 26 to 27 ms (every row made again, the diff
    writing what changed), ABOUT 43 ms. Read back from the tilemap: the tab line in the medium glyphs, the values in
    the big text, ABOUT in the order of row 176, the 32 logo tiles placed and defined as `nextbox_logo.h`.
  - A zsdcc bug found there: in `home_row`, `r = y - HM_ROW_Y(i) + 1` over the loop on `i` came out as `y - 7 + 8 i`
    (the sign of the induction term and the constant wrong), so HOME's rows drew two rows low and the second row on
    the wrong rows. The loop now moves a `top` byte on by `HM_FRAME_H` (checked in the listing and on the KS3).
  - Fix round 1: the line, the text and the tile definitions of `pages.c` and `home.c` (`pen`, `emit`, `blank`,
    `row_diff`, `def_rows`, `flen`, `text`, `str`) are one source, the static header `tiletext.h`, included by each
    after its pragmas with `S`, `L`, `TT_QUAD` and `TT_TALL(c)` (the medium glyph: the cache of `pages.c`, the title
    glyphs of `home.c`) defined first, so each bank still has its own copy (the assembly labels are local to each
    module). `BANK_33` 9,450 -> 9,461 bytes, `BANK_34` 5,500 -> 5,481, resident and `PAGE_56` unchanged. Draw times
    on the KS3, a timing build of the committed code against one of the fix: HOME first draw 49 / 48-50 ms, a new
    tab or row 27 / 25-28 ms (a value 34), ABOUT 44 ms, FX full draw 87 / 88 ms, the SAVE pages 46 / 47 ms.
- **Plan 5b task 7 (the CPU, latency and memory with the pages, KS3, 2026-12-12)**: perfcheck has a fifth phase,
  `page` (10 s, after `roll`): synth track 0 selected, `SLC_VIEW` `SLV_PAGES` with the FX button, then every 100 ms
  `SLC_PAGE` on DIST (card 0, place 0) +1, -1 in turn, so the Pi builds the page image of the FX page (bulk slot 4)
  every period it changes; the track and the view are restored afterwards. `make perfcheck`, twice (the second with
  `make latency` running beside it), render CPU per phase:

  | Phase | Average | Max |
  | --- | --- | --- |
  | the demo alone (10 s) | 38.2-38.3 % | 40.7-40.8 % |
  | a PUNCH key held (5 s) | 39.7 % | 40.5-41.0 % |
  | the same with both throws held (5 s) | 39.7-39.8 % | 40.8-40.9 % |
  | a ROLL of two pads (10 s) | 47.5-47.6 % | 48.7 % |
  | the page phase (10 s) | 40.0-40.2 % | 49.2-49.6 % |

  Every phase under 60 %, no xruns, `key_to_dac_us_max` 7,360 and 7,642 us. The page phase adds about 2 points to
  the demo's average and its spikes reach the ROLL's maximum (49.6 % against 48.7 %). The Pi builds the image twice
  in a period where bulk bit 4 is set (`core_page_digest`, then `sloop_bulk`); at 10 steps a second that cost shows
  only as that maximum, so it does not matter at this rate (the two builds were not timed apart; perfcheck cannot
  split them). The rows of 5a (demo 37.3 %, ROLL 45.4-45.6 %) are 1 to 2 points under today's.

  `make latency`, key tick to DAC, scan 1 ms and debounce 2 ms added. `latency.py` polls nextboxd's counters once a
  second: `k2s_us_avg` is an average only key events move and `k2s_us_max` is the maximum since the daemon started,
  so the "samples" it prints are stats lines, not key presses, and a run is only about the keys played in it after
  `make run-pi FOLLOW=0` restarted the daemon. perfcheck's own phases play keys (punch, throws, roll) but its page
  phase sends commands only, so the page phase alone gives no latency figure; the figure under the page load is
  smoke's notes played while `make perfcheck PERFCHECK_ARGS="--only page"` runs (`--only` runs the phases named).
  Each row below follows a restart of nextboxd and is with the pause lock below:
  - smoke playing notes alone (216 events): average 7.1 ms, worst 13.7 ms, 16.7 ms end to end (`key_to_dac_us_max`
    7,809 us). Row 165: 7.5 / 9.7 ms.
  - smoke playing notes while `perfcheck --only page` runs: average 8.6 ms, worst 16.8 ms (`key_to_dac_us_max`
    8,645 us), 19.8 ms end to end. Against 38.8 and 42.8 ms before the lock.
  - **A single worst is noise, so the gate is read from several runs.** The tool's worst is the Pi-side
    `key_to_dac` plus the age of the stamp, a whole number of 1 ms Z80 ticks (1 to 4 ms), so it moves by several ms
    from run to run. An A/B, smoke alone beside `latency.py --seconds 25`, 5 runs per build, nextboxd restarted
    before each run (the 5a build is main at 30ee800, the 5b build plan5b at 0afbc5b):

    | Build | Worst per run (ms) | Median / max worst | Mean of the averages | `key_to_dac_us_max` |
    |---|---|---|---|---|
    | 5a | 10.8, 9.8, 10.3, 11.8, 10.8 | 10.8 / 11.8 | 7.7 ms | 7.8-8.9 ms |
    | 5b | 10.8, 12.4, 9.8, 10.7, 9.8 | 10.7 / 12.4 | 7.8 ms | 7.9-8.9 ms |

    Both builds range 9.8-12.4 ms worst, mean 10.7: **no 5b regression**. Row 165's 9.7 ms sits at the bottom of 5a's
    own spread. The figure that does not depend on the stamp's age is `key_to_dac_us_max`, 7.8-8.9 ms in every run
    of both builds and under the page load (8.6-8.8 ms); with the scan and the debounce (3 ms) that is about
    11-12 ms end to end, under the 15 ms gate. The page load adds about 1 ms to it. Single worst figures of 13.7
    and 16.8 ms above are the same noise plus the age of a stale stamp; a real key is stamped by the Next's
    interrupt, which smoke's stamp (the header tick read with the Z80 paused) only imitates.
  - **The 38.8 ms (and 42.8) of the earlier run, measured cause:** two pidbg tools could corrupt each other's pause
    window. `cpu_pause` and `cpu_resume` were not shared between processes, so the page phase's resume could restart
    the Z80 between smoke's tick read and its head write; the event then carried an old tick and `k2s` (header
    tick minus the event's tick, plus `key_to_dac`) grew by that age. On the KS3, with the page phase and smoke
    together: 60 of 216 pushes drifted by 1 to 99 ms before, none with a lock held from pause to resume, k2s max
    100.8 ms before, 8.8 ms after (`key_to_dac_us_max` 7.8-8.8 ms in all the runs). `pidbg.py` `cpu_pause` now takes
    an exclusive flock on /tmp/pidbg.lock and `cpu_resume` releases it. Real keys cannot drift like this. A tool
    that finds the lock held (a DeZog session stopped at a breakpoint holds it) prints `pidbg: waiting for another
    tool's pause` with the path on stderr, then waits; the file is opened read-only, so one made by another user
    still locks.
  - the perfcheck runs of the first measurement (all phases, `latency` beside): average 7.3-7.4 ms, worst 8.4 ms:
    those are the punches and rolls of that tool (row 165: 7.6 / 9.8 ms), not the page phase.
  - `make perfcheck` again after the lock: demo 38.9 / 41.4 %, punch 40.4 / 41.5 %, throws 40.4 / 41.1 %, roll 50.5 /
    51.6 %, page 40.6 / 48.5 % (average / max), no xruns, `key_to_dac_us_max` 8,645 us. The roll is 3 points over the
    first run (47.6 %); the other phases 1 to 2 points over. All under 60 %.
  - mapcheck (the build of this commit): resident 103 free (0x8000-0xBE99), `PAGE_56` 25 (0x0000-0x0FE7), `BANK_24`
    84, `BANK_25` 10,508 (5,876 bytes), `BANK_26` 375, `BANK_27` 4,149, `BANK_29` 4,974, `BANK_30` 154, `BANK_31`
    57, `BANK_32` 564, `BANK_33` 9,461 bytes (4,107 free of 13,568), `BANK_34` 5,481 bytes (9,879 free of 15,360):
    as after task 6, this task changes no Z80 code.
  - Draw times were not measured again here: `app_draw_ms` is the figure of a page screen (task 5), `app_full_ms`
    reads about 1 ms there since the first real full draw lands in `app_draw_ms`.
  - perfcheck's `send_cmd`, the replies the page phase did not read: `SLC_PAGE` marks the song changed and nobody is
    at the keys, so the Next app's autosave (`files.c`, FJ_AUTO: `SLC_FILE` MAKE_SONG and SAVED, with the app's own
    `cr_seq`) runs about every 1 to 2 s in the page phase and writes the same command ring. nextboxd keeps one reply
    slot, so the app's reply can replace perfcheck's (the app's seqs trail the tool's by 7 or 8). nextboxd's log
    shows no detach or attach. The app never reads the replies of SLC_PAGE and its own file job accepts the job
    state, so the autosave still works. `send_cmd` decides from the ring: when no reply came, it accepts the
    command if the Pi's tail has passed its entry and an entry that is not its own follows it (a `perfcheck:
    warning` line says so); otherwise, or when the reply read is its own seq with a status that is not OK, it fails.
    (`smoke.py`'s PING check has the same one-slot weakness; not changed.)
- **Plan 5b O2 change 2 (ABOUT, design B, spec row 200)**: the logo is 12 x 6 tiles from
  `docs/logo/nextbox-96x48.txt` (`tools/raster_logo.py` from `nextbox.svg`; `nextbox-64x32.txt` is gone).
  `gen_logo.py` keeps each different tile once: 37 tiles (1,184 bytes) and a 72-byte map, in place of 32 tiles
  (1,024 bytes). NEXTBOX is the app font at 2 x, defined at draw time by `home.c` `def_big` (24 tiles: 6 letters,
  the second X shares the first). ABOUT's tiles: NEXTBOX 164..187, the logo 219..255 (`HM_TLOGO` = 256 -
  `NB_LOGO_NT`), 61 of the 93; ABOUT no longer defines the knob bar, the quadrants or the medium glyphs, and HOME no
  longer defines the logo. They share the range: each full draw defines its own screen's tiles, and a switch between
  HOME and ABOUT is a full draw. On such a switch (`hm_t.tiles` names the screen whose tiles are defined) every row
  goes first with the cells of the shared tiles (164..187 for ABOUT, 164..218 for HOME) as spaces, then those
  tiles are defined and only those rows made again, so no cell of the screen before shows a redefined tile.
  mapcheck: `BANK_34` 5,481 -> 6,476 bytes (8,884 free of 15,360; 6,122 before the switch order); resident (103
  free), `PAGE_56` (25) and the other banks unchanged.
- **Plan 5b O2 change 3 (the page screens of O2, spec rows 201-203)**: `pages.c` lays a screen out from a table per
  screen and count of cards drawn (`layout.h` `PG_ENVLFO` ... `PG_GLO_4`: each card its box x0, y0, x1, all 11 rows
  high) and works out each place as the mockup does (`card_geo`: the columns as wide as their widest place, from
  `SLG_VF_TMAX` and `UMAX`). Its buffers in the second page of bank 33 grow: `pages_geo` (84: x, y, width of each
  place), `pages_dc` (56: the cards drawn, 8 bytes each), `pages_cmap` (7), `pages_keep` (24), so they end at
  0xFFBA (0xFFAD with 6-byte cards; 0xFF0A in task 4). Tiles: the G3 box 163, the G2 box 169, the white frame
  ring 175, the slicer play 181, the levels 183, the keys 191, the tall pairs 196-255 (30); the quadrant tiles are
  gone from the page screens (`tiletext.h` builds SC_B only with `TT_QUAD`, which `home.c` defines). The curve and
  bar graphs (ENV + LFO's 630 cells) go through `lvl_row`, in assembly on the Next (about 900 T-states a cell from
  zsdcc, about 130 now; the host build has the same loop in C, and a z88dk-ticks run gave the same tilemap from
  both). Full draws under z88dk-ticks (the canned images, T-states): ENV + LFO 1,903,893, SEL + ARP 1,567,483, FX
  2,226,683, FX on the drum track 2,184,889, EDIT 1,674,418, EDIT on FM6 1,424,955, GLO 1,600,132; O1 on the same
  harness: ENV 1,678,345, LFO 1,904,089, FX 2,215,576, SEL 1,907,582, EDIT 1,805,834, ARP 1,263,086, GLO 1,767,055
  (O1's FX was 85-88 ms on the KS3). mapcheck: `BANK_33` 9,634 -> 11,532 bytes (2,036 free of 13,568; 113 with
  `PAGES_CANNED=1`), `BANK_34` 6,476 -> 6,547 (`tiletext.h`: `blank` a memset, `text` a loop per scale), resident
  (103 free) and `PAGE_56` (25) unchanged.
- **Plan 5b O2 change 4 (the scale as a piano keyboard, spec row 204)**: the key tiles are two (191 a solid cell,
  192 the same with its top row empty; 193-195 spare), used with the level tiles 8 and 7. A column of the keyboard
  keeps in `pages_gcol` the style of its white key, the style of the black key over it (in the height byte) and
  `G_KEY` with `G_KR` (the right cell of its white key), `G_KB` (a black key over it) and `G_KX` (a black key over
  the next cell); `graph_row` picks the tile from these and the row. SEL + ARP's full draw under z88dk-ticks:
  1,516,087 T-states (1,567,483 with the caps and stems).
- **Plan 5b O2 and the final review (2026-12-12)**: O2 passed on cb56b30 (spec row 205).
  - Draw times of the O2 page screens on the KS3 (913f95e, before the piano scale; `app_draw_ms` and
    `app_draw_max` polled from the Pi every 100 ms during the owner's session): the worst draw 93 ms, then 91 and
    90 ms; most new images of a screen 61-80 ms; a value step 4-5 ms; a step with the bar and the footer 23-25 ms.
    All under the 100 ms target. The poller read only the screen number (15 for every page screen), so the figures
    are not split by screen. The piano scale (cb56b30) is faster on the host (SEL + ARP 1,516,087 against
    1,567,483 T-states) and was not polled on the KS3.
  - The final review: `pages.c` drops page steps made on another track (`SLC_PAGE` acts on the track the Pi has
    selected) and makes none on the image of another track; `mouse.c` `layout_hit` serves TRACKS only (its GLOBAL
    card branch and the GLOBAL card macros of `layout.h` were dead since GLO left `cards.c`): resident 103 -> 213
    bytes free; `BANK_33` 2,005 -> 1,959 free (the track check of the steps).
  - mapcheck (the final build): resident 213 free (0x8000-0xBE2B), `PAGE_56` 25, `BANK_24` 84, `BANK_25` 10,508,
    `BANK_26` 375, `BANK_27` 4,149, `BANK_29` 4,974, `BANK_30` 154, `BANK_31` 57, `BANK_32` 564, `BANK_33` 11,609
    bytes (1,959 free of 13,568), `BANK_34` 6,547 bytes (8,813 free of 15,360).
- **`.nexload` and the mailbox page**: the mailbox page comes from the NextZXOS allocator in `mb_open`, after the
  NEX is loaded, so it must not be one of the pages of banks 24-29 (48-59). There is no launcher header then
  (`pg_dev_banks` gives NULL), so nothing in the app checks it. NR 0x7F after loading the NEX through
  `.nexload` on the KS3: NR 0x7F = 0xDE (222), outside 48-59 (checked 2026-12-07: `.nexload /dev/sloop.nex` from NextBASIC, app d93d264, nextboxd attached page 222).
- **`mapcheck.py`** (`tools/`), run by the app make rule after the link, prints the free bytes of each part and
  fails the build (removing the NEX) when `__BSS_END_tail` is over 0xBF00, a `BANK_24..27`, `BANK_29` or `BANK_30`
  section is over 16,384 bytes, `BANK_31` or `BANK_32` over 8,192 (plan 4 task 9), `BANK_33` over 13,568 (its
  buffers at 0xF500, plan 5b task 5), `BANK_34` over 15,360 (its buffers at 0xFC00, plan 5b task 6), `BANK_35` or
  `BANK_36` over 8,192 (plan 6 task 6; `--limit BANK=BYTES` sets another for one of the six), `PAGE_56` is not at
  org 0x0000 or ends past 0x0FFF, or the map has no `__z_fd_nex` (the NEX header names it, spec row 208).
- **A zsdcc and z80asm trap**: in a bank, the symbols carry the page in their upper bits (`_tracks_draw` =
  0x30D85A: page 0x30, 0xD85A). A 16-bit load truncates that silently and correctly, but sdcc sometimes takes the
  high byte of an address as `sym / 256`, which is then out of the byte range and z80asm warns (the build fails on
  any warning). `cards.c` `big2` indexed `BIG2[t]` that way; it walks a pointer now. The same rewrite fixes it
  anywhere else.
- **Variables in a bank (task 16)**: zsdcc has no `bssseg` or `dataseg` pragma (warning 115), so the variables
  of `erase.c` are one struct, `er_t erase_ram`, reserved in `erase_ram.asm` (`SECTION BANK_26`, `defs 40`; a
  typedef in `erase.c` fails the build if the struct outgrows it). Only `erase.c` reads them, with bank 26 mapped.
  They are zero when the NEX loads (the bank image) and survive a screen switch, since nothing else uses bank 26
  RAM. This kept the resident cost of ERASE to its screen row and the `main.c` and `keys.c` lines (60 bytes).
  Plan 4 task 9 did the same for `ring_at` of `tracks.c` (`tracks_ram.asm`, bank 24) and the state buffers of
  `main.c` `read_state` (`model_ram.asm`, bank 27, used only while it has bank 27 mapped). The NEX now holds banks
  2 and 24 to 32 (`make run-next` printed `banks 2,24,25,26,27,28,29,30,31,32`).
- **Mechanism (task 10 step 1)**: built once with only `tracks.c` moved, zsdcc honoured the pragmas: `_tracks_draw`
  went to 0x30D9AF in `BANK_24` (0xD9AF, at or above 0xC000), its strings and tables with it, and `__BSS_END_tail`
  fell from 0xEE30 to 0xD301 (by 7,076 bytes, the size of `BANK_24`). It was still above 0xC000 then, since
  `cards.c` and `names.c` were still resident; with them moved it is 0xB6F6. So the fallback (compiling the files
  apart with `--codesegBANK_24 --constsegBANK_24`) was not needed.
- **The TRACKS dial debris (Plan 2 carry)**: the page cards define tiles 163..249 for themselves, over the dial
  tiles of TRACKS (188..251). TRACKS coming back before any state placed its dial tiles with no ring drawn into
  them yet, so they showed card glyphs. Now its full draw leaves the dial cells blank, and `draw_dials` places the
  tiles only once it has drawn the rings (`tests/test_tracks.c` `test_dials_after_cards_no_debris`).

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
- **The NEX held banks 2 and 0 from T16 to plan 3 task 10** (the app passed 0xC000). Since task 10 it holds banks
  2, 24, 25 and 28 (the resident code, the two screen banks and the shared page), and everything resident is below
  0xBF00, so `mb_open` (with +3DOS paging RAM 7 in at 0xC000) never sees a data pointer above 0xC000.
- **Bank 5**:
  - The tilemap and the definitions are fixed.
  - Tiles 0..95 are the glyphs and 96..162 the art of `scr.c` (`TL_*`, 67 tiles). Tiles 163..251 are the TRACKS
    screen own (`tracks.c`): the track numbers on their DIM boxes (4), the section letters B..D (3), the transport
    (6), the BPM digits (12) and the four dials (16 each). **Tiles 252..255 are free.** Another screen may define
    163..255 its own way (`scr_tiledef`); TRACKS defines all of its own again on each full draw (T17).
  - The card screen of SAVE's pages (`cards.c`; since plan 5b task 6 GLO is a page screen and `cards.c` keeps
    SAVE's pages only) defines, on each full draw, 163..170 (the box of the card with the frame, G3), 172..173 (the
    status bar transport) and 174..181 (the box of a card without the frame, G2). 171 and 182..255 are free while it
    shows. (Until plan 5b it also defined GLOBAL's quadrant tiles of the 4 x values and the `BIG2` tiles of its
    labels, from 174 to 249.)
  - The page screens (`pages.c`, `pages.h` `PG_T*`): the G3 box 163, the G2 box 169, the white frame 175, the
    transport 181, the levels 183, the keys 191 (193..195 spare), the tall glyph pairs 196..255. HOME and ABOUT
    (`home.c`, `home.h` `HM_T*`) have their own map, above (plan 5b O2 change 2).
  - The spike put its EVEN and ODD fonts in tiles 139..254 (`ALT_BASE`), over the newer art tiles. Since the font
    comparison (plan 3 task 13F) its screen 1 puts four fonts in tiles 1..252 (codes 34..95 and 127 of each), and
    its screen 4 the 2 x characters in 96..207, over all the art; screens 2 and 3 run `scr_init` again. `#error`
    checks in `tilespike.c` keep both below tile 256.
  - `scr_glyphs` never defines a tile past 255 (`SCR_GLYPHS_FIT` cuts n): tile 256 would be 0x8000, slot 2, the
    code of the app. (In T16 the spike fonts followed `TL_COUNT` and 23 tiles went to 0x8000-0x82DF.)
  - The stack has about 2.8 KB to spare; since plan 3 task 10 the IM2 table (0x5800-0x5900) sits in it, which leaves
    0x5900-0x5EFA (1,531 bytes) between the table and the measured depth (0x5EFB after STEPS, plan 3 T13; NOTES,
    DRUMS and ERASE not painted).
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
- **COLOR (plan 5b task 6, `theme.h`)**: on the page screens, SAVE pages, HOME and ABOUT each full draw loads the
  styles of the HOME theme. MONO is `scr_styles_m2` itself. GREEN, AMBER, CYAN and RED take a copy with `PAL_G3`
  (units, dim) on step 1 of the theme, `PAL_G4` (values) on step 4, `PAL_REC` as `TH_S2` (titles and labels
  without a knob colour, step 2), `PAL_HELP` and `PAL_MSG` on step 0; then, as `scr_styles` writes the greys of
  today at indices 5..8 of every style, `theme_styles` writes the theme's over them (G1, G2 step 0: rules and boxes;
  G3 step 2: the box with the frame; G4 step 4: the transport). Any later `scr_styles` writes today's greys again,
  and a themed screen loads `scr_styles_m2` in its leave when the next screen has no theme. ABOUT also writes the
  colours of the logo into indices 0..4 of `PAL_RED` (`HM_LOGO_PAL`), which nothing on ABOUT uses.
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
  never touches the ring. The single-tile quarter rings of T13 (`TL_RING_*`) are no longer used by the app as
  rings: REC defines tiles 102..109 as its red frame and rule (plan 3 task 13G).

## The font

- **The app font is unscii-8** by viznut (public domain, `tools/fonts/unscii-8-ascii.hex`), since plan 3 task 13G.
  `tools/gen_nextfont.py` writes `$(GEN)/sloop_font8.h` (`sl_font8[96][8]`, ASCII 32..127) for `FONT_METHOD`,
  which defaults to `unscii` in `module.mk`: `unscii` and `font8x8` are native 8 x 8 fonts (`--source`); `or`,
  `or-fixed`, `even` and `odd` reduce SLOOP's Terminus Bold 8 x 16 (`ter-u16b.bdf`):
  - `or`: each row is the OR of a row pair (`or-fixed`: with hand-drawn glyphs, below);
  - `even`: rows 0, 2, 4, ...;
  - `odd`: rows 1, 3, 5, ....
  It also writes the candidates of the font comparison under their own names, for the spike only: the app
  includes `sloop_font8.h` alone (one 768-byte table in its rodata, in `scr.c`).
- unscii glyphs use rows 0..6, with row 7 blank but for the descenders (`,` `;` `_` and lower case); the OR font
  used rows 1..5. Text on the row under other text has one blank pixel row between them; a badge (black on a
  colour) has its ink up to the top edge of the cell.
- Code 127 (DEL) is U+25A0, the solid square of the font, tile 95 on every screen: the fill of the DELETE ring
  (`hold.h` `HOLD_CH_FULL`, owner O1 2026-12-07). In unscii it is 6 x 6 pixels (rows 1..6), unscii's own square,
  where Terminus OR had 5 x 4 (rows 2..5): the owner chose it with the font (2026-12-07). It costs no memory: the
  table always held 96 glyphs.
- **The font comparison (plan 3 task 13F).** The owner found G, 8 and 0 hard to read in OR. `gen_nextfont.py`
  also writes four candidates of the same shape for tilespike screen 1 (A-D) and 4 (the 2 x title):
  - A, `sloop_font8_or.h`: OR as the app has it;
  - B, `sloop_font8_orfixed.h` (`--method or-fixed`): OR with the glyphs that lose their identity drawn by hand
    (`OR_FIXED`);
  - C, `sloop_font8_unscii.h` (`--source unscii`): unscii-8 by viznut, public domain;
  - D, `sloop_font8_font8x8.h` (`--source font8x8`): font8x8_basic by Daniel Hepper, public domain.
  The two native fonts are vendored as data in `tools/fonts/` (its `README.md`: sources and licences).
- **The history.**
  - OR (owner O1, 2026-12-05): the owner compared OR, EVEN and ODD on the TV (tilespike screen 1) and chose OR. At
    the same checkpoint the owner confirmed that the whole 80 x 32 screen fits with nothing cut off, and that the
    colours of screens 2 and 3 look right.
  - S and B drawn by hand (task 13 fix round 2): OR read S as 6 and B as 8 (`OR_HAND`).
  - **unscii-8 (owner, 2026-12-07)**: at the 13F comparison the owner chose C over A, B and D, with unscii's own
    6 x 6 square at code 127 as the DELETE ring fill. `FONT_METHOD` defaults to `unscii` (task 13G).

## The launch of a release (plan 6 task 6)

The app launches a release itself (spec 7, rows 227-244; `launch.h`): the platform part `nbboot.c` (plan 6 task 5)
and the side of SLOOP, in two banks of their own and the bank 5 area under the IM2 jump.

- **Bank 35 (`SB_LAUNCH`)**: `launch.c` with `uart.c`, `nbboot.c`, `nbboot_next.c` and `proto/nbver.c` included at
  its end, at most 8,192 bytes (mapcheck): `nbboot_next.c` maps the boot and ring pages into slot 7, so only slot 6
  holds the bank. **7,706 bytes, 486 free** (`launch.c` itself about 900; `nbb_pages` compiled out, `NBB_NO_PAGES`).
  It calls resident code only: `esx_call`, `kbd_ui_pop`, `nr_read`, `nr_write16`, `cr_send` and the library
  `__divuint_callee`, `memcmp`, `memset`, `strlen`, which SLOOP links already (checked from the listing and the map).
- **Bank 36 (`SB_LSCREEN`)**: `lscreen.c`, the texts of spec 7 and the install screen, at most 8,192 bytes (mapcheck,
  as bank 35). **3,565 bytes, 4,627 free.** It calls `scr_fill`, `scr_text` and `scr_tfill` only.
- **The launch block and `nbb` in bank 5.** The two banks never call each other; main calls bank 35 (`launch_frame`),
  then bank 36 (`lscreen_frame`) with what it returned (`main.c` `lframe`). They meet in `LV` at 0x5400 (`lv_t`, 116
  bytes: the bytes of `nbb` a screen shows, the frames left of the NB-E10 warning, the two versions of the question, the status text, the pages main took),
  which no bank swap hides. `nbb` itself (400 bytes) is at 0x5480-0x560F (`launch.c` defines `nbb` as the `nbb_t` at `NBB_ADDR`, so
  `NBB_ADDR` in `launch.h` is its only address), not in bank 35:
  - bank 35 held 7,870 bytes of code with `nbb` banked: with `nbb` in it, 8,270 was over its 8,192 (`nbb` at a
    fixed address at the end of slot 6 would have left 7,792 for the code); at the fixed address the code is 7,706;
  - a banked `nbb` does not link: zsdcc reaches its fields by splitting the address into bytes (`(_nbb+267) / 256`),
    which z80asm refuses for a bank address (the trap above). A fixed 16-bit address avoids it.
  Bank 5 from 0x5400 to the IM2 jump at 0x5757 was free: the tilemap ends at 0x53FF and the stack, measured at most
  about 260 bytes deep from 0x6000 (0x5EFB), would have to run through the IM2 table (0x5800-0x5900) first. It is
  not zero at the start (the NEX loader leaves bank 5 as it was): `launch_mode` clears `LV` and `nbb`. Both are at
  0x4000 or above, as `esx_call` wants for the registers (`nbb.r`) and the buffers.
- **The Z80 CRC of `nbboot_next.c`** took the high byte of its table addresses as `sym / 256` too; it now loads them
  whole and adds the index with the Z80N `ADD HL,A`: **301 T-states a byte** (323 before), checked against zlib under
  z88dk-ticks (`123456789`, and 4 KB fed in three pieces with an empty one).
- **`mb_alloc_page` stays resident-called.** The IDE_BANK call behind it pages RAM 7 into 0xC000 while it runs, so a
  bank in slots 6 and 7 must not call it. Main takes the boot page and the four ring pages after `mb_open` straight
  into `LV.page`, and `launch_choose` hands them to `nbb`.
- **Resident: 201 -> 145 bytes free (56 used by task 6; with task 5's 12, 68 of the plan's 80).** Per symbol against
  ef76df6: `main` +44 (`launch_mode`, the pages into `LV.page`, `launch_choose` and the install loop, `lframe` in the
  main loop for the status bar), `lframe` +23, `frame_wait` +20 (the heartbeat, which `main` lost, so the install
  loop moves it too), `app_launch_ms` +2, `__z_fd_nex` +1, `act` -6 (ENTER is `launch_enter`, which sends `SLC_REC`
  itself once connected), the NO PI text -28 (bank 36 now).
- **`__z_fd_nex`** (`main.c` `_z_fd_nex`, 0xFF in the build) at 0xB690; the NEX header names it at bytes 140-141
  (read back with `nexfile`). The NEX holds banks 2 and 24 to 36: 229,888 bytes; the release 607,012.
- `BANK_34` 6,547 -> 6,647 (the version on ABOUT); `BANK_31` 8,135 -> 8,150, 42 free (`files_frame` says whether a
  job runs).
- **The dial rings before the launch (KS3, step 7.2).** The first full draw of TRACKS ran `ring_init` (`tracks.c`),
  over 255 ms (`app_full_ms` stopped at 255, against 82 for the later full draws). After an install nextboxd is already
  attached when TRACKS first draws, and APP_HB did not move for that draw and the frame after it, so nextboxd
  detached on the heartbeat (400-500 ms) and attached again 0.34 s later. `tracks_prep` now lays the rings out from
  `main` after `scr_init`, before `launch_choose` and the first `frame_wait`, while nothing can be attached; the first
  full draw calls it too and then does nothing (`test_prep_first`). Resident 145 -> 137 free, `BANK_24` 84 -> 82.
- **NR 0x7F waits for the launch (KS3, step 7.6).** A running release nextboxd attached to the app while the question
  was up (the question loop moves APP_HB, and mb_open had published NR 0x7F). For the install screen `launch_choose`
  now writes NR 0x7F = 0xFF (`nbb_hw_nr7f`, bank 35): it is published again at NB-E0 or NB-E10 (`nbboot.c`, as
  before) or by BREAK on a failure (TRACKS without the Pi), never on KEEP. A start and the dev path keep what mb_open
  wrote, so a running nextboxd links at once (`test_nr7f_published_when_decided`). `BANK_35` +19 bytes; resident
  unchanged.
- **The KS3 run of plan 6 task 6, step 7 (2026-12-13, the app at ea02a5d; `build/t6-step7`).** Times are frames of
  the app (`app_frames`, 20 ms) and `app_launch_ms` (kbd_ticks at the first attach) read over pidbg by a read-only
  probe:
  - 7.2 install (no nextboxd on the Pi): COPY 4 -> 100 % in 12.2 s (about 42 ms frames: an 8 KB write or read back
    each frame), the line 382 bytes, `app_launch_ms` 5,489, `current` and the binary written, NEXTBOX.NEX ea02a5d.
  - 7.3 start, ours running: linked at frame 9, `app_launch_ms` 991, nothing typed on the console.
  - 7.4 start, none running: CHECK, the line typed in about 12 frames, STATE 1 61 frames after it, STARTING NEXTBOXD,
    linked at frame 91, `app_launch_ms` 2,625, no SEND.
  - 7.5 repair (the binary removed): SEND 0 -> 100 % in 2.73 s over 79 frames (about 35 ms each: one 8 KB esxDOS read
    of a chunk in a frame), SAVE, START, linked at frame 188, `app_launch_ms` 4,568; the binary back with its SHA-256.
    Only `current` removed: the loader rewrites it from the binary (STATE 3, no SEND).
  - 7.6 old.nex v0.0.1 over ea02a5d: the question, ask NBV_UNKNOWN; ENTER installed v0.0.1. mid.nex v0.0.2 over
    v0.0.1: no question, installed. old.nex under v0.0.2: IT IS OLDER (NBV_LOWER); BREAK, NOTHING CHANGED, the soft
    reset; the Pi folder identical before and after, and the next start found NEXTBOX.NEX v0.0.2, no question.
    With the release daemon running (and attached), CHECK took about 7.5 s from the line to STATE 1, against 1.2 s
    with none: STATE 1 is the loader first write, so the time is stage 1 (python3, then stage 2 read and inflated)
    on the one-core Pi Zero while the attached nextboxd renders at SCHED_FIFO (75 % of the CPU at O2). With NR 0x7F
    taken back the running daemon stays idle (NR 0x7F read every 250 ms), so this wait should go back to about 1 s.
  - 7.7 dev (`make run-next` without the hook, run-pi stopped the release v0.0.2 daemon): `ui OFF`, attached, `make
    smoke` OK (216 events, 0 xruns, 0 link errors, key to DAC 8.65 ms at most).
  - Full draws 81-82 ms, `app_draw_max` 37 after linking. The first full draw of TRACKS read 255 (the ring layout,
    above).
- **Confirmed on the KS3 with the ca02265 release (2026-12-13, logs `build/t6-step7/c1-*` to `c3-*`).** v0.0.2 started
  so its release nextboxd ran; then the ca02265 app with C:/DEV/nextbox-sloop.nex: the question (NBV_UNKNOWN) stayed
  up about 6.5 minutes and the running nextboxd never attached (NR 0x7F 0xFF). ENTER: the line typed 0.25 s after
  CHECK began, STATE 1 1.3 s after the line (7.5 s before 0c441a8), SEND 2.9 s, then SAVE, START, ATTACH, COPY,
  INSTALLED; `app_launch_ms` 13,446. ENTER on INSTALLED: TRACKS, linked, the first full draw 83 ms (255 before
  75feaa6) and no heartbeat detach in the Pi log; `current` names ca02265 with the dist SHA-256. Back on the dev loop
  (run-pi stopped the release daemon, a dev push at ca02265): attached, `make smoke` OK (216 events, 0 xruns, 0 link
  errors, key to DAC 8.65 ms at most).
- mapcheck (0c441a8): resident 137 free (0x8000-0xBE77), `BANK_24` 82, `BANK_35` 467 free of 8,192.
- mapcheck (task 6 commit): resident 145 free (0x8000-0xBE6F), `PAGE_56` 25, `BANK_24` 84, `BANK_25` 10,508, `BANK_26`
  375, `BANK_27` 4,149, `BANK_29` 4,974, `BANK_30` 154, `BANK_31` 42, `BANK_32` 564, `BANK_33` 1,959 free of 13,568,
  `BANK_34` 8,713 free of 15,360, `BANK_35` 486 free of 8,192, `BANK_36` 4,627 free of 8,192.

## Open items

- **TRACKS (done in T16, without a per-screen style table).** The track number of an unselected track is a glyph
  tile drawn in `ART_FULL` on `ART_DIM` (`scr_glyph_art`); the level bars of unselected tracks use `TL_BAR_G3`;
  the dials are drawn (above). The tilespike screen 2 is not updated: it draws the redefined step and bar tiles
  in its old cells.
- **File I/O (milestone 4).** Settled by Plan 4 task 1: see "The ULA and the ROM" above.
