# Fonts of the Next app

`gen_nextfont.py` reads these files as data (it parses them; nothing here is compiled, included or run).

The two native 8 x 8 fonts are the candidates C and D of the tilespike font screen of the font comparison (plan 3
task 13F), next to SLOOP's Terminus reduced to 8 x 8 (A and B). The owner chose C at that comparison (2026-12-07):
`unscii-8-ascii.hex` is the app font since task 13G (`sloop_font8.h`). `4x6.bdf` is the medium text of the card
screen of plan 5b (`sloop_font46.h`, `next/pages.c`).

## unscii-8-ascii.hex

- **Font:** unscii 2.x, the 8 x 8 variant `unscii-8`, by viznut.
- **Source:** http://viznut.fi/unscii/unscii-8.hex (downloaded 2026-12-07).
- **Licence:** public domain. The unscii page says the variants other than the Unifont-derived ones are public
  domain. This is the plain `unscii-8`, the 8 x 8 variant.
- **What is kept:** the lines of U+0020..U+007F and U+25A0 (the solid square, shown as code 127), copied unchanged
  from the source file:

      grep -E '^0(00[2-7][0-9A-F]|25A0):' unscii-8.hex > unscii-8-ascii.hex

- **Format:** one glyph a line, `CODE:HEX`. The code is in hex; the 16 hex digits are 8 rows, MSB left.

## font8x8_basic.h.txt

- **Font:** `font8x8_basic` by Daniel Hepper, from the public domain IBM VGA fonts by way of Marcel Sondaar.
- **Source:** https://github.com/dhepper/font8x8 (`font8x8_basic.h`, downloaded 2026-12-07).
- **Licence:** public domain (its README and its header say so).
- **What is kept:** the whole file, byte for byte. Only the name changes (`.h.txt`), so no C build or source lint
  takes it for one of our headers. SHA-256
  `49d8df366296b203ca3211bc0672cf2a762135bf12710735b6292756b19dffd5`.
- **Format:** 128 entries (U+0000..U+007F) of 8 row bytes. The **LSB is the leftmost pixel**; the generator mirrors
  each byte to the MSB-left order of the app. Code 127 is blank there, so the generator draws the solid square of
  the Terminus OR font (5 x 4 pixels, rows 2..5) in its place.

## 4x6.bdf

- **Font:** X11 misc-fixed `4x6` (`-Misc-Fixed-Medium-R-Normal--6-60-75-75-C-40-ISO10646-1`), contributed by Janne
  V. Kujala, from Markus Kuhn's ucs-fonts (`4x6.bdf,v 1.5 2002-08-26`), as xorg `font-misc-misc` ships it.
- **Source:** xorg `font-misc-misc`, `4x6.bdf`. The xorg GitLab (gitlab.freedesktop.org/xorg/font/misc-misc) did
  not answer from here, so it was downloaded on 2026-12-11 from the GitHub mirror of that repository,
  https://github.com/freedesktop-unofficial-mirror/xorg__font__misc-misc (branch master, commit
  `8fabb91a796ff95d4c45f286c646c81109b70581`), file `4x6.bdf`.
- **Licence:** public domain. The font's `COPYRIGHT` property and the repository's `COPYING` both read "Public
  domain font. Share and enjoy."
- **What is kept:** the whole file, byte for byte (919 glyphs). SHA-256
  `dab0fc40105137bae55cd60c8f061c942787a4da21e44df28deca1525851a9c0`. The generator takes ASCII 32..126 and
  U+25A0 (as code 127) from it.
- **Format:** BDF 2.1; every glyph `BBX 4 6 0 -1` (ascent 5, descent 1), 6 rows of one hex byte each, MSB the
  leftmost pixel, the four low bits zero. `gen_nextfont.py --source 4x6` writes `sl_font46[96][6]` from it.
