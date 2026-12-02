# nextbox

A synth platform for the ZX Spectrum Next: a Raspberry Pi Zero does the synthesis and the Next supplies keys and UI over SPI. Its first module is SLOOP, a port of the SLOOP synth firmware (from the M-VAVE FM-1).

The repository holds the **nextbox platform** (`platform/`, MIT): the Pi daemon `nextboxd`, the Next-side apps, the wire protocol and the dev tools, reusable for any synth engine. On top of it sits the **SLOOP module** (`firmware/sloop/`, GPL-3.0-only): the SLOOP engine and, later, its screens. See [LICENSING.md](LICENSING.md) for which folder carries which licence and why; `platform/` is MIT, the SLOOP `.nex` and `nextboxd` with the SLOOP engine are GPL-3.0-only.

It builds on [SLOOP](https://github.com/isod89/sloop-fm1) by isod89 and on Felucca by Leo Kuroshita (Hügelton Instruments).

- Licences: [LICENSING.md](LICENSING.md); the platform: [platform/README.md](platform/README.md)
- Platform split design: [docs/superpowers/specs/2026-12-02-platform-split-design.md](docs/superpowers/specs/2026-12-02-platform-split-design.md)
- Design: [docs/superpowers/specs/2026-11-30-next-sloop-design.md](docs/superpowers/specs/2026-11-30-next-sloop-design.md)
- Development loop (build, run, debug, recovery): [platform/docs/devloop.md](platform/docs/devloop.md)
- Pi access: [platform/docs/pi-access.md](platform/docs/pi-access.md)
- Milestone 0/1 report (spike results, decisions, open issues): [docs/spikes/README.md](docs/spikes/README.md)
