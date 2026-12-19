# The Next app: the memory map

How the app (`firmware/sloop/next/`, built as `nextbox.nex`) lays out the Next's memory, and the rules that keep it
so. `mapcheck.py` (`tools/`) runs after each link, prints the free bytes of each part below and fails the build
when a limit is broken. The figures are its output on the current build.

## The slots

The Z80 sees 64 KB through eight 8 KB MMU slots (NR 0x50-0x57). The app sets them like this:

| CPU address | Slot | Page | What |
| --- | --- | --- | --- |
| 0x0000-0x0FFF | 0 | 56 (bank 28, lower half) | the **shared page** `PAGE_56` (org 0x0000): `names.c`, `shared.c`, `vals.c`, `applink.c` |
| 0x1000-0x1FFF | 0 | 56 | the four **pattern copies**, 1,024 bytes each (`shared.h` `PAT(k)`) |
| 0x2000-0x3FFF | 1 | the mailbox page (from NextZXOS) | the **NBNX v5 mailbox** (`MB` = 0x2000); it hides the upper half of the ROM |
| 0x4000-0x53FF | 2 | 10 (bank 5) | the **tilemap**: 80 x 32 cells of 2 bytes (tile, attribute) = 5,120 bytes |
| 0x5400-0x547F | 2 | 10 | the **launch block** `LV` (`launch.h` `lv_t`, 118 of 128 bytes) |
| 0x5480-0x560F | 2 | 10 | **`nbb`**, the state of the launch (`nbboot.h`, `NBB_RAM` = 400 bytes) |
| 0x5610-0x567F | 2 | 10 | **`nbf`**, the state of the files step of the launch (`nbfiles.h`, `NBF_RAM` = 112 bytes) |
| 0x5680-0x5FFF | 2 | 10 | the **stack** (SP starts at 0x6000), with the IM2 jump at 0x5757 and the IM2 table at 0x5800-0x5900 in it |
| 0x6000-0x7FFF | 3 | 11 (bank 5) | the **tile definitions**: 256 tiles of 32 bytes (4 bits a pixel) = 8 KB |
| 0x8000-0xBEFF | 4, 5 | 4, 5 (bank 2) | the **resident** area: code, rodata, data and BSS (z88dk ORG 0x8000) |
| 0xBF00-0xBFFF | 5 | 5 | 256 bytes of margin under the window |
| 0xC000-0xFFFF | 6, 7 | 2 n, 2 n + 1 (bank n) | the **screen window**: the bank of the screen being called, n = 24-27 and 29-36 |

- **Bank 5** holds the tilemap and the tile definitions together. The CPU sees all of it at 0x4000-0x7FFF where
  the NEX loader maps it, so the app draws without paging, and the tilemap reads it from block RAM. Bank 7 is free.
- **The launch block, `nbb` and `nbf`** sit in bank 5 between the tilemap (ends at 0x53FF) and the IM2 jump
  (0x5757), at fixed addresses: `LV_ADDR` 0x5400, `NBB_ADDR` 0x5480, `NBF_ADDR` 0x5610 (`launch.h`). No bank swap
  hides them, and all three are at 0x4000 or above as `esx_call` requires of its buffers. Build guards check the
  layout: `lv_fits` (`launch.h`: `LV` ends at or before `NBB_ADDR`), `l_nbb_fits` and `l_im2` (`launch.c`:
  `NBB_ADDR + NBB_RAM` is at or under `LV_END`, which is the IM2 jump of `kbd.asm` for `KBD_IM2_I` 0x58), and
  `lf_nbf_fits` (`lfiles.c`: `nbf` starts at or after the end of `nbb` and ends at or under `LV_END`; `nbfiles.c`
  checks `sizeof (nbf_t)` against `NBF_RAM`). 0x5680-0x5756 (215 bytes) stay free. `launch_mode` clears `LV` and
  `nbb` at the start (the NEX loader leaves bank 5 as it was); `nbf_begin` sets `nbf`.
- **The stack** has 0x5900-0x5FFF, about 1.8 KB, under the IM2 table. The deepest write measured was 0x5EFB (about
  260 bytes from 0x6000), with TRACKS, the cards, REC and STEPS drawn; NOTES, DRUMS, ERASE and the screens of banks
  30-36 were not measured. The bytes `mb_open` and `mb_alloc_page` push stay in 0x5F00-0x5FFF, which relies on
  NextZXOS IDE_BANK leaving that area alone (it does on the KS3); otherwise `REGISTER_SP` would go back to 0xBFE0 and
  the resident area would have to end below about 0xBE00. Nothing guards it in hardware: an overflow runs into the IM2 table and jump (the next
  interrupt crashes the app), then `nbf`, `nbb`, `LV` and the last tilemap rows. The stack stays below 0xC000, as the
  NextZXOS IDE_BANK call in `mb_open` requires (+3DOS pages RAM 7 into 0xC000-0xFFFF while it runs).
