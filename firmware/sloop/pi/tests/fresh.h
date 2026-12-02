/* SPDX-License-Identifier: GPL-3.0-only */
/* Run SLOOP renders in fresh forked processes: core_init does not reset the effects buffers or the voices
 * (see sloop_core.c), so renders that are compared must each start from a process that never rendered. */
#ifndef FRESH_H
#define FRESH_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>

/* fn() in a child; returns its value (0 if the child failed) */
static inline uint64_t in_fresh_process(uint64_t (*fn)(void))
{
    int fd[2]; uint64_t h = 0;
    fflush(stdout);
    if (pipe(fd) != 0) return 0;
    pid_t p = fork();
    if (p == 0) { close(fd[0]); uint64_t v = fn(); ssize_t w = write(fd[1], &v, sizeof v); (void)w; _exit(0); }
    close(fd[1]);
    ssize_t r = read(fd[0], &h, sizeof h); (void)r;
    close(fd[0]); waitpid(p, NULL, 0);
    return h;
}

/* fn(out, n) fills n int16 samples in a child; they are copied into out. Returns 0 ok, -1 failed. */
static inline int render_fresh(void (*fn)(int16_t *out, size_t n), int16_t *out, size_t n)
{
    int fd[2];
    fflush(stdout);
    if (pipe(fd) != 0) return -1;
    pid_t p = fork();
    if (p == 0) {
        close(fd[0]);
        int16_t *b = calloc(n, sizeof *b);
        if (!b) _exit(1);
        fn(b, n);
        const char *c = (const char *)b; size_t left = n * sizeof *b;
        while (left) { ssize_t w = write(fd[1], c, left); if (w <= 0) _exit(1); c += w; left -= (size_t)w; }
        _exit(0);
    }
    close(fd[1]);
    char *c = (char *)out; size_t left = n * sizeof *out;
    while (left) { ssize_t r = read(fd[0], c, left); if (r <= 0) break; c += r; left -= (size_t)r; }
    close(fd[0]);
    int st = 0; waitpid(p, &st, 0);
    return left || !WIFEXITED(st) || WEXITSTATUS(st) ? -1 : 0;
}
#endif
