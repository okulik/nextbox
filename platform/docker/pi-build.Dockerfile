# SPDX-License-Identifier: MIT
FROM --platform=linux/arm/v6 alpine:3.23
RUN apk add --no-cache build-base linux-headers alsa-lib-dev python3