- **The IM2 table** is at 0x5800 because the app builds with `-DKBD_IM2_I=0x58 -Ca-DKBD_IM2_I=0x58` (both flags:
  with the C flag alone `kbd.asm` keeps 0xFE). The map shows `IM2_TABLE` = 0x5800 and `IM2_JP` = 0x5757.
- **A cell past row 31 would land in the stack.** `scr_tile`, which every drawing call goes through, ignores any
  cell outside 80 x 32, and `scr_glyphs` never defines a tile past 255 (tile 256 would be 0x8000).
- **The shared page** is at org 0x0000 (`#pragma output CRT_ORG_PAGE_56 = 0x380000` in `zpragma.inc`; z88dk defaults to
  0xC000) and is mapped by `shared_map` (`screens.c`, resident: the page cannot map itself) right after
  `kbd_start`. An NMI with RAM in slot 0 jumps to 0x0066, into the name tables of `names.c`: an NMI is fatal (the
  ROM's handler would need the system variables the app overwrites).
- **The mailbox is in slot 1**: every app file builds with `-DMB_SLOT=1` (`next/app.mk`). `mailbox.h` defaults to
  slot 3 (0x6000), which bank 5 needs here for the tile definitions.
- **The NEX** holds banks 2 and 24 to 36 (229,888 bytes), and in a build with the picture (`PICTURE=1`: a release, or
  `LAUNCH_DEVFILE` set) banks 37 to 39 as well (49,152 bytes more).
  `nxdev push` refuses a NEX with a bank over the dev page.
- **The pages from NextZXOS.** `mb_open` takes the mailbox page (published in NR 0x7F), the two bulk pages
  (`mb_bulk[2]`, 8 slots of 2 KB) and the three NBNX v5 file pages (`mb_file[3]`, `NBNX_FILE_PAGES`). Main then takes
  a release launch's five pages into `LV.page` and the OPEN list page (`app_list_page`, 0 when there is none: OPEN
  says NO MEMORY), all before `kbd_start`. Every page goes through `pg_ok`, which refuses a page that a bank of the
  NEX uses: a release reads the bank table of its own NEX (`mb_nex_banks`), the dev loop the launcher's copy
  (`pg_dev_banks`).

NR values the app leaves set:

- MMU 0x50-0x57: 56 (shared page), 0xFF (ROM, until `mb_open` maps the mailbox), then 10, 11, 4, 5 and the screen
  bank in 0x56/0x57 (48/49 on TRACKS, 50/51 on the SAVE pages and so on: 2 n, 2 n + 1). NR 0x7F is the mailbox page.
- NR 0x6B = 0xC0: tilemap on, 80 x 32, attributes, the first tilemap palette, 4-bit tiles, 256 tiles. NR 0x6C = 0,
  NR 0x6E = 0x00 (map at bank 5 + 0x0000), NR 0x6F = 0x20 (definitions at bank 5 + 0x2000), NR 0x4C = 0x0F
  (transparent index 15), NR 0x4A = 0 (black fallback), NR 0x2F-0x31 = 0 (no scroll), the tilemap clip window
  full (0, 159, 0, 255).
- NR 0x68 bit 7 set: the ULA off. Its pixel memory (0x4000-0x57FF) is the tilemap and its attributes
  (0x5800-0x5AFF) are in the stack area, so it cannot stay on.
- NR 0x07 = 0x03: 28 MHz. Interrupts: `kbd_start` clears NR 0xC0 but bit 3 and NR 0xC4 bits 0-1 (read back 0x0C and 0x80), sets NR 0x68 bit 4,
  NR 0xC5 = 0x01 and I = 0x58;
  CTC 0 runs at 1,003 ticks a second (`kbd_ticks`).
- The mouse pointer sets NR 0x15 = 0x03 and NR 0x4B = 0xE3 (below).

## The ROM and esxDOS

