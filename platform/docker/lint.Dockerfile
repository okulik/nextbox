# SPDX-License-Identifier: MIT
FROM python:3.12-alpine3.23
RUN apk add --no-cache cppcheck~2.18 shellcheck~0.11 make~4.4 actionlint~1.7 \
 && pip install --no-cache-dir ruff==0.16.1
