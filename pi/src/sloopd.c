/* sloopd: SLOOP synth daemon for the Pi inside the Next. Skeleton: --version only. */
#include <stdio.h>
#include <string.h>
#include "sloop_core.h"

#ifndef SLOOPD_VERSION
#define SLOOPD_VERSION "unknown"
#endif

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("sloopd %s\n", SLOOPD_VERSION);
        return 0;
    }
    fprintf(stderr, "sloopd: not implemented yet\n");
    return 2;
}
