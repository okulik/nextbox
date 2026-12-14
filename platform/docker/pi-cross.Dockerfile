# SPDX-License-Identifier: MIT
# The Pi's build image (PI_IMAGE, platform/mk/defs.mk; its tag is this file's hash): clang, lld, the LLVM tools
# (llvm-strip) and GNU readelf, for the build machine's own arch, so nothing runs under QEMU, and in /sysroot the
# armhf packages of Alpine 3.23 that nextboxd links with (musl, ALSA, the kernel headers, GCC's crtbegin.o and
# libgcc.a). The armhf signing keys come from the image's own key store (/usr/share/apk/keys/armhf), so every package
# is checked; /sysroot/etc/apk/repositories names the repo, so `apk --root /sysroot fetch` takes armhf packages
# (fetch-apks.sh). Compile with
#   clang --target=armv6-alpine-linux-musleabihf --sysroot=/sysroot -fuse-ld=lld
# Pinned by the multi-arch index digest: a local single-arch alpine:3.23 tag never decides the platform. PI_RUN
# (platform/mk/defs.mk) runs the builds in the same alpine:3.23 digest, for armv6. fortify-headers: Alpine's clang
# defines _FORTIFY_SOURCE=2 and finds them first under /sysroot/usr/include/fortify (as Alpine's GCC does).
FROM --platform=$BUILDPLATFORM alpine:3.23@sha256:469c9ea410b9215eaee7976ba6c0639039b444be8e5d638f7abbada189971eb2
# The repo is v3.23/main, which moves; the sysroot's musl must be the base image's own (the musl PI_RUN runs with).
# When the check fails: get the new digest with `docker buildx imagetools inspect alpine:3.23` and put it in the FROM
# line above and in PI_ALPINE (platform/mk/defs.mk); if alpine:3.23 still carries the old musl, wait for its rebuild.
RUN musl_v() { sed -n '/^P:musl$/,/^$/s/^V://p' "$1/lib/apk/db/installed"; } \
 && base=$(musl_v "") \
 && apk add --no-cache clang lld llvm binutils \
 && mkdir -p /sysroot/etc/apk/keys \
 && cp /usr/share/apk/keys/armhf/*.pub /sysroot/etc/apk/keys/ \
 && echo https://dl-cdn.alpinelinux.org/alpine/v3.23/main > /sysroot/etc/apk/repositories \
 && apk add --no-cache --root /sysroot --arch armhf --initdb --no-scripts \
      musl-dev alsa-lib-dev gcc libgcc linux-headers fortify-headers \
 && sysroot=$(musl_v /sysroot) \
 && { [ -n "$base" ] && [ "$sysroot" = "$base" ] || { \
      echo "pi-cross: the sysroot's musl ($sysroot, from v3.23/main) is not the base image's ($base, PI_RUN's)." >&2; \
      echo "Get the new digest: docker buildx imagetools inspect alpine:3.23; put it in the FROM line of" >&2; \
      echo "platform/docker/pi-cross.Dockerfile and in PI_ALPINE in platform/mk/defs.mk." >&2; \
      echo "If alpine:3.23 still carries the old musl, wait for its rebuild." >&2; exit 1; }; }
