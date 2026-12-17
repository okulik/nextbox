// SPDX-License-Identifier: GPL-3.0-only
// The PDF layout of the manual: `conf` is what Pandoc's Typst writer calls (variables: template in manual.yaml). A4,
// the cover with the header image (logo/nextbox-hero.jpg in the staging folder, see firmware/sloop/module.mk), the
// contents, and page numbers that start at 1 after the cover. Screenshots print at the full text width; a long table
// breaks across pages, and table cells are not justified.
#let content-to-string(content) = {
  if content.has("text") {
    content.text
  } else if content.has("children") {
    content.children.map(content-to-string).join("")
  } else if content.has("body") {
    content-to-string(content.body)
  } else if content == [ ] {
    " "
  }
}

#let conf(
  title: none,
  subtitle: none,
  authors: (),
  keywords: (),
  date: none,
  abstract-title: none,
  abstract: none,
  thanks: none,
  cols: 1,
  margin: (x: 22mm, y: 24mm),
  paper: "a4",
  lang: "en",
  region: "GB",
  font: (),
  fontsize: 10.5pt,
  mathfont: none,
  codefont: none,
  linestretch: 1,
  sectionnumbering: none,
  linkcolor: none,
  citecolor: none,
  filecolor: none,
  pagenumbering: "1",
  doc,
) = {
  set document(title: title, keywords: keywords)
  set page(paper: paper, margin: margin)
  set text(lang: lang, region: region, font: font, size: fontsize)
  set par(justify: true, leading: linestretch * 0.7em)
  show raw: set text(font: codefont, size: 1.1em) if codefont != none
  set heading(numbering: sectionnumbering)
  show heading.where(level: 1): it => {
    pagebreak(weak: true)
    v(1cm)
    text(size: 22pt, it)
    v(0.6cm)
  }
  show heading.where(level: 2): set text(size: 14pt)
  show heading: set block(above: 1.4em, below: 0.8em)
  show link: set text(fill: rgb("#1a5fb4"))
  set image(width: 100%, scaling: "pixelated")
  show figure.where(kind: image): set block(breakable: false)
  show figure.where(kind: table): set block(breakable: true)
  show table: set par(justify: false)
  show figure.caption: set text(size: 9pt)

  page(numbering: none, margin: margin)[
    #align(center)[
      #v(2.5cm)
      #image("logo/nextbox-hero.jpg", width: 100%, scaling: "smooth")
      #v(1.2cm)
      #text(size: 32pt, weight: "bold")[#title]
      #v(0.6cm)
      #if subtitle != none { text(size: 14pt)[#subtitle] }
    ]
  ]
  set page(numbering: pagenumbering)
  counter(page).update(1)

  doc
}
