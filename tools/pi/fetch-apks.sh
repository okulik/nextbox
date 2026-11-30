#!/bin/sh
# Install gdbserver on the Pi, which has no internet.
# Alpine ships gdbserver inside the `gdb` package, and `apk add gdb` would drag in python3, musl and zlib
# upgrades from the (newer) Docker repos. The Pi already has gdbserver's three libraries (libstdc++,
# libgcc_s, musl), so we pull the one binary out of the arm/v6 image's gdb .apk and scp it.
# Also builds build/pi-sysroot from the Pi's own libraries, so gdb's symbols match what the Pi really runs.
set -eu
cd "$(dirname "$0")/../.."
IMAGE=${IMAGE:-sloopnext/pi-build:3.23}
OUT=build/pi-apks
mkdir -p "$OUT"
docker run --rm --platform linux/arm/v6 -v "$PWD/$OUT:/out" "$IMAGE" sh -c '
  apk update >/dev/null 2>&1; cd /out; rm -f gdb-*.apk gdbserver
  apk fetch gdb >/dev/null && tar xzf gdb-*.apk usr/bin/gdbserver -O > gdbserver && chmod 755 gdbserver'
scp "$OUT/gdbserver" nextpi:/usr/local/bin/gdbserver
ssh nextpi 'chmod 755 /usr/local/bin/gdbserver; gdbserver --version | head -1'

SYSROOT=build/pi-sysroot
mkdir -p "$SYSROOT/lib" "$SYSROOT/usr/lib"
rsync -aL nextpi:/lib/ld-musl-armhf.so.1 "$SYSROOT/lib/"
ln -sf ld-musl-armhf.so.1 "$SYSROOT/lib/libc.musl-armhf.so.1"
rsync -aL nextpi:/usr/lib/libgcc_s.so.1 nextpi:/usr/lib/libstdc++.so.6 "$SYSROOT/usr/lib/"
