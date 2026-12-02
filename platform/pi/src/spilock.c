/* SPDX-License-Identifier: GPL-3.0-only */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>
#include "spilock.h"

static char g_path[256] = SPILOCK_DEFAULT_PATH;
static int g_fd = -1, g_warned;

void spilock_set_path(const char *p)
{
    if (g_fd >= 0) { close(g_fd); g_fd = -1; }
    snprintf(g_path, sizeof g_path, "%s", p);
    g_warned = 0;
}

int spilock_try(void)
{
    if (g_fd < 0) {
        g_fd = open(g_path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (g_fd < 0) {
            if (!g_warned) { fprintf(stderr, "spilock: cannot open %s: %s\n", g_path, strerror(errno)); g_warned = 1; }
            return 0;
        }
    }
    return flock(g_fd, LOCK_EX | LOCK_NB) == 0;
}

void spilock_release(void)
{
    if (g_fd >= 0) flock(g_fd, LOCK_UN);
}