- **The ROM is gone while the app runs.** The system variables, the BASIC area and the NextZXOS paging stubs
  (0x5B00-0x5CFF) are inside the stack area and the tile definitions, and the mailbox in slot 1 hides ROM
  0x2000-0x3FFF. So the app builds with `-startup=31` (z88dk's terminal reads the ROM font at 0x3D00), and no ROM
  or NextZXOS call is made after `mb_open`. `mb_open` with `MB_SLOT` below 2 turns interrupts off before it maps
  the page; `kbd_start` turns them on in IM2. `mb_alloc_page` maps the ROM back into the mailbox slot for its
  NextZXOS call and the mailbox page after it.
- **The one exception is esxDOS file I/O, through `esx_call`** (`platform/next/common/esx.{asm,h}`, 193 bytes of
  code and 14 of data and BSS). It sets FILE BUSY, turns interrupts off, masks the CTC interrupt (NR 0xC5 = 0),
  selects ROM 3 (NR 0x8E = 0x03: the DivMMC entry at 0x0008 maps esxDOS in only with the 48K ROM there), maps the ROM
  into slots 0 and 1, does `RST 0x08` with the function code after it (the pointer argument in IX), then restores
  NR 0x8E, the app's pages, NR 0xC5 and interrupts, and clears FILE BUSY. The area 0x5B00-0x5CFF is not touched by
  esxDOS, so data or stack there is safe across a call, and a call adds almost nothing to the stack depth.
- Measured on the KS3: the longest esxDOS call 77 ms (a mkdir that made a folder); create 52 ms, rename 63 ms,
  unlink 22 ms, opendir 10 ms, close 8 ms, write 7 ms (512 bytes), read 2 ms, readdir 2 ms. `kbd_ticks` stop during a
  call, so the call times come from CTC channels 1 and 2 counting channel 0.
- nextboxd detaches when the heartbeat stands still past `MB_HB_TIMEOUT_US` (500 ms), or past
  `MB_FBUSY_TIMEOUT_US` (3 s) while FLAGS has FILE BUSY. So every frame of the app, and every call inside it, stays
  well under 500 ms, and a file call under 3 s.
- `M_GETDATE` returns carry on the KS3: there is no clock.

## The resident area

Code, rodata, data and BSS run from 0x8000 to `__BSS_END_tail` = 0xBE4E in a dev build, **178 bytes free** under the
0xBF00 limit, and to 0xBDCB in a release, 309 free: a dev build carries the platform emulator mode (`NB_EMU`,
`platform/mk/next.mk`), a release does not. What lives there is what maps the banks (`screens.c`, `screentab.c`),
the main loop (`main.c`), the keyboard and mouse, the drawing primitives (`scr.c`), `esx_call`, the keys and dials,
the hold (`hold.c`) and the bulk copy (`bulk.c`), and all C data and BSS: zsdcc places data only in the resident
sections (no `bssseg` pragma). A variable that one bank alone uses is reserved in an assembly file in that bank's
section instead (the `*_ram.asm` files below), so it costs the bank, not the resident area.

`__z_fd_nex` (`main.c`) is in the map at 0xB66D in a dev build (0xB5EC in a release): appmake writes its address
into the NEX header (bytes 140-141), and the NEX loader writes the handle of the open file there. `mapcheck` fails
when the map has no such symbol.

## The screen window and the banks

A screen group is a z88dk `BANK_n` section (org 0xC000), placed by `#pragma codeseg BANK_n` and
`#pragma constseg BANK_n` at the top of its file (under `#ifdef __SDCC`). Only code and rodata move. `screen_bank`
(`screens.c`, resident) writes NR 0x56 = 2 n and NR 0x57 = 2 n + 1 with `nextreg` instructions, so the interrupt may
come at any point. Main reaches a screen through its row of `screen_tab` (`screens.h`, `screentab.c`):
`screen_map(s)` maps the bank of row s, then main calls an entry of the row (`draw`, `key`, `help`, `status`,
`leave`) while it is mapped. Where a row needs more than its arguments, its entry is an adapter in its own bank that
reads the resident state of `main.c`.

The banks, as `mapcheck` prints them (the limit is 16,384 bytes unless noted; free is the limit less the section):

| Bank | Pages | `screens.h` | Sources | Bytes | Free |
| --- | --- | --- | --- | --- | --- |
| 24 | 48, 49 | `SB_TRACKS` | `tracks.c` (with `ring_at`, `tracks_ram.asm`, 194 bytes), `rec.c` | 16,373 | 11 |
| 25 | 50, 51 | `SB_CARDS`, `SB_LFILES` | `cards.c` (the SAVE pages), `lfiles.c` with `nbfiles.c` and `nbfiles_next.c` (the files step); limit 15,872 (`lfiles_buf` at 0xFE00) | 8,582 | 7,290 |
| 26 | 52, 53 | `SB_LAYERS` | `steps.c`, `erase.c` (its variables in `erase_ram.asm`, 40 bytes) | 16,009 | 375 |
| 27 | 54, 55 | `SB_DRUMS`, `SB_MODEL`, `SB_LMAP` | `drums.c`, `model.c`, `lmap.c`; the state buffers (`model_ram.asm`, 292 + 272 bytes) | 12,363 | 4,021 |
| 29 | 58, 59 | `SB_NOTES` | `notes.c` (bank 28 is the shared page) | 11,412 | 4,972 |
| 30 | 60, 61 | `SB_SONG` | `savel.c`, `song.c` (`song_ram.asm`), `lpunch.c`, `lroll.c`, `lkey.c`, `lmix.c`, `keybed.c` | 16,281 | 103 |
| 31 | 62, 63 | `SB_FILES` | `files.c` with `farea.c` (`files_ram.asm`, 602 + 34 bytes); limit 8,192 | 8,167 | 25 |
| 32 | 64, 65 | `SB_OPEN` | `open.c`, `saveas.c` (`open_ram.asm`, 324 + 13 bytes); limit 8,192 | 7,752 | 440 |
| 33 | 66, 67 | `SB_PAGES` | `pages.c` (`pages_ram.asm`); limit 13,568 (buffers at 0xF500) | 11,805 | 1,763 |
| 34 | 68, 69 | `SB_HOME` | `home.c` (`home_ram.asm`); limit 15,360 (buffers at 0xFC00) | 6,744 | 8,616 |
| 35 | 70, 71 | `SB_LAUNCH` | `launch.c` with `uart.c`, `nbboot.c`, `nbboot_next.c`, `proto/nbver.c`; limit 8,192 | 8,004 | 188 |
| 36 | 72, 73 | `SB_LSCREEN` | `lscreen.c`: the texts of the launch and the install screens; `lpic.c` and `lpic_ram.asm`: Layer 2, the copper, the picture; `mouse_init.c`: the pointer sprite, set up once after the launch (its arrow tables stay resident); limit 8,192 | 6,853 | 1,339 |
| 37-39 | 74-79 | | the header picture (`lpic_data.asm`), 16,384 bytes each, in a build with `PICTURE=1` only | 16,384 | 0 |
| 56 | 56 | `PAGE_56` | `names.c`, `shared.c`, `vals.c`, `applink.c`: 0x0000-0x0FE7, limit 0x1000 | | 25 |

Banks 34 and 36 hold the version text (ABOUT, the install screens), so they move by a byte per character of VERSION:
the figures are for an 18-character VERSION, `v0.6.1-NN-gHHHHHHH`, the default of `make release` on a clean tree
(`git describe`).

The tight parts are the resident area, the shared page, and banks 24, 26, 30, 31 and 35.

**Banks 9 to 11** (pages 18 to 23) are the install buffer: the install screen copies the picture into them line by
line and Layer 2 shows them (NR 0x12 = 9). The NEX holds no byte of them (`mapcheck` fails if the map does).
NextZXOS keeps these 16 KB banks for its Layer 2 screen. The app checks every page it takes from NextZXOS against
them, the mailbox page, the OPEN list page, the bulk pages, the file pages and a release launch's pages
(`lpic_allowed`, `lpic_pages_ok`: the page guard), and shows no picture if one is in pages 18 to 23. The picture
window is black then (`lscreen.c`): the stripes show in the border, and the messages as usual.

**Layer 2 and the copper.** The install screen and the splash turn Layer 2 on (NR 0x69 bit 7, 256 x 192 in NR 0x70 = 0,
the Layer 2 palette from `nextbox_pic.h`) and program the copper with a list built each frame, `lpic_cop`, at 0xE000
in page 73 (`lpic_ram.asm`; the copy of a line maps other pages into slot 7 and puts page 73 back). The list sets the
fallback colour (NR 0x4A) per line for the border stripes. NR 0x15 = 0x08 while the install screen is up (the tilemap
over Layer 2, the sprites off); `lpic_end` sets 0x03 again. Layer 2 and the copper are off outside the install screen
and the splash (`lpic_hide`). The tape sound of the install screen uses AY 1 (Turbosound, port 0xFFFD with 0xFF),
tone A only (R7 = 0x3E, volume 12); `lpic_hide` silences it (R8 = 0, R7 = 0x3F). The splash shows banks 37 to 39
themselves (NR 0x12 = 37) with NR 0x6B = 0, nothing copied.

**The limits:**

- Banks 31, 32 and 35 hold at most 8,192 bytes, so only slot 6 holds them: slot 7 is their data window, a file
  page for `files.c`, the list page for `open.c`, the boot and ring pages for `nbboot_next.c`. `mapcheck` holds bank 36
  to 8,192 as well.
- The list page of OPEN holds an index of 2 bytes a record (510 for `OPEN_MAX` 255), then the records of 9 bytes and the
  name: 156 names of 40 characters or 255 of 21 fill it (`open.h` `OL_*`).
- Bank 25 holds at most 15,872 bytes: the buffer of the files step of the launch, `lfiles_buf` (`lfiles_ram.asm`,
  512 bytes, `nbfiles.h` `NBF_BUF`), is at 0xFE00-0xFFFF in its second page, past the section. It is a fixed address
  (a `defc`, as `home_ram.asm` does), not bytes of the section: `nbfiles.c` takes the high byte of the buffer
  address, which zsdcc writes as the address / 256, and z80asm refuses that for a bank address.
- Banks 33 and 34 run past 8 KB: their code can reach their buffers in the second page of the bank (slot 7), at
  0xF500 (the image `pages_img`, the image drawn (`pages_old`), the line, the graph columns, the tall glyph cache) and at 0xFC00
  (HOME's image and line). `pg_fetch` (`applink.c`, assembly) copies the page image from the second bulk page, which
  it maps into slot 6 for the copy, so nothing else maps slot 7 while those screens run.
- Bank 36 calls only the resident `scr_*` (`scr_text`, `scr_tfill`, `scr_tiledef`) and `kbd_ui_pop`. It writes the
  registers with the NEXTREG instruction (`lpic.c`: `ZXN_NEXTREG`, `ZXN_NEXTREGA`), not `nr_write16`, and zsdcc
  inlines its `memset` and `memcpy`.
- Bank 25 holds `cards.c` (the SAVE pages) and `lfiles.c` (the files step, with the platform `nbfiles.c` and
  `nbfiles_next.c`), which never call each other: main maps it for a SAVE page call or for `lfiles_frame`. The files
  step calls only `esx_call` (zsdcc inlines its copies and its 32-bit shifts).

**Variables in a bank.** The `*_ram.asm` files put a struct's bytes in the section of the bank (`SECTION BANK_n`,
`defs`); a typedef in the C file fails the build when the struct outgrows them. They are zero when the NEX loads
(the bank image), survive a screen switch since nothing else uses that bank's RAM, and are read only while the bank is
mapped.

**The rules:**

- **Banks never call each other.** A bank calls resident code and the shared page only; the shared page calls
  resident code only. What more than one bank calls goes to the shared page (`names.c`, `vals.c`, `applink.c`); what
  only resident code and the page call stays resident (`hold.c`, `bulk.c`). Data a bank hands to resident code must
  stay valid while that bank is mapped. Bank 35 (`launch_*`) and bank 36 (`lscreen_*`) meet in `LV`, which main reads
  and passes between them (`main.c` `lframe`).
- Code that maps a page into slot 6 is resident or in the shared page, never in a bank: `al_slots` (`applink.c`) maps a
  bulk page for the pattern copy, and `pg_fetch` the second bulk page for the page and HOME images, then the first
  page of the screen bank back. This is why `applink.c` is in the shared page.
- Bank 35 (`launch_*`), bank 36 (`lscreen_*`) and bank 25 (`lfiles_frame`) meet in `LV` and `nbb` in bank 5: main
  calls bank 25, then 35, then 36 in each `lframe`.
- `mb_alloc_page` and the IDE_BANK call behind it are resident-called only: they page RAM 7 into 0xC000, so a bank in
  slots 6 and 7 must not call them. Main takes the boot page and the ring pages straight into `LV.page`.
- **No apostrophes** in a z88dk source or in any header it includes (`nextbox_logo.h` and `nb_release.h` too): the
  pragma pre-pass of z88dk chokes on them, comments included.
- **Pragmas come before the includes** (`codeseg`, `constseg`): a static header (`theme.h`, `tiletext.h`, the
  `sloop_ids.h` tables) is compiled into the file that includes it, so each bank that includes it has its own copy,
  in its own section. `sloop_ids.h` and `sloop_bank.h` keep a copy of their tables in every file that includes them,
  used or not: `SL_IDS_NO_NAMES`, `SL_IDS_NO_LANES`, `SLB_NO_TABLES` and `SLB_NO_ENGINE` leave out what a file does not
  use.
- **A banked table is reached through a function.** In a bank the symbols carry the page in their upper bits
  (`_tracks_draw` = 0x30D85A: page 0x30, address 0xD85A). A 16-bit load truncates that correctly, but zsdcc
  sometimes takes the high byte of an address as `sym / 256`, which z80asm refuses (and the build fails on any
  warning). So a table or a banked address is walked by a pointer or taken from a small function (`cols`,
  `canned_at`), and anything that needs a plain 16-bit address (`nbb`) is at a fixed address, not in a bank.
- zsdcc works a static struct out in far fewer bytes than one through a pointer (`mouse.c`, `applink.c`, `vals.c`
  keep a static copy, moved in and out with `ldir`). Byte arithmetic that promotes to int costs a shift loop and a
  signed compare, so it is cast to `uint8_t`. A chain of `if`/`else` on one value hits warning 110 as a `switch`
  does, so such a choice goes through a table of functions. Check the listing when a loop variable feeds an
  address: sdcc made `y - HM_ROW_Y(i) + 1` over a loop into `y - 7 + 8 i`, so `home_row` steps a `top` byte instead.
- The library `memmove`, `memcmp` and `strcat` are resident when linked (96 bytes for the three): bank code avoids
  them (bank 35 links `memcmp`, `memset`, `strlen` and `__divuint_callee`, which the resident code already has).

## The tiles

A tile is 8 x 8 pixels at 4 bits, 32 bytes. Tile numbers 0-255 index the definitions at 0x6000.

- **0-95: the font**, ASCII 32-127, ink 1 on background 0. The app font is unscii-8 (public domain,
  `tools/fonts/unscii-8-ascii.hex`; sources and licences in `tools/fonts/README.md`): `tools/gen_nextfont.py` writes
  `$(GEN)/sloop_font8.h` (`sl_font8[96][8]`, 768 bytes, in `scr.c`). `module.mk` makes it from
  the unscii file (`--source unscii`); `gen_nextfont.py` also reads `font8x8` and reduces Terminus Bold 8 x 16
  (`or`, `or-fixed`, `even`, `odd`). Glyphs use rows 0-6 (row 7 blank but for descenders), so text on the row under
  other text has one blank pixel row between them, and a badge (black on a colour) has its ink up to the top edge. Code 127 is the solid
  square (6 x 6), tile 95: the fill of the DELETE ring (`hold.h` `HOLD_CH_FULL`).
- **96-162: the art** of `scr.c` (`TL_*`, `TL_COUNT` 163): the block and half block, the playhead, the quarter rings
  and `RING_OFF`, the white frame corners and edges, the rule, the lights, the step cells (6 x 11 pixels over two
  rows, `TL_STEP_*` and `TL_STEP_*_LO`), the level bars (`TL_BAR_ON/G3/OFF`, `TL_BAR_P(n)` filled n pixels of 8),
  the frame top on a rule row, and `TL_SOLID` + i (colour index i over the whole cell, 124-138). REC redefines tiles 102-109 (`TL_RING_*`, which
  no screen draws as rings) as its red frame and rule (`rec.c` `TR_FRAME`) on each full draw.
- **163-255: the screen's own.** Each screen defines them as it likes (`scr_tiledef`, `scr_glyphs`), on each full draw:

  | Screen | Tiles |
  | --- | --- |
  | TRACKS (`tracks.c`) | 163 the transport (3 x 2), 169 the section letters A-D on DIM, 173 the track numbers on DIM (`TRK_POOL0`), 177 the BPM digits (2 x 2), 189 + 16 k the four dial rings, 253-254 the red disc |
  | REC screens (`rec.c`) | a pool from 173 to 255 (83 tiles): the donut or disc, the title and the lines, the numbers at the end. Each cell is made once and shared by the cells that look alike; the numbers that change take the end of the pool and empty it alone when it runs out |
  | NOTES, PATTERN (`notes.h` `NT_*`) | 163 to 253: empty and line cells, the shapes top and bottom, the beat shapes, the playhead cap, the transport, the card box, the rules and bars |
  | SAVE pages (`cards.c`) | 163 the box with the frame (8), 172 the transport (2), 174 the box without (8) |
  | page screens (`pages.h` `PG_T*`) | 163 the G3 box, 169 the G2 box, 175 the white frame, 181 the transport, 183 the levels (8), 191 the keys (2), 196-255 the tall glyph pairs (30) |
  | HOME (`home.h` `HM_T*`) | 163 the knob bar and the quarter cells (up to 15), 179 the medium glyphs of the tab line (20 pairs) to 218 |
  | ABOUT (`home.h`) | 164-187 NEXTBOX at 2 x (`HM_TNAME`, 6 kinds of 4), 219-255 the logo (`HM_TLOGO` = 256 - `NB_LOGO_NT`) |
  | the install screens (`lscreen.c`) | 255 the transparent tile (`LS_TCLEAR`, every pixel index 15): the cells outside the message panel (without the picture: outside the picture window) |

  A switch between HOME and ABOUT is a full draw: the rows first with the shared cells as spaces, then the tiles, then
  the rows again. Build guards keep the tiles under 256: `ab_tiles_fit` (`home.c`), `NT_END` (`notes.h`) and
  `SCR_GLYPHS_FIT` (`scr.h`).

  The tiles of the dial rings are placed only after their rings are drawn, so a screen that defined those numbers
  before shows no stray glyphs. The logo is `$(GEN)/nextbox_logo.h` (`tools/gen_logo.py` from
  `docs/logo/nextbox-64x32.txt`).

## The text styles

80 x 32 cells, each a tile and an attribute. The attribute holds a 4-bit palette offset in bits 7-4 (the mirror and
rotate bits are not used). In 4-bit mode each offset has its own 16 colours, and **each offset is one text style**:
index 0 its background and index 1 its ink. The table (`SCR_STYLES_M2`, loaded by `scr_init`):

| Offset | Name | Ink on background |
| --- | --- | --- |
| 0 | `PAL_WHITE` | white on black |
| 1-4 | `PAL_T1`-`PAL_T4` | track full colour on black |
| 5 | `PAL_G3` | G3 on black |
| 6 | `PAL_G4` | G4 on black |
| 7 | `PAL_RED` | red on black |
| 8-11 | `PAL_INV_T1`-`PAL_INV_T4` | black on the track full colour |
| 12 | `PAL_INV_WHITE` | black on white |
| 13 | `PAL_REC` | white on red |
| 14 | `PAL_HELP` | G3 on G1 |
| 15 | `PAL_MSG` | white on G1 |

- **Art indices 2-15 mean the same in every style** (`ART_*`): 2 black, 3 white, 4 red, 5-8 G1 to G4; 9, 10, 11 the
  style's ramp, FULL, MID (two thirds) and DIM (one third) of its track for offsets 1-4 and 8-11, and white, G4 and
  G2 in the others; 12-14 spare (black); 15 the tilemap transparent index, which art never uses.
- Colours are RGB333, `round(c x 7 / 255)` per channel; the rounding is coarse at the dark end (G1 becomes
  36,36,36). `scr_styles(table)` loads 16 styles into all 256 entries of the first tilemap palette (NR 0x40/0x44,
  9 bits each), so a screen may load its own table.
- **COLOR** (`theme.h`): the page screens, the SAVE pages, HOME and ABOUT load the styles of the HOME theme on each
  full draw. MONO is `scr_styles_m2` itself; GREEN, AMBER, CYAN and RED take a copy with `PAL_G3` on step 1 of the
  theme, `PAL_G4` on step 4, `PAL_REC` as `TH_S2` and `PAL_HELP`, `PAL_MSG` on step 0, and `theme_styles` writes the
  theme's greys over indices 5-8. A later `scr_styles` writes the plain greys again, and a themed screen loads
  `scr_styles_m2` in its `leave` when the next screen has no theme.
- The install screens use the default styles. `LV.shown` is 1 from the first frame of the screen to `lpic_end`, which
  puts the display back as the app has it. ABOUT writes the logo's colours into indices 0-4 of `PAL_RED`, which
  nothing on it uses.
- **Dials**: a 270-degree ring in 16 tiles per dial (6 x 3 cells but the two at the bottom middle). Each ring pixel
  gets a pseudo-angle once (the diamond angle, no trigonometry), sorted, so a value change recolours only the pixels
  between the old and the new value; the pointer stops at radius 24, inside the ring (28), and is redrawn in black to
  erase it. `ring_init` keeps `ring_pos` (255 bytes) in the definitions of dial 0 (`TL_DIAL(0)`, 189-204) while it runs, and the
  first `dial_art` of each dial clears them. The layout is made once by `tracks_prep` from `main`, before the first frame wait.

## The mouse pointer

The pointer is hardware sprite 0, not a tile: pattern 0 is uploaded through port 0x5B (a 16-byte arrow, 8 x 8,
white with a black edge, in the top-left of the 16 x 16 pattern, 8 bits a pixel), so it takes no tilemap cell and no
bank 5 space, and a move is five port writes. `mouse_init` (after `scr_init`) clears the attributes of all 128
sprites, loads sprite palette entries 0x00 black and 0xFF white (NR 0x43 = 0x20, then back to 0x30), sets NR 0x4B =
0xE3 (transparent index), the sprite clip window to 0, 255, 0, 255, and **NR 0x15 = 0x03**: sprites visible, over
the border, layer order S L U (sprites over the tilemap). Sprite coordinates are the 320 x 256 of the tilemap,
border included, so a cell is 4 x 8 sprite pixels. The KS3 reads X 0, Y 0, buttons 0x0F without a mouse and does not
read 0xFF, so the pointer is hidden at the start, shows from the first read that differs from the one before, and
2 s of 0xFF hide it again.

## The release's pages

A release launches itself (`launch.h`): the app asks for pages before `kbd_start` (`LAUNCH_REL` = 5) and main takes
them with `mb_alloc_page` into `LV.page`:

- the **boot page**, 8 KB, which `nbboot.c` stages (the payload header copy, the ring list, the compressed loader)
  and whose address the launch line typed on the Pi console names, and
- four **ring pages** (`NBB_RING_WANT`), which the app feeds with the chunks of its own file while the Pi takes them
  (`NBB_ST_NEED`, `TAKEN`).

`nbboot_next.c` maps a boot or ring page into slot 7 (`NBB_WIN` 0xE000) for a peek, a poke, a CRC, or a file read or
write into it, and puts the page slot 7 held back; so the launch code and every buffer it passes (`nbb` included)
lie in slot 6 or resident or bank 5, never in slot 7. NR 0x7F is taken back (0xFF) for the install screens and
published again when the launch reaches its own attach point, so a running nextboxd does not attach while a question
is up. The launch's CRC runs at 301 T-states a byte on the Z80N (the table addresses loaded whole, the index added
with `ADD HL,A`).

