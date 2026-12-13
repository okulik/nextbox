# Native 8 x 8 fonts

`gen_nextfont.py` reads these files as data (it parses them; nothing here is compiled, included or run).
`unscii-8-ascii.hex` is the app font (`FONT_METHOD=unscii`, the default in `module.mk`, makes `sloop_font8.h` from
it). `font8x8_basic.h.txt` is the other native font `FONT_METHOD` can pick (`font8x8`); the remaining methods reduce
SLOOP's Terminus Bold 8 x 16 to 8 x 8 (`or`, `or-fixed`, `even`, `odd`). The tilespike app shows four of them side
by side: OR, OR with hand-fixed glyphs, unscii-8 and font8x8.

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
