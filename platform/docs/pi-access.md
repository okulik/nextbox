# Reaching and debugging the Next's Pi Zero from the Mac

This is how the development Mac talks to the Pi Zero on the KS3 (AlpineNext). For the day-to-day build, run and
debug commands, see [devloop.md](devloop.md).

## The link

There is no WiFi: the Pi is a Zero **Rev 1.3**. The Pi acts as a USB Ethernet adapter ("gadget") over a cable.

```
Mac USB-A port ── USB-A→micro-USB data cable, 5 V pin taped ── Next port labelled "USB"
Mac: en11 "RNDIS/Ethernet Gadget"  10.55.0.1/24   (MAC 02:5e:00:00:00:01)
Pi:  usb0                          10.55.0.2/24   (MAC 02:5e:00:00:00:02)
```

**Tape the cable's 5 V pin.** The Next powers the Pi; the cable must carry data only. A USB cable also carries the
computer's 5 V supply, which would feed the Pi's 5 V rail from a second source while the Next's own supply drives it.
Cover the 5 V contact of the USB-A plug with a narrow strip of Kapton (or other thin insulating) tape. It is pin 1,
VBUS: one of the two longer contacts at the edges; a USB-A pinout diagram shows which, as it depends on how you hold
the plug. The two data contacts in the middle and ground at the other edge stay bare. A ready-made "USB data only"
adapter or a USB power blocker between the plug and the computer does the same.

**Never** plug anything into the Next's other, unlabelled micro-USB port. It is the Pi's power input.

**Cable rule:** plug the cable in **before** powering on the Next, and never unplug it or replug it while the
Next is running. A hot replug crashes the Pi's kernel (a data abort in the USB driver, then a panic and a reboot
120 s later). The crash logs are kept, see below.

## Logging in

```sh
ssh nextpi                 # alias in ~/.ssh/config → root@10.55.0.2, key ~/.ssh/nextpi
ssh nextpi 'uptime'        # one-off command
```

The root password is the AlpineNext default (`nextpi`). Only the key is needed from the Mac; `ssh nextpi passwd`
changes it.

If `ssh nextpi` times out:

1. Run `ping 10.55.0.2`.
2. Run `ifconfig en11`. You should see `status: active` and `inet 10.55.0.1`. If the IP is missing, run
   `networksetup -setmanual "RNDIS/Ethernet Gadget" 10.55.0.1 255.255.255.0`.
3. On the Next, run `ip addr show usb0` in `.term`. It should show `10.55.0.2`. If it doesn't, run
   `ip link set usb0 up; ip addr add 10.55.0.2/24 dev usb0`.
4. If `ifconfig en11` shows `status: inactive`, or it is active but the Pi never answers (`arp` shows `(incomplete)`),
   the USB network link has wedged, with the Pi healthy (no reboot, no crash log) and `usb0` up on its side.
   Toggling the Mac's service with `networksetup` and toggling `usb0` on the Pi do **not** help. The likely cause:
   macOS suspends the idle USB device and the Pi's dwc2 gadget never resumes, after 5-10 quiet minutes.
   **Prevention:** `/etc/local.d/usb0-keepalive.start` on the Pi pings the Mac every 2 s, so the link never idles
   (pid in `/run/usb0-keepalive.pid`; delete the file to undo). **Fix if it still wedges: type `reboot` in `.term`
   on the Next.** The Pi is back in about 2 minutes and the link comes up clean. Never replug the cable.
5. If the Mac slept (on battery with the lid closed, which `caffeinate` cannot prevent), the link drops too. Keep the
   Mac on power with the lid open during hardware sessions and soaks.
6. If the Mac's packet counters stop moving (`netstat -I en11 -b`), the Mac's adapter has hung. Power-cycle the
   Next with the cable plugged in. Don't replug the cable while the Next runs.

## Pi-side setup that makes this work

- `/boot/usercfg.txt` contains `dtoverlay=dwc2,dr_mode=peripheral` (DEV MODE ON, below), `dtoverlay=ramoops` and
  `[pi0] arm_freq=1000 [all]`: the Pi runs at up to 1 GHz under `ondemand`, and
  nextboxd holds the `performance` governor while it plays. `/boot` is mounted read-only, so remount it with
  `mount -o remount,rw /boot` before editing.
- **A stock Pi takes a USB sound card as it is** (verified on the KS3 on 2026-12-24, with the `dtoverlay=dwc2`
  line commented out, which is how AlpineNext ships: its `/boot/config.txt` has no dwc2 line either): the port
  runs as a host under the built-in `dwc_otg` driver, the C-Media card enumerates as `1-1` (`USB PnP Sound
  Device`), and once `snd-usb-audio` is loaded (AlpineNext ships the module, but does not load it at boot) ALSA
  lists it as `USB-Audio` and `speaker-test -D plughw:1` plays through it. nextboxd loads the driver itself at
  start when a device sits on the port (`nb_usbcard_driver`, piusb.c: `modprobe -q snd-usb-audio` when
  `/sys/bus/usb/devices/1-1` exists, device `auto` only), so a user powers the Next off, plugs the card in, powers
  on and starts Nextbox, with nothing to set up. A card plugged in while nextboxd runs is found at its next start.