**The files step.** After a launch that ends `NBB_OK` (an install or a start; also a start connected to a nextboxd
that ran already, before its line began), `lfiles.c` (bank 25) copies the files of the payload (`HOUSE ONE.nxb` for
`C:/NEXTBOX/SONGS`) to the card when no file of that name is there, through the platform `nbfiles.c`: its state `nbf`
at `NBF_ADDR` in bank 5, its 512-byte buffer at 0xFE00 in bank 25, and the NEX handle of the launch (`nbb.fd`), with a
seek of its own before each read that follows another place (before the head and before each entry; the reads of a
file's bytes follow in order). It writes each file as `~NBF.TMP` in the folder and renames it once its CRC-32
matches. It begins on the first frame of `lframe` with no file job, makes one esxDOS call a
frame (a read, a frame of CRC, a write: three frames for 512 bytes, so the 19,200 bytes of House One take about 125
frames, 2.5 s), and never runs in a frame with `nbb_frame`. While it runs, main calls no `files_frame`, `app_file`
says BUSY and starts nothing, ENTER makes no retry of the launch, and OPEN and SAVE AS read neither their folder nor
a header (`LAUNCH_FILES_RUN`, `launch.h`, which also names the two edges it accepts: a file job that starts in the
frame the step begins waits it out, and an attach pulse inside the step is missed for a Pi that is not fresh).

## What the draw times limit

The app keeps its heartbeat moving every frame (20 ms of `kbd_ticks`), and nextboxd detaches after 500 ms without it,
so no draw or call may take near that. Measured on the KS3 (`app_full_ms`, `app_draw_ms`, 28 MHz, z88dk-ticks for the
T-states):

- Full draws: TRACKS 79-91 ms (2.42 M T-states), REC 58-60 ms, PUNCH, ROLL, KEY and MIX
  35-47 ms, the page screens 61-93 ms (most 61-80), the SAVE pages 46-47 ms, HOME 47-50 ms, ABOUT 43 ms. From
  z88dk-ticks only (26.6 T-states a microsecond, the TRACKS rate, to 19.9, the slowest REC rate): STEPS 1.47 M
  (55-74 ms), NOTES 2.14 M (80-107 ms; 1.61 M stopped with an empty copy). The largest partial draw measured is
  56 ms (TRACKS just after REC closed a take); a step of a value 6-27 ms; an idle frame about 0.013 M T-states.
- The ring layout of TRACKS (`ring_init`) takes over 250 ms, so `tracks_prep` does it before the launch and the first
  frame wait, while no nextboxd can be attached; the first full draw then costs the same as the rest.
- The REC screens look their text tiles up by font bits before drawing, the discs a row of pixels at a time and a row
  of cells in one call (`scr_tiles`, `scr_tfill`), which holds a REC full draw to 1.5 M T-states (a
  call per cell would take 521 ms and detach nextboxd).
- The DELETE hold fills its ring in steps of `HOLD_STEP_MS` (143 ms), so its 13th square comes at 1,859 ms and the
  clear at 2,000 ms.
- OPEN builds its list a step a frame: one sort step of 12 records is at most 40 ms (156 names of 40 characters,
  reversed), a read step of 8 entries 14.5 ms of CPU and 25-30 ms with esxDOS, a header read 40-50 ms. The whole
  stepped sort of 255 names of 21 characters is 479 ms over 22 frames.
- Files: SAVE (19,200 bytes) 1.45-1.50 s, OPEN of a song 1.93 s, NEW SONG 0.85 s, the settings file read at start
  0.24 s; the longest call of `files.c` since start is kept in `files_tm` (`files.h`, 34 bytes in bank 31) and `make
  filesmoke` prints it (68 ms, a rename).
- The release's install: the copy of the NEX to the card runs at about 42 ms a frame (an 8 KB write or read back),
  the send of a chunk to the Pi about 35 ms a frame (one 8 KB esxDOS read).
