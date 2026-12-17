# Licensing

This repository holds two things under two licences. Which one applies depends on the folder.

| Folder | Licence | Why |
|--------|---------|-----|
| `platform/` | MIT (`platform/LICENSE`) | The nextbox platform (the Pi daemon, the Next-side apps, the wire protocol, the dev tools) is the author's own code and works with no SLOOP code present. Anyone may reuse it, for example for a different synth firmware. |
| `firmware/sloop/` | GPL-3.0-only (`firmware/sloop/LICENSE`) | The SLOOP module builds on SLOOP (GPL-3.0), which it links and whose sources it includes. |
| `firmware/sloop/third_party/` | the upstream project's own licence | A git submodule of [SLOOP](https://github.com/isod89/sloop-fm1). We do not edit it. |
| `site/` | GPL-3.0-only (`LICENSE`) | The website nextbox.nisdom.com: its templates, styles and tools; it renders the manual (`docs/`, GPL) and links the release files. |
| `site/static/fonts/` | SIL Open Font License 1.1 (`site/static/fonts/OFL.txt`) | Inter 4.1 by Rasmus Andersson, unchanged. |
| everything else (root files, `docs/`) | GPL-3.0-only (`LICENSE`) | Project records and glue. The root `LICENSE` is GPL because what people download, `nextbox-installer.nex` (the app with the SLOOP screens and `nextboxd` with the SLOOP engine), is GPL. GitHub shows the root licence only. |

`platform/` is MIT, and says so here, in `platform/LICENSE`, and in the `SPDX-License-Identifier` line at the top of
every source file we own (`MIT` under `platform/`, `GPL-3.0-only` elsewhere). JSON files, Markdown and binary or
data files carry no line; their folder's LICENSE covers them. `make lint-spdx` checks the lines.

## The boundary

The dependency goes one way. Nothing under `platform/` may include, import, name a path in, or otherwise reach
into `firmware/` or the SLOOP submodule. A module uses the platform; the platform never uses a module. `make lint`
enforces this (the boundary check), and the platform builds and passes its tests on its own
(`make -C platform test`).

The platform reaches a firmware module only through the engine interface (`platform/pi/src/engine.h`): the module
registers its engine from its `module.mk`, and the build links it into `nextboxd`.

## What a binary is licensed as

- `nextboxd` built with the SLOOP engine, and the Next app with the SLOOP screens, are GPL-3.0-only as a whole,
  because they combine GPL code. Distribute them with the GPL's obligations, including the source.
- `nextboxd` built with only MIT engines (for example the platform's own test engine) is MIT.
- The platform's own source stays MIT either way; combining it with GPL code does not relicense the files.

## The release files

A GitHub release (made from a tag `vX.Y.Z`) carries these files:

- `nextbox-installer.nex`, the installer: the Next app with the SLOOP screens, nextboxd with the SLOOP engine, and the
  platform's Pi loader that installs it. **The file is GPL-3.0-only as a whole.** The loader inside it is platform
  code and stays MIT.
- `nextbox-installer.nex.sha256`, its SHA-256.
- `nextbox-<version>-source.tar.gz`: **the corresponding source** of that `.nex`, the whole tree at the tag with the
  SLOOP submodule included (GitHub's own source archives leave submodules out). It is offered from the same place as
  the `.nex`, as GPL-3.0 section 6(d) asks; the tag in this repository holds the same source.
- `SUPPORTED.md`, what the release was tested on.

The installed copies (`C:/NEXTBOX/NEXTBOX.NEX` on the Next's card, `nextboxd-<version>` on the Pi's card) are
the same programs under the same licence.

## The songs

The installer also carries a demo song, which the app copies to `C:/NEXTBOX/SONGS/HOUSE ONE.nxb` on the Next's card
when no file of that name is there:

| Song | Source | Author | Licence |
|------|--------|--------|---------|
| House One (`firmware/sloop/songs/house-one.sloopsong`) | the TATER project, https://github.com/davydegravy/tater-sloop2, commit `dcfae13b0b9f` | Teachie Beachie (original) | GPL-3.0-only |

`firmware/sloop/songs/README.md` says how the file was made; the build converts it into the `.nxb` the app reads.

## Credits

The manual's [Credits](docs/manual/credits.md) names the work Nextbox is built on (SLOOP, Felucca, the demo song and
the fonts) and its authors.

## Contributions

Contributions to `platform/` are accepted under the MIT licence. Contributions to `firmware/sloop/` are accepted
under GPL-3.0-only. Do not copy code from SLOOP (`firmware/sloop/third_party/`) into `platform/`.
