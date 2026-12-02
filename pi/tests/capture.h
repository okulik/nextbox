/* SPDX-License-Identifier: GPL-3.0-only */
/* Capture what a call writes to stdout or stderr: cap_begin(fd), the call, then cap_end() returns the text. */
#ifndef CAPTURE_H
#define CAPTURE_H
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static FILE *cap_file;
static int cap_fd = -1, cap_saved = -1;
static char cap_text[4096];

static inline void cap_begin(int fd)                 /* STDOUT_FILENO or STDERR_FILENO */
{
    fflush(stdout); fflush(stderr);
    cap_file = tmpfile();
    if (!cap_file) return;
    cap_fd = fd;
    cap_saved = dup(fd);
    dup2(fileno(cap_file), fd);
}

static inline const char *cap_end(void)
{
    cap_text[0] = 0;
    if (!cap_file) return cap_text;
    fflush(stdout); fflush(stderr);
    dup2(cap_saved, cap_fd);
    close(cap_saved);
    rewind(cap_file);
    size_t n = fread(cap_text, 1, sizeof cap_text - 1, cap_file);
    cap_text[n] = 0;
    fclose(cap_file);
    cap_file = NULL; cap_fd = cap_saved = -1;
    return cap_text;
}
#endif
