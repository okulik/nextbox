#!/bin/sh
# SPDX-License-Identifier: MIT
# Install gdbserver on the Pi, which has no internet.
# Alpine ships gdbserver inside the `gdb` package, and `apk add gdb` would drag in python3, musl and zlib
# upgrades from the (newer) Alpine repos. The Pi already has gdbserver's three libraries (libstdc++,
# libgcc_s, musl), so we pull the one binary out of Alpine 3.23's armhf gdb .apk and scp it. The .apk is fetched
# in the Pi's build image (IMAGE, `make -s pi-image-tag`), from its armhf sysroot's repo: no QEMU.
# Also builds $BUILD/pi-sysroot from the Pi's own libraries, so gdb's symbols match what the Pi really runs.
# BUILD: the build dir (`make pi-gdbserver-install` passes it and IMAGE); default: build/ under the platform root
# (the script changes there first). FETCH_ONLY=1 stops after $BUILD/pi-apks/gdbserver, before anything reaches the Pi.
set -eu
cd "$(dirname "$0")/../.."
BUILD=${BUILD:-$PWD/build}
IMAGE=${IMAGE:?IMAGE: the Pi build image, make -s pi-image-tag}
OUT=$BUILD/pi-apks
mkdir -p "$OUT"
GDB_VER=${GDB_VER:-16.3-r2}   # pinned: the version checked against the Pi's 3.23.3 libs
docker run --rm -v "$OUT:/out" -e GDB_VER="$GDB_VER" "$IMAGE" sh -c '
  set -e; apk --root /sysroot update >/dev/null 2>&1; cd /out; rm -f gdb-*.apk gdbserver gdbserver.tmp
  apk --root /sysroot fetch gdb >/dev/null   # apk fetch cannot take gdb=VER here, so pin by checking the file name
  test -f "gdb-$GDB_VER.apk" || { echo "repo has $(ls gdb-*.apk), expected gdb-$GDB_VER; review, then set GDB_VER" >&2; exit 1; }
  tar xzf gdb-*.apk usr/bin/gdbserver -O > gdbserver.tmp
  test -s gdbserver.tmp
  chmod 755 gdbserver.tmp; mv gdbserver.tmp gdbserver'
test -s "$OUT/gdbserver"
if [ "${FETCH_ONLY:-}" = 1 ]; then
	echo "$OUT/gdbserver"
	exit 0
fi
scp "$OUT/gdbserver" nextpi:/usr/local/bin/gdbserver
# CHECK_BIN lets the negative test point the check at a deliberately broken copy.
CHECK_BIN=${CHECK_BIN:-/usr/local/bin/gdbserver}
# shellcheck disable=SC2029  # CHECK_BIN is meant to expand here, on the client
ssh nextpi "chmod 755 /usr/local/bin/gdbserver
  out=\$(ldd '$CHECK_BIN' 2>&1) || { echo \"ldd failed on $CHECK_BIN:\" >&2; echo \"\$out\" >&2; exit 1; }
  if echo \"\$out\" | grep -iE 'not found|Error loading shared library'; then echo 'gdbserver has unresolved libraries' >&2; exit 1; fi
  v=\$(gdbserver --version) || exit 1
  echo \"\$v\" | head -1"

SYSROOT=$BUILD/pi-sysroot
mkdir -p "$SYSROOT/lib" "$SYSROOT/usr/lib"
rsync -aL nextpi:/lib/ld-musl-armhf.so.1 "$SYSROOT/lib/"
ln -sf ld-musl-armhf.so.1 "$SYSROOT/lib/libc.musl-armhf.so.1"
rsync -aL nextpi:/usr/lib/libgcc_s.so.1 nextpi:/usr/lib/libstdc++.so.6 "$SYSROOT/usr/lib/"
