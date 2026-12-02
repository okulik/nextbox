# next-fm1

A port of the SLOOP synth firmware (from the M-VAVE FM-1) to the ZX Spectrum Next, with a Raspberry Pi Zero doing the synthesis and the Next supplying keys and UI over SPI.

Licensed under GPL-3.0. It builds on [SLOOP](https://github.com/isod89/sloop-fm1) by isod89 and on Felucca by Leo Kuroshita (Hügelton Instruments).

- Design: [docs/superpowers/specs/2026-11-30-next-sloop-design.md](docs/superpowers/specs/2026-11-30-next-sloop-design.md)
- Development loop (build, run, debug, recovery): [platform/docs/devloop.md](platform/docs/devloop.md)
- Pi access: [platform/docs/pi-access.md](platform/docs/pi-access.md)
- Milestone 0/1 report (spike results, decisions, open issues): [docs/spikes/README.md](docs/spikes/README.md)
