/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of fname.h: the names typed (Global Constraints, spec 10.5), the paths in C:/NEXTBOX/SLOOP/, names
 * equal without case, SONG-nnn. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "../fname.h"

static void test_ok_names(void)
{
    CHECK(fn_ok("MY SONG 2"));
    CHECK(fn_ok("A.B-C_D"));
    CHECK(fn_ok("X"));
    CHECK(fn_ok("12345678901234567890123456789012"));   /* 32 */
    CHECK(fn_ok(" .A"));
}

static void test_bad_names(void)
{
    CHECK(!fn_ok(""));
    CHECK(!fn_ok("..."));
    CHECK(!fn_ok("   "));
    CHECK(!fn_ok(". ."));
    CHECK(!fn_ok("123456789012345678901234567890123"));  /* 33 */
    CHECK(!fn_ok("A/B"));
    CHECK(!fn_ok("A:B"));
    CHECK(!fn_ok("A*"));
}

static void test_path(void)
{
    char b[300];

    fn_path(b, "MY SONG", ".nxb");
    CHECK(strcmp(b, "C:/NEXTBOX/SLOOP/MY SONG.nxb") == 0);
    fn_path(b, "SETTINGS", ".CFG");
    CHECK(strcmp(b, "C:/NEXTBOX/SLOOP/SETTINGS.CFG") == 0);
    fn_path(b, "X", "");
    CHECK(strcmp(b, "C:/NEXTBOX/SLOOP/X") == 0);
}

static void test_eq_no_case(void)
{
    CHECK(fn_eq("Song", "SONG"));
    CHECK(fn_eq("my tune.nxb", "MY TUNE.NXB"));
    CHECK(fn_eq("", ""));
    CHECK(!fn_eq("SONG", "SONG1"));
    CHECK(!fn_eq("SONG1", "SONG"));
    CHECK(!fn_eq("A-B", "A_B"));
}

static void test_songnum(void)
{
    char b[16];

    fn_songnum(b, 1);
    CHECK(strcmp(b, "SONG-001") == 0);
    fn_songnum(b, 42);
    CHECK(strcmp(b, "SONG-042") == 0);
    fn_songnum(b, 999);
    CHECK(strcmp(b, "SONG-999") == 0);
}

int main(void)
{
    RUN(test_ok_names);
    RUN(test_bad_names);
    RUN(test_path);
    RUN(test_eq_no_case);
    RUN(test_songnum);
    T_DONE();
}
