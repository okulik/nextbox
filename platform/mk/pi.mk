# SPDX-License-Identifier: MIT
# The nextboxd build, shared by the root Makefile, platform/Makefile, platform/pi/Makefile and module.mk files.
# The includer sets BUILD (absolute: all output goes under it) and NB_PLATFORM (the platform dir, relative to the
# includer's directory).
#
# A firmware module registers an engine in its module.mk with:
#   NB_ENGINES       += <name>            engine names; the first one is the default
#   NB_ENGINE_SRC    += <abs paths>       C sources built with the daemon (our C: -Werror)
#   NB_ENGINE_OBJ    += <abs paths>       objects the module builds itself, under $(BUILD)/$(NB_ARCH)
#   NB_ENGINE_CFLAGS += -I<abs paths>     include paths for its sources
#   NB_ENGINE_DEPS   += <targets>         made before any of it is compiled (or linted)
# The module's variables are read when the rules run, so the module is included after this file.

# Flags shared by the daemon and the modules' objects (SLOOP's sources need the same float settings).
NB_WARN      := -Wall -Wextra -Werror
NB_HOSTCC    ?= cc
NB_HOSTBASE  := -O2 -ffp-contract=off
NB_CROSSBASE := -g -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off

# host (the Mac's cc, null audio) or pi (the pi-build container, ALSA): where engine objects go.
NB_ARCH ?= host

# The daemon variant: the engine names joined with "-", or testeng (the platform's test engine) when no module
# registered one. Binaries: $(BUILD)/host/nextboxd-<variant>, $(BUILD)/pi/nextboxd-<variant>.
nb_empty :=
nb_space := $(nb_empty) $(nb_empty)
NB_VARIANT = $(if $(strip $(NB_ENGINES)),$(subst $(nb_space),-,$(strip $(NB_ENGINES))),testeng)
NB_HOST_DAEMON = $(BUILD)/host/nextboxd-$(NB_VARIANT)
NB_PI_DAEMON   = $(BUILD)/pi/nextboxd-$(NB_VARIANT)

NB_IMAGE := sloopnext/pi-build:3.23

# The targets below are for the top-level makefiles (root, platform/Makefile: NB_TOP set); platform/pi/Makefile
# only takes the variables above.
ifdef NB_TOP

VERSION := $(shell git describe --always --dirty 2>/dev/null || echo unknown)

# platform/pi/Makefile with the modules' engines.
NB_PI_MAKE = $(MAKE) --no-print-directory -C $(NB_PLATFORM)/pi BUILD=$(BUILD) \
  NB_ENGINES='$(strip $(NB_ENGINES))' NB_ENGINE_SRC='$(strip $(NB_ENGINE_SRC))' \
  NB_ENGINE_OBJ='$(strip $(NB_ENGINE_OBJ))' NB_ENGINE_CFLAGS='$(strip $(NB_ENGINE_CFLAGS))'

.PHONY: pi-test nextboxd-host pi-image pi pi-cross
.SECONDEXPANSION:

# The platform's C tests, the host daemons (nextboxd-testeng and nextboxd-<variant>) and a host run of testeng.
pi-test: $$(NB_ENGINE_DEPS) $$(NB_ENGINE_OBJ)
	$(NB_PI_MAKE) test

nextboxd-host: $$(NB_ENGINE_DEPS) $$(NB_ENGINE_OBJ)
	$(NB_PI_MAKE) host

pi-image:
	@docker image inspect $(NB_IMAGE) >/dev/null 2>&1 || \
	  docker build --platform linux/arm/v6 -t $(NB_IMAGE) -f $(NB_PLATFORM)/docker/pi-build.Dockerfile $(NB_PLATFORM)/docker

# The cross build runs this makefile again inside the container (the top dir mounted at /src), as pi-cross.
pi: pi-image $$(NB_ENGINE_DEPS)
	docker run --rm --platform linux/arm/v6 -v $(CURDIR):/src -w /src $(NB_IMAGE) \
	  make pi-cross NB_ARCH=pi SLOOPD_VERSION='$(VERSION)'

pi-cross: $$(NB_ENGINE_OBJ)
	$(NB_PI_MAKE) cross

endif
