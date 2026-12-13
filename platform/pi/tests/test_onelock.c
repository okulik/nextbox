/* SPDX-License-Identifier: MIT */
/* nb_onelock: the one-daemon lock. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "t.h"
#include "onelock.h"

static char g_path[256];

static void tmp_path(void)
{
    const char *d = getenv("TMPDIR");
    snprintf(g_path, sizeof g_path, "%s/nb_onelock_%d.lock", d && *d ? d : "/tmp", (int)getpid());
    unlink(g_path);
}

static void test_lock_free_returns_fd_and_writes_pid(void)
{
    tmp_path();
    char who[32] = "";
    int fd = nb_onelock(g_path, who, sizeof who);
    CHECK(fd >= 0);
    FILE *f = fopen(g_path, "r");
    CHECK(f != NULL);
    long pid = 0;
    if (f) { CHECK(fscanf(f, "%ld", &pid) == 1); fclose(f); }
    CHECK(pid == (long)getpid());
    if (fd >= 0) close(fd);
    unlink(g_path);
}

static void test_lock_held_by_child_reports_pid(void)
{
    tmp_path();
    int up[2], down[2];
    CHECK(pipe(up) == 0 && pipe(down) == 0);
    pid_t c = fork();
    if (c == 0) {                                   /* the child holds the lock until the parent writes */
        char w[32], b = 'k';
        int fd = nb_onelock(g_path, w, sizeof w);
        if (write(up[1], fd >= 0 ? &b : "x", 1) != 1) _exit(1);
        if (read(down[0], &b, 1) != 1) _exit(1);
        _exit(0);
    }
    char b = 0;
    CHECK(read(up[0], &b, 1) == 1 && b == 'k');
    char who[32] = "";
    CHECK(nb_onelock(g_path, who, sizeof who) == -1);
    CHECK(atol(who) == (long)c);
    CHECK(write(down[1], "x", 1) == 1);
    int st = 0;
    waitpid(c, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    int fd = nb_onelock(g_path, who, sizeof who);   /* free again once the holder is gone */
    CHECK(fd >= 0);
    if (fd >= 0) close(fd);
    unlink(g_path);
}

static void test_lock_unopenable_is_minus_2(void)
{
    char who[32] = "";
    CHECK(nb_onelock("/nonexistent-nb-dir/x.lock", who, sizeof who) == -2);
}

int main(void)
{
    RUN(test_lock_free_returns_fd_and_writes_pid);
    RUN(test_lock_held_by_child_reports_pid);
    RUN(test_lock_unopenable_is_minus_2);
    T_DONE();
}
