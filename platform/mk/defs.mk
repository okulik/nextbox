# SPDX-License-Identifier: MIT
# The definitions, read first by the top-level makefiles (the root: then the modules' module.mk, then rules.mk;
# platform/Makefile: then rules.mk). Variables only, no rule: a module may use any of them, and appends to the module
# interface's lists at the end; rules.mk, read last, sees the final lists. Paths are relative to the top dir (the
# dir make runs in), outputs absolute under BUILD.
NB_PLATFORM := $(patsubst %/,%,$(dir $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))))
BUILD    ?= $(CURDIR)/build
NB_MOUNT := $(CURDIR)
NB_TOOLS := $(NB_PLATFORM)/tools
GEN      := $(BUILD)/gen
HOSTDIR  := $(BUILD)/host
PIDIR    := $(BUILD)/pi
NEXTDIR  := $(BUILD)/next
DIST     ?= $(CURDIR)/dist

# --tags: a lightweight tag (git tag v0.6.0) names the release as an annotated one does (git tag -a). The same string
# goes to nextboxd, the app (nb_release.h: release.mk) and the payload.
VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)

# Flags shared by the daemon and the modules' objects (SLOOP's sources need the same float settings).
NB_WARN      := -Wall -Wextra -Werror
NB_HOSTCC    ?= cc
NB_HOSTBASE  := -O2 -ffp-contract=off
NB_CROSSBASE := -g -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off