- **The Mac link and USB audio exclude each other.** With the dwc2 line in force as a peripheral the Pi is the USB
  device (the Ethernet gadget), and a sound card or a hub plugs into a host, so nothing enumerates; a hub does not
  change that. Two other roles were tried, and neither keeps the Mac link while the card is attached:
  - `dr_mode=otg`: should let the cable decide the role — the Mac's ordinary cable leaves the Pi a peripheral,
    a micro-USB OTG adapter (ID pin grounded) should make it the host — but on the KS3 it does not switch: with
    the adapter and a card attached the port stays peripheral (the card stays unpowered, the bus stays empty).
    The ID pin does not seem to reach the Pi through the Next's wiring. Swap cables only with the Next powered
    off — the cable rule above is about exactly this replug.
  - `dr_mode=host`: verified on the KS3 with a bus-powered C-Media card — the port sources VBUS (the card's LED
    lights), the card enumerates as `usb 1-1`, ALSA lists it as `USB-Audio`, and nextboxd's `auto` opens it at
    44100 Hz with no fallback. It does what the stock port does, so DEV MODE OFF comments the line out instead.
- **DEV MODE on HOME (SYSTEM tab) switches between the two** without editing the file by hand (firmware/sloop,
  `platform/pi/src/piusb.c`). ON: a dwc2 line in force that is not `dr_mode=host`, the Mac link, no USB audio.
  OFF: no dwc2 line in force (a stock Pi) or `dr_mode=host`, USB audio. OFF comments every dwc2 line out; ON
  uncomments the first commented one, or else appends `[all]` and `dtoverlay=dwc2,dr_mode=peripheral`, and sets
  `dr_mode=peripheral` on it. The row reads the file once when nextboxd starts and keeps the value with each set;
  it is in the image wherever the file can be read (not in the emulator). Stepping it holds to confirm, as DELETE
  clears a track (hold.h): the press picks the direction (LEFT OFF, RIGHT or 0 ON; toward the value shown, nothing)
  and shows `DEV MODE ON: USB AUDIO OFF. REBOOT THE PI?` or `DEV MODE OFF: USB AUDIO ON. REBOOT THE PI?` with the
  ring over the title, sending nothing; 2 s held (HOLD_DONE) sends the step, let go earlier or any other key
  cancels, and a repeat never starts or restarts the hold (home.c usb_key; the frame tick of home_tab_draw drives a
  running hold). Then piusb rewrites the file (`/boot` remounted rw and back only when it changes, the file
  replaced by temp+rename), and nextboxd reboots the Pi about a second later to apply it, through the `reboot`
  command (OpenRC stops the services and unmounts; `reboot(2)` at once only when the command is missing). Setting
  the value the Pi booted with cancels a pending reboot, and a failed remount answers BADARG and writes nothing. The
  app marks the flip and begins the launch again on its own once the Pi is gone (first attempt 90 s after the step,
  then every 30 s, `AL_FLIP_*` in `firmware/sloop/next/applink.h`; each attempt waits for the console prompt
  itself, so a slow boot is ridden out), so no ENTER is needed. While the Pi is gone the status line shows
  `PI REBOOTING` with the same ring, a cell every 512 frames (launch.c retags, lscreen.c builds the text); the
  launch texts take over when an attempt runs. DEV MODE ON gives only the gadget's port: `g_ether` in
  `/etc/modules`, its MACs, `usb0` and sshd (this list) are the rest of the dev link. The hand edit above stays the
  fallback and the way to inspect what the row wrote.
- `/etc/local.d/` (run by the `local` service in the default runlevel): `pstore-save.start` (crash logs, below)
  and `usb0-keepalive.start`, which pings the Mac every 2 s so the USB link never idles (pid file
  `/run/usb0-keepalive.pid`; delete the file to undo).
- `/etc/modules` loads `dwc2`, `g_ether` and `ramoops`.
- `/etc/modprobe.d/g_ether.conf` sets the fixed MAC addresses above.
- `/etc/network/interfaces` has a static `auto usb0` stanza. The `networking` and `sshd` services run in the
  default runlevel.
- The Pi runs **read-write**, not in AlpineNext's read-only overlay mode, so changes persist without
  `nextpi-admin_persist`.
- **`/etc/ssh/sshd_config` has `AllowTcpForwarding local`.** AlpineNext 0.5.9 ships `no`, which makes every
  `ssh -L` channel fail ("administratively prohibited"; the client sees ECONNRESET). `make dzrp`'s tunnel to
  the DZRP bridge needs it. The original is in `/etc/ssh/sshd_config.orig-0.5.9`. After an AlpineNext update,
  check it again:
  `ssh nextpi 'sshd -T | grep -i allowtcpforwarding'` should print `allowtcpforwarding local`.

## AlpineNext version and the SPI link

