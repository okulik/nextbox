# SPDX-License-Identifier: MIT
# The nextboxd build, shared by the root Makefile, platform/Makefile, platform/pi/Makefile and module.mk files.
# The includer reads defs.mk first (PI_IMAGE) and sets BUILD (absolute: all output goes under it) and NB_PLATFORM
# (the platform dir, relative to the includer's directory).
#
# A firmware module registers an engine in its module.mk with:
#   NB_ENGINES       += <name>            engine names; the first one is the default
#   NB_ENGINE_SRC    += <abs paths>       C sources built with the daemon (our C: -Werror)
#   NB_ENGINE_OBJ    += <names>           objects the module builds itself (x.o): its rules make $(BUILD)/host/x.o
#                                         with NB_HOSTCC and $(BUILD)/pi/x.o with PI_CC
#   NB_ENGINE_CFLAGS += -I<abs paths>     include paths for its sources
#   NB_ENGINE_DEPS   += <targets>         made before any of it is compiled (or linted)
# The module's variables are read when the rules run, so the module is included after this file.

# Flags shared by the daemon and the modules' objects (SLOOP's sources need the same float settings).
NB_WARN      := -Wall -Wextra -Werror
NB_HOSTCC    ?= cc
NB_HOSTBASE  := -O2 -ffp-contract=off
NB_CROSSBASE := -g -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off

# The daemon variant: the engine names joined with "-", or testeng (the platform's test engine) when no module
# registered one. Binaries: $(BUILD)/host/nextboxd-<variant>, $(BUILD)/pi/nextboxd-<variant>.
nb_empty :=
nb_space := $(nb_empty) $(nb_empty)
NB_VARIANT = $(if $(strip $(NB_ENGINES)),$(subst $(nb_space),-,$(strip $(NB_ENGINES))),testeng)
NB_HOST_DAEMON = $(BUILD)/host/nextboxd-$(NB_VARIANT)
NB_PI_DAEMON   = $(BUILD)/pi/nextboxd-$(NB_VARIANT)

# The Pi's compiler and strip: clang, lld and llvm-strip in PI_IMAGE (platform/mk/defs.mk), the build machine's own
# arch (no QEMU), for armv6 with the image's armhf Alpine sysroot (musl, ALSA). The top dir (NB_MOUNT) is mounted at
# /src, the work dir. Every path given to them is relative to the top dir (pi_path; pi_inc for the -I flags of a
# list), so the debug info names /src/... files (debug-pi: substitute-path /src). -fuse-ld=lld is unused on a -c line,
# and clang warns about an unused argument (-Werror), hence -Wno-unused-command-line-argument.
NB_MOUNT ?= $(CURDIR)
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
pi_path  = $(if $(filter-out $(NB_MOUNT)/%,$(abspath $(1))),$(error not under NB_MOUNT=$(NB_MOUNT) (mounted at /src for \
  the Pi build): $(filter-out $(NB_MOUNT)/%,$(abspath $(1)))),$(patsubst $(NB_MOUNT)/%,%,$(abspath $(1))))
pi_inc   = $(patsubst -I$(NB_MOUNT)/%,-I%,$(1))

# $(call pi_flags_check,<record>,<text>,<files>): when <text>, everything a set of Pi files is built with (the
# compiler and strip lines, every flag, the version), is not the text in the file <record>, removes <files> and
# writes <text> to <record>, when the makefile is read: make 3.81 compares whole seconds, so a stamp written in the
# second of the last build would not be newer than its objects. The mount path is left out of the text (the objects
# name only /src). The image's tag is its Dockerfile's hash, so another Dockerfile is another compile line. The same
# Dockerfile built again later (newer clang or sysroot packages from v3.23/main) keeps its tag, so its objects are not
# rebuilt, and CI's cached image and a local one can differ in package revisions.
pi_flags_check = $(if $(call nb_same,$(call nb_pi_text,$(2)),$(strip $(shell cat $(1) 2>/dev/null))),,$(shell \
  rm -f $(3); mkdir -p $(dir $(1)); printf '%s\n' '$(subst ','\'',$(call nb_pi_text,$(2)))' > $(1)))
nb_pi_text = $(strip $(subst -v $(NB_MOUNT):/src,-v TOP:/src,$(1)))
nb_same    = $(and $(findstring x$(1)x,x$(2)x),$(findstring x$(2)x,x$(1)x))

# The targets below are for the top-level makefiles (root, platform/Makefile: NB_TOP set); platform/pi/Makefile
# only takes the variables above.
ifdef NB_TOP

# --tags: a lightweight tag (git tag v0.6.0) names the release as an annotated one does (git tag -a).
VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)

