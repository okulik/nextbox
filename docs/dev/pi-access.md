# Reaching and debugging the Next's Pi Zero from the Mac

This is how the development Mac talks to the Pi Zero on the KS3 (AlpineNext). It was set up and checked on
2026-11-30.

## The link

There is no WiFi: the Pi is a Zero **Rev 1.3**. The Pi acts as a USB Ethernet adapter ("gadget") over a cable.

```
Mac USB-A port ── USB-A→micro-USB data cable, 5 V pin taped ── Next port labelled "USB"
Mac: en11 "RNDIS/Ethernet Gadget"  10.55.0.1/24   (MAC 02:5e:00:00:00:01)
Pi:  usb0                          10.55.0.2/24   (MAC 02:5e:00:00:00:02)
```

**Never** plug anything into the Next's other, unlabelled micro-USB port. It is the Pi's power input.

**Cable rule:** plug the cable in **before** powering on the Next, and never unplug it or replug it while the
Next is running. A hot replug crashed the Pi's kernel (data abort in the USB driver, followed by a panic and a
reboot 120 s later). Crash logs are now kept, see below.

## Logging in

```sh
ssh nextpi                 # alias in ~/.ssh/config → root@10.55.0.2, key ~/.ssh/nextpi
ssh nextpi 'uptime'        # one-off command
```

The root password is still the AlpineNext default (`nextpi`). Only the key is needed from the Mac.

If `ssh nextpi` times out:

1. Run `ping 10.55.0.2`.
2. Run `ifconfig en11`. You should see `status: active` and `inet 10.55.0.1`. If the IP is missing, run
   `networksetup -setmanual "RNDIS/Ethernet Gadget" 10.55.0.1 255.255.255.0`.
3. On the Next, run `ip addr show usb0` in `.term`. It should show `10.55.0.2`. If it doesn't, run
   `ip link set usb0 up; ip addr add 10.55.0.2/24 dev usb0`.
4. If the Mac's packet counters stop moving (`netstat -I en11 -b`), the Mac's adapter has hung. Power-cycle the
   Next with the cable plugged in. Don't replug the cable while the Next runs.

## Pi-side setup that makes this work

- `/boot/usercfg.txt` contains `dtoverlay=dwc2,dr_mode=peripheral` and `dtoverlay=ramoops`. `/boot` is mounted
  read-only, so remount it with `mount -o remount,rw /boot` before editing.
- `/etc/modules` loads `dwc2`, `g_ether` and `ramoops`.
- `/etc/modprobe.d/g_ether.conf` sets the fixed MAC addresses above.
- `/etc/network/interfaces` has a static `auto usb0` stanza. The `networking` and `sshd` services run in the
  default runlevel.
- The Pi runs **read-write**, not in AlpineNext's read-only overlay mode, so changes persist without
  `nextpi-admin_persist`.

## AlpineNext version and the SPI link

- **AlpineNext version:** 0.5.9, installed on 2026-11-30.
  - Done over SSH: copy the zip to `/ram/update.zip`, then run `/opt/nextpi/bin/update --yes`.
  - The offline updater skips the Next-side dot commands, so they were pushed with `nextspi fs put` into
    `C:/DOT/`.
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
- **Debugging our programs** (once the project tooling exists; see the plan):
  - `make run-pi` cross-builds, copies to the Pi and restarts `sloopd`;
  - `gdbserver` on the Pi plus `gdb-multiarch` or VS Code on the Mac attach over `10.55.0.2`;
  - `nxdev` is the Mac-side helper for pushing Next builds and the DeZog bridge.
