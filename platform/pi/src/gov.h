/* SPDX-License-Identifier: GPL-3.0-only */
/* sloopd's cpufreq governor rule (see gov_performance in nextboxd.c). */
#ifndef GOV_H
#define GOV_H
#include <string.h>

#define GOV_DEFAULT "ondemand"   /* AlpineNext's governor */

/* The governor to put back after playing, given the one read before switching to performance. A sloopd that died
 * without its atexit (SIGKILL, a crash) leaves "performance" set, and the next sloopd would save it and later
 * "restore" performance for good. So a "performance" read here is taken as that leftover: restore GOV_DEFAULT. */
static inline const char *gov_restore_target(const char *read)
{
    return strcmp(read, "performance") ? read : GOV_DEFAULT;
}

#endif
