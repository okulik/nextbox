/* SPDX-License-Identifier: GPL-3.0-only */
#include <string.h>
#include "t.h"
#include "../src/gov.h"

static void keeps_a_normal_governor(void)
{
    CHECK(strcmp(gov_restore_target("ondemand"), "ondemand") == 0);
    CHECK(strcmp(gov_restore_target("powersave"), "powersave") == 0);
}
static void performance_left_by_a_crash_restores_ondemand(void)
{
    CHECK(strcmp(gov_restore_target("performance"), GOV_DEFAULT) == 0);
    CHECK(strcmp(GOV_DEFAULT, "ondemand") == 0);
}
int main(void)
{
    RUN(keeps_a_normal_governor); RUN(performance_left_by_a_crash_restores_ondemand);
    T_DONE();
}