# make runs NB_JOBS jobs at once (-j; the CPU count by default; `NB_JOBS=1 make test` for serial output). A -j in
# the makefile wins over one on the command line (make 3.81), so NB_JOBS is the knob. Only goals that may run
# together run in parallel: none or one goal, or goals that are all in NB_PARALLEL_GOALS (a module adds its own in
# its module.mk); any other set runs in order, serially (`make clean test`, `make release release-broken`). A
# sub-make (release's) takes its parent's jobs (MAKELEVEL above 0: no -j of its own). rules.mk applies the rule
# last, once the modules have added their goals.
NB_NPROC := $(shell getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
NB_JOBS  ?= $(NB_NPROC)
# Not in the list: check-standalone (its daemon test takes the fixed /tmp socket of test's).
NB_PARALLEL_GOALS := test lint pi next pi-test next-test py-test lint-% hello nbdev spike kbdtest
NB_JOBS_FLAG = $(if $(filter 0,$(MAKELEVEL)),$(if $(and $(word 2,$(MAKECMDGOALS)),$(filter-out \
  $(NB_PARALLEL_GOALS),$(MAKECMDGOALS))),,-j$(NB_JOBS)))

# n when this run is `make -n`, at the top or in a sub-make (release's): the checks made when the makefiles are read
# (nb_flags_check) then change nothing. MFLAGS holds the options alone (-n, -sn,
# --no-print-directory), never a variable, in make 3.81 and 4.x alike. The options with their argument in the same
# word are left out: the n of make 4's -Oline or -Onone (or of -I dir, -j, -l) is not -n.
NB_DRYRUN := $(findstring n,$(filter-out --% -O% -I% -j% -l%,$(filter -%,$(MFLAGS))))

# The daemon variant: the engine names joined with "-", or testeng (the platform's test engine) when no module
# registered one. Binaries: $(HOSTDIR)/nextboxd-<variant>, $(PIDIR)/nextboxd-<variant>.
nb_empty :=
nb_space := $(nb_empty) $(nb_empty)
NB_VARIANT = $(if $(strip $(NB_ENGINES)),$(subst $(nb_space),-,$(strip $(NB_ENGINES))),testeng)
NB_HOST_DAEMON = $(HOSTDIR)/nextboxd-$(NB_VARIANT)
NB_PI_DAEMON   = $(PIDIR)/nextboxd-$(NB_VARIANT)

# The release header of the Next app (release.mk): the version, the installed file, the firmware id.
NB_RELEASE_H := $(GEN)/nb_release.h

# The host C tests, a table per test dir (the platform's in pi.mk and next.mk; a module may make its own). The table
# <T> is a list of words <name>:<src>,<src>,...: the test $(HOSTDIR)/test_<name>, built from <T>_DIR/tests/test_<name>.c
# and the sources after it, relative to <T>_DIR (or absolute). $(call nb_host_tests,<T>) makes its rules, with
#   <T>_DIR   the dir, relative to the top dir
#   <T>_CC    the compiler and the flags of every test
#   <T>_LINK  what every test links after its sources (objects, libraries)
#   <T>_DEP   the prerequisites of every test, coarse: every .c and .h of the dirs the tests read, the generated
#             headers and the objects they link, so an edit to any of them builds every test of the table again;
#             a new test source dir goes into it
# and sets <T>_BINS, the tests in table order (the run order). A test may have T_FLAGS_<name>, its own flags (a -l
# goes after the sources), T_CC_<name> in place of <T>_CC, and T_SRC_<name>, set before the call: its source is
# tests/test_$(T_SRC_<name>).c; or T_MAIN_<name>: its source is that file, relative to <T>_DIR (or absolute), for a
# test that lives with the tool it tests. The compile line names every file relative to the top dir.
nb_comma := ,
nb_rel = $(patsubst $(CURDIR)/%,%,$(abspath $(1)))
nb_test_name = $(firstword $(subst :, ,$(1)))
nb_test_list = $(subst $(nb_comma), ,$(word 2,$(subst :, ,$(1))))
# $(call nb_test_srcs,<T>,<word>,<name>): the sources of a test, its own first, relative to the top dir
nb_test_srcs = $(call nb_rel,$(foreach s,$(or $(T_MAIN_$(3)),tests/test_$(or $(T_SRC_$(3)),$(3)).c) $(call \
  nb_test_list,$(2)),$(if $(filter /%,$(s)),$(s),$($(1)_DIR)/$(s))))
# $(call nb_host_test,<T>,<name>,<sources>), under $(eval): the rule of a test
define nb_host_test
$(HOSTDIR)/test_$(2): $(3) $($(1)_DEP)
	@mkdir -p $$(@D)
	$$(strip $$(or $$(T_CC_$(2)),$$($(1)_CC)) $$(filter-out -l%,$$(T_FLAGS_$(2))) -o $$@ $(3) $$($(1)_LINK) \
	  $$(filter -l%,$$(T_FLAGS_$(2))))
endef
nb_host_tests = $(eval $(1)_BINS := $(foreach w,$($(1)),$(HOSTDIR)/test_$(call nb_test_name,$(w))))$(foreach \
  w,$($(1)),$(eval $(call nb_host_test,$(1),$(call nb_test_name,$(w)),$(call nb_test_srcs,$(1),$(w),$(call \
  nb_test_name,$(w))))))

# The Pi's build image (platform/docker/pi-cross.Dockerfile: clang and an armhf sysroot, for the build machine's own
# arch). Its tag is the Dockerfile's hash, made here only: an edited Dockerfile is a new tag, so pi-image builds it and
# every Pi object compiles again (their compile line names the tag). `make -s pi-image-tag` prints it.
PI_DOCKERFILE := $(abspath $(NB_PLATFORM)/docker/pi-cross.Dockerfile)
PI_IMAGE := nextbox/pi-cross:$(shell git hash-object $(PI_DOCKERFILE) | cut -c1-12)

# The Pi's compiler and strip: clang, lld and llvm-strip in PI_IMAGE, the build machine's own arch (no QEMU), for
# armv6 with the image's armhf Alpine sysroot (musl, ALSA). The top dir (NB_MOUNT) is mounted at /src, the work dir.
# Every path given to them is relative to the top dir (pi_path; pi_inc for the -I flags of a list), so the debug info
# names /src/... files (debug-pi: substitute-path /src). -fuse-ld=lld is unused on a -c line, and clang warns about
# an unused argument (-Werror), hence -Wno-unused-command-line-argument.
PI_DOCKER = docker run --rm -v $(NB_MOUNT):/src -w /src $(PI_IMAGE)
PI_CC    = $(PI_DOCKER) clang --target=armv6-alpine-linux-musleabihf --sysroot=/sysroot -fuse-ld=lld \
  -Wno-unused-command-line-argument
PI_STRIP = $(PI_DOCKER) llvm-strip
# PI_READELF reads the attributes of what they built (GNU readelf -A). PI_RUN runs an armv6 binary of the build under
# QEMU in Alpine 3.23, the Pi's runtime musl, pinned by its multi-arch index digest (PI_ALPINE, the base of PI_IMAGE
# too: pi-image checks that its Dockerfile names it, and the image build that its sysroot's musl is this one's);
# paths as for PI_CC.
PI_READELF = $(PI_DOCKER) readelf
PI_ALPINE := alpine:3.23@sha256:469c9ea410b9215eaee7976ba6c0639039b444be8e5d638f7abbada189971eb2
PI_RUN   = docker run --rm --platform linux/arm/v6 -v $(NB_MOUNT):/src -w /src $(PI_ALPINE)
pi_path  = $(if $(filter-out $(NB_MOUNT)/%,$(abspath $(1))),$(error not under NB_MOUNT=$(NB_MOUNT) (mounted at \
  /src for the Pi build): $(filter-out $(NB_MOUNT)/%,$(abspath $(1)))),$(patsubst $(NB_MOUNT)/%,%,$(abspath $(1))))
pi_inc   = $(patsubst -I$(NB_MOUNT)/%,-I%,$(1))

# $(call nb_flags_check,<record>,<text>,<files>): when <text>, everything a set of files is built with (the compiler
# and strip lines, every flag, the version, a dev hook), is not the text in the file <record>, removes <files> and
# writes <text> to <record>, when the makefile is read (never under make -n): make 3.81 compares whole seconds, so a
# stamp written in the second of the last build would not be newer than its objects. The mount path is left out of
# the text (the Pi's objects name only /src). The Pi image's tag is its Dockerfile's hash, so another Dockerfile is
# another compile line. The same Dockerfile built again later (newer clang or sysroot packages from v3.23/main) keeps
# its tag, so its objects are not rebuilt, and CI's cached image and a local one can differ in package revisions.
nb_flags_check = $(if $(NB_DRYRUN),,$(if $(call nb_same,$(call nb_flags_text,$(2)),$(strip $(shell cat $(1) \
  2>/dev/null))),,$(shell rm -f $(3); mkdir -p $(dir $(1)); printf '%s\n' '$(subst ','\'',$(call nb_flags_text,$(2)))' \
  > $(1))))
nb_flags_text = $(strip $(subst -v $(NB_MOUNT):/src,-v TOP:/src,$(1)))
nb_same    = $(and $(findstring x$(1)x,x$(2)x),$(findstring x$(2)x,x$(1)x))

# z88dk in Docker for the Next apps (next.mk), the image pinned in next/Z88DK_IMAGE. $(call ZCC,<work dir>): zcc with
# the top dir mounted at /src and its work dir <work dir> (a path under /src).
Z88DK_IMAGE_FILE := $(NB_PLATFORM)/next/Z88DK_IMAGE
Z88DK_IMAGE := $(shell cat $(Z88DK_IMAGE_FILE))
ZCC = docker run --rm -v $(NB_MOUNT):/src -w $(1) $(Z88DK_IMAGE) zcc +zxn -subtype=nex -clib=sdcc_iy -SO3 --list \
  --c-code-in-asm

# The lint tools' image (lint.mk: platform/docker/lint.Dockerfile).
LINT_IMAGE := nextbox/lint:3

# The module interface: a module's module.mk appends to these (platform/README.md, "Adding a module").
NB_ENGINES       :=
NB_ENGINE_SRC    :=
NB_ENGINE_OBJ    :=
NB_ENGINE_CFLAGS :=
NB_ENGINE_DEPS   :=
NB_NEXT_APPS     :=
MODULE_TESTS     :=
MODULE_PY_TESTS  :=
LINT_C_SRC       :=
LINT_C_INC       :=
NB_RELEASE_APP   :=
NB_RELEASE_NAME  :=
NB_FWID          :=
NB_INSTALL_NEX   :=
NB_RELEASE_MAKEFLAGS :=
NB_RELEASE_CHECKS    :=
