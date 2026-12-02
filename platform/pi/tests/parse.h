/* SPDX-License-Identifier: GPL-3.0-only */
/* nb_parse_args on "a b c" (split on spaces): the args are copied, so each call gets a fresh argv. */
#ifndef PARSE_H
#define PARSE_H
#include <stdio.h>
#include <string.h>
#include "../src/nbopts.h"

static char parse_buf[512];
static char *parse_argv[32];

static inline int parse_with(const engine_t *const *table, const char *args, nb_opts_t *o)
{
    int argc = 0;
    parse_argv[argc++] = "sloopd";
    snprintf(parse_buf, sizeof parse_buf, "%s", args);
    for (char *p = strtok(parse_buf, " "); p && argc < 31; p = strtok(NULL, " ")) parse_argv[argc++] = p;
    parse_argv[argc] = NULL;
    memset(o, 0, sizeof *o);
    return nb_parse_args(argc, parse_argv, table, o);
}
#endif
