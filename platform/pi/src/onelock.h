/* SPDX-License-Identifier: MIT */
/* One nextboxd per Pi: an exclusive flock on a file that holds the owner's pid. */
#ifndef ONELOCK_H
#define ONELOCK_H
#include <stddef.h>

/* Take the lock on path without waiting, and write this process's pid into the file. Returns the fd, which the
 * caller keeps open for the life of the process; -1 when another process holds the lock (who gets the pid in the
 * file, "?" if none); -2 when the file cannot be opened (who is empty). */
int nb_onelock(const char *path, char *who, size_t n);

#endif
