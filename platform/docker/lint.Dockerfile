# SPDX-License-Identifier: MIT
FROM python:3.12-alpine3.23
RUN apk add --no-cache cppcheck=2.18.3-r0 shellcheck=0.11.0-r0 make=4.4.1-r3 \
 && pip install --no-cache-dir ruff==0.16.1
