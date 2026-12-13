/* SPDX-License-Identifier: MIT */
/* Host test of proto/nbver.c, the version order: every case of proto/nbver_cases.txt (the table that
 * tools/nxdev/tests/test_nbpack.py checks nbpack.vercmp against). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../../proto/nbver.c"

#ifndef NBVER_CASES
#define NBVER_CASES "../proto/nbver_cases.txt"
#endif

static int8_t answer(const char *s)
{
    if (!strcmp(s, "lower")) return NBV_LOWER;
    if (!strcmp(s, "same")) return NBV_SAME;
    if (!strcmp(s, "higher")) return NBV_HIGHER;
    if (!strcmp(s, "unknown")) return NBV_UNKNOWN;
    return 99;
}

/* A field of a case line: "" is the empty version */
static const char *field(const char *s)
{
    return strcmp(s, "\"\"") ? s : "";
}

static void test_cases_file(void)
{
    char line[256], a[128], b[128], r[32];
    int n = 0;
    FILE *f = fopen(NBVER_CASES, "r");
    CHECK(f != NULL);
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, "%127s %127s %31s", a, b, r) != 3) {
            printf("  bad line: %s", line);
            CHECK(0);
            continue;
        }
        n++;
        if (nbv_cmp(field(a), field(b)) != answer(r)) {
            printf("  case %s %s: want %s, got %d\n", a, b, r, nbv_cmp(field(a), field(b)));
            CHECK(0);
        }
    }
    fclose(f);
    CHECK(n >= 12);
}

/* A header field: 32 characters and no NUL, read no further */
static void test_reads_32_characters(void)
{
    char v[40];
    memset(v, 'a', sizeof v);
    memcpy(v, "v0.6.0-1-g", 10);
    v[39] = 'z';
    CHECK(nbv_cmp(v, "v0.6.0") == NBV_HIGHER);
    CHECK(nbv_cmp("v0.6.0", v) == NBV_LOWER);
    v[31] = 'z';
    CHECK(nbv_cmp(v, "v0.6.0") == NBV_UNKNOWN);
}

int main(void)
{
    RUN(test_cases_file);
    RUN(test_reads_32_characters);
    T_DONE();
}
