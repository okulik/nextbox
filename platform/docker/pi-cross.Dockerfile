# SPDX-License-Identifier: MIT
# The Pi's cross compiler: clang, lld and the LLVM tools (llvm-strip, llvm-readelf) for the build machine's own arch,
# so nothing runs under QEMU, and in /sysroot the armhf packages of Alpine 3.23 that nextboxd links with (musl, ALSA,
# the kernel headers, GCC's crtbegin.o and libgcc.a). The armhf signing keys come from the image's own key store
# (/usr/share/apk/keys/armhf), so every package is checked. Compile with
#   clang --target=armv6-alpine-linux-musleabihf --sysroot=/sysroot -fuse-ld=lld
# Pinned by the multi-arch index digest: a local single-arch alpine:3.23 tag never decides the platform.
FROM --platform=$BUILDPLATFORM alpine:3.23@sha256:469c9ea410b9215eaee7976ba6c0639039b444be8e5d638f7abbada189971eb2
RUN apk add --no-cache clang lld llvm \
 && mkdir -p /sysroot/etc/apk/keys \
 && cp /usr/share/apk/keys/armhf/*.pub /sysroot/etc/apk/keys/ \
 && apk add --no-cache --root /sysroot --arch armhf --initdb --no-scripts \
      --repository https://dl-cdn.alpinelinux.org/alpine/v3.23/main \
      musl-dev alsa-lib-dev gcc libgcc linux-headers