- **AlpineNext version:** 0.5.9.
  - To update over SSH: copy the zip to `/ram/update.zip`, then run `/opt/nextpi/bin/update --yes`.
  - The offline updater skips the Next-side dot commands: put them into `C:/DOT/` with `nextspi fs put`.
  - A backup of 0.5.8's `/opt/nextpi` is in `/root/nextpi-0.5.8-backup`.
- **The Next's SPI slave is off after power-on.** The card's `.spiserve` (1.1) does not turn it on: every reply is
  `00`. To turn it on, type `REG 160,2` in NextBASIC, or let a program set NR 0xA0 bit 1.
  `nextspi probe` then shows `connected ... protocol v1 caps $FF`.
- **Running AlpineNext's file server** (`nextspi fs ...`):
  1. turn the link on;
  2. run `ssh nextpi 'nextspi fs push'`, which stages the code;
  3. run `.spiserve` on the Next, which starts it;
  4. `nextspi fs quit` stops it.
  Over SSH, put `/opt/nextpi/bin:/usr/local/bin` on the PATH, or use full paths.
- **The Pi's clock is wrong:** no real-time clock, no network. Set it from the Mac with
  `ssh nextpi date -s @$(date +%s)`.

## Debugging on the Pi

- **Kernel crashes:** ramoops keeps the kernel log in RAM through a panic reboot.
  `/etc/local.d/pstore-save.start` copies it to `/var/log/pstore/<date>/` at boot.
  Read it with `ssh nextpi 'ls /var/log/pstore; cat /var/log/pstore/*/dmesg-ramoops-*'`.
- **Live kernel log:** `ssh nextpi 'dmesg -w'`.
- **System log:** `ssh nextpi 'tail -f /var/log/messages'`.
- **Services:** `ssh nextpi 'rc-status'` and `rc-service <name> restart|status`.
- **Next-side state over SPI** (AlpineNext's `nextspi`):
  - `ssh nextpi nextspi status`;
  - `nextspi nr 0x7f` reads a NextReg;
  - `nextspi read <addr> <len>` reads SRAM.
  Every call takes the `/run/nextspi.lock` lock per transaction, so our own tools must do the same.
- **Debugging our programs:** see [devloop.md](devloop.md):
  - `make run-pi` cross-builds (clang in a Docker image for the build machine's own arch, with Alpine's armhf
    sysroot; no QEMU), copies to the Pi and restarts `nextboxd`;
  - `make debug-pi` source-level debugging, see below;
  - `nxdev` (in `/opt/nextbox/nxdev` on the Pi) pushes Next builds, runs the DeZog bridge and reads nextboxd's stats.

## gdb (`make debug-pi`)

- **One-time setup:** `make pi-gdbserver-install` (`platform/tools/pi/fetch-apks.sh`).
  - It copies `gdbserver` to `/usr/local/bin` on the Pi (GNU gdbserver 16.3).
  - It does **not** use `apk add gdb`. Alpine ships gdbserver inside the `gdb` package. Alpine 3.23's repos
    are newer than the Pi's 3.23.3, so `apk add` would upgrade musl, zlib, xz-libs, zstd-libs, libexpat and
    python3 on the Pi. Instead the script fetches the armhf `.apk` in the cross image and takes the one binary out
    of it (`FETCH_ONLY=1` stops there, before the Pi). The Pi already has its three libraries: libstdc++, libgcc_s
    and musl.
  - The gdb version is pinned (`GDB_VER`, default `16.3-r2`). After copying, the script runs `ldd` on the Pi and fails on
    any "not found" library. Extraction is checked non-empty before `scp`.
  - It builds `build/pi-sysroot` from the Pi's own libraries (not the image's, which are newer), so gdb's
    view of musl matches the target.
- **Interactive:** `make debug-pi ARGS=--demo`. It builds, deploys the stripped binary, then runs on the Mac
  `gdb build/pi/nextboxd-<variant>` (at the repo root `build/pi/nextboxd-fm1`) with
  `target remote | ssh nextpi gdbserver - /opt/nextbox/nextboxd $ARGS`.
  The unstripped `build/pi/nextboxd-<variant>` is built with `-g`, which provides symbols and source.
  `platform/tools/pi/gdbinit` holds the shared settings; the Makefile adds the sysroot and
  `set substitute-path /src <repo>`, because the build runs at `/src` in the container.
  The program stops at the first instruction; type `break core_render` and `continue`.
- **Non-interactive:** `make debug-pi BREAK=core_render ARGS="--demo --device null --seconds 3"` prints the
  stop, a backtrace and the source, then kills the program (it stops in `core_render` called from
  `play_period`).
- **Transport:** gdb talks to gdbserver through an ssh pipe, not TCP port 2345. The Homebrew gdb fails with
  "No route to host" to `10.55.0.2` (plain `nc` works, probably macOS local-network privacy for that binary). The
  pipe has no port and leaves no gdbserver behind; check with `ssh nextpi pgrep gdbserver`.
- **gdb:** Homebrew `/opt/homebrew/bin/gdb` (all targets) works against the ARM remote; `gdb-multiarch` is not needed.
- **VS Code:** `.vscode/tasks.json` has a `debug-pi` task that runs `make debug-pi`.
