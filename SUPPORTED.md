# What this release is tested on

Nextbox (`nextbox-installer.nex`) is tested on the setup below, and on nothing else. Other versions may work; this
list says only what was checked. How to install it: [chapter 2 of the manual](https://nextbox.nisdom.com/manual/installing/).

| Part | Tested version |
|---|---|
| ZX Spectrum Next | KS3 (board issue 5) |
| Next core | 3.03.03 |
| NextZXOS | 2.10a (System/Next 26.11a) |
| Raspberry Pi accelerator | Pi Zero Rev 1.3, at 1 GHz |
| AlpineNext (the Pi's system) | 0.5.9, its root file system read-write |
| USB sound card (optional) | a bus-powered C-Media card (`USB PnP Sound Device`) in the Next's USB socket |

The app checks only what it needs, when it starts: AlpineNext's `nextspi` tool, Python with `spidev` and `lzma` on
the Pi, and the Pi SPI link of the core. The NEX header names no minimum core, since an older core with the Pi SPI
link may work; if the link is missing, the app says `THE PI SPI LINK IS OFF`.

AlpineNext's read-only overlay mode was tested only in the host tests of the Pi loader, not on a Pi.

## Checking the AlpineNext version

On the Pi's console (or over SSH, if you have set it up), run:

```
/opt/nextpi/bin/nextpi-admin_version
```

It prints the AlpineNext version installed on the Pi's card, for example `0.5.9`. If `/opt/nextpi/bin/nextspi` is missing, AlpineNext is
older than Nextbox needs, and the app says `ALPINENEXT IS TOO OLD`.

## What the install writes

Running `nextbox-installer.nex` once installs three things:

- on the Next's card, a copy of the app as `C:/NEXTBOX/NEXTBOX.NEX`, which you start from then on;
- on the Next's card, the demo song `C:/NEXTBOX/SONGS/HOUSE ONE.nxb`, when no file of that name is there. The
  installer never overwrites it, so your changes to the song stay. To get the original back, delete the song in OPEN
  and run `nextbox-installer.nex` again;
- on the Pi's own card, nextboxd (the sound engine) in `/opt/nextbox/release/`: the program `nextboxd-<version>`
  and a file `current` that names it. The Pi holds one release; an install removes any other `nextboxd-*` there.

The app keeps your settings in `C:/NEXTBOX/SETTINGS.CFG` and your songs in `C:/NEXTBOX/SONGS/`.

The Pi's copy survives a power-off. nextboxd never starts when the Pi boots: only the app starts it. Its log is
`/tmp/nextboxd.log` on the Pi (in RAM, new at each start). When it starts with a device on the Pi's USB port, it
loads AlpineNext's driver for USB sound cards, `snd-usb-audio`, until the Pi restarts. It changes the Pi's boot
config, `/boot/usercfg.txt`, only when you switch DEV MODE on HOME (chapter 9 of the manual), and then restarts the
Pi.

If AlpineNext runs in its read-only overlay mode, the install saves these files to the card through AlpineNext's own
`nextpi-admin_persist`, which also saves any other change waiting in the overlay at that moment.
