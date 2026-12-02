/* SPDX-License-Identifier: GPL-3.0-only */
/* Minimal C test harness: CHECK(cond), RUN(fn), T_DONE() as the last line of main. */
#ifndef T_H
#define T_H
#include <stdio.h>
static int t_fail, t_run, t_failed_fns;
#define CHECK(cond) do { if (!(cond)) { t_fail++; \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define RUN(fn) do { int before_ = t_fail; t_run++; fn(); \
    if (t_fail != before_) { t_failed_fns++; printf("FAIL %s\n", #fn); } \
    else printf("ok   %s\n", #fn); } while (0)
#define T_DONE() do { printf("%d passed, %d failed\n", t_run - t_failed_fns, t_failed_fns); \
    return t_fail ? 1 : 0; } while (0)
#endif