# The release header of the Next app: the version (VERSION, the one this make run also gives nextboxd as
# NEXTBOXD_VERSION and the payload: release.mk), in capitals for the screen, the installed file and the firmware id
# the module names (NB_INSTALL_NEX, NB_FWID: module.mk; empty when no module sets them). Rewritten only when its text
# changes, so the app builds again only then.
NB_RELEASE_H = $(BUILD)/gen/nb_release.h
NB_VERSION_UC = $(shell echo '$(VERSION)' | tr a-z A-Z)

.PHONY: nb-release-h-force
$(NB_RELEASE_H): nb-release-h-force
	@mkdir -p $(@D)
	@{ echo '/* Generated by the build (platform/mk/pi.mk): the release version, the installed file, the firmware id. */'; \
	  echo '#define NB_VERSION "$(VERSION)"'; echo '#define NB_VERSION_UC "$(NB_VERSION_UC)"'; \
	  echo '#define NB_INSTALL_NEX "$(NB_INSTALL_NEX)"'; echo '#define NB_FWID "$(NB_FWID)"'; } > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv -f $@.tmp $@; echo "$@: $(VERSION)"; fi

# platform/pi/Makefile with the modules' engines, the top dir and this run's version.
NB_PI_MAKE = $(MAKE) --no-print-directory -C $(NB_PLATFORM)/pi BUILD=$(BUILD) NB_MOUNT=$(NB_MOUNT) \
  NEXTBOXD_VERSION='$(VERSION)' NB_ENGINES='$(strip $(NB_ENGINES))' NB_ENGINE_SRC='$(strip $(NB_ENGINE_SRC))' \
  NB_ENGINE_OBJ='$(strip $(NB_ENGINE_OBJ))' NB_ENGINE_CFLAGS='$(strip $(NB_ENGINE_CFLAGS))'

.PHONY: pi-test nextboxd-host pi-image pi-image-tag pi
.SECONDEXPANSION:

# The platform's C tests, the host daemons (nextboxd-testeng and nextboxd-<variant>) and a host run of testeng.
pi-test: $$(NB_ENGINE_DEPS) $$(addprefix $(BUILD)/host/,$$(NB_ENGINE_OBJ))
	+$(NB_PI_MAKE) test

nextboxd-host: $$(NB_ENGINE_DEPS) $$(addprefix $(BUILD)/host/,$$(NB_ENGINE_OBJ))
	+$(NB_PI_MAKE) host

# PI_IMAGE, built for the build machine's own platform when no image has its tag (CI builds it through its cache).
pi-image:
	@grep -q '^FROM .*$(PI_ALPINE)$$' $(PI_DOCKERFILE) || \
	  { echo "pi-image: $(PI_DOCKERFILE) is not FROM $(PI_ALPINE) (PI_RUN's image)"; exit 1; }
	@docker image inspect $(PI_IMAGE) >/dev/null 2>&1 || \
	  docker build -t $(PI_IMAGE) -f $(PI_DOCKERFILE) $(dir $(PI_DOCKERFILE))

pi-image-tag:
	@echo $(PI_IMAGE)

# The Pi daemon: $(NB_PI_DAEMON) and its .stripped, file targets of platform/pi/Makefile compiled and linked by
# PI_CC (the modules' objects by their own rules); nothing runs when nothing changed.
pi: $$(NB_ENGINE_DEPS) $$(addprefix $(BUILD)/pi/,$$(NB_ENGINE_OBJ)) | pi-image
	+$(NB_PI_MAKE) pi

endif
