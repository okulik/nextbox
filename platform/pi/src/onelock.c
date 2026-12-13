/* SPDX-License-Identifier: MIT */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/file.h>
#include "onelock.h"

int nb_onelock(const char *path, char *who, size_t n)
{
    if (n) who[0] = 0;
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return -2;
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        char b[32];
        ssize_t r = read(fd, b, sizeof b - 1);
        b[r > 0 ? r : 0] = 0;
        b[strcspn(b, "\n")] = 0;
        if (n) snprintf(who, n, "%s", b[0] ? b : "?");
        close(fd);
        return -1;
    }
    char b[32];
    int len = snprintf(b, sizeof b, "%ld\n", (long)getpid());
    if (ftruncate(fd, 0) == 0 && pwrite(fd, b, (size_t)len, 0) < 0) { /* the lock holds; the pid text is a courtesy */ }
    if (n) snprintf(who, n, "%ld", (long)getpid());
    return fd;
}
