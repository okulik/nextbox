-- SPDX-License-Identifier: GPL-3.0-only
-- Pandoc filter of the manual (manual.yaml): the key reference (11-key-reference.md) wraps its table in
-- <div class="keyref">, which GitHub and Hugo show as the plain table. In the PDF that div prints in a smaller type
-- with tight, shaded table rows, so the whole reference fits on one A4 page; Pandoc's Typst writer makes the div a
-- block, so these rules end with it. The HTML keeps the div as it is.
function Div(div)
  if FORMAT ~= "typst" or not div.classes:includes("keyref") then
    return nil
  end
  div.content:insert(1, pandoc.RawBlock("typst", table.concat({
    "#set text(size: 9pt)",
    "#set par(justify: false, leading: 0.5em)",
    "#set table(inset: (x: 4pt, y: 3.5pt), fill: (_, y) => if calc.even(y) and y > 0 { luma(238) })",
    "#show raw: set text(size: 1.05em)",
  }, "\n")))
  return div
end
