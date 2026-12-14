# SPDX-License-Identifier: MIT
# Settings read first by the top-level makefiles (root, platform/Makefile) and by platform/pi/Makefile.
#
# make runs NB_JOBS jobs at once (-j; the CPU count by default; `NB_JOBS=1 make test` for serial output). A -j in
# the makefile wins over one on the command line (make 3.81), so NB_JOBS is the knob. Only goals that may run
# together run in parallel: none or one goal, or goals that are all in NB_PARALLEL_GOALS (a module adds its own in
# its module.mk); any other set runs in order, serially (`make clean test`, `make release release-broken`). A
# sub-make takes its parent's jobs (MAKELEVEL above 0: no -j of its own). The top-level makefile applies the rule
# last, once the modules have added their goals: $(eval MAKEFLAGS += $(NB_JOBS_FLAG)). A recipe line that runs a
# sub-make through a variable ($(NB_PI_MAKE) ...) starts with +: make 4 gives the jobs only to the lines it sees as
# recursive, and it does not see a $(MAKE) inside a variable ("jobserver unavailable: using -j1").
NB_NPROC := $(shell getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
NB_JOBS  ?= $(NB_NPROC)

# Not in the list: all and nextboxd-host (each runs a platform/pi sub-make that writes the same outputs as pi's) and
# check-standalone (its daemon test takes the fixed /tmp socket of test's).
NB_PARALLEL_GOALS := test lint pi next pi-test next-test nxdev-test lint-test lint-% hello nbdev bank5test uartprobe \
  mbtest spike kbdtest filespike filespike-rom0 filespike-sysvars nbspike

NB_JOBS_FLAG = $(if $(filter 0,$(MAKELEVEL)),$(if $(and $(word 2,$(MAKECMDGOALS)),$(filter-out \
  $(NB_PARALLEL_GOALS),$(MAKECMDGOALS))),,-j$(NB_JOBS)))

# The Pi's build image (platform/docker/pi-cross.Dockerfile: clang and an armhf sysroot, for the build machine's own
# arch). Its tag is the Dockerfile's hash, made here only: an edited Dockerfile is a new tag, so pi-image builds it and
# every Pi object compiles again (their compile line names the tag). `make -s pi-image-tag` prints it.
PI_DOCKERFILE := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))../docker/pi-cross.Dockerfile)
PI_IMAGE := nextbox/pi-cross:$(shell git hash-object $(PI_DOCKERFILE) | cut -c1-12)
